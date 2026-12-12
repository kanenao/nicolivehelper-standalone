const http = require('http');
const fs = require('fs');
const path = require('path');
const os = require('os');
const WebSocket = require('ws');

const DEFAULTS = Object.freeze({
  rankingBaseUrl: 'https://kane-nao.tail7d733c.ts.net',
  rankingFallbackUrl: 'https://kanachin-app-collection.kanenao0224.workers.dev',
  weatherAreaCode: '270000',
  newsRssUrl: 'https://www.nhk.or.jp/rss/news/cat0.xml',
  displayMode: 'full',
  sceneSeconds: 45,
  autoStart: false
});

const JMA_FEEDS = [
  { key: 'earthquake', url: 'https://www.data.jma.go.jp/developer/xml/feed/eqvol.xml' },
  { key: 'warning', url: 'https://www.data.jma.go.jp/developer/xml/feed/extra.xml' },
  { key: 'regular', url: 'https://www.data.jma.go.jp/developer/xml/feed/regular.xml' }
];

function safeText(value, max = 240) {
  return String(value == null ? '' : value)
    .replace(/<[^>]*>/g, ' ')
    .replace(/[\u0000-\u001f\u007f]/g, ' ')
    .replace(/\s+/g, ' ')
    .trim()
    .slice(0, max);
}

