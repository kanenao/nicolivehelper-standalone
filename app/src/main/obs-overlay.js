(() => {
  'use strict';

  const root = document.getElementById('overlay');
  const state = {
    socket: null,
    options: {
      fontSize: 34,
      speedSeconds: 16,
      showUserName: false,
      maxComments: 18,
      shadow: true
    },
    active: [],
    laneCursor: 0
  };

  function applyOptions(options) {
    state.options = Object.assign({}, state.options, options || {});
    root.style.setProperty('--comment-size', String(state.options.fontSize || 34) + 'px');
    root.style.setProperty('--comment-speed', String(state.options.speedSeconds || 16) + 's');
    while (state.active.length > Number(state.options.maxComments || 18)) {
      const old = state.active.shift();
      if (old && old.parentNode) old.parentNode.removeChild(old);
    }
  }

  function addComment(comment) {
    if (!comment || !String(comment.text || '').trim()) return;

    const row = document.createElement('div');
    row.className = 'mirror-comment' + (state.options.shadow ? '' : ' no-shadow');

    if (state.options.showUserName && comment.userName) {
      const user = document.createElement('span');
      user.className = 'comment-user';
      user.textContent = String(comment.userName).slice(0, 36) + ':';
      row.appendChild(user);
    }

    const text = document.createElement('span');
    text.className = 'comment-text';
    text.textContent = String(comment.text).slice(0, 300);
    row.appendChild(text);

    const lanes = Math.max(5, Math.min(12, Math.floor(window.innerHeight / 90)));
    const lane = state.laneCursor % lanes;
    state.laneCursor += 1;
    row.style.top = (4 + lane * (88 / lanes)) + '%';
    row.style.animationDuration = String(state.options.speedSeconds || 16) + 's';

    root.appendChild(row);
    state.active.push(row);

    const max = Number(state.options.maxComments || 18);
    while (state.active.length > max) {
      const old = state.active.shift();
      if (old && old.parentNode) old.parentNode.removeChild(old);
    }

    row.addEventListener('animationend', () => {
      const index = state.active.indexOf(row);
      if (index >= 0) state.active.splice(index, 1);
      row.remove();
    }, { once: true });
  }

  function connect() {
    const scheme = 'ws://';
    const socket = new WebSocket(scheme + location.host + '/ws');
    state.socket = socket;

    socket.addEventListener('message', (event) => {
      let message;
      try { message = JSON.parse(event.data); } catch (e) { return; }

      if (message.type === 'init') {
        applyOptions(message.options);
        root.replaceChildren();
        state.active = [];
        (message.comments || []).slice(-Number(state.options.maxComments || 18)).forEach(addComment);
      } else if (message.type === 'comment') {
        addComment(message.comment);
      } else if (message.type === 'options') {
        applyOptions(message.options);
      } else if (message.type === 'clear') {
        root.replaceChildren();
        state.active = [];
      }
    });

    socket.addEventListener('close', () => {
      if (state.socket === socket) {
        state.socket = null;
        setTimeout(connect, 2000);
      }
    });

    socket.addEventListener('error', () => {
      try { socket.close(); } catch (e) {}
    });
  }

  connect();
})();
