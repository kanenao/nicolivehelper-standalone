const test = require('node:test');
const assert = require('node:assert/strict');
const crypto = require('crypto');
const WebSocket = require('ws');
const ObsMirrorService = require('./obsMirrorService');

function hash(value) {
  return crypto.createHash('sha256').update(value).digest('base64');
}

test('OBS WebSocket v5 authentication and scene retrieval', async (t) => {
  const password = 'mirror-test-password';
  const salt = 'mock-salt';
  const challenge = 'mock-challenge';
  const expectedSecret = hash(password + salt);
  const expectedAuthentication = hash(expectedSecret + challenge);
  let authenticationVerified = false;

  const server = new WebSocket.Server({ host: '127.0.0.1', port: 0 });
  await new Promise((resolve) => server.once('listening', resolve));
  server.on('connection', (socket) => {
    socket.send(JSON.stringify({
      op: 0,
      d: {
        obsWebSocketVersion: '5.0.0',
        rpcVersion: 1,
        authentication: { salt, challenge }
      }
    }));

    socket.on('message', (raw) => {
      const message = JSON.parse(raw.toString());
      if (message.op === 1) {
        authenticationVerified = message.d.authentication === expectedAuthentication;
        socket.send(JSON.stringify({ op: 2, d: { negotiatedRpcVersion: 1 } }));
        return;
      }
      if (message.op === 6) {
        const data = message.d || {};
        const responseData = data.requestType === 'GetSceneList'
          ? {
              currentProgramSceneName: 'テストシーン',
              scenes: [{ sceneName: 'テストシーン', sceneIndex: 0 }]
            }
          : {};
        socket.send(JSON.stringify({
          op: 7,
          d: {
            requestType: data.requestType,
            requestId: data.requestId,
            requestStatus: { result: true, code: 100, comment: '' },
            responseData
          }
        }));
      }
    });
  });

  const service = new ObsMirrorService();
  t.after(async () => {
    service.dispose();
    await new Promise((resolve) => server.close(resolve));
  });

  const connection = await service.connectObs({
    host: '127.0.0.1',
    port: server.address().port,
    password
  });
  assert.equal(connection.connected, true);
  assert.equal(authenticationVerified, true);
  assert.equal(connection.scenes.currentProgramSceneName, 'テストシーン');
  assert.equal(connection.scenes.scenes[0].name, 'テストシーン');
});

test('local comment overlay server serves assets and buffers safe comment data', async (t) => {
  const service = new ObsMirrorService();
  t.after(() => service.dispose());

  const baseUrl = await service.startOverlayServer();
  const health = await fetch(baseUrl + '/health');
  assert.equal(health.status, 200);
  assert.equal((await health.json()).service, 'obs-nico-mirror');

  const page = await fetch(baseUrl + '/overlay');
  assert.equal(page.status, 200);
  assert.match(await page.text(), /obs-overlay\.js/);

  assert.equal(service.pushComment({
    no: 12,
    userName: 'テストユーザー',
    text: '<script>alert(1)</script>テストコメント',
    date: 1760000000
  }), true);
  assert.equal(service.getStatus().bufferedComments, 1);
  assert.equal(service.comments[0].text, '<script>alert(1)</script>テストコメント');
  service.clearComments();
  assert.equal(service.getStatus().bufferedComments, 0);

  const options = service.setOverlayOptions({
    fontSize: 200,
    speedSeconds: 1,
    maxComments: 2,
    showUserName: true
  });
  assert.equal(options.fontSize, 72);
  assert.equal(options.speedSeconds, 6);
  assert.equal(options.maxComments, 4);
  assert.equal(options.showUserName, true);
});