function decodeXml(value) {
  return String(value || '')
    .replace(/<!\[CDATA\[([\s\S]*?)\]\]>/g, '$1')
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&apos;/g, "'")
    .replace(/&#(\d+);/g, (_, n) => String.fromCodePoint(Math.min(0x10ffff, Number(n))))
    .replace(/&#x([0-9a-f]+);/gi, (_, n) => String.fromCodePoint(Math.min(0x10ffff, parseInt(n, 16))))
    .replace(/&amp;/g, '&');
}

function tagValue(block, tag) {
  const match = new RegExp('<(?:[A-Za-z0-9_-]+:)?' + tag + '\\b[^>]*>([\\s\\S]*?)<\\/(?:[A-Za-z0-9_-]+:)?' + tag + '\\s*>', 'i').exec(block);
  return match ? safeText(decodeXml(match[1]), 1200) : '';
}

function attributeValue(block, attribute) {
  const match = new RegExp("\\b" + attribute + "=[\"']([^\"']+)[\"']", "i").exec(block);
  return match ? decodeXml(match[1]) : '';
}

function parseRssFeed(xml, source = 'ニュース') {
  const items = [];
  const matches = String(xml || '').match(/<item\b[\s\S]*?<\/item>/gi) || [];
  for (const block of matches.slice(0, 80)) {
    const title = tagValue(block, 'title');
    const link = tagValue(block, 'link');
    const description = tagValue(block, 'description');
    const dateText = tagValue(block, 'pubDate') || tagValue(block, 'date');
    const timestamp = Date.parse(dateText) || 0;
    if (!title) continue;
    items.push({
      id: tagValue(block, 'guid') || link || title,
      title: safeText(title, 180),
      summary: safeText(description, 260),
      url: /^https:\/\/[^/\s]+/i.test(link) ? link : '',
      source: safeText(source, 60),
      publishedAt: timestamp > 0 ? timestamp : null
    });
  }
  return items;
}

function classifyJmaAlert(title, feedKey) {
  const text = String(title || '');
  if (/緊急地震速報/.test(text)) return 'emergency';
  if (/津波/.test(text)) return 'tsunami';
  if (/地震|震度|震源|長周期地震動|火山/.test(text) || feedKey === 'earthquake') return 'earthquake';
  if (/特別警報|警報|注意報|大雨|洪水|暴風|暴風雪|大雪|高潮|竜巻|土砂災害/.test(text)) return 'weather';
  return '';
}

function parseAtomFeed(xml, feedKey = 'warning', now = Date.now()) {
  const entries = [];
  const blocks = String(xml || '').match(/<entry\b[\s\S]*?<\/entry>/gi) || [];
  for (const block of blocks.slice(0, 100)) {
    const title = tagValue(block, 'title');
    const updatedText = tagValue(block, 'updated') || tagValue(block, 'published');
    const updatedAt = Date.parse(updatedText) || 0;
    const type = classifyJmaAlert(title, feedKey);
    if (!title || !type || !updatedAt || updatedAt > now + 30000 || now - updatedAt > 30 * 60 * 1000) continue;
    const linkMatch = /<link\b([^>]*)\/?\s*>/i.exec(block);
    entries.push({
      id: tagValue(block, 'id') || (title + '|' + updatedAt),
      title: safeText(title, 180),
      type,
      source: '気象庁',
      updatedAt,
      url: linkMatch ? attributeValue(linkMatch[1], 'href') : ''
    });
  }
  return entries;
}

function parseJmaForecast(payload, areaCode, now = Date.now()) {
  const report = Array.isArray(payload) ? payload[0] : null;
  if (!report || !Array.isArray(report.timeSeries)) throw new Error('気象庁の予報データ形式を確認できません。');
  const findArea = (series) => {
    if (!series || !Array.isArray(series.areas)) return null;
    return series.areas.find(item => String(item.area && item.area.code) === String(areaCode)) ||
      (series.areas.length === 1 ? series.areas[0] : null);
  };
  const weatherSeries = report.timeSeries.find((series) => series.areas && series.areas.some(item => item.weathers || item.weatherCodes)) || report.timeSeries[0];
  const weatherArea = findArea(weatherSeries);
  if (!weatherArea) throw new Error('指定地域の予報データがありません。');
  const temperatureSeries = report.timeSeries.find((series) => series.areas && series.areas.some(item => item.temps || item.tempsMin || item.tempsMax));
  const temperatureArea = findArea(temperatureSeries);
  const probabilitySeries = report.timeSeries.find((series) => series.areas && series.areas.some(item => item.pops));
  const probabilityArea = findArea(probabilitySeries);
  const timeDefines = weatherSeries.timeDefines || [];
  const forecast = {
    areaCode: String((weatherArea.area && weatherArea.area.code) || areaCode),
    areaName: safeText(weatherArea.area && weatherArea.area.name || '指定地域', 80),
    weather: safeText((weatherArea.weathers || [])[0] || '', 120),
    weatherCode: safeText((weatherArea.weatherCodes || [])[0] || '', 12),
    wind: safeText((weatherArea.winds || [])[0] || '', 80),
    wave: safeText((weatherArea.waves || [])[0] || '', 80),
    temperature: temperatureArea ? safeText((temperatureArea.temps || [])[0] || '', 20) : '',
    precipitationProbability: probabilityArea ? safeText((probabilityArea.pops || [])[0] || '', 12) : '',
    forecastAt: timeDefines[0] ? Date.parse(timeDefines[0]) || null : null,
    publishedAt: Date.parse(report.reportDatetime || '') || now,
    source: '気象庁'
  };
  return forecast;
}

function validHttpsUrl(value, allowLoopback = false, preservePath = false) {
  try {
    const url = new URL(String(value || '').trim());
    if (url.protocol !== 'https:' && !(allowLoopback && url.protocol === 'http:' && ['127.0.0.1', 'localhost', '::1'].includes(url.hostname))) return '';
    if (url.username || url.password || url.port && url.port !== '443') return '';
    if (!allowLoopback && (url.hostname === 'localhost' || url.hostname.endsWith('.local') || /^\d{1,3}(?:\.\d{1,3}){3}$/.test(url.hostname))) return '';
    return preservePath ? url.toString() : url.origin;
  } catch (e) {
    return '';
  }
}

function normalizeRankings(payload, now = Date.now()) {
  if (!payload || payload.status !== 'ok' || !payload.frames) throw new Error('ランキングAPIの応答が未取得です。');
  const result = { nico: [], kick: [], fetchedAt: null, source: 'KANACHIN LIVE AI RANKING' };
  const frameTimes = [];
  for (const platform of ['nico', 'kick']) {
    const frame = payload.frames[platform];
    const fetchedAt = Date.parse(frame && frame.fetchedAt || '');
    if (!frame || frame.status !== 'ok' || !Array.isArray(frame.entries) || !fetchedAt || fetchedAt > now + 30000 || now - fetchedAt > 15 * 60 * 1000) continue;
    frameTimes.push(fetchedAt);
    const rows = frame.entries.filter(row => row && typeof row.id === 'string').map(row => {
      const estimateAt = Number(row.nicoConcurrentEstimate && row.nicoConcurrentEstimate.at);
      const activeAt = Number(row.activeEstimateAt);
      const viewers = platform === 'nico'
        ? (Number.isFinite(estimateAt) && estimateAt <= now + 30000 && now - estimateAt <= 180000
          ? Number(row.nicoConcurrentEstimate.value)
          : null)
        : Number(row.viewers);
      const active = platform === 'nico'
        ? (Number.isFinite(activeAt) && activeAt <= now + 30000 && now - activeAt <= 180000
          ? Number(row.activeEstimate)
          : null)
        : (row.activePartial !== true && row.activeWindowSeconds === 600 ? Number(row.activeUsers) : null);
      return {
        platform,
        id: row.id,
        name: safeText(row.name || row.id, 90),
        title: safeText(row.title || '番組タイトル未取得', 160),
        category: safeText(row.category || row.game || '', 70),
        viewers: Number.isFinite(viewers) && viewers >= 0 ? viewers : null,
        active: Number.isFinite(active) && active >= 0 ? active : null,
        score: Number.isFinite(Number(row.overallScore)) ? Number(row.overallScore) : null,
        gift: Number.isFinite(Number(row.gift)) ? Number(row.gift) : null,
        advertising: Number.isFinite(Number(row.advertising)) ? Number(row.advertising) : null,
        startedAt: row.startedAt || null,
        url: platform === 'nico' ? 'https://live.nicovideo.jp/watch/' + encodeURIComponent(row.id) : 'https://kick.com/' + encodeURIComponent(row.id)
      };
    });
    rows.sort((a, b) => (b.score ?? -1) - (a.score ?? -1) || (b.viewers ?? -1) - (a.viewers ?? -1));
    result[platform] = rows.slice(0, 8);
  }
  if (!result.nico.length && !result.kick.length) throw new Error('最新のニコニコ・Kick配信データがありません。');
  result.fetchedAt = frameTimes.length ? Math.min(...frameTimes) : null;
  result.stale = frameTimes.some(at => now - at > 180000);
  return result;
}

function normalizeAiNews(payload, now = Date.now()) {
  if (!payload || payload.schema !== 1 || payload.status !== 'ok' || payload.publication !== 'human-reviewed' ||
      !Number.isFinite(payload.generatedAt) || payload.generatedAt > now || !Number.isFinite(payload.expiresAt) || payload.expiresAt <= now ||
      !Array.isArray(payload.rows)) return [];
  return payload.rows.filter(row => row && ['nico', 'kick'].includes(row.platform) &&
      typeof row.id === 'string' && typeof row.title === 'string' && typeof row.summary === 'string' &&
      Number.isFinite(row.approvedAt) && row.approvedAt <= now && row.expiresAt > now)
    .slice(0, 30)
    .map(row => ({
      id: row.platform + '|' + row.id + '|' + row.observedAt,
      title: safeText(row.title, 180),
      summary: safeText(row.summary, 320),
      source: 'KANACHIN AI配信分析',
      platform: row.platform,
      url: row.platform === 'nico' ? 'https://live.nicovideo.jp/watch/' + encodeURIComponent(row.id) : 'https://kick.com/' + encodeURIComponent(row.id),
      publishedAt: row.approvedAt
    }));
}

class InfoBroadcastService {
  constructor(options = {}) {
    this.fetchImpl = options.fetchImpl || global.fetch;
    this.settingsPath = options.userDataPath ? path.join(options.userDataPath, 'obs-info-broadcast.json') : path.join(os.tmpdir(), 'obs-info-broadcast-settings.json');
    this.settings = Object.assign({}, DEFAULTS);
    this.loadSettings();
    this.server = null;
    this.wsServer = null;
    this.port = null;
    this.overlayUrl = '';
    this.timers = [];
    this.sceneTimer = null;
    this.running = false;
    this.busy = new Set();
    this.sceneIndex = 0;
    this.alertOverrideUntil = 0;
    this.knownAlertIds = new Set();
    this.state = {
      running: false,
      scene: 'weather',
      sceneUpdatedAt: Date.now(),
      weather: { status: 'pending', checkedAt: null, data: null },
      news: { status: 'pending', checkedAt: null, items: [] },
      streamers: { status: 'pending', checkedAt: null, data: null },
      aiNews: { status: 'pending', checkedAt: null, items: [] },
      alerts: { status: 'pending', checkedAt: null, items: [] },
      ticker: [],
      lastError: ''
    };
  }

  loadSettings() {
    try {
      const stored = JSON.parse(fs.readFileSync(this.settingsPath, 'utf8'));
      this.settings = this.sanitizeSettings(stored);
    } catch (e) {}
  }

  sanitizeSettings(raw = {}) {
    const rankingBaseUrl = validHttpsUrl(raw.rankingBaseUrl || DEFAULTS.rankingBaseUrl, true) || DEFAULTS.rankingBaseUrl;
    const rankingFallbackUrl = validHttpsUrl(raw.rankingFallbackUrl || DEFAULTS.rankingFallbackUrl, true) || DEFAULTS.rankingFallbackUrl;
    const newsRssUrl = validHttpsUrl(raw.newsRssUrl || DEFAULTS.newsRssUrl, false, true) || DEFAULTS.newsRssUrl;
    const area = String(raw.weatherAreaCode || DEFAULTS.weatherAreaCode).replace(/\D/g, '').slice(0, 6);
    const sceneSeconds = Number(raw.sceneSeconds);
    return {
      rankingBaseUrl,
      rankingFallbackUrl,
      weatherAreaCode: /^\d{6}$/.test(area) ? area : DEFAULTS.weatherAreaCode,
      newsRssUrl,
      displayMode: raw.displayMode === 'overlay' ? 'overlay' : 'full',
      sceneSeconds: Number.isFinite(sceneSeconds) ? Math.max(20, Math.min(180, Math.round(sceneSeconds))) : DEFAULTS.sceneSeconds,
      autoStart: raw.autoStart === true
    };
  }

  updateSettings(raw = {}) {
    this.settings = this.sanitizeSettings(Object.assign({}, this.settings, raw));
    try {
      fs.mkdirSync(path.dirname(this.settingsPath), { recursive: true });
      fs.writeFileSync(this.settingsPath, JSON.stringify(this.settings, null, 2), 'utf8');
    } catch (error) {
      throw new Error('設定を保存できません: ' + error.message);
    }
    if (this.running && this.sceneTimer) {
      clearInterval(this.sceneTimer);
      this.timers = this.timers.filter(timer => timer !== this.sceneTimer);
      this.sceneTimer = this.schedule(() => this.advanceScene(), this.settings.sceneSeconds * 1000);
    }
    this.broadcast({ type: 'settings', settings: this.settings });
    return this.settings;
  }

  async requestText(url, maxBytes = 2 * 1024 * 1024) {
    if (typeof this.fetchImpl !== 'function') throw new Error('この環境ではHTTP取得を利用できません。');
    const response = await this.fetchImpl(url, {
      headers: { accept: 'application/atom+xml, application/rss+xml, application/xml, application/json, text/xml;q=0.9, */*;q=0.8', 'user-agent': 'OBS-Nico-Mirror/1.0' },
      signal: AbortSignal.timeout(10000),
      redirect: 'follow'
    });
    if (!response || !response.ok) throw new Error('HTTP ' + (response && response.status || '取得失敗'));
    const length = Number(response.headers && response.headers.get && response.headers.get('content-length'));
    if (Number.isFinite(length) && length > maxBytes) throw new Error('取得データが上限サイズを超えています。');
    const text = await response.text();
    if (Buffer.byteLength(text, 'utf8') > maxBytes) throw new Error('取得データが上限サイズを超えています。');
    return text;
  }

  async requestJson(url, maxBytes = 2 * 1024 * 1024) {
    return JSON.parse(await this.requestText(url, maxBytes));
  }

  async startOverlayServer() {
    if (this.server && this.overlayUrl) return this.overlayUrl;
    const files = {
      '/info-overlay': ['info-overlay.html', 'text/html; charset=utf-8'],
      '/info-overlay.html': ['info-overlay.html', 'text/html; charset=utf-8'],
      '/info-overlay.js': ['info-overlay.js', 'text/javascript; charset=utf-8'],
      '/info-overlay.css': ['info-overlay.css', 'text/css; charset=utf-8']
    };
    const server = http.createServer((request, response) => {
      const pathname = new URL(request.url, 'http://127.0.0.1').pathname;
      if (pathname === '/health') {
        response.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' });
        response.end(JSON.stringify(this.getStatus()));
        return;
      }
      const file = files[pathname];
      if (!file) {
        response.writeHead(404);
        response.end('Not found');
        return;
      }
      try {
        const body = fs.readFileSync(path.join(__dirname, file[0]));
        response.writeHead(200, {
          'Content-Type': file[1],
          'Cache-Control': 'no-store',
          'X-Content-Type-Options': 'nosniff'
        });
        response.end(body);
      } catch (error) {
        response.writeHead(500);
        response.end('Overlay file unavailable');
      }
    });
    const wsServer = new WebSocket.Server({ noServer: true });
    server.on('upgrade', (request, socket, head) => {
      if (new URL(request.url, 'http://127.0.0.1').pathname !== '/ws') {
        socket.destroy();
        return;
      }
      wsServer.handleUpgrade(request, socket, head, client => wsServer.emit('connection', client, request));
    });
    wsServer.on('connection', client => {
      client.send(JSON.stringify({ type: 'state', state: this.getPublicState() }));
    });

    let selectedPort = null;
    for (let port = 18780; port <= 18789; port += 1) {
      try {
        await new Promise((resolve, reject) => {
          const onError = error => reject(error);
          server.once('error', onError);
          server.listen(port, '127.0.0.1', () => {
            server.removeListener('error', onError);
            resolve();
          });
        });
        selectedPort = port;
        break;
      } catch (error) {
        if (error.code !== 'EADDRINUSE') throw error;
      }
    }
    if (!selectedPort) throw new Error('情報番組用のローカルポートを確保できませんでした。');
    this.server = server;
    this.wsServer = wsServer;
    this.port = selectedPort;
    this.overlayUrl = 'http://127.0.0.1:' + selectedPort + '/info-overlay';
    return this.overlayUrl;
  }

  getPublicState() {
    return Object.assign({}, this.state, {
      settings: this.settings,
      generatedAt: Date.now()
    });
  }

  broadcast(message) {
    if (!this.wsServer) return;
    const payload = JSON.stringify(message);
    for (const client of this.wsServer.clients) {
      if (client.readyState === WebSocket.OPEN) {
        try { client.send(payload); } catch (e) {}
      }
    }
  }

  publish() {
    this.rebuildTicker();
    this.broadcast({ type: 'state', state: this.getPublicState() });
  }

  rebuildTicker() {
    const items = [];
    for (const alert of this.state.alerts.items.slice(0, 3)) {
      const published = new Date(alert.updatedAt).toLocaleTimeString('ja-JP', { timeZone: 'Asia/Tokyo', hour: '2-digit', minute: '2-digit' });
      items.push({ label: '発表', text: alert.title + '（' + published + '発表）', source: alert.source });
    }
    for (const story of this.state.news.items.slice(0, 4)) items.push({ label: 'NEWS', text: story.title, source: story.source });
    const weather = this.state.weather.data;
    if (weather) items.push({ label: '天気', text: weather.areaName + ' ' + weather.weather, source: '気象庁' });
    const streamers = this.state.streamers.data;
    if (streamers) {
      for (const row of [...streamers.nico.slice(0, 2), ...streamers.kick.slice(0, 2)]) {
        items.push({ label: row.platform === 'nico' ? 'ニコ生' : 'Kick', text: row.name + ' ／ ' + row.title, source: 'KANACHIN LIVE AI RANKING' });
      }
    }
    this.state.ticker = items.slice(0, 14);
  }

  schedule(fn, intervalMs) {
    const timer = setInterval(() => {
      Promise.resolve().then(fn).catch(error => {
        this.state.lastError = safeText(error.message || error, 180);
        this.publish();
      });
    }, intervalMs);
    if (timer.unref) timer.unref();
    this.timers.push(timer);
    return timer;
  }

  async start() {
    await this.startOverlayServer();
    if (this.running) return this.getStatus();
    this.running = true;
    this.state.running = true;
    this.schedule(() => this.refreshWeather(), 30 * 60 * 1000);
    this.schedule(() => this.refreshNews(), 5 * 60 * 1000);
    this.schedule(() => this.refreshStreamers(), 15 * 1000);
    this.schedule(() => this.refreshAiNews(), 60 * 1000);
    this.schedule(() => this.refreshJmaAlerts(), 60 * 1000);
    this.sceneTimer = this.schedule(() => this.advanceScene(), this.settings.sceneSeconds * 1000);
    await this.refreshNow();
    this.publish();
    return this.getStatus();
  }

  stop() {
    for (const timer of this.timers) clearInterval(timer);
    this.timers = [];
    this.sceneTimer = null;
    this.running = false;
    this.state.running = false;
    this.publish();
    return this.getStatus();
  }

  async refreshNow() {
    const tasks = await Promise.allSettled([
      this.refreshWeather(),
      this.refreshNews(),
      this.refreshStreamers(),
      this.refreshAiNews(),
      this.refreshJmaAlerts()
    ]);
    const failures = tasks.filter(task => task.status === 'rejected');
    this.state.lastError = failures.length ? failures.map(task => safeText(task.reason && task.reason.message || task.reason, 100)).join(' / ') : '';
    this.publish();
    return this.getStatus();
  }

  async runExclusive(key, callback) {
    if (this.busy.has(key)) return null;
    this.busy.add(key);
    try {
      return await callback();
    } finally {
      this.busy.delete(key);
    }
  }

  async refreshWeather() {
    return this.runExclusive('weather', async () => {
      const areaCode = this.settings.weatherAreaCode;
      try {
        const payload = await this.requestJson('https://www.jma.go.jp/bosai/forecast/data/forecast/' + areaCode + '.json', 1024 * 1024);
        this.state.weather = { status: 'ok', checkedAt: Date.now(), data: parseJmaForecast(payload, areaCode) };
      } catch (error) {
        this.state.weather = Object.assign({}, this.state.weather, { status: this.state.weather.data ? 'stale' : 'error', checkedAt: Date.now(), error: safeText(error.message, 160) });
      }
      this.publish();
      return this.state.weather;
    });
  }

  async refreshNews() {
    return this.runExclusive('news', async () => {
      try {
        const xml = await this.requestText(this.settings.newsRssUrl, 2 * 1024 * 1024);
        const hostname = new URL(this.settings.newsRssUrl).hostname.replace(/^www\./, '');
        const source = hostname.endsWith('nhk.or.jp') ? 'NHKニュース' : hostname;
        const items = parseRssFeed(xml, source);
        this.state.news = { status: items.length ? 'ok' : 'empty', checkedAt: Date.now(), items: items.slice(0, 30) };
      } catch (error) {
        this.state.news = Object.assign({}, this.state.news, { status: this.state.news.items.length ? 'stale' : 'error', checkedAt: Date.now(), error: safeText(error.message, 160) });
      }
      this.publish();
      return this.state.news;
    });
  }

  async rankingRequest(pathname) {
    const bases = [this.settings.rankingBaseUrl, this.settings.rankingFallbackUrl].filter(Boolean);
    let lastError = null;
    for (const base of [...new Set(bases)]) {
      try {
        const url = base.replace(/\/+$/, '') + pathname;
        return await this.requestJson(url, 3 * 1024 * 1024);
      } catch (error) {
        lastError = error;
      }
    }
    throw lastError || new Error('ランキングサーバーに接続できません。');
  }

  async refreshStreamers() {
    return this.runExclusive('streamers', async () => {
      try {
        const payload = await this.rankingRequest('/api/home-ranking-data');
        const data = normalizeRankings(payload);
        this.state.streamers = { status: data.stale ? 'stale' : 'ok', checkedAt: Date.now(), data };
      } catch (error) {
        this.state.streamers = Object.assign({}, this.state.streamers, { status: this.state.streamers.data ? 'stale' : 'error', checkedAt: Date.now(), error: safeText(error.message, 160) });
      }
      this.publish();
      return this.state.streamers;
    });
  }

  async refreshAiNews() {
    return this.runExclusive('aiNews', async () => {
      try {
        const payload = await this.rankingRequest('/api/live-ai-reviewed');
        const items = normalizeAiNews(payload);
        this.state.aiNews = { status: items.length ? 'ok' : 'empty', checkedAt: Date.now(), items };
      } catch (error) {
        this.state.aiNews = Object.assign({}, this.state.aiNews, { status: this.state.aiNews.items.length ? 'stale' : 'error', checkedAt: Date.now(), error: safeText(error.message, 160) });
      }
      this.publish();
      return this.state.aiNews;
    });
  }

  async refreshJmaAlerts() {
    return this.runExclusive('alerts', async () => {
      const results = await Promise.allSettled(JMA_FEEDS.map(async feed => {
        const xml = await this.requestText(feed.url, 2 * 1024 * 1024);
        return parseAtomFeed(xml, feed.key);
      }));
      const items = results.filter(x => x.status === 'fulfilled').flatMap(x => x.value);
      const unique = new Map();
      for (const item of items) unique.set(item.id, item);
      const sorted = [...unique.values()].sort((a, b) => b.updatedAt - a.updatedAt).slice(0, 20);
      const newlySeen = sorted.filter(item => !this.knownAlertIds.has(item.id));
      for (const item of sorted) this.knownAlertIds.add(item.id);
      if (this.knownAlertIds.size > 300) this.knownAlertIds = new Set([...this.knownAlertIds].slice(-150));
      if (newlySeen.length) {
        this.alertOverrideUntil = Date.now() + 30000;
        this.state.scene = 'alerts';
        this.state.sceneUpdatedAt = Date.now();
      }
      this.state.alerts = {
        status: results.some(x => x.status === 'fulfilled') ? 'ok' : (this.state.alerts.items.length ? 'stale' : 'error'),
        checkedAt: Date.now(),
        items: sorted
      };
      this.publish();
      return this.state.alerts;
    });
  }

  advanceScene() {
    const order = ['weather', 'news', 'streamers', 'aiNews'];
    if (Date.now() < this.alertOverrideUntil && this.state.alerts.items.length) {
      this.state.scene = 'alerts';
    } else {
      if (this.state.scene === 'alerts') this.sceneIndex = (this.sceneIndex + 1) % order.length;
      else this.sceneIndex = (this.sceneIndex + 1) % order.length;
      this.state.scene = order[this.sceneIndex];
    }
    this.state.sceneUpdatedAt = Date.now();
    this.publish();
    return this.state.scene;
  }

  getStatus() {
    return {
      running: this.running,
      overlayUrl: this.overlayUrl,
      port: this.port,
      scene: this.state.scene,
      weather: { status: this.state.weather.status, checkedAt: this.state.weather.checkedAt },
      news: { status: this.state.news.status, checkedAt: this.state.news.checkedAt, count: this.state.news.items.length },
      streamers: { status: this.state.streamers.status, checkedAt: this.state.streamers.checkedAt, nico: this.state.streamers.data ? this.state.streamers.data.nico.length : 0, kick: this.state.streamers.data ? this.state.streamers.data.kick.length : 0 },
      aiNews: { status: this.state.aiNews.status, checkedAt: this.state.aiNews.checkedAt, count: this.state.aiNews.items.length },
      alerts: { status: this.state.alerts.status, checkedAt: this.state.alerts.checkedAt, count: this.state.alerts.items.length },
      settings: this.settings,
      lastError: this.state.lastError
    };
  }

  dispose() {
    this.stop();
    if (this.wsServer) {
      try { this.wsServer.close(); } catch (e) {}
      this.wsServer = null;
    }
    if (this.server) {
      try { this.server.close(); } catch (e) {}
      this.server = null;
    }
    this.overlayUrl = '';
    this.port = null;
  }
}

InfoBroadcastService.DEFAULTS = DEFAULTS;
InfoBroadcastService.parseRssFeed = parseRssFeed;
InfoBroadcastService.parseAtomFeed = parseAtomFeed;
InfoBroadcastService.parseJmaForecast = parseJmaForecast;
InfoBroadcastService.normalizeRankings = normalizeRankings;
InfoBroadcastService.normalizeAiNews = normalizeAiNews;
InfoBroadcastService.validHttpsUrl = validHttpsUrl;

module.exports = InfoBroadcastService;
