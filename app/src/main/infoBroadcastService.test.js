const test = require('node:test');
const assert = require('node:assert/strict');
const InfoBroadcastService = require('./infoBroadcastService');

test('RSS headlines are parsed as short attributed items', () => {
  const xml = `<?xml version="1.0"?><rss><channel><item>
    <title><![CDATA[国内ニュースの見出し]]></title>
    <link>https://www.nhk.or.jp/news/example.html</link>
    <description><![CDATA[短い要約です。]]></description>
    <guid>news-001</guid>
    <pubDate>Sat, 12 Dec 2026 10:00:00 +0900</pubDate>
  </item></channel></rss>`;
  const rows = InfoBroadcastService.parseRssFeed(xml, 'NHK');
  assert.equal(rows.length, 1);
  assert.equal(rows[0].title, '国内ニュースの見出し');
  assert.equal(rows[0].summary, '短い要約です。');
  assert.equal(rows[0].source, 'NHK');
  assert.equal(rows[0].url, 'https://www.nhk.or.jp/news/example.html');
  assert.ok(rows[0].publishedAt > 0);
});

test('JMA Atom entries classify earthquake, tsunami and weather bulletins', () => {
  const now = Date.parse('2026-12-12T10:00:00+09:00');
  const xml = `<feed>
    <entry><id>eq-1</id><title>震度速報 北海道</title><updated>2026-12-12T09:59:00+09:00</updated><link href="https://www.data.jma.go.jp/eq/1"/></entry>
    <entry><id>ts-1</id><title>津波注意報</title><updated>2026-12-12T09:58:00+09:00</updated><link href="https://www.data.jma.go.jp/ts/1"/></entry>
    <entry><id>wa-1</id><title>大雨警報</title><updated>2026-12-12T09:57:00+09:00</updated></entry>
    <entry><id>old-1</id><title>地震情報</title><updated>2026-12-12T08:00:00+09:00</updated></entry>
  </feed>`;
  const rows = InfoBroadcastService.parseAtomFeed(xml, 'warning', now);
  assert.deepEqual(rows.map(row => row.type).sort(), ['earthquake', 'tsunami', 'weather']);
  assert.equal(rows.find(row => row.id === 'ts-1').source, '気象庁');
});

test('JMA forecast parser selects configured area and forecast values', () => {
  const payload = [{
    reportDatetime: '2026-12-12T09:00:00+09:00',
    timeSeries: [
      {
        timeDefines: ['2026-12-12T12:00:00+09:00'],
        areas: [{
          area: { code: '270000', name: '大阪府' },
          weathers: ['晴れ時々くもり'],
          weatherCodes: ['101'],
          winds: ['北の風'],
          waves: ['０．５メートル']
        }]
      },
      {
        timeDefines: ['2026-12-12T12:00:00+09:00'],
        areas: [{ area: { code: '270000', name: '大阪府' }, pops: ['20'] }]
      },
      {
        timeDefines: ['2026-12-12T12:00:00+09:00'],
        areas: [{ area: { code: '270000', name: '大阪府' }, temps: ['12'] }]
      }
    ]
  }];
  const result = InfoBroadcastService.parseJmaForecast(payload, '270000');
  assert.equal(result.areaName, '大阪府');
  assert.equal(result.weather, '晴れ時々くもり');
  assert.equal(result.temperature, '12');
  assert.equal(result.precipitationProbability, '20');
  assert.equal(result.source, '気象庁');
});

test('ranking API frames are normalized into separate Nico and Kick streamer lists', () => {
  const now = Date.now();
  const payload = {
    status: 'ok',
    frames: {
      nico: {
        status: 'ok',
        fetchedAt: new Date(now - 1000).toISOString(),
        entries: [{
          id: 'lv123456789',
          name: 'ニコ生配信者',
          title: 'テスト配信',
          overallScore: 80,
          nicoConcurrentEstimate: { value: 120, at: now - 1000 },
          activeEstimate: 42,
          activeEstimateAt: now - 1000,
          gift: 300,
          advertising: 20
        }]
      },
      kick: {
        status: 'ok',
        fetchedAt: new Date(now - 2000).toISOString(),
        entries: [{
          id: 'kickstreamer',
          name: 'KickStreamer',
          title: 'Live test',
          overallScore: 70,
          viewers: 240,
          activeUsers: 55,
          activePartial: false,
          activeWindowSeconds: 600
        }]
      }
    }
  };
  const result = InfoBroadcastService.normalizeRankings(payload, now);
  assert.equal(result.nico[0].viewers, 120);
  assert.equal(result.nico[0].active, 42);
  assert.equal(result.kick[0].viewers, 240);
  assert.equal(result.kick[0].active, 55);
  assert.equal(result.kick[0].platform, 'kick');

  const stalePayload = JSON.parse(JSON.stringify(payload));
  stalePayload.frames.nico.entries[0].nicoConcurrentEstimate.at = now - 240000;
  stalePayload.frames.nico.entries[0].activeEstimateAt = now - 240000;
  stalePayload.frames.kick.entries[0].activePartial = true;
  const staleResult = InfoBroadcastService.normalizeRankings(stalePayload, now);
  assert.equal(staleResult.nico[0].viewers, null);
  assert.equal(staleResult.nico[0].active, null);
  assert.equal(staleResult.kick[0].active, null);
});

test('AI news is shown only when the source is human-reviewed and unexpired', () => {
  const now = Date.now();
  const valid = {
    schema: 1,
    status: 'ok',
    publication: 'human-reviewed',
    generatedAt: now - 1000,
    expiresAt: now + 60000,
    rows: [{
      platform: 'nico',
      id: 'lv123456789',
      title: 'AI配信ニュース',
      summary: '確認済みの短い要約',
      approvedAt: now - 500,
      expiresAt: now + 30000,
      observedAt: now - 1500
    }]
  };
  assert.equal(InfoBroadcastService.normalizeAiNews(valid, now).length, 1);
  assert.equal(InfoBroadcastService.normalizeAiNews({ ...valid, publication: 'review-required' }, now).length, 0);
  assert.equal(InfoBroadcastService.normalizeAiNews({ ...valid, expiresAt: now - 1 }, now).length, 0);
});

test('settings keep safe HTTPS feeds and clamp the rotation interval', () => {
  const service = new InfoBroadcastService({ userDataPath: require('os').tmpdir() });
  const settings = service.sanitizeSettings({
    rankingBaseUrl: 'https://ranking.example.jp/path',
    newsRssUrl: 'https://news.example.jp/rss.xml',
    weatherAreaCode: '270000',
    sceneSeconds: 1,
    displayMode: 'overlay',
    autoStart: true
  });
  assert.equal(settings.rankingBaseUrl, 'https://ranking.example.jp');
  assert.equal(settings.newsRssUrl, 'https://news.example.jp/rss.xml');
  assert.equal(settings.sceneSeconds, 20);
  assert.equal(settings.displayMode, 'overlay');
  assert.equal(settings.autoStart, true);
  assert.equal(service.sanitizeSettings({ newsRssUrl: 'http://127.0.0.1/private' }).newsRssUrl, InfoBroadcastService.DEFAULTS.newsRssUrl);
});
