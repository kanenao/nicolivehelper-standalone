const http = require('http');
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const WebSocket = require('ws');

class ObsWebSocketClient {
  constructor() {
    this.socket = null;
    this.connected = false;
    this.pending = new Map();
    this.host = '127.0.0.1';
    this.port = 4455;
  }

  async connect(options = {}) {
    this.disconnect();
    const host = String(options.host || '127.0.0.1').trim();
    const port = Number(options.port || 4455);
    const password = String(options.password || '');
    if (!host || !Number.isInteger(port) || port < 1 || port > 65535) {
      throw new Error('OBSの接続先ホストまたはポートが正しくありません。');
    }

    this.host = host;
    this.port = port;

    return new Promise((resolve, reject) => {
      let settled = false;
      const socket = new WebSocket('ws://' + host + ':' + port);
      this.socket = socket;

      const timer = setTimeout(() => {
        if (settled) return;
        settled = true;
        try { socket.close(); } catch (e) {}
        reject(new Error('OBS WebSocketへの接続がタイムアウトしました。OBS側のWebSocket設定を確認してください。'));
      }, 9000);

      const fail = (error) => {
        if (settled) return;
        settled = true;
        clearTimeout(timer);
        reject(error instanceof Error ? error : new Error(String(error)));
      };

      socket.on('message', async (raw) => {
        let message;
        try {
          message = JSON.parse(raw.toString());
        } catch (e) {
          return;
        }

        if (message.op === 0) {
          const hello = message.d || {};
          const identify = { rpcVersion: 1, eventSubscriptions: 0 };
          if (hello.authentication) {
            if (!password) {
              fail(new Error('OBS WebSocketのパスワードが必要です。'));
              try { socket.close(); } catch (e) {}
              return;
            }
            const secret = crypto.createHash('sha256')
              .update(password + hello.authentication.salt)
              .digest('base64');
            identify.authentication = crypto.createHash('sha256')
              .update(secret + hello.authentication.challenge)
              .digest('base64');
          }
          try {
            socket.send(JSON.stringify({ op: 1, d: identify }));
          } catch (e) {
            fail(e);
          }
          return;
        }

        if (message.op === 2) {
          this.connected = true;
          if (!settled) {
            settled = true;
            clearTimeout(timer);
            resolve({ connected: true, host: this.host, port: this.port });
          }
          return;
        }

        if (message.op === 7) {
          const data = message.d || {};
          const pending = this.pending.get(data.requestId);
          if (!pending) return;
          this.pending.delete(data.requestId);
          clearTimeout(pending.timer);
          if (data.requestStatus && data.requestStatus.result === false) {
            pending.reject(new Error(data.requestStatus.comment || ('OBS request failed: ' + data.requestStatus.code)));
          } else {
            pending.resolve(data.responseData || {});
          }
        }
      });

      socket.on('error', (error) => {
        if (!settled) fail(new Error('OBSに接続できません: ' + error.message));
      });

      socket.on('close', () => {
        if (this.socket === socket) {
          this.connected = false;
          this.socket = null;
          for (const [id, pending] of this.pending.entries()) {
            clearTimeout(pending.timer);
            pending.reject(new Error('OBS WebSocket connection closed'));
            this.pending.delete(id);
          }
        }
        if (!settled) fail(new Error('OBS WebSocketが接続前に切断されました。'));
      });
    });
  }

  call(requestType, requestData = {}) {
    if (!this.connected || !this.socket || this.socket.readyState !== WebSocket.OPEN) {
      return Promise.reject(new Error('先にOBSへ接続してください。'));
    }

    const requestId = Date.now().toString(36) + '-' + Math.random().toString(36).slice(2, 9);
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(requestId);
        reject(new Error('OBSから応答がありません: ' + requestType));
      }, 10000);

      this.pending.set(requestId, { resolve, reject, timer });
      try {
        this.socket.send(JSON.stringify({
          op: 6,
          d: { requestType, requestId, requestData }
        }));
      } catch (error) {
        clearTimeout(timer);
        this.pending.delete(requestId);
        reject(error);
      }
    });
  }

  disconnect() {
    this.connected = false;
    for (const [id, pending] of this.pending.entries()) {
      clearTimeout(pending.timer);
      pending.reject(new Error('OBS WebSocket disconnected'));
      this.pending.delete(id);
    }
    if (this.socket) {
      try { this.socket.close(); } catch (e) {}
      this.socket = null;
    }
  }
}

