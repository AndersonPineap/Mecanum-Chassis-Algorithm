'use strict';

const get = id => document.getElementById(id);
const arm = get('arm');
const duty = get('duty');
const jogButtons = [...document.querySelectorAll('[data-jog]')];
const motors = [...document.querySelectorAll('[data-motor]')];
const wheels = [...document.querySelectorAll('[data-wheel]')];
const requestHeaders = { 'X-Mecanum-Control': '1' };
let online = false;
let lastStatus = 0;
let held = null;
let stopPending = false;
let sending = false;

function updateControls() {
  arm.disabled = !online;
  jogButtons.forEach(button => button.disabled = !online || !arm.checked);
}

function release() {
  if (!held) return;
  delete held.dataset.held;
  held = null;
  stopPending = true;
  void sendMotion();
}

function disarm() {
  arm.checked = false;
  release();
  updateControls();
}

async function sendMotion() {
  if (sending || (!stopPending && !held)) return;
  const stop = stopPending;
  const body = stop ? 'J,S,0' : 'J,' + held.dataset.jog + ',' + duty.value;
  stopPending = false;
  sending = true;
  try {
    const response = await fetch('/api/motion', {
      method: 'POST', headers: requestHeaders, body,
      signal: AbortSignal.timeout(240), keepalive: stop
    });
    if (!response.ok) throw Error(response.status);
    get('motionMessage').textContent = stop ? '已发送停车指令' : '正在发送点动指令';
  } catch {
    disarm();
    get('motionMessage').textContent = '指令发送失败，STM32 将按超时条件停车';
  } finally {
    sending = false;
    if (stopPending) void sendMotion();
  }
}

function press(button) {
  if (!arm.checked || !online || held) return;
  held = button;
  button.dataset.held = 'true';
  void sendMotion();
}

jogButtons.forEach(button => {
  button.addEventListener('pointerdown', event => {
    if (event.button !== 0 || held) return;
    button.setPointerCapture(event.pointerId);
    press(button);
  });
  ['pointerup', 'pointercancel', 'lostpointercapture', 'blur'].forEach(event => {
    button.addEventListener(event, () => { if (held === button) release(); });
  });
  button.addEventListener('keydown', event => {
    if (event.key !== ' ' && event.key !== 'Enter') return;
    event.preventDefault();
    if (!event.repeat) press(button);
  });
  button.addEventListener('keyup', event => {
    if ((event.key === ' ' || event.key === 'Enter') && held === button) release();
  });
});
arm.addEventListener('change', () => { if (!arm.checked) release(); updateControls(); });
duty.addEventListener('input', () => { get('dutyValue').textContent = duty.value + '%'; });
get('stop').addEventListener('click', () => { disarm(); stopPending = true; void sendMotion(); });
window.addEventListener('blur', disarm);
window.addEventListener('pagehide', disarm);
document.addEventListener('visibilitychange', () => { if (document.hidden) disarm(); });
setInterval(() => {
  if (online && performance.now() - lastStatus > 850) showLink('offline');
  void sendMotion();
}, 90);

function showLink(state) {
  const link = get('link');
  if (link.dataset.state !== state) {
    link.dataset.state = state;
    get('linkText').textContent = {
      online: 'STM32 在线', waiting: '等待 STM32 遥测', offline: 'ESP32-C3 连接中断'
    }[state];
  }
  online = state === 'online';
  if (online) {
    updateControls();
    return;
  }

  disarm();
  get('standby').textContent = 'STBY —';
  get('sceneState').textContent = '等待 PWM 遥测';
  for (const motor of motors) motor.querySelector('strong').textContent = '—';
  for (const wheel of wheels) wheel.dataset.spin = '0';
  for (let i = 0; i < 3; i++) get('servo' + i).textContent = '—';
  sample(null);
}

