const bridge = (window.chrome && window.chrome.webview)
  ? { send: (msg) => window.chrome.webview.postMessage(msg), onMessage: (fn) => window.chrome.webview.addEventListener('message', e => fn(String(e.data))) }
  : (window.ZYX && window.ZYX.postMessage)
    ? { send: (msg) => window.ZYX.postMessage(msg), onMessage: (fn) => { window.__zyx_fromNative = (msg) => fn(String(msg)); } }
    : null;

const $ = id => document.getElementById(id);

const state = { mode: 'audio', url: '', working: false };

function send(...parts) {
  if (bridge) bridge.send(parts.join('\t'));
}

function showError(message) {
  $('error').textContent = message || '';
  $('error').hidden = !message;
}

function formatTime(total) {
  total = Math.round(total);
  if (!isFinite(total) || total <= 0) return '';
  const h = Math.floor(total / 3600);
  const m = Math.floor((total % 3600) / 60);
  const s = String(total % 60).padStart(2, '0');
  return h ? `${h}:${String(m).padStart(2, '0')}:${s}` : `${m}:${s}`;
}

function formatSpeed(raw) {
  let value = parseFloat(raw);
  if (!isFinite(value) || value <= 0) return '';
  const units = ['B/s', 'KB/s', 'MB/s', 'GB/s'];
  let i = 0;
  while (value >= 1024 && i < units.length - 1) {
    value /= 1024;
    i++;
  }
  return `${value.toFixed(i ? 1 : 0)} ${units[i]}`;
}

function formatEta(raw) {
  const seconds = Math.round(parseFloat(raw));
  if (!isFinite(seconds) || seconds < 0) return '';
  return formatTime(seconds) || '0:00';
}

function setMode(mode) {
  state.mode = mode;
  document.querySelectorAll('.tab').forEach(t => t.classList.toggle('active', t.dataset.mode === mode));
  $('audioOpts').hidden = mode !== 'audio';
  $('videoOpts').hidden = mode !== 'video';
  const lossless = ['wav', 'flac'].includes($('aFormat').value);
  $('aRate').disabled = lossless;
}

function setWorking(on) {
  state.working = on;
  $('download').disabled = on;
  $('check').disabled = on;
  $('pick').disabled = on;
  document.querySelectorAll('.tab, select').forEach(el => { el.disabled = on; });
  if (!on) setMode(state.mode);
  $('progress').hidden = false;
  $('cancel').hidden = !on;
}

function fetchInfo() {
  const url = $('url').value.trim();
  showError('');
  if (!url) return showError('Paste a YouTube link first.');
  $('check').disabled = true;
  $('check').textContent = 'Fetching...';
  $('result').hidden = true;
  $('progress').hidden = true;
  state.url = url;
  send('info', url);
}

function startDownload() {
  showError('');
  $('open').hidden = true;
  $('fill').classList.add('busy');
  $('fill').style.width = '0';
  $('statusText').textContent = 'Starting...';
  $('statusText').classList.remove('ok');
  $('numbers').textContent = '';
  setWorking(true);

  if (state.mode === 'audio') {
    send('download', state.url, 'audio', $('aFormat').value, $('aRate').value);
  } else {
    send('download', state.url, 'video', $('vFormat').value, $('vHeight').value);
  }
}