class ObsMirrorService {
  constructor() {
    this.client = new ObsWebSocketClient();
    this.httpServer = null;
    this.wsServer = null;
    this.overlayPort = null;
    this.overlayUrl = '';
    this.comments = [];
    this.playerWindowTitle = '';
    this.overlayOptions = {
      fontSize: 34,
      speedSeconds: 16,
      showUserName: false,
      maxComments: 18,
      shadow: true
    };
  }

  async startOverlayServer() {
    if (this.httpServer && this.overlayUrl) return this.overlayUrl;

    const files = {
      '/overlay': ['obs-overlay.html', 'text/html; charset=utf-8'],
      '/overlay.html': ['obs-overlay.html', 'text/html; charset=utf-8'],
      '/overlay.js': ['obs-overlay.js', 'text/javascript; charset=utf-8'],
      '/overlay.css': ['obs-overlay.css', 'text/css; charset=utf-8']
    };

    const server = http.createServer((request, response) => {
      const pathname = new URL(request.url, 'http://127.0.0.1').pathname;
      if (pathname === '/health') {
        response.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8' });
        response.end(JSON.stringify({ ok: true, service: 'obs-nico-mirror' }));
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
      const pathname = new URL(request.url, 'http://127.0.0.1').pathname;
      if (pathname !== '/ws') {
        socket.destroy();
        return;
      }
      wsServer.handleUpgrade(request, socket, head, (client) => {
        wsServer.emit('connection', client, request);
      });
    });

    wsServer.on('connection', (client) => {
      client.send(JSON.stringify({
        type: 'init',
        comments: this.comments.slice(-this.overlayOptions.maxComments),
        options: this.overlayOptions
      }));
    });

    let selectedPort = null;
    for (let port = 18769; port <= 18779; port += 1) {
      try {
        await new Promise((resolve, reject) => {
          const onError = (error) => reject(error);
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

    if (!selectedPort) throw new Error('コメント表示用のローカルポートを確保できませんでした。');

    this.httpServer = server;
    this.wsServer = wsServer;
    this.overlayPort = selectedPort;
    this.overlayUrl = 'http://127.0.0.1:' + selectedPort;
    return this.overlayUrl;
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

  clearComments() {
    this.comments = [];
    this.broadcast({ type: 'clear' });
    return true;
  }

  pushComment(rawComment) {
    if (!rawComment || typeof rawComment !== 'object') return false;
    const comment = {
      no: Number(rawComment.no) || 0,
      userName: String(rawComment.userName || '').slice(0, 48),
      text: String(rawComment.text || '').slice(0, 500),
      date: Number(rawComment.date) || Math.floor(Date.now() / 1000),
      premium: Number(rawComment.premium) || 0
    };
    if (!comment.text.trim()) return false;

    this.comments.push(comment);
    if (this.comments.length > 100) this.comments.splice(0, this.comments.length - 100);
    this.broadcast({ type: 'comment', comment });
    return true;
  }

  setOverlayOptions(options = {}) {
    const number = (value, fallback, min, max) => {
      const parsed = Number(value);
      return Number.isFinite(parsed) ? Math.min(max, Math.max(min, parsed)) : fallback;
    };
    this.overlayOptions = {
      fontSize: number(options.fontSize, this.overlayOptions.fontSize, 18, 72),
      speedSeconds: number(options.speedSeconds, this.overlayOptions.speedSeconds, 6, 40),
      showUserName: options.showUserName === undefined ? this.overlayOptions.showUserName : !!options.showUserName,
      maxComments: number(options.maxComments, this.overlayOptions.maxComments, 4, 40),
      shadow: options.shadow === undefined ? this.overlayOptions.shadow : !!options.shadow
    };
    this.broadcast({ type: 'options', options: this.overlayOptions });
    return this.overlayOptions;
  }

  getStatus() {
    return {
      connected: this.client.connected,
      host: this.client.host,
      port: this.client.port,
      overlayUrl: this.overlayUrl,
      bufferedComments: this.comments.length,
      playerWindowTitle: this.playerWindowTitle
    };
  }

  setPlayerWindowTitle(title) {
    this.playerWindowTitle = String(title || '').slice(0, 160);
    return this.playerWindowTitle;
  }

  async connectObs(options) {
    const result = await this.client.connect(options || {});
    return Object.assign(result, { scenes: await this.getScenes() });
  }

  disconnectObs() {
    this.client.disconnect();
    return { connected: false };
  }

  async getScenes() {
    const result = await this.client.call('GetSceneList');
    return {
      currentProgramSceneName: result.currentProgramSceneName || '',
      scenes: (result.scenes || []).map((scene) => ({
        name: scene.sceneName,
        index: scene.sceneIndex
      }))
    };
  }

  async getInputKinds() {
    const result = await this.client.call('GetInputKindList', { unversioned: true });
    return result.inputKinds || [];
  }

  async getDefaultSettings(inputKind) {
    try {
      const result = await this.client.call('GetInputDefaultSettings', { inputKind });
      return result.defaultInputSettings || {};
    } catch (error) {
      return {};
    }
  }

  async ensureInput(sceneName, inputName, inputKind, inputSettings) {
    if (!sceneName || !inputName) throw new Error('OBSのシーン名とソース名を指定してください。');
    const list = await this.client.call('GetInputList');
    const existing = (list.inputs || []).find((input) => input.inputName === inputName);

    if (existing && existing.inputKind !== inputKind) {
      throw new Error('同じ名前の別種類のソースが既にあります: ' + inputName);
    }

    if (existing) {
      await this.client.call('SetInputSettings', {
        inputName,
        inputSettings: inputSettings || {},
        overlay: true
      });
      const scene = await this.client.call('GetSceneItemList', { sceneName });
      const alreadyInScene = (scene.sceneItems || []).some((item) => item.sourceName === inputName);
      if (!alreadyInScene) {
        await this.client.call('CreateSceneItem', { sceneName, sourceName: inputName, sceneItemEnabled: true });
      }
    } else {
      await this.client.call('CreateInput', {
        sceneName,
        inputName,
        inputKind,
        inputSettings: inputSettings || {},
        sceneItemEnabled: true
      });
    }
  }

  async getWindowOptions(sourceName) {
    const result = await this.client.call('GetInputPropertiesListPropertyItems', {
      inputName: sourceName,
      propertyName: 'window'
    });
    return (result.propertyItems || []).map((item) => ({
      label: String(item.itemName || item.itemValue || ''),
      value: String(item.itemValue || '')
    })).filter((item) => item.value);
  }

  async addCommentOverlay(options = {}) {
    const sceneName = String(options.sceneName || '').trim();
    const sourceName = String(options.sourceName || 'ニコ生コメント').trim();
    const baseUrl = await this.startOverlayServer();
    let width = 1920;
    let height = 1080;
    try {
      const video = await this.client.call('GetVideoSettings');
      width = Number(video.baseWidth) || width;
      height = Number(video.baseHeight) || height;
    } catch (e) {}

    await this.ensureInput(sceneName, sourceName, 'browser_source', {
      url: baseUrl + '/overlay',
      width,
      height,
      css: 'body { background: rgba(0,0,0,0); overflow: hidden; }'
    });

    return { success: true, sourceName, overlayUrl: baseUrl + '/overlay', width, height };
  }

  async addInfoOverlay(options = {}) {
    const sceneName = String(options.sceneName || '').trim();
    const sourceName = String(options.sourceName || '24時間情報番組').trim();
    const url = String(options.url || '').trim();
    if (!/^http:\/\/127\.0\.0\.1:\d{1,5}\/info-overlay$/.test(url)) {
      throw new Error('情報番組オーバーレイのローカルURLが正しくありません。');
    }
    let width = 1920;
    let height = 1080;
    try {
      const video = await this.client.call('GetVideoSettings');
      width = Number(video.baseWidth) || width;
      height = Number(video.baseHeight) || height;
    } catch (e) {}
    await this.ensureInput(sceneName, sourceName, 'browser_source', {
      url,
      width,
      height,
      css: 'body { margin: 0; overflow: hidden; }'
    });
    return { success: true, sourceName, overlayUrl: url, width, height };
  }

  async addPlayerCapture(options = {}) {
    const sceneName = String(options.sceneName || '').trim();
    const sourceName = String(options.sourceName || 'ニコ生ミラー映像').trim();
    const audioSourceName = String(options.audioSourceName || 'ニコ生ミラー音声').trim();
    const includeAudio = options.includeAudio !== false;
    const defaultVideoSettings = await this.getDefaultSettings('window_capture');

    await this.ensureInput(sceneName, sourceName, 'window_capture', defaultVideoSettings);
    const windowOptions = await this.getWindowOptions(sourceName);
    const title = this.playerWindowTitle.toLowerCase();
    const selected = windowOptions.find((item) => title && item.label.toLowerCase().includes(title));

    if (selected) {
      await this.client.call('SetInputSettings', {
        inputName: sourceName,
        inputSettings: { window: selected.value },
        overlay: true
      });
    }

    let audioAdded = false;
    let audioWarning = '';
    let audioWindowOptions = [];
    if (includeAudio) {
      try {
        const kinds = await this.getInputKinds();
        if (!kinds.includes('wasapi_process_output_capture')) {
          audioWarning = 'このOBS環境ではアプリ音声キャプチャが見つかりません。OBSのデスクトップ音声を利用してください。';
        } else {
          const defaultAudioSettings = await this.getDefaultSettings('wasapi_process_output_capture');
          await this.ensureInput(sceneName, audioSourceName, 'wasapi_process_output_capture', defaultAudioSettings);
          audioWindowOptions = await this.getWindowOptions(audioSourceName);
          const audioSelected = audioWindowOptions.find((item) => title && item.label.toLowerCase().includes(title));
          if (audioSelected) {
            await this.client.call('SetInputSettings', {
              inputName: audioSourceName,
              inputSettings: { window: audioSelected.value },
              overlay: true
            });
            audioAdded = true;
          } else {
            audioWarning = '音声キャプチャの対象ウィンドウを自動判定できませんでした。OBS側で音声ソースの対象を選択してください。';
          }
        }
      } catch (error) {
        audioWarning = 'アプリ音声キャプチャを追加できませんでした: ' + error.message;
      }
    }

    return {
      success: true,
      sourceName,
      windowOptions,
      selectedWindowValue: selected ? selected.value : '',
      audioAdded,
      audioSourceName: audioAdded ? audioSourceName : '',
      audioWarning,
      audioWindowOptions
    };
  }

  async setPlayerWindow(options = {}) {
    const sourceName = String(options.sourceName || 'ニコ生ミラー映像');
    const windowValue = String(options.windowValue || '');
    if (!windowValue) throw new Error('キャプチャ対象のウィンドウを選択してください。');

    await this.client.call('SetInputSettings', {
      inputName: sourceName,
      inputSettings: { window: windowValue },
      overlay: true
    });

    let audioAdded = false;
    let audioWarning = '';
    const audioSourceName = String(options.audioSourceName || 'ニコ生ミラー音声');
    if (options.includeAudio !== false) {
      try {
        const kinds = await this.getInputKinds();
        if (kinds.includes('wasapi_process_output_capture')) {
          const list = await this.client.call('GetInputList', { inputKind: 'wasapi_process_output_capture' });
          const audioSource = (list.inputs || []).find((input) => input.inputName === audioSourceName);
          if (audioSource) {
            await this.client.call('SetInputSettings', {
              inputName: audioSourceName,
              inputSettings: { window: windowValue },
              overlay: true
            });
            audioAdded = true;
          }
        } else {
          audioWarning = 'アプリ音声キャプチャが利用できません。OBSのデスクトップ音声を確認してください。';
        }
      } catch (error) {
        audioWarning = error.message;
      }
    }
    return { success: true, sourceName, audioAdded, audioWarning };
  }

  dispose() {
    this.client.disconnect();
    if (this.wsServer) {
      try { this.wsServer.close(); } catch (e) {}
      this.wsServer = null;
    }
    if (this.httpServer) {
      try { this.httpServer.close(); } catch (e) {}
      this.httpServer = null;
    }
    this.overlayUrl = '';
    this.overlayPort = null;
  }
}

module.exports = ObsMirrorService;