function renderStatus(state) {
  lastStatus = performance.now();
  showLink(state.online ? 'online' : 'waiting');
  get('rx').textContent = state.rx.toLocaleString();
  get('tx').textContent = state.tx.toLocaleString();
  if (!state.online) return;

  get('standby').textContent = state.stby ? 'STBY 已使能' : 'STBY 待机';
  get('sceneState').textContent = state.stby ? '驱动已使能' : '驱动待机';
  for (const [i, value] of state.motor.entries()) {
    motors[i].querySelector('strong').textContent = (value > 0 ? '+' : '') + value + '%';
    const spin = !state.stby || value === 0 ? '0' : value > 0 ? '+' : '-';
    if (wheels[i].dataset.spin !== spin) wheels[i].dataset.spin = spin;
    wheels[i].style.setProperty('--spin-period', (1.6 - Math.min(Math.abs(value), 20) * .067) + 's');
  }
  state.servo.forEach((width, i) => {
    get('servo' + i).textContent = width + ' µs · ' + (width / 200).toFixed(2) + '%';
  });
  sample(state.motor);
}

async function pollStatus() {
  try {
    const response = await fetch('/api/status', { cache: 'no-store', signal: AbortSignal.timeout(550) });
    if (!response.ok) throw Error(response.status);
    renderStatus(await response.json());
  } catch {
    showLink('offline');
    get('rx').textContent = get('tx').textContent = '—';
  } finally {
    setTimeout(pollStatus, 250);
  }
}

const chart = get('pwmChart');
const ctx = chart.getContext('2d');
const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)');
const colors = ['--lf', '--rf', '--lb', '--rb'].map(token =>
  getComputedStyle(document.documentElement).getPropertyValue(token).trim());
const traces = [true, true, true, true];
const samples = [];
let rangeSeconds = 30;
let chartDirty = true;
let lastPaint = 0;

function sample(values) {
  if (values === null && samples.at(-1)?.values === null) return;
  const now = performance.now();
  samples.push({ time: now, values });
  while (samples.length > 1 && (samples[0].time < now - 61000 || samples.length > 320)) {
    samples.shift();
  }
  chartDirty = true;
}

function drawChart(now) {
  const width = chart.clientWidth;
  const height = chart.clientHeight;
  if (!width || !height) return;
  const scale = Math.min(window.devicePixelRatio || 1, 2);
  const pixelsWide = Math.round(width * scale);
  const pixelsHigh = Math.round(height * scale);
  if (chart.width !== pixelsWide || chart.height !== pixelsHigh) {
    chart.width = pixelsWide;
    chart.height = pixelsHigh;
  }
  ctx.setTransform(scale, 0, 0, scale, 0, 0);
  ctx.clearRect(0, 0, width, height);
  const left = 42, right = width - 13, top = 15, bottom = height - 24;
  const start = now - rangeSeconds * 1000;
  let peak = 20;
  let visibleValues = 0;
  for (const entry of samples) {
    if (entry.time < start || !entry.values) continue;
    visibleValues++;
    peak = Math.max(peak, ...entry.values.map(Math.abs));
  }
  peak = Math.ceil(peak / 20) * 20;
  get('chartEmpty').hidden = visibleValues > 0;
  const x = time => left + (time - start) / (rangeSeconds * 1000) * (right - left);
  const y = value => top + (peak - value) / (2 * peak) * (bottom - top);

  ctx.font = '11px system-ui';
  ctx.textAlign = 'right';
  ctx.textBaseline = 'middle';
  for (const value of [peak, peak / 2, 0, -peak / 2, -peak]) {
    ctx.strokeStyle = value === 0 ? '#b4a5c8' : '#e4dced';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(left, y(value));
    ctx.lineTo(right, y(value));
    ctx.stroke();
    ctx.fillStyle = '#645976';
    ctx.fillText((value > 0 ? '+' : '') + value + '%', left - 6, y(value));
  }
  ctx.textAlign = 'center';
  const horizontalSteps = width > 330 ? 5 : 2;
  for (let i = 0; i <= horizontalSteps; i++) {
    const seconds = Math.round(rangeSeconds * (horizontalSteps - i) / horizontalSteps);
    const position = x(start + i / horizontalSteps * rangeSeconds * 1000);
    ctx.strokeStyle = '#ebe4f2';
    ctx.beginPath();
    ctx.moveTo(position, top);
    ctx.lineTo(position, bottom);
    ctx.stroke();
    ctx.fillText(seconds === 0 ? '现在' : '-' + seconds + 's', position, bottom + 13);
  }

  ctx.save();
  ctx.beginPath();
  ctx.rect(left, top - 3, right - left + 4, bottom - top + 6);
  ctx.clip();
  for (const [i, enabled] of traces.entries()) {
    if (!enabled) continue;
    let previous = null;
    ctx.beginPath();
    for (const entry of samples) {
      if (!entry.values) {
        previous = null;
        continue;
      }
      const point = { x: x(entry.time), y: y(entry.values[i]), time: entry.time };
      if (previous && point.time - previous.time < 750) {
        ctx.lineTo(point.x, previous.y);
        ctx.lineTo(point.x, point.y);
      } else {
        ctx.moveTo(point.x, point.y);
      }
      previous = point;
    }
    ctx.lineWidth = 2;
    ctx.strokeStyle = colors[i];
    ctx.stroke();
    if (previous && previous.time >= start) {
      ctx.beginPath();
      ctx.arc(previous.x, previous.y, 2.75, 0, 2 * Math.PI);
      ctx.fillStyle = colors[i];
      ctx.fill();
    }
  }
  ctx.restore();
}