const handlers = {
  tools(state) {
    if (state === '1') {
      $('banner').hidden = true;
      return;
    }
    $('banner').hidden = false;
    if (state === 'preparing') {
      $('bannerTitle').textContent = 'Preparing tools...';
      $('bannerText').textContent = 'Unpacking built-in tools for first run. This can take a moment.';
      $('bannerBar').hidden = false;
    } else {
      $('bannerTitle').textContent = 'Something went wrong.';
      $('bannerText').textContent = 'The built-in tools could not be prepared. Try restarting the app.';
      $('bannerBar').hidden = true;
    }
  },

  folder(path) {
    $('folderPath').textContent = path;
    $('folderPath').title = path;
  },

  info(status, a, b, c, d) {
    $('check').disabled = false;
    $('check').textContent = 'Fetch';
    if (status !== 'ok') return showError(a);
    $('thumb').src = d && d.startsWith('http') ? d : '';
    $('title').textContent = a;
    const length = formatTime(parseFloat(c));
    $('sub').textContent = [b !== 'NA' ? b : '', length].filter(Boolean).join(' \u00b7 ');
    $('result').hidden = false;
  },

  progress(percent, speed, eta) {
    const value = parseFloat(percent);
    const bar = $('fill');
    if (value >= 0) {
      bar.classList.remove('busy');
      bar.style.width = Math.min(100, value).toFixed(1) + '%';
    }
    $('statusText').textContent = value >= 0 ? `Downloading ${Math.min(100, value).toFixed(1)}%` : 'Downloading...';
    const pieces = [formatSpeed(speed), formatEta(eta) && `${formatEta(eta)} left`].filter(Boolean);
    $('numbers').textContent = pieces.join(' \u00b7 ');
  },

  status(text) {
    $('fill').classList.add('busy');
    $('statusText').textContent = text;
    $('numbers').textContent = '';
  },

  credits(...lines) {
    const list = $('creditsList');
    list.innerHTML = '';
    if (!lines.length) {
      const li = document.createElement('li');
      li.textContent = 'No credits available.';
      list.appendChild(li);
    } else {
      lines.forEach(line => {
        const [name, version] = line.split('|');
        const li = document.createElement('li');
        li.textContent = name + ' ';
        const span = document.createElement('span');
        span.textContent = version || 'version unknown';
        li.appendChild(span);
        list.appendChild(li);
      });
    }
    $('creditsModal').hidden = false;
  },

  done(result, message) {
    $('fill').classList.remove('busy');
    setWorking(false);
    $('cancel').hidden = true;
    if (result === 'ok') {
      $('fill').style.width = '100%';
      $('statusText').textContent = 'Done. Your file is saved.';
      $('statusText').classList.add('ok');
      $('open').hidden = false;
    } else if (result === 'cancelled') {
      $('fill').style.width = '0';
      $('statusText').textContent = 'Cancelled.';
    } else {
      $('fill').style.width = '0';
      $('statusText').textContent = '';
      showError(message || 'The download failed.');
    }
    $('numbers').textContent = '';
  }
};

if (bridge) {
  bridge.onMessage(data => {
    const [kind, ...rest] = String(data).split('\t');
    if (handlers[kind]) handlers[kind](...rest);
  });
}

// Android: folder is managed by the app.
if (window.ZYX && !window.chrome?.webview) {
  const pick = document.getElementById('pick');
  if (pick) pick.style.display = 'none';
}

$('check').addEventListener('click', fetchInfo);
$('url').addEventListener('keydown', e => { if (e.key === 'Enter') fetchInfo(); });
$('download').addEventListener('click', startDownload);
$('cancel').addEventListener('click', () => send('cancel'));
$('pick').addEventListener('click', () => send('pickfolder'));
$('open').addEventListener('click', () => send('openfolder'));
$('credits').addEventListener('click', () => {
  const list = $('creditsList');
  list.innerHTML = '<li>Loading...</li>';
  $('creditsModal').hidden = false;
  send('credits');
});
$('creditsClose').addEventListener('click', () => { $('creditsModal').hidden = true; });
$('creditsModal').addEventListener('click', e => { if (e.target === $('creditsModal')) $('creditsModal').hidden = true; });
document.addEventListener('keydown', e => { if (e.key === 'Escape') $('creditsModal').hidden = true; });
$('aFormat').addEventListener('change', () => setMode(state.mode));
document.querySelectorAll('.tab').forEach(t => t.addEventListener('click', () => setMode(t.dataset.mode)));

setMode('audio');
send('ready');
