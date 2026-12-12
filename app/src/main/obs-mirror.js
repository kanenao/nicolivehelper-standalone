(() => {
  'use strict';

  const api = window.stsen;
  const $ = (id) => document.getElementById(id);
  const state = { connected: false, playerOpened: false, videoSourceName: 'ニコ生ミラー映像' };

  function setText(id, text, type) {
    const element = $(id);
    if (!element) return;
    element.textContent = text;
    element.classList.remove('error', 'success');
    if (type) element.classList.add(type);
  }

  function setOverallStatus(text, good) {
    const element = $('overall-status');
    element.textContent = text;
    element.classList.toggle('good', !!good);
  }

  function getMode() {
    const selected = document.querySelector('input[name="mirror-mode"]:checked');
    return selected ? selected.value : 'other';
  }

  function normalizeLiveId(value) {
    const input = String(value || '').trim();
    const match = input.match(/lv\d+/i);
    return match ? match[0].toLowerCase() : '';
  }

  function updateModeWarning() {
    const warning = $('mode-warning');
    if (getMode() === 'self') {
      warning.textContent = '自分の放送を同じ配信シーンへ戻すと映像が遅延してループする場合があります。別のモニター用シーンで使用してください。';
      warning.classList.add('warning');
    } else {
      warning.textContent = '視聴権限のある番組、または配信者からミラーの許可を得た番組を指定してください。';
      warning.classList.remove('warning');
    }
  }

  function setObsConnected(connected) {
    state.connected = !!connected;
    $('btn-obs-connect').disabled = state.connected;
    $('btn-obs-disconnect').disabled = !state.connected;
    $('scene-select').disabled = !state.connected;
    $('btn-refresh-scenes').disabled = !state.connected;
    $('btn-add-video').disabled = !state.connected;
    $('btn-add-comments').disabled = !state.connected;
    setText('obs-status', state.connected ? 'OBS接続済み' : '未接続', state.connected ? 'success' : '');
    setOverallStatus(state.connected ? 'OBS接続済み' : 'OBS未接続', state.connected);
  }

  async function refreshScenes() {
    const result = await api.getObsScenes();
    const select = $('scene-select');
    select.replaceChildren();
    (result.scenes || []).forEach((scene) => {
      const option = document.createElement('option');
      option.value = scene.name;
      option.textContent = scene.name;
      select.appendChild(option);
    });
    if (result.currentProgramSceneName) select.value = result.currentProgramSceneName;
    if (!select.value && select.options.length) select.selectedIndex = 0;
    return result;
  }

  async function openPlayer() {
    const lvid = normalizeLiveId($('live-url').value);
    if (!lvid) {
      setText('player-status', 'lvから始まる放送IDまたは視聴URLを入力してください。', 'error');
      return;
    }

    $('btn-open-player').disabled = true;
    setText('player-status', '放送情報とコメント接続を準備しています…');
    try {
      await api.loadMirrorLive(lvid);
      const result = await api.openMirrorPlayer(lvid);
      state.playerOpened = true;
      setText('player-status', 'プレイヤー起動済み: ' + lvid, 'success');
      setText('video-result', '視聴ウィンドウ: ' + result.windowTitle);
      if (getMode() === 'self') {
        setText('player-status', '自分の放送をモニター中: ' + lvid, 'success');
      }
    } catch (error) {
      setText('player-status', error.message || String(error), 'error');
    } finally {
      $('btn-open-player').disabled = false;
    }
  }

  async function connectObs() {
    $('btn-obs-connect').disabled = true;
    setText('obs-status', '接続中…');
    try {
      const result = await api.connectObs({
        host: $('obs-host').value.trim(),
        port: Number($('obs-port').value),
        password: $('obs-password').value
      });
      setObsConnected(true);
      const select = $('scene-select');
      select.replaceChildren();
      (result.scenes || []).forEach((scene) => {
        const option = document.createElement('option');
        option.value = scene.name;
        option.textContent = scene.name;
        select.appendChild(option);
      });
      if (result.scenes && result.scenes.length) {
        select.value = result.scenes.some((scene) => scene.name === result.currentProgramSceneName)
          ? result.currentProgramSceneName
          : result.scenes[0].name;
      }
      setText('obs-status', 'OBS接続済み / シーン ' + (result.scenes || []).length + '件', 'success');
    } catch (error) {
      setObsConnected(false);
      $('btn-obs-connect').disabled = false;
      setText('obs-status', error.message || String(error), 'error');
      setOverallStatus('OBS接続エラー', false);
    }
  }

  async function addVideoSource() {
    if (!state.playerOpened) {
      setText('video-result', '先に「接続して番組を開く」を実行してください。', 'error');
      return;
    }
    const sceneName = $('scene-select').value;
    if (!sceneName) {
      setText('video-result', '追加先シーンを選択してください。', 'error');
      return;
    }

    $('btn-add-video').disabled = true;
    setText('video-result', 'OBSに映像ソースを作成しています…');
    try {
      const sourceName = $('video-source-name').value.trim() || 'ニコ生ミラー映像';
      state.videoSourceName = sourceName;
      const result = await api.addPlayerCapture({
        sceneName,
        sourceName,
        audioSourceName: 'ニコ生ミラー音声',
        includeAudio: $('include-audio').checked
      });

      const select = $('window-select');
      select.replaceChildren();
      (result.windowOptions || []).forEach((item) => {
        const option = document.createElement('option');
        option.value = item.value;
        option.textContent = item.label;
        select.appendChild(option);
      });
      select.disabled = !(result.windowOptions || []).length;
      $('btn-apply-window').disabled = !(result.windowOptions || []).length;
      if (result.selectedWindowValue) select.value = result.selectedWindowValue;

      let message = result.selectedWindowValue
        ? '映像ソースを追加し、ニコニコのプレイヤーを選択しました。'
        : '映像ソースを追加しました。対象ウィンドウを下から選択してください。';
      if (result.audioAdded) message += ' 音声ソースも追加しました。';
      if (result.audioWarning) message += ' ' + result.audioWarning;
      setText('video-result', message, result.selectedWindowValue ? 'success' : '');
    } catch (error) {
      setText('video-result', error.message || String(error), 'error');
    } finally {
      $('btn-add-video').disabled = false;
    }
  }

  async function applyWindow() {
    try {
      const result = await api.setPlayerWindow({
        sourceName: state.videoSourceName,
        windowValue: $('window-select').value,
        audioSourceName: 'ニコ生ミラー音声',
        includeAudio: $('include-audio').checked
      });
      let message = 'キャプチャ対象を設定しました。';
      if (result.audioAdded) message += ' 音声も設定しました。';
      if (result.audioWarning) message += ' ' + result.audioWarning;
      setText('video-result', message, 'success');
    } catch (error) {
      setText('video-result', error.message || String(error), 'error');
    }
  }

  async function addCommentSource() {
    const sceneName = $('scene-select').value;
    if (!sceneName) {
      setText('comment-result', '追加先シーンを選択してください。', 'error');
      return;
    }
    try {
      const result = await api.addCommentOverlay({
        sceneName,
        sourceName: $('comment-source-name').value.trim() || 'ニコ生コメント'
      });
      setText('comment-result', 'コメント表示ソースを追加しました: ' + result.overlayUrl, 'success');
      await updateOverlayOptions();
    } catch (error) {
      setText('comment-result', error.message || String(error), 'error');
    }
  }

  async function updateOverlayOptions() {
    try {
      await api.setObsOverlayOptions({
        fontSize: Number($('font-size').value),
        speedSeconds: Number($('speed').value),
        showUserName: $('show-user').checked,
        shadow: $('show-shadow').checked
      });
      $('font-size-value').textContent = $('font-size').value + 'px';
      $('speed-value').textContent = $('speed').value + '秒';
    } catch (error) {
      setText('comment-result', error.message || String(error), 'error');
    }
  }

  async function initialize() {
    document.querySelectorAll('input[name="mirror-mode"]').forEach((input) => {
      input.addEventListener('change', updateModeWarning);
    });
    $('btn-open-player').addEventListener('click', openPlayer);
    $('btn-obs-connect').addEventListener('click', connectObs);
    $('btn-obs-disconnect').addEventListener('click', async () => {
      await api.disconnectObs();
      setObsConnected(false);
    });
    $('btn-refresh-scenes').addEventListener('click', async () => {
      try { await refreshScenes(); } catch (error) { setText('obs-status', error.message, 'error'); }
    });
    $('btn-add-video').addEventListener('click', addVideoSource);
    $('btn-apply-window').addEventListener('click', applyWindow);
    $('btn-add-comments').addEventListener('click', addCommentSource);
    ['font-size', 'speed', 'show-user', 'show-shadow'].forEach((id) => {
      $(id).addEventListener('input', updateOverlayOptions);
      $(id).addEventListener('change', updateOverlayOptions);
    });

    updateModeWarning();
    updateOverlayOptions();

    try {
      const status = await api.getObsMirrorStatus();
      setObsConnected(!!status.connected);
      if (status.connected) await refreshScenes();
      if (status.playerWindowTitle) {
        state.playerOpened = true;
        setText('player-status', 'プレイヤー起動済み: ' + status.playerWindowTitle, 'success');
      }
    } catch (error) {
      setOverallStatus('初期化エラー', false);
      setText('obs-status', error.message || String(error), 'error');
    }
  }

  window.addEventListener('DOMContentLoaded', initialize);
})();