function chartLoop(now) {
  if (chartDirty || (!reducedMotion.matches && now - lastPaint >= 34)) {
    chartDirty = false;
    lastPaint = now;
    drawChart(now);
  }
  requestAnimationFrame(chartLoop);
}

function chooseIn(group, selected) {
  group.querySelectorAll('button').forEach(button =>
    button.setAttribute('aria-pressed', String(button === selected)));
}
get('chartRange').addEventListener('click', event => {
  const button = event.target.closest('[data-range]');
  if (!button) return;
  rangeSeconds = Number(button.dataset.range);
  chooseIn(event.currentTarget, button);
  chartDirty = true;
});
get('legend').addEventListener('click', event => {
  const button = event.target.closest('[data-series]');
  if (!button) return;
  const i = Number(button.dataset.series);
  traces[i] = !traces[i];
  button.setAttribute('aria-pressed', String(traces[i]));
  chartDirty = true;
});
new ResizeObserver(() => { chartDirty = true; }).observe(chart);
requestAnimationFrame(chartLoop);

const terminal = get('serialOutput');
const serialFilter = get('serialFilter');
const serialNames = { R: 'RX', T: 'TX', I: '系统' };
const retainedEntries = 600;
let serialLog = [];
let serialAfter = 0;
let serialBoot = null;
let serialMode = 'ascii';
let serialPaused = false;
let skippedEntries = 0;

function serialText(hex) {
  const bytes = hex.match(/../g) || [];
  if (serialMode === 'hex') return bytes.join(' ');
  return bytes.map(byte => {
    const value = Number.parseInt(byte, 16);
    if (value === 10) return '\\n';
    if (value === 13) return '\\r';
    if (value === 9) return '\\t';
    return value >= 32 && value <= 126 ? String.fromCharCode(value) : '\\x' + byte;
  }).join('');
}

function entryTime(ms) {
  return '+' + (ms / 1000).toFixed(3);
}

function appendSerial(entries, rebuild = false) {
  const hadEmpty = terminal.firstElementChild?.classList.contains('terminal-empty');
  const follow = rebuild || hadEmpty || terminal.scrollHeight - terminal.clientHeight - terminal.scrollTop < 45;
  if (rebuild || hadEmpty) terminal.replaceChildren();
  const fragment = document.createDocumentFragment();
  for (const [id, ms, direction, hex] of entries) {
    if (serialFilter.value && direction !== serialFilter.value) continue;
    const row = document.createElement('div');
    row.className = 'terminal-row';
    row.dataset.id = id;
    const time = document.createElement('time');
    time.textContent = entryTime(ms);
    const label = document.createElement('b');
    label.className = direction;
    label.textContent = serialNames[direction];
    const data = document.createElement('code');
    data.textContent = serialText(hex);
    row.append(time, label, data);
    fragment.append(row);
  }
  terminal.append(fragment);
  const oldest = serialLog[0]?.[0];
  while (terminal.firstElementChild && Number(terminal.firstElementChild.dataset.id) < oldest) {
    terminal.firstElementChild.remove();
  }
  if (!terminal.childElementCount) {
    const empty = document.createElement('p');
    empty.className = 'terminal-empty';
    empty.textContent = serialFilter.value ? '等待此方向的数据…' : '等待串口数据…';
    terminal.append(empty);
  }
  if (follow) terminal.scrollTop = terminal.scrollHeight;
  get('serialExport').disabled = !serialLog.some(entry => !serialFilter.value || entry[2] === serialFilter.value);
}

