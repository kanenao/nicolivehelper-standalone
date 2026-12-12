(() => {
  'use strict';

  const $ = id => document.getElementById(id);
  const state = { current: null, socket: null, reconnect: null, lastRender: '' };
  const sceneNames = {
    weather: ['WEATHER', 'お天気情報'],
    news: ['NEWS', 'ニュース速報'],
    streamers: ['LIVE STREAMERS', '配信者情報'],
    aiNews: ['AI NEWS', 'AI配信分析ニュース'],
    alerts: ['DISASTER ALERT', '地震・気象速報']
  };

  function element(tag, text, className) {
    const node = document.createElement(tag);
    if (text !== undefined && text !== null) node.textContent = String(text);
    if (className) node.className = className;
    return node;
  }

  function fmt(value) {
    return Number.isFinite(Number(value)) ? Number(value).toLocaleString('ja-JP') : '—';
  }

  function time(value) {
    const stamp = typeof value === 'number' ? value : Date.parse(value || '');
    return Number.isFinite(stamp) && stamp > 0
      ? new Date(stamp).toLocaleTimeString('ja-JP', { timeZone: 'Asia/Tokyo', hour: '2-digit', minute: '2-digit' })
      : '時刻未取得';
  }

  function setClock() {
    $('clock').textContent = new Date().toLocaleTimeString('ja-JP', {
      timeZone: 'Asia/Tokyo', hour: '2-digit', minute: '2-digit', second: '2-digit'
    });
  }

  function setSourceLine(state) {
    const parts = [];
    if (state.weather && state.weather.data) parts.push('気象庁 ' + time(state.weather.checkedAt));
    if (state.news && state.news.checkedAt) parts.push('NHK ' + time(state.news.checkedAt));
    if (state.streamers && state.streamers.checkedAt) parts.push('配信ランキング ' + time(state.streamers.checkedAt));
    $('source-line').textContent = parts.join(' ／ ') || '情報取得待ち';
  }

  function renderWeather(state) {
    const host = $('scene-content');
    const weather = state.weather && state.weather.data;
    if (!weather) {
      host.append(element('div', 'お天気情報を取得しています。地域コードとネットワークを確認してください。', 'empty'));
      return;
    }
    host.append(element('h1', weather.areaName + ' の天気予報', 'scene-title'));
    host.append(element('p', weather.weather || '天気概況を取得できません', 'scene-subtitle'));
    const grid = element('div', null, 'weather-grid');
    const cards = [
      ['予報地域', weather.areaName, ''],
      ['気温', weather.temperature || '—', weather.temperature ? '℃' : ''],
      ['降水確率', weather.precipitationProbability || '—', weather.precipitationProbability ? '%' : ''],
      ['風', weather.wind || '—', ''],
      ['波', weather.wave || '—', '']
    ];
    for (const [label, value, unit] of cards) {
      const card = element('div', null, 'info-card');
      card.append(element('small', label));
      const strong = element('strong', value);
      if (unit) strong.append(element('span', unit, 'unit'));
      card.append(strong);
      grid.append(card);
    }
    host.append(grid);
    host.append(element('p', '予報発表 ' + time(weather.publishedAt) + ' ／ 予報対象 ' + time(weather.forecastAt), 'story-summary'));
  }

  function renderStories(state, key, label) {
    const host = $('scene-content');
    const data = state[key] || {};
    const items = Array.isArray(data.items) ? data.items.slice(0, 6) : [];
    host.append(element('h1', label, 'scene-title'));
    host.append(element('p', '見出しと短い要約を表示しています。詳しい内容は出典元をご確認ください。', 'scene-subtitle'));
    if (!items.length) {
      host.append(element('div', '現在、新しい記事は取得できていません。前回データまたは次の更新を待っています。', 'empty'));
      return;
    }
    const list = element('ol', null, 'story-list');
    for (const [index, item] of items.entries()) {
      const row = element('li', null, 'story');
      row.append(element('span', String(index + 1).padStart(2, '0'), 'story-number'));
      const text = element('div');
      text.append(element('div', item.title, 'story-title'));
      if (item.summary) text.append(element('div', item.summary, 'story-summary'));
      row.append(text, element('span', item.source || 'ニュース', 'story-source'));
      list.append(row);
    }
    host.append(list);
  }

  function renderStreamers(state) {
    const host = $('scene-content');
    const data = state.streamers && state.streamers.data;
    host.append(element('h1', 'ニコニコ・Kick LIVE配信者', 'scene-title'));
    host.append(element('p', '配信ランキングから取得した最新の配信情報。未取得値は — で表示します。', 'scene-subtitle'));
    if (!data) {
      host.append(element('div', '配信者データを取得しています。', 'empty'));
      return;
    }
    const list = element('ol', null, 'streamer-list');
    const entries = [...(data.nico || []).slice(0, 4), ...(data.kick || []).slice(0, 4)];
    for (const item of entries) {
      const row = element('li', null, 'streamer');
      const platform = item.platform === 'kick' ? 'Kick' : 'ニコ生';
      row.append(element('span', platform, 'platform-tag ' + item.platform));
      const who = element('div');
      who.append(element('div', item.name, 'streamer-name'));
      who.append(element('div', item.title, 'streamer-detail'));
      if (item.category) who.append(element('div', item.category, 'streamer-detail'));
      const metrics = element('div', null, 'streamer-metrics');
      metrics.append(element('div', '同接 ' + fmt(item.viewers)));
      metrics.append(element('div', 'アクティブ ' + fmt(item.active)));
      row.append(who, metrics);
      list.append(row);
    }
    if (!entries.length) host.append(element('div', '現在ライブ中の配信者データがありません。', 'empty'));
    else host.append(list);
    host.append(element('p', 'ランキング取得 ' + time(data.fetchedAt) + (data.stale ? ' ／ 前回取得データ' : ''), 'story-summary'));
  }

  function renderAlerts(state) {
    const host = $('scene-content');
    const alerts = state.alerts && Array.isArray(state.alerts.items) ? state.alerts.items.slice(0, 7) : [];
    host.append(element('h1', '地震・気象 防災情報', 'scene-title'));
    host.append(element('p', '気象庁の公開情報。発表時刻と情報源を確認してください。', 'scene-subtitle'));
    if (!alerts.length) {
      host.append(element('div', '現在、表示対象の新しい防災情報はありません。', 'empty'));
      return;
    }
    const list = element('ul', null, 'alert-list');
    for (const item of alerts) {
      const row = element('li', null, 'alert-item');
      row.append(element('span', item.type === 'weather' ? '気象' : item.type === 'tsunami' ? '津波' : item.type === 'emergency' ? '緊急' : '地震', 'alert-type' + (item.type === 'weather' ? ' weather' : '')));
      const body = element('div');
      body.append(element('div', item.title, 'alert-item-title'));
      body.append(element('small', '気象庁発表 ' + time(item.updatedAt), ''));
      row.append(body);
      list.append(row);
    }
    host.append(list);
  }

  function renderScene(state) {
    const scene = sceneNames[state.scene] ? state.scene : 'weather';
    const host = $('scene-content');
    host.replaceChildren();
    $('scene-kicker').textContent = sceneNames[scene][0];
    $('scene-time').textContent = '情報更新 ' + time(state.sceneUpdatedAt);
    if (scene === 'weather') renderWeather(state);
    else if (scene === 'news') renderStories(state, 'news', '国内・海外ニュース');
    else if (scene === 'streamers') renderStreamers(state);
    else if (scene === 'aiNews') renderStories(state, 'aiNews', 'AIが整理した配信関連ニュース');
    else renderAlerts(state);
  }

  function renderTicker(state) {
    const items = Array.isArray(state.ticker) ? state.ticker : [];
    const text = items.length
      ? items.map(item => '【' + item.label + '】' + item.text + (item.source ? '（' + item.source + '）' : '')).join('　　◆　　')
      : '情報を取得しています。取得できない場合は前回の情報を保持します。';
    const ticker = $('ticker-text');
    if (ticker.textContent !== text) {
      ticker.textContent = text;
      ticker.style.animation = 'none';
      void ticker.offsetWidth;
      ticker.style.animation = '';
    }
  }

  function render(state) {
    if (!state) return;
    state.current = state;
    document.body.dataset.mode = state.settings && state.settings.displayMode === 'overlay' ? 'overlay' : 'full';
    $('live-state').textContent = state.running ? '● 自動放送中' : '待機中';
    $('live-state').classList.toggle('stopped', !state.running);
    const alert = state.alerts && Array.isArray(state.alerts.items) ? state.alerts.items[0] : null;
    const alertBar = $('alert-bar');
    alertBar.hidden = !alert;
    if (alert) {
      $('alert-label').textContent = alert.type === 'emergency' ? '緊急地震速報' : alert.type === 'tsunami' ? '津波情報' : alert.type === 'weather' ? '気象警報' : '地震情報';
      $('alert-title').textContent = alert.title;
      $('alert-source').textContent = '気象庁 ' + time(alert.updatedAt);
    }
    renderScene(state);
    renderTicker(state);
    setSourceLine(state);
  }

  function connect() {
    const socket = new WebSocket('ws://' + location.host + '/ws');
    state.socket = socket;
    socket.addEventListener('message', event => {
      let message;
      try { message = JSON.parse(event.data); } catch (e) { return; }
      if (message.type === 'state') render(message.state);
    });
    socket.addEventListener('close', () => {
      if (state.socket === socket) {
        $('live-state').textContent = '再接続中';
        state.reconnect = setTimeout(connect, 2500);
      }
    });
    socket.addEventListener('error', () => {
      try { socket.close(); } catch (e) {}
    });
  }

  window.addEventListener('DOMContentLoaded', () => {
    setClock();
    setInterval(setClock, 1000);
    connect();
  });
})();