async function pollSerial() {
  let next = 360;
  try {
    const response = await fetch('/api/serial?after=' + serialAfter, {
      cache: 'no-store', signal: AbortSignal.timeout(800)
    });
    if (!response.ok) throw Error(response.status);
    const batch = await response.json();
    const restarted = serialBoot !== null && batch.boot !== serialBoot;
    serialBoot = batch.boot;
    if (restarted) {
      serialAfter = 0;
      serialLog = [];
      skippedEntries = 0;
      if (!serialPaused) appendSerial([], true);
      next = 0;
      return;
    }
    skippedEntries += batch.skipped;
    if (batch.entries.length) {
      serialAfter = batch.entries.at(-1)[0];
      serialLog.push(...batch.entries);
      if (serialLog.length > retainedEntries) {
        serialLog.splice(0, serialLog.length - retainedEntries);
      }
      if (!serialPaused) appendSerial(batch.entries);
    }
    get('serialState').textContent = (serialPaused ? '显示已暂停，后台继续接收。' : '时间戳从 ESP 启动起计。')
      + (skippedEntries ? ' 设备缓冲区已覆盖 ' + skippedEntries + ' 条记录。' : '');
    if (batch.more) next = 25;
  } catch {
    get('serialState').textContent = '串口日志暂时不可用，正在重连。';
    next = 900;
  } finally {
    setTimeout(pollSerial, next);
  }
}

get('serialMode').addEventListener('click', event => {
  const button = event.target.closest('[data-mode]');
  if (!button) return;
  serialMode = button.dataset.mode;
  chooseIn(event.currentTarget, button);
  appendSerial(serialLog, true);
});
serialFilter.addEventListener('change', () => appendSerial(serialLog, true));
get('serialPause').addEventListener('click', event => {
  serialPaused = !serialPaused;
  event.currentTarget.textContent = serialPaused ? '继续' : '暂停';
  event.currentTarget.setAttribute('aria-pressed', serialPaused);
  if (!serialPaused) appendSerial(serialLog, true);
});
get('serialClear').addEventListener('click', () => {
  serialLog = [];
  skippedEntries = 0;
  appendSerial([], true);
});
get('serialExport').addEventListener('click', () => {
  const output = serialLog.filter(entry => !serialFilter.value || entry[2] === serialFilter.value)
    .map(([, ms, dir, hex]) => entryTime(ms) + '\t' + serialNames[dir] + '\t' + serialText(hex));
  if (!output.length) return;
  const url = URL.createObjectURL(new Blob([output.join('\n') + '\n'], { type: 'text/plain;charset=utf-8' }));
  const anchor = document.createElement('a');
  anchor.href = url;
  anchor.download = 'mecanum-serial-' + serialMode + '.txt';
  anchor.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
});

get('pingForm').addEventListener('submit', async event => {
  event.preventDefault();
  const input = get('ping').value.trim();
  const message = get('pingMessage');
  if (!/^PING,[0-9]{1,4}$/.test(input)) {
    message.textContent = '请输入 PING,0 到 PING,9999。';
    return;
  }
  const send = get('pingSend');
  send.disabled = true;
  try {
    const response = await fetch('/api/serial/ping', {
      method: 'POST', headers: requestHeaders, body: input, signal: AbortSignal.timeout(850)
    });
    message.textContent = response.status === 202 ? '已排队，发送与应答见串口日志。'
      : response.status === 503 ? '发送队列繁忙。' : '指令被拒绝。';
  } catch {
    message.textContent = '未连接 ESP32-C3。';
  } finally {
    send.disabled = false;
  }
});

void pollStatus();
void pollSerial();
