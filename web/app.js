'use strict';
// Wandpanel Web-Oberfläche
const $ = s => document.querySelector(s);
const $$ = s => [...document.querySelectorAll(s)];
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const UICONS = {};   // eigene Icons: Name -> PNG-Daten-URL (Maske)
const ico = (n, cls = '') => {
  if (n && n.startsWith('u:')) return UICONS[n.slice(2)] ? `<span class="uic ${cls}" style="--m:url(${UICONS[n.slice(2)]})"></span>` : '';
  return ICONS[n] ? `<svg viewBox="0 0 24 24" class="${cls}"><path d="${ICONS[n]}"/></svg>` : '';
};
const S = { status: null, settings: null, values: {}, layout: null, saved: '', page: 0, tile: -1, tab: 'overview', ws: null, wsOk: false };

async function api(path, opt = {}) {
  const o = { ...opt, headers: { ...(opt.headers || {}) } };
  if (o.json !== undefined) { o.method = o.method || 'POST'; o.body = JSON.stringify(o.json); o.headers['Content-Type'] = 'application/json'; }
  const r = await fetch(path, o);
  const ct = r.headers.get('content-type') || '';
  const data = ct.includes('json') ? await r.json() : await r.text();
  if (!r.ok) throw new Error((data && data.error) || ('HTTP ' + r.status));
  return data;
}

// ---------------- Theme ----------------
const SUN = 'M12,7A5,5 0 0,1 17,12A5,5 0 0,1 12,17A5,5 0 0,1 7,12A5,5 0 0,1 12,7M12,9A3,3 0 0,0 9,12A3,3 0 0,0 12,15A3,3 0 0,0 15,12A3,3 0 0,0 12,9M12,2L14.39,5.42C13.65,5.15 12.84,5 12,5C11.16,5 10.35,5.15 9.61,5.42L12,2M3.34,7L7.5,6.65C6.9,7.16 6.36,7.78 5.94,8.5C5.5,9.24 5.25,10 5.11,10.79L3.34,7M3.36,17L5.12,13.23C5.26,14 5.53,14.78 5.95,15.5C6.37,16.24 6.91,16.86 7.5,17.37L3.36,17M20.65,7L18.88,10.79C18.74,10 18.47,9.23 18.05,8.5C17.63,7.78 17.1,7.15 16.5,6.64L20.65,7M20.64,17L16.5,17.36C17.09,16.85 17.62,16.22 18.04,15.5C18.46,14.77 18.73,14 18.87,13.21L20.64,17M12,22L9.59,18.56C10.33,18.83 11.14,19 12,19C12.82,19 13.63,18.83 14.37,18.56L12,22Z';
const MOON = 'M17.75,4.09L15.22,6.03L16.13,9.09L13.5,7.28L10.87,9.09L11.78,6.03L9.25,4.09L12.44,4L13.5,1L14.56,4L17.75,4.09M21.25,11L19.61,12.25L20.2,14.23L18.5,13.06L16.8,14.23L17.39,12.25L15.75,11L17.81,10.95L18.5,9L19.19,10.95L21.25,11M18.97,15.95C19.8,15.87 20.69,17.05 20.16,17.8C19.84,18.25 19.5,18.67 19.08,19.07C15.17,23 8.84,23 4.94,19.07C1.03,15.17 1.03,8.83 4.94,4.93C5.34,4.53 5.76,4.17 6.21,3.85C6.96,3.32 8.14,4.21 8.06,5.04C7.79,7.9 8.75,10.87 10.95,13.06C13.14,15.26 16.1,16.22 18.97,15.95Z';
function isDark() { const t = document.documentElement.dataset.theme; return t ? t === 'dark' : matchMedia('(prefers-color-scheme: dark)').matches; }
function paintTheme() { $('#themeIcon').setAttribute('d', isDark() ? SUN : MOON); }
$('#themeBtn').onclick = () => {
  const t = isDark() ? 'light' : 'dark';
  document.documentElement.dataset.theme = t;
  try { localStorage.setItem('wp-theme', t); } catch (e) {}
  paintTheme();
};
paintTheme();

// ---------------- Tabs ----------------
function showTab(t) {
  if (!document.getElementById('tab-' + t)) t = 'overview';
  S.tab = t;
  $$('nav a').forEach(a => a.classList.toggle('active', a.dataset.tab === t));
  $$('.tab').forEach(s => s.classList.toggle('hidden', s.id !== 'tab-' + t));
  if (t === 'settings') loadSettings();
  if (t === 'designer') { renderDesigner(); pxPoll(); schedPoll(); }
  if (t === 'files') loadFiles();
  if (t === 'system') loadSystemExtras();
  if (t === 'overview') { mxPoll(true); LIVE.full = true; liveSchedule(50); }
  history.replaceState(null, '', '#' + t);
}
$$('nav a').forEach(a => a.onclick = () => showTab(a.dataset.tab));
// Verweise auf Ordner der SD-Karte (data-goto)
const GOTO = { slides: '/wandpanel/diashow', backup: '/wandpanel/sicherung', log: '/wandpanel/protokoll' };
document.addEventListener('click', e => {
  const a = e.target.closest('[data-goto]'); if (!a) return;
  e.preventDefault(); F.fs = 'sd'; F.path = GOTO[a.dataset.goto] || '/'; showTab('files');
});
window.addEventListener('hashchange', () => { const t = location.hash.slice(1); if (t && t !== S.tab) showTab(t); });

// ---------------- Formatierung ----------------
const toNum = v => { const s = String(v ?? '').trim().replace(',', '.'); return s !== '' && isFinite(s) ? +s : null; };
const isTrue = v => { const s = String(v ?? '').trim().toLowerCase(); if (['true','on','an','ja','yes'].includes(s)) return true; const n = toNum(s); return n !== null && n !== 0; };
function fmt(raw, dec, unit, map) {
  let v = raw == null ? '' : String(raw);
  if (map) for (const pair of map.split(';')) {
    const i = pair.indexOf('='); if (i <= 0) continue;
    const k = pair.slice(0, i).trim(), t = pair.slice(i + 1);
    let hit = k.toLowerCase() === v.toLowerCase();
    if (!hit && /^(true|false)$/i.test(k) && v !== '') hit = isTrue(v) === (k.toLowerCase() === 'true');
    if (hit) return t;
  }
  const n = toNum(v);
  if (dec != null && dec >= 0 && n !== null) v = n.toFixed(dec);
  if (S.settings?.decimalComma !== false && toNum(v) !== null) v = v.replace('.', ',');
  if (unit && v !== '') v += (unit === '%' || unit === '°') ? unit : ' ' + unit;
  return v;
}
function uptime(s) { const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60); return (d ? d + ' T ' : '') + (d || h ? h + ' h ' : '') + m + ' min'; }
const kb = b => b > 1048576 ? (b / 1048576).toFixed(1) + ' MB' : Math.round(b / 1024) + ' kB';
const gb = b => b >= 1e9 ? (b / 1e9).toFixed(1) + ' GB' : b >= 1048576 ? (b / 1048576).toFixed(0) + ' MB' : kb(b);
const fsize = b => b < 1024 ? b + ' B' : b < 1048576 ? (b / 1024).toFixed(b < 10240 ? 1 : 0) + ' kB' : (b / 1048576).toFixed(1) + ' MB';

// ---------------- Gerät ----------------
// Auflösung und Ausstattung meldet die Firmware in /api/status (4848S040: 480 x 480, Panda Touch: 800 x 480)
const SCR = { W: 480, H: 480, cols: 6, board: '' };
function boardApply(s) {
  if (!s.board || SCR.board === s.board) return;
  SCR.board = s.board; SCR.W = s.w || 480; SCR.H = s.h || 480; SCR.cols = s.colsMax || 6;
  PV.W = SCR.W; PV.H = SCR.H;
  const root = document.documentElement.style, wide = SCR.W !== SCR.H, noSd = s.sd && s.sd.slot === false;
  root.setProperty('--pw', SCR.W + 'px'); root.setProperty('--ph', SCR.H + 'px'); root.setProperty('--par', SCR.W + ' / ' + SCR.H);
  document.body.classList.toggle('wide', wide);
  document.body.classList.toggle('nosd', noSd);
  document.body.classList.toggle('norelay', s.hasRelays === false && s.hasBuzzer === false);
  $('#fwName').textContent = (s.fwFile || 'Wandpanel') + '-x.y.z.bin';
  $('#liveCv').width = SCR.W; $('#liveCv').height = SCR.H; LIVE.full = true;
  $('#ttCanvas').height = Math.round($('#ttCanvas').width * SCR.H / SCR.W);
  // Auswahllisten auf das beschränken, was das Gerät kann
  const pclk = SCR.board === 'pandatouch' ? [15, 18, 23] : [8, 10, 12, 14, 16], cur = S.settings || {};
  $('#s_pclkMHz').innerHTML = pclk.map(v => `<option value="${v}">${v} MHz</option>`).join('');
  if (cur.pclkMHz) $('#s_pclkMHz').value = cur.pclkMHz;
  [...$('#s_bounceLines').options].forEach(o => { if (+o.value > (s.bounceMax || 40)) o.remove(); });
  if ((s.blFreqMax || 0) >= 30000) { $('#s_blFreq').insertAdjacentHTML('beforeend', '<option value="30000">30 kHz (Vorgabe)</option>'); $('#s_blFreq option[value="500"]').textContent = '500 Hz'; }
  if (cur.blFreq) $('#s_blFreq').value = cur.blFreq;
  if (wide) [...$('#s_rotation').options].forEach(o => { if (+o.value % 2) o.remove(); });
  const cell = (w, h) => `${Math.floor(SCR.W / w)} × ${Math.floor(SCR.H / h)} Zeichen`;
  [[16, 20, 'groß', ''], [12, 15, 'mittel', ', Vorgabe'], [10, 12, 'klein', '']].forEach(([w, h, n, x], i) => $('#s_mxSize').options[i].textContent = `${n} · ${w} × ${h} (${cell(w, h)}${x})`);
  if (noSd) {
    F.fs = 'int'; $$('#fsSeg a').forEach(a => a.classList.toggle('active', a.dataset.fs === 'int'));
    if (S.tab === 'files') loadFiles();
  }
  if (S.tab === 'designer') renderDesigner();
}

// ---------------- Status / Seitenleiste ----------------
async function pollStatus() {
  if (document.hidden) return;
  try { S.status = await api('/api/status'); renderStatus(); }
  catch (e) { /* Panel startet evtl. gerade neu */ }
}
function renderStatus() {
  const s = S.status; if (!s) return;
  boardApply(s);
  if (S.tab === 'system' && IOB.on !== undefined && IOB.on !== !!s.store?.on) loadIob();
  IOB.on = !!s.store?.on;
  $('#bName').textContent = (s.name || 'Wandpanel').toUpperCase();
  $('#bHost').textContent = s.hostname;
  document.title = s.name + ' – Wandpanel';
  $('#apBanner').classList.toggle('hidden', !s.ap);
  $('#kpis').innerHTML = [
    ['Seite', `${s.page + 1} / ${s.pages}`],
    ['Adapter', s.adapter ? '<span class="ok">verbunden</span>' : '<span class="err">getrennt</span>'],
    ['Datenpunkte', s.values],
    ['Anzeige', ['an', 'gedimmt', 'aus'][s.sleep] + ` · ${s.brightness} %`],
  ].map(([k, v]) => `<div class="kpi"><span>${k}</span><b>${v}</b></div>`).join('');
  const bar = (t, val, pct, warn) => `<div class="sv"><div class="t"><span>${t}</span><span>${val}</span></div><div class="bar"><i style="width:${Math.max(0, Math.min(100, pct))}%;${warn ? 'background:var(--red)' : ''}"></i></div></div>`;
  const heapUsed = 100 - s.heapFree / s.heapSize * 100, psUsed = s.psramSize ? 100 - s.psramFree / s.psramSize * 100 : 0;
  const q = Math.max(0, Math.min(100, 2 * (s.rssi + 100)));
  $('#sys').innerHTML =
    bar('CPU-Temperatur', s.temp.toFixed(0) + ' °C', s.temp / 90 * 100, s.temp > 75) +
    bar('Heap', kb(s.heapSize - s.heapFree) + ' / ' + kb(s.heapSize), heapUsed, heapUsed > 85) +
    bar('PSRAM', kb(s.psramSize - s.psramFree) + ' / ' + kb(s.psramSize), psUsed) +
    bar('Dateisystem', kb(s.fsUsed) + ' / ' + kb(s.fsTotal), s.fsTotal ? s.fsUsed / s.fsTotal * 100 : 0) +
    (s.sd && s.sd.mounted ? bar('SD-Karte', gb(s.sd.used) + ' / ' + gb(s.sd.total), s.sd.used / s.sd.total * 100) : '') +
    bar('Firmware', kb(s.sketchSize) + ' / ' + kb(s.sketchSize + s.sketchFree), s.sketchSize / (s.sketchSize + s.sketchFree) * 100) +
    bar('WLAN', s.ap && !s.ssid ? 'AP' : s.rssi + ' dBm', q, q < 30) +
    bar('Laufzeit', uptime(s.uptime), 100);
  // Status-Punkte an der Gerätezeichnung
  const dots = [['WLAN', 14, 202, s.ap && !s.ssid ? 'err' : 'on'], ['Adapter', 58, 202, s.adapter ? 'on' : 'err'], ['Touch', 110, 202, s.touch ? 'on' : 'err']];
  if (s.relays) s.relays.forEach((r, i) => dots.push(['R' + (i + 1), 158 + i * 14, 202, r ? 'on' : 'off']));
  $('#devDots').innerHTML = dots.map(([n, x, y, c]) =>
    `<g><title>${n}: ${c === 'on' ? 'aktiv' : c === 'err' ? 'Störung/getrennt' : 'aus'}</title><circle cx="${x}" cy="${y}" r="5" class="dot ${c}"/>${n.length > 2 ? `<text x="${x + 8}" y="${y + 3}" class="dotlbl">${n}</text>` : ''}</g>`).join('');
  const rows = [['Name', s.name], ['IP-Adresse', s.ip], ['WLAN', s.ssid ? `${esc(s.ssid)} (${s.rssi} dBm)` : '–'], ['Gerät', esc(s.boardName || '')], ['Firmware', s.version],
    ['Seriennummer', s.serial], ['Adapter', s.adapter ? 'verbunden' : 'nicht verbunden'], ['Web-Verbindungen', s.clients], ['Layout-Revision', s.layoutRev]];
  $('#statusTbl').innerHTML = rows.map(([k, v]) => `<tr><td>${k}</td><td>${v}</td></tr>`).join('');
  $('#devTbl').innerHTML = [['Firmware', s.version], ['MAC', s.mac], ['Hostname', s.hostname], ['Heap', `${kb(s.heapFree)} frei, kleinster Wert seit dem Start ${kb(s.heapMin)}`], ['Wischen', s.swipeMs ? `${Math.round(1000 / s.swipeMs)} Bilder/s (${s.swipeMs} ms je Bild, ${s.swipeFast ? 'mit' : 'ohne'} Seitenbildern, ${s.swipePics} im Speicher)` : 'noch nicht gewischt'], ['Laufzeit', uptime(s.uptime)]]
    .map(([k, v]) => `<tr><td>${k}</td><td>${esc(v)}</td></tr>`).join('');
  if (S.layout) renderPageBtns();
  renderOta(s.ota);
}

// Online-Update
let otaWasInstalling = false;
function renderOta(o) {
  if (!o) return;
  const fmtDate = d => d ? new Date(d).toLocaleDateString('de-DE') : '';
  $('#updDot').classList.toggle('hidden', !o.available && !o.sdVersion);
  $('#otaTbl').innerHTML = [['Installiert', o.current], ['Neueste auf GitHub', o.latest ? `${esc(o.latest)} <span class="muted">${fmtDate(o.published)}</span>` : (o.checked ? '–' : 'noch nicht geprüft')],
    ...(o.via === 'iobroker' && o.available ? [['Download', 'über den ioBroker-Adapter']] : []),
    ['Quelle', `<a href="https://github.com/${o.repo}/releases" target="_blank">${o.repo}</a>`]].map(([k, v]) => `<tr><td>${k}</td><td>${v}</td></tr>`).join('');
  const inst = o.state === 'installing';
  $('#otaInstall').classList.toggle('hidden', !o.available || inst);
  $('#otaInstall').textContent = o.available ? `Version ${o.latest} installieren` : 'Installieren';
  $('#otaCheck').disabled = o.state === 'checking' || inst;
  $('#otaNotes').classList.toggle('hidden', !o.available || !o.notes);
  if (o.available) $('#otaNotes').textContent = o.notes || '';
  $('#otaBar').classList.toggle('hidden', !inst);
  if (inst) { $('#otaBar i').style.width = (o.pct || 0) + '%'; otaWasInstalling = true; }
  let msg = '';
  if (o.state === 'checking') msg = 'prüfe …';
  else if (inst) msg = `wird installiert … ${o.pct || 0} %`;
  else if (o.error) msg = `<span class="err">${esc(o.error)}</span>`;
  else if (o.checked && !o.available) msg = '<span class="ok">Die Firmware ist aktuell.</span>';
  else if (o.available) msg = 'Neue Version verfügbar' + (o.verified ? ' (mit Prüfsumme)' : '') + '.';
  $('#otaMsg').innerHTML = msg;
}

async function refreshShot() {
  try {
    $('#devHint').textContent = 'lädt …';
    const r = await fetch('/api/screen.bmp?t=' + Date.now());
    const b = await r.blob();
    const old = $('#devShot').getAttribute('href');
    $('#devShot').setAttribute('href', URL.createObjectURL(b));
    if (old) URL.revokeObjectURL(old);
    $('#devHint').textContent = '';
    $('#devCap').textContent = 'Stand ' + new Date().toLocaleTimeString('de-DE') + ' · klicken zum Aktualisieren';
  } catch (e) { $('#devHint').textContent = 'Fehler'; }
}
$('#dev').onclick = refreshShot;

// ---------------- Panel live (Übersicht) ----------------
// holt nur geänderte 32x32-Blöcke (/api/screen.diff) und schickt Finger als {"t":"tp"} über den WebSocket
const LIVE = { sid: 1 + Math.floor(Math.random() * 2e9), busy: false, timer: null, down: false, lastMove: 0, frames: 0, bytes: 0, t0: Date.now(), full: true };
function liveSchedule(ms) { clearTimeout(LIVE.timer); LIVE.timer = setTimeout(livePoll, ms); }
async function livePoll() {
  if (LIVE.busy) return;
  if (S.tab !== 'overview' || document.hidden || !$('#liveOn').checked) { LIVE.full = true; return liveSchedule(800); }
  LIVE.busy = true;
  let wait = 350;
  try {
    const r = await fetch(`/api/screen.diff?s=${LIVE.sid}${LIVE.full ? '&full=1' : ''}`, { cache: 'no-store' });
    if (!r.ok) throw new Error('HTTP ' + r.status);
    const buf = await r.arrayBuffer(), dv = new DataView(buf);
    if (buf.byteLength < 11 || dv.getUint8(0) !== 0x57) throw new Error('Antwort unbekannt');
    LIVE.full = false;
    const blk = dv.getUint8(8), n = dv.getUint16(9, true);
    const ctx = $('#liveCv').getContext('2d'), img = ctx.createImageData(blk, blk), px = img.data;
    let o = 11;
    for (let k = 0; k < n; k++) {
      const bx = dv.getUint8(o), by = dv.getUint8(o + 1); o += 2;
      for (let i = 0; i < blk * blk; i++, o += 2) {
        const v = dv.getUint16(o, true), j = i * 4;
        px[j] = ((v >> 11) & 31) * 255 / 31; px[j + 1] = ((v >> 5) & 63) * 255 / 63; px[j + 2] = (v & 31) * 255 / 31; px[j + 3] = 255;
      }
      ctx.putImageData(img, bx * blk, by * blk);
    }
    LIVE.frames++; LIVE.bytes += buf.byteLength;
    if (buf.byteLength > 150000) wait = 900;   // viel Bewegung (z. B. Matrix-Regen): seltener holen
    if (LIVE.down) wait = 120;
    const dt = (Date.now() - LIVE.t0) / 1000;
    if (dt > 3) {
      $('#liveState').textContent = `· live · ${(LIVE.frames / dt).toFixed(1).replace('.', ',')} Abrufe/s · ${Math.round(LIVE.bytes / dt / 1024)} kB/s`;
      LIVE.frames = 0; LIVE.bytes = 0; LIVE.t0 = Date.now();
    }
  } catch (e) {
    $('#liveState').textContent = '· keine Verbindung';
    LIVE.full = true; wait = 2000;
  } finally {
    LIVE.busy = false;
    liveSchedule(wait);
  }
}
function livePos(e) {
  const r = $('#liveCv').getBoundingClientRect();
  return { x: Math.round((e.clientX - r.left) / r.width * SCR.W), y: Math.round((e.clientY - r.top) / r.height * SCR.H) };
}
function liveTouch(e, d) {
  const p = livePos(e);
  wsSend({ t: 'tp', x: Math.max(0, Math.min(SCR.W - 1, p.x)), y: Math.max(0, Math.min(SCR.H - 1, p.y)), d: d ? 1 : 0 });
}
{
  const cv = $('#liveCv');
  cv.addEventListener('pointerdown', e => {
    e.preventDefault(); cv.setPointerCapture(e.pointerId);
    LIVE.down = true; liveTouch(e, true); liveSchedule(100);
  });
  cv.addEventListener('pointermove', e => {
    if (!LIVE.down || Date.now() - LIVE.lastMove < 40) return;
    LIVE.lastMove = Date.now(); liveTouch(e, true);
  });
  const up = e => { if (!LIVE.down) return; LIVE.down = false; liveTouch(e, false); liveSchedule(150); };
  cv.addEventListener('pointerup', up);
  cv.addEventListener('pointercancel', up);
  cv.addEventListener('contextmenu', e => e.preventDefault());
  $('#liveOn').onchange = () => { LIVE.full = true; liveSchedule(50); };
  $('#liveWake').onclick = () => { wsSend({ t: 'wake' }); liveSchedule(200); };
  $('#liveSave').onclick = () => {
    const a = document.createElement('a');
    a.download = `wandpanel-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.png`;
    a.href = $('#liveCv').toDataURL('image/png'); a.click();
  };
  document.addEventListener('visibilitychange', () => { if (!document.hidden) liveSchedule(50); });
  liveSchedule(300);
}

// ---------------- WebSocket ----------------
async function wsConnect() {
  try {
    const t = await api('/api/wstoken');
    const ws = new WebSocket(`ws://${location.hostname}:${t.port}/`);
    S.ws = ws;
    ws.onopen = () => ws.send(JSON.stringify({ t: 'hello', role: 'ui', key: t.token }));
    ws.onmessage = e => {
      let m; try { m = JSON.parse(e.data); } catch (x) { return; }
      if (m.t === 'info') { S.wsOk = true; if (S.tab === 'system') loadIob(); }
      else if (m.t === 'vals') { S.values = m.v || {}; renderValues(); renderPreview(); }
      else if (m.t === 'val') { S.values[m.id] = m.val; renderValues(); renderPreview(); }
      else if (m.t === 'objr') pickerResult(m);
      else if (m.t === 'iobr') { const w = IOB.wait[m.req]; delete IOB.wait[m.req]; if (w) m.error ? w.no(new Error(m.error)) : w.ok(m); }
      else if (m.t === 'page' && S.status) { S.status.page = m.page; renderStatus(); }
      else if (m.t === 'ids' && S.layout && S.rev !== undefined && m.rev !== S.rev && !S.saving) layoutChangedElsewhere(m.rev);
    };
    ws.onclose = () => { S.wsOk = false; setTimeout(wsConnect, 3000); };
  } catch (e) { setTimeout(wsConnect, 5000); }
}
function wsSend(o) { if (S.ws && S.ws.readyState === 1) S.ws.send(JSON.stringify(o)); }
// Anfrage an den ioBroker-Adapter (Sicherungen usw.), das Panel reicht sie durch
const IOB = { req: 0, wait: {} };
function iob(cmd, extra, timeout = 60000) {
  return new Promise((ok, no) => {
    if (!S.ws || S.ws.readyState !== 1) return no(new Error('Keine Verbindung zum Panel (WebSocket).'));
    const req = ++IOB.req;
    IOB.wait[req] = { ok, no };
    wsSend({ t: 'iobq', req, cmd, ...extra });
    setTimeout(() => { if (IOB.wait[req]) { delete IOB.wait[req]; no(new Error('ioBroker antwortet nicht')); } }, timeout);
  });
}

// ---------------- Übersicht ----------------
function layoutIds() {
  const ids = new Set();
  for (const p of S.layout?.pages || []) for (const t of p.tiles || []) for (const k of ['state', 'target', 'fb', 'lock', 'trig', 'rest', 'open', 'fault']) if (t[k]) ids.add(t[k]);
  return ids;
}
function renderValues() {
  const tb = $('#valTbl tbody');
  if (tb.contains(document.activeElement)) return;   // nicht beim Tippen neu zeichnen
  const ids = new Set([...layoutIds(), ...Object.keys(S.values)]);
  const list = [...ids].sort();
  $('#valInfo').textContent = `(${list.length})`;
  tb.innerHTML = list.map(id => `<tr><td>${esc(id)}</td><td>${id in S.values ? esc(S.values[id]) : '<span class="muted">–</span>'}</td>
    <td><div class="row"><input data-id="${esc(id)}" placeholder="Wert"><button class="small ghost" data-set="${esc(id)}">Setzen</button></div></td></tr>`).join('')
    || '<tr><td colspan="3" class="muted">Noch keine Datenpunkte im Layout.</td></tr>';
  tb.querySelectorAll('[data-set]').forEach(b => b.onclick = () => {
    const inp = b.parentElement.querySelector('input');
    wsSend({ t: 'val', id: b.dataset.set, val: inp.value });
    inp.value = '';
  });
}
function renderPageBtns() {
  const cur = S.status?.page ?? -1;
  const html = (S.layout.pages || []).map((p, i) => `<button class="${i === cur ? '' : 'ghost'}" data-p="${i}">${i + 1}. ${esc(p.title || 'Seite')}</button>`).join('');
  if ($('#pageBtns').innerHTML !== html) {
    $('#pageBtns').innerHTML = html;
    $$('#pageBtns [data-p]').forEach(b => b.onclick = async () => { await api('/api/page', { json: { page: +b.dataset.p } }); pollStatus(); setTimeout(refreshShot, 700); });
  }
}
$('#toastBtn').onclick = async () => { const t = $('#toastText').value.trim(); if (!t) return; await api('/api/display', { json: { toast: t } }); $('#toastText').value = ''; };

// ---------------- Designer ----------------
const TYPES = { value: 'Wert', switch: 'Schalter', button: 'Taster', scene: 'Szene', goto: 'Seite öffnen', alarm: 'Alarmanlage', image: 'Bild', slider: 'Schieberegler', shutter: 'Rollladen',
  color: 'Farbe / Farbtemperatur', wheel: 'Farbkreis', thermostat: 'Thermostat', chart: 'Verlauf', clock: 'Uhr', text: 'Text', timer: 'Zeitschaltuhr' };
const PV = { W: 480, H: 480, HDR: 48, GAP: 8, TOP: 6 };
const LBL_PX = { s: 16, m: 20, l: 28 }, VAL_PX = { s: 20, m: 28, l: 48, xl: 96 };
const SIZE_LBL = { '': 'Standard', s: 'klein', m: 'mittel', l: 'groß' }, SIZE_VAL = { '': 'Standard', s: 'klein', m: 'mittel', l: 'groß', xl: 'sehr groß' };
const isQuick = () => S.page === -1;
const quickPage = () => (S.layout.quick = S.layout.quick || { tiles: [] }, S.layout.quick.tiles = S.layout.quick.tiles || [], { title: 'Schnellmenü', tiles: S.layout.quick.tiles });
const grid = () => isQuick() ? { cols: 4, rows: 1 } : S.layout.grid;
function geo() {
  if (isQuick()) {   // wie im Schnellmenü des Panels: 4 Kacheln, 96 px hoch
    const cw = Math.floor((PV.W - 32 - 3 * PV.GAP) / 4), ch = 96;
    return { cols: 4, rows: 1, cw, ch, x: c => 16 + c * (cw + PV.GAP), y: () => 150, w: n => n * cw + (n - 1) * PV.GAP, h: () => ch };
  }
  const g = S.layout.grid, cols = g.cols, rows = g.rows, areaH = PV.H - PV.HDR - PV.TOP - PV.GAP;
  const cw = Math.floor((PV.W - (cols + 1) * PV.GAP) / cols), ch = Math.floor((areaH - (rows - 1) * PV.GAP) / rows);
  return { cols, rows, cw, ch, x: c => PV.GAP + c * (cw + PV.GAP), y: r => PV.HDR + PV.TOP + r * (ch + PV.GAP), w: n => n * cw + (n - 1) * PV.GAP, h: n => n * ch + (n - 1) * PV.GAP };
}
const curPage = () => isQuick() ? quickPage() : S.layout.pages[S.page];
const theme = () => (S.layout.theme = S.layout.theme || {});
const saver = () => (S.layout.saver = S.layout.saver || {});
function setDirty() { const d = JSON.stringify(S.layout) !== S.saved; $('#dirty').classList.toggle('hidden', !d && !S.staleLayout); $('#saveBtn').disabled = !d; $('#discardBtn').disabled = !d && !S.staleLayout; }

function renderDesigner() {
  if (!S.layout) return;
  if (S.page >= S.layout.pages.length || S.page < -1) S.page = 0;
  const sel = (id, v, max) => { $(id).innerHTML = Array.from({ length: max - 1 }, (_, i) => `<option ${i + 2 === v ? 'selected' : ''}>${i + 2}</option>`).join(''); };
  sel('#gCols', S.layout.grid.cols, SCR.cols); sel('#gRows', S.layout.grid.rows, 6);
  const th = theme(), sv = saver();
  $('#gAccent').value = th.accent || '#7ac143';
  $('#gMode').value = th.mode || 'dark';
  $('#gOpa').value = th.tileOpa ?? 100; $('#vOpa').textContent = $('#gOpa').value + ' %';
  setBgDark($('#bgDark').value);
  pxFill();
  $('#svMode').value = sv.mode || 'dim';
  $('#svState').value = sv.state || ''; $('#svLabel').value = sv.label || ''; $('#svUnit').value = sv.unit || ''; $('#svDec').value = sv.decimals ?? '';
  $('#svInterval').value = String(sv.interval || 20); $('#svOverlay').value = sv.overlay || 'clock'; $('#svShuffle').checked = !!sv.shuffle; $('#svSource').value = sv.source || 'auto';
  $('#svMxAll').value = sv.mxAll ? '1' : '0';
  $('#svBright').value = sv.bright || 0; $('#vSvBright').textContent = sv.bright ? sv.bright + ' %' : 'wie gedimmt';
  saverVis(); bootFill();
  renderPageBgs();
  renderUserIcons();
  fitPreview(); renderPageList(); renderPreview(); renderProps(); setDirty();
}
function renderPageList() {
  $('#pageTabs').innerHTML = S.layout.pages.map((p, i) => `<a class="${i === S.page ? 'sel' : ''}" data-i="${i}" draggable="true" title="Ziehen ändert die Reihenfolge">${ico(p.icon)}<span>${esc(p.title || 'Seite ' + (i + 1))}</span></a>`).join('') +
    `<a class="add" id="addPage" title="Neue Seite">+ Seite</a><a class="quick ${isQuick() ? 'sel' : ''}" data-i="-1">${ico('chevron-down')}<span>Schnellmenü</span></a>`;
  $('#addPage').onclick = () => {
    if (S.layout.pages.length >= 12) return alert('Höchstens 12 Seiten.');
    S.layout.pages.push({ title: 'Neue Seite', icon: 'home', tiles: [] }); S.page = S.layout.pages.length - 1; S.tile = -1; insShow('props'); renderDesigner();
  };
  $$('#pageTabs [data-i]').forEach(a => {
    const i = +a.dataset.i;
    a.onclick = () => { S.page = i; S.tile = -1; renderDesigner(); };
    if (i < 0) return;
    a.ondragstart = e => { e.dataTransfer.setData('text/plain', String(i)); e.dataTransfer.effectAllowed = 'move'; S.dragPage = i; };
    a.ondragover = e => { if (S.dragPage === undefined) return; e.preventDefault(); a.classList.add('over'); };
    a.ondragleave = () => a.classList.remove('over');
    a.ondragend = () => { delete S.dragPage; };
    a.ondrop = e => { e.preventDefault(); const f = S.dragPage; delete S.dragPage; if (f !== undefined) movePageTo(f, i); };
  });
}
function movePageTo(i, j) {
  const P = S.layout.pages; if (i === j || j < 0 || j >= P.length) return;
  const old = [...P], cur = P[S.page];
  P.splice(j, 0, P.splice(i, 1)[0]);
  remapGoto(n => P.indexOf(old[n - 1]) + 1);
  S.page = isQuick() ? -1 : P.indexOf(cur);
  renderDesigner();
}
// ---- Bedienfeld rechts: Kachel bzw. Seite, Design, Bildschirmschoner, Mehr ----
const INS = { props: '#props', design: '#insDesign', saver: '#insSaver', more: '#insMore' };
function insShow(name) {
  S.ins = name;
  for (const [k, id] of Object.entries(INS)) $(id).classList.toggle('hidden', k !== name);
  $$('#insTabs a').forEach(a => a.classList.toggle('active', a.dataset.ins === name));
}
$$('#insTabs a').forEach(a => a.onclick = () => insShow(a.dataset.ins));
insShow('props');
// Vorschau und Bedienfeld nebeneinander, solange es passt; die Vorschau darf dafür etwas schrumpfen
function fitPreview() {
  const C = $('#dwork').clientWidth; if (!C) return;
  const INSW = 350, EDGE = 22, GAP = 16, room = C - INSW - GAP - EDGE, side = room >= PV.W * .7;
  const z = Math.min(1, (side ? room : C - EDGE) / PV.W);
  $('#dwork').classList.toggle('side', side);
  $('#pvBox').style.width = PV.W * z + 'px'; $('#pvBox').style.height = PV.H * z + 'px';
  $('#pv').style.transform = z < 1 ? `scale(${z})` : '';
}
addEventListener('resize', () => { if (S.tab === 'designer') fitPreview(); });
// Kacheln „Seite öffnen“ zeigen nach dem Verschieben oder Löschen weiter auf dieselbe Seite (0 = gibt es nicht mehr)
function remapGoto(fn) {
  for (const p of [...S.layout.pages, S.layout.quick || {}]) for (const t of p.tiles || [])
    if (t.type === 'goto' && t.page) { const n = fn(t.page); if (n) t.page = n; else delete t.page; }
}
$('#gCols').onchange = e => { S.layout.grid.cols = +e.target.value; clampTiles(); renderDesigner(); };
$('#gRows').onchange = e => { S.layout.grid.rows = +e.target.value; clampTiles(); renderDesigner(); };
$('#gAccent').oninput = e => { theme().accent = e.target.value; renderPreview(); setDirty(); };
$('#gMode').onchange = e => { theme().mode = e.target.value; renderPreview(); setDirty(); };
// Hintergrund: „eigenes Bild“ steht im Layout, picsum.photos in den Einstellungen des Panels (wirkt sofort)
$('#bgSrc').onchange = e => {
  const v = e.target.value, px = !!S.settings?.pxOn;
  if (v === 'own') theme().bgImage = true; else if (v === 'none') delete theme().bgImage;
  if (px !== (v === 'px')) { pxStore({ pxOn: v === 'px' }, 0); if (px) { S.pxUrl = null; pxShown = null; } }
  renderDesigner();
};
$('#gOpa').oninput = e => { theme().tileOpa = +e.target.value; $('#vOpa').textContent = e.target.value + ' %'; renderPreview(); setDirty(); };
function setBgDark(v) { $('#bgDark').value = $('#pbgDark').value = v; $$('.vDark').forEach(x => x.textContent = v + ' %'); }
$('#bgDark').oninput = $('#pbgDark').oninput = e => setBgDark(e.target.value);
function saverVis() {
  const sv = saver(), m = sv.mode || 'dim';
  $('#svSlides').classList.toggle('hidden', m !== 'slides');
  const st = S.status?.store || {};
  $('#svIobInfo').innerHTML = st.on ? `<span class="ok">ioBroker verbunden</span> – ${st.slides ? st.slides + (st.slides === 1 ? ' Bild' : ' Bilder') : 'noch keine Bilder'} für die Diashow` : 'Kein ioBroker-Adapter ab 0.5.0 verbunden.';
  const mx = m === 'matrix' || m === 'mxclock';
  $('#svMatrix').classList.toggle('hidden', !mx);
  $('#svBrightBox').classList.toggle('hidden', m !== 'slides' && !mx);
  $('#svMxHint').textContent = m === 'mxclock'
    ? 'Die Uhrzeit entsteht aus den Regenzeichen, Datum und Wert stehen klar darunter. Farbe, Dichte und Tempo wie unter Übersicht → Matrix-Regen, Zeichengröße unter Einstellungen. „Auf allen Geräten“ startet dort normalen Regen.'
    : 'Tempo, Dichte, Farbe und Text wie unter Übersicht → Matrix-Regen. Läuft, bis jemand das Panel berührt; „auf allen Geräten“ stoppt dann auch die anderen.';
  $('#svOpts').classList.toggle('hidden', !(m === 'clock' || m === 'mxclock' || (m === 'slides' && (sv.overlay || 'clock') !== 'none')));
}
// ---- Startanimation (layout.boot), ohne Angabe Matrix-Regen; Bild in /boot.img ----
const BOOT_HEAD = 0x4257;
function boot() { return S.layout.boot || (S.layout.boot = {}); }
function bootClean() { if (S.layout.boot && !Object.keys(S.layout.boot).length) delete S.layout.boot; }   // unverändert = nichts speichern
function bootFill() {
  const b = S.layout.boot || {}, m = b.mode || 'matrix';
  $('#btMode').value = m;
  $('#btTextBox').classList.toggle('hidden', m !== 'matrix' && m !== 'logo');
  if (document.activeElement !== $('#btText')) $('#btText').value = b.text || '';
  $('#btText').placeholder = S.settings?.name || 'Name des Panels';
  $('#btIconBox').classList.toggle('hidden', m !== 'logo');
  $('#btIcon').innerHTML = `${ico(b.icon || 'home')}<button type="button" class="small ghost">${esc(b.icon || 'home')}</button>`;
  $('#btIcon button').onclick = () => pickIcon(n => { if (n && n !== 'home') boot().icon = n; else delete boot().icon; bootClean(); renderDesigner(); });
  $('#btImgBox').classList.toggle('hidden', m !== 'image');
  $('#btBox').style.backgroundImage = S.bootUrl ? `url(${S.bootUrl})` : '';
  $('#btBox').textContent = S.bootUrl ? '' : 'noch kein Bild';
  $('#btDel').disabled = !S.bootUrl;
  $('#btTestBox').classList.toggle('hidden', m === 'off');
  $('#btTest').disabled = m === 'image' && !S.bootUrl;
  $('#btHint').classList.toggle('hidden', m === 'off');
}
async function loadPinIds() { try { S.pinIds = (await api('/api/alarm/pins')).ids || []; } catch (e) { S.pinIds = []; } }
async function loadBootImg() {
  try {
    const r = await fetch('/api/boot/img'); S.bootUrl = null; if (!r.ok) return;
    const u = new Uint16Array(await r.arrayBuffer()); if (u[0] !== BOOT_HEAD) return;
    const [, w, h, bg] = u, c = document.createElement('canvas'), css = p => [(p >> 11) * 255 / 31, ((p >> 5) & 63) * 255 / 63, (p & 31) * 255 / 31].map(Math.round);
    c.width = SCR.W; c.height = SCR.H;
    const x = c.getContext('2d'), d = x.createImageData(w, h);
    x.fillStyle = `rgb(${css(bg)})`; x.fillRect(0, 0, SCR.W, SCR.H);
    for (let i = 0; i < w * h; i++) { const q = css(u[4 + i]); d.data.set([q[0], q[1], q[2], 255], i * 4); }
    x.putImageData(d, (SCR.W - w) >> 1, (SCR.H - h) >> 1); S.bootUrl = c.toDataURL('image/png');
  } catch (e) { S.bootUrl = null; }
}
$('#btMode').onchange = e => { if (e.target.value === 'matrix') delete boot().mode; else boot().mode = e.target.value; bootClean(); bootFill(); setDirty(); };
$('#btText').oninput = e => { const v = e.target.value.trim(); if (v) boot().text = v; else delete boot().text; bootClean(); setDirty(); };
$('#btPick').onclick = () => $('#btFile').click();
$('#btFile').onchange = async e => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  try {
    const img = await loadImg(f), k = +$('#btSize').value, s = Math.min(SCR.W * k / img.width, SCR.H * k / img.height);
    const w = Math.max(1, Math.min(SCR.W, Math.round(img.width * s))), h = Math.max(1, Math.min(SCR.H, Math.round(img.height * s)));
    const c = document.createElement('canvas'); c.width = w; c.height = h;
    const x = c.getContext('2d'), col = $('#btBg').value, p565 = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    x.imageSmoothingQuality = 'high'; x.fillStyle = col; x.fillRect(0, 0, w, h); x.drawImage(img, 0, 0, w, h);
    const d = x.getImageData(0, 0, w, h).data, out = new Uint16Array(4 + w * h);
    out.set([BOOT_HEAD, w, h, p565(...[1, 3, 5].map(i => parseInt(col.slice(i, i + 2), 16)))]);
    for (let i = 0; i < w * h; i++) out[4 + i] = p565(d[i * 4], d[i * 4 + 1], d[i * 4 + 2]);
    $('#btBox').style.backgroundImage = ''; $('#btBox').textContent = 'lädt hoch …';
    await uploadBlob('/api/boot/img', new Blob([out.buffer]));
    await loadBootImg(); renderDesigner();
  } catch (x) { alert('Hochladen fehlgeschlagen: ' + x.message); bootFill(); }
};
$('#btDel').onclick = async () => {
  if (!confirm('Bild der Startanimation vom Panel löschen?')) return;
  await api('/api/boot/img/delete', { method: 'POST' }); S.bootUrl = null; renderDesigner();
};
$('#btTest').onclick = async () => {
  try { await api('/api/boot/test', { json: S.layout.boot || {} }); $('#btMsg').textContent = 'läuft am Panel'; }
  catch (e) { $('#btMsg').textContent = e.message; }
  setTimeout(() => $('#btMsg').textContent = '', 4000);
};
$('#svMode').onchange = e => { saver().mode = e.target.value; saverVis(); setDirty(); };
$('#svInterval').onchange = e => { saver().interval = +e.target.value; setDirty(); };
$('#svOverlay').onchange = e => { if (e.target.value === 'none') saver().overlay = 'none'; else delete saver().overlay; saverVis(); setDirty(); };
$('#svMxAll').onchange = e => { if (e.target.value === '1') saver().mxAll = true; else delete saver().mxAll; setDirty(); };
$('#svSource').onchange = e => { if (e.target.value === 'auto') delete saver().source; else saver().source = e.target.value; setDirty(); };
$('#svShuffle').onchange = e => { if (e.target.checked) saver().shuffle = true; else delete saver().shuffle; setDirty(); };
$('#svBright').oninput = e => { const v = +e.target.value; if (v) saver().bright = v; else delete saver().bright; $('#vSvBright').textContent = v ? v + ' %' : 'wie gedimmt'; setDirty(); };
[['#svState', 'state'], ['#svLabel', 'label'], ['#svUnit', 'unit']].forEach(([id, k]) => $(id).oninput = e => { if (e.target.value) saver()[k] = e.target.value; else delete saver()[k]; setDirty(); });
$('#svDec').oninput = e => { if (e.target.value === '') delete saver().decimals; else saver().decimals = +e.target.value; setDirty(); };
function clampTiles() {
  const g = S.layout.grid;
  for (const p of S.layout.pages) for (const t of p.tiles) {
    t.col = Math.min(t.col, g.cols - 1); t.row = Math.min(t.row, g.rows - 1);
    t.w = Math.min(t.w, g.cols - t.col); t.h = Math.min(t.h, g.rows - t.row);
  }
}
function occupied(tiles, skip) {
  const g = grid(), occ = Array.from({ length: g.rows }, () => Array(g.cols).fill(-1));
  tiles.forEach((t, i) => { if (i === skip) return; for (let r = t.row; r < t.row + t.h; r++) for (let c = t.col; c < t.col + t.w; c++) if (occ[r]) occ[r][c] = i; });
  return occ;
}
function fits(tiles, skip, col, row, w, h) {
  const g = grid(); if (col < 0 || row < 0 || col + w > g.cols || row + h > g.rows) return false;
  const occ = occupied(tiles, skip);
  for (let r = row; r < row + h; r++) for (let c = col; c < col + w; c++) if (occ[r][c] >= 0) return false;
  return true;
}

// ---- Vorschau der Kacheln (gleiche Maße wie auf dem Panel) ----
const fsz = (map, k, def) => map[k] || def;
const NARROW_W = 106;   // wie in GuiInternal.h
const fitCtx = document.createElement('canvas').getContext('2d');
// größte Schrift (px), in der txt in maxW passt; wie setFit() auf dem Panel. Liefert [px, passt]
function fitPx(txt, want, maxW, fixed) {
  const w = px => { fitCtx.font = `${px > 16 ? 600 : 400} ${px}px "Source Sans 3","Source Sans Pro","Segoe UI",system-ui,sans-serif`; return fitCtx.measureText(txt).width; };
  if (fixed || w(want) <= maxW) return [want, w(want) <= maxW];
  for (const px of [48, 28, 20, 16]) if (px < want && w(px) <= maxW) return [px, true];
  return [16, false];
}
// Farben wie tileColors() in GuiTiles.cpp: auf eigener Hintergrundfarbe kippt die Schrift, wenn sie sonst kaum lesbar wäre
function contrast(a, b) {
  const L = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16) / 255).map(v => v <= .03928 ? v / 12.92 : ((v + .055) / 1.055) ** 2.4).reduce((s, v, i) => s + v * [.2126, .7152, .0722][i], 0);
  const x = L(a), y = L(b); return (Math.max(x, y) + .05) / (Math.min(x, y) + .05);
}
function tileColors(t) {
  const light = theme().mode === 'light', base = light ? '#22262b' : '#e8eaed', alt = light ? '#e8eaed' : '#14181d';
  let txt = base;
  if (t.color && (S.pvOpa ?? 1) >= .5 && contrast(base, t.color) < 2.6 && contrast(alt, t.color) > contrast(base, t.color)) txt = alt;
  txt = t.textColor || txt;
  const icon = t.iconColor || txt;
  return { txt, icon, iconOff: t.iconOffColor || icon, own: !!t.iconColor };
}
// Vorschaubild einer Bild-Kachel über den Adapter holen. Schlüssel mit Wert: ändert er sich, wird neu geladen
const PICS = new Map();
function tilePic(t, w, h) {
  if (!t.state) return { text: 'Datenpunkt fehlt' };
  if (!S.status?.adapter) return { text: 'keine Verbindung zu ioBroker' };
  const bg = /^#[0-9a-f]{6}$/i.test(t.color || '') ? t.color : theme().mode === 'light' ? '#ffffff' : '#262a33';
  const key = [t.state, w, h, t.fit, bg, S.values[t.state]].join('|');
  let p = PICS.get(key);
  if (!p) {
    if (PICS.size > 60) PICS.delete(PICS.keys().next().value);
    PICS.set(key, p = { text: 'lädt …' });
    const k = Math.min(1, 340 / Math.max(w, h));   // klein genug für eine WebSocket-Nachricht
    iob('tileimg', { id: t.state, w: Math.round(w * k), h: Math.round(h * k), fit: t.fit || 'contain', bg }, 45000)
      .then(r => { if (r.img) p.url = 'data:image/jpeg;base64,' + r.img; else p.text = 'kein Bild'; })
      .catch(e => { p.err = /unbekannte Anfrage/.test(e.message) ? 'Adapter ab 0.6.0 nötig' : e.message; setTimeout(() => PICS.delete(key), 30000); })
      .finally(renderPreview);
  }
  return p;
}
function isLocked(t) {
  const raw = t.lock ? S.values[t.lock] : null;
  return raw != null && raw !== '' && (t.lockValue ? String(raw) === t.lockValue : isTrue(raw));
}
function tileHtml(t, G) {
  const w = G.w(t.w), h = G.h(t.h), big = t.w >= 2 || t.h >= 2, v = S.values, narrow = w < NARROW_W, fixed = !!t.valueSize;
  let inner = '', fill = '', cls = 'tile ' + t.type;
  const tc = tileColors(t);
  const lbPx = fsz(LBL_PX, t.labelSize, 16);
  const label = `<div class="lb" style="font-size:${lbPx}px">${esc(t.label || '')}</div>`;
  const vpx = def => fsz(VAL_PX, t.valueSize, def);
  const smallTop = (txt, icon = t.icon, lab = t.label) => `<div class="th-top" style="font-size:${lbPx}px;font-weight:400">${ico(icon)}<span style="opacity:.75;overflow:hidden;white-space:nowrap;text-overflow:ellipsis">${esc(lab || '')}</span><span class="ist" style="font-size:${vpx(t.h >= 2 && !(t.type === 'shutter' && w < 150) ? 28 : 20)}px;font-weight:600">${esc(txt)}</span></div>`;
  // schmale Kachel: Icon und Wert oben, Beschriftung darunter (Regler, Thermostat)
  const narrowTop = (txt, icon, pad, want, fx, withLabel) => {
    let [px, ok] = fitPx(txt, want, w - 20 - pad - 26, fx);
    if (!ok) px = fitPx(txt, want, w - 20 - pad, fx)[0];
    return `<div class="th-top">${ok ? ico(icon) : ''}<span class="ist" style="font-size:${px}px;font-weight:${px > 16 ? 600 : 400};white-space:nowrap">${esc(txt)}</span></div>` +
      (withLabel && h >= 90 ? `<div class="lb" style="font-size:${lbPx}px;top:33px;bottom:auto">${esc(t.label || '')}</div>` : '');
  };
  switch (t.type) {
    case 'value': {
      const raw = v[t.state];
      const txt = raw == null ? '–' : fmt(raw, t.decimals ?? -1, t.unit, t.map);
      const numeric = toNum(raw) !== null && !t.map;
      const fs = fitPx(txt, vpx(numeric && t.h >= 2 ? 48 : 28), w - 20, fixed)[0];
      const pos = t.w >= 2 ? `right:10px;top:${h / 2 - fs * .7}px` : `left:10px;top:${h / 2 - fs * .65}px`;
      inner = `<div class="ic ${big ? '' : 's'}">${ico(t.icon)}</div><div class="va" style="${pos};font-size:${fs}px">${esc(txt)}</div>${label}`;
      break;
    }
    case 'switch': {
      const raw = v[t.state], on = t.onValue ? raw === t.onValue : isTrue(raw);
      if (on) cls += ' on';
      const st = raw == null ? '–' : t.map ? fmt(raw, -1, '', t.map) : on ? 'An' : 'Aus';
      inner = `<div class="ic">${ico(t.iconOff && !on ? t.iconOff : t.icon)}</div><div class="st" style="font-size:${vpx(16)}px">${esc(st)}</div>${label}`;
      break;
    }
    case 'button': case 'scene': {
      let on = false;
      if (t.fb) { const raw = v[t.fb]; on = t.fbValue ? raw === t.fbValue : isTrue(raw); if (on) cls += ' on'; }
      inner = `<div class="ic">${ico(t.iconOff && t.fb && !on ? t.iconOff : t.icon)}</div>${label}`;
      break;
    }
    case 'alarm': {
      const a = alarmView(t, tc.txt); if (a.brief && w < 150) a.text = a.brief;
      const px = fitPx(a.text, vpx(t.h >= 2 || w >= 300 ? 28 : 20), w - 20, fixed)[0];
      fill = a.fill ? `background:${a.fill};color:${a.fg};` : '';
      inner = `<div class="al" style="color:${a.fill ? a.fg : a.color};width:${t.h >= 2 ? 40 : 24}px">${ico(a.icon)}</div><div class="alsub" style="color:${a.fill ? a.fg : a.subColor}">${esc(a.sub)}</div>
        <div class="alst" style="font-size:${px}px;bottom:${10 + (t.label ? lbPx * 1.25 : 0)}px">${esc(a.text)}</div>${label}`;
      break;
    }
    case 'image': {   // Maße wie imageBuild() in GuiImage.cpp
      const cover = t.fit === 'cover', lh = t.label ? Math.round(lbPx * 1.25) + 4 : 0, pad = cover ? 0 : 8;
      const p = tilePic(t, w - 2 * pad, h - 2 * pad - (cover ? 0 : lh));
      const box = `position:absolute;left:${pad}px;right:${pad}px;top:${pad}px;bottom:${cover ? 0 : pad + lh}px;`;
      inner = p.url ? `<img src="${p.url}" alt="" draggable="false" style="${box}width:${w - 2 * pad}px;height:${h - 2 * pad - (cover ? 0 : lh)}px;object-fit:${cover ? 'cover' : 'contain'}">`
        : `<div class="noimg" style="${box}"><span>${ico(p.err ? 'image-off-outline' : 'image-outline')}</span>${esc(p.err || p.text)}</div>`;
      inner += !t.label ? '' : cover ? `<div class="imlb" style="font-size:${lbPx}px;${t.textColor ? '' : 'color:#fff'}">${esc(t.label)}</div>` : label;
      break;
    }
    case 'goto': {   // ohne eigene Angaben: Icon und Titel der Zielseite
      const dst = S.layout.pages[t.page - 1] || {};
      inner = `<div class="ic">${ico(t.icon || dst.icon)}</div><div class="go">${ico('chevron-right')}</div><div class="lb" style="font-size:${lbPx}px">${esc(t.label || dst.title || '')}</div>`;
      break;
    }
    case 'slider': {
      const raw = toNum(v[t.state]), mn = t.min ?? 0, mx = t.max ?? 100;
      const pct = raw == null ? 0 : Math.max(0, Math.min(100, (raw - mn) / (mx - mn) * 100));
      const th = t.h >= 2 ? 22 : 14;
      const sv = raw == null ? '–' : fmt(v[t.state], t.decimals ?? -1, t.unit);
      inner = (narrow ? narrowTop(sv, t.icon, 0, vpx(t.h >= 2 ? 28 : 20), fixed, true) : smallTop(sv)) +
        `<div class="sl" style="height:${th}px;bottom:${t.h >= 2 ? 24 : 18}px"><i style="width:${pct}%"></i><b style="left:${pct}%"></b></div>`;
      break;
    }
    case 'shutter': {
      let open = toNum(v[t.state]);
      if (open != null && t.invert) open = 100 - open;
      const txt = open == null ? '–' : open >= 100 ? 'offen' : open <= 0 ? 'zu' : Math.round(open) + ' %';
      const bh = t.h >= 2 ? 56 : 40;
      inner = (narrow ? narrowTop(txt, t.icon || 'blinds', 12, vpx(t.h >= 2 ? 28 : 20), fixed, false) : smallTop(txt, t.icon || 'blinds', w < 150 ? '' : t.label) + (w < 150 && t.h >= 2 ? `<div class="lb" style="font-size:${lbPx}px;top:44px;bottom:auto;right:24px">${esc(t.label || '')}</div>` : '')) + `<div class="shb" style="height:${h - 20}px"><i style="height:${open == null ? 0 : 100 - open}%"></i></div>
        <div class="shbtns" style="height:${bh}px"><div>${ico('chevron-up')}</div>${t.stop ? `<div>${ico('stop')}</div>` : ''}<div>${ico('chevron-down')}</div></div>`;
      break;
    }
    case 'wheel': {
      const raw = v[t.state], hex = raw && /^#?[0-9a-f]{6}$/i.test(raw) ? (raw[0] === '#' ? raw : '#' + raw) : null;
      const popup = !!t.popup || t.w < 2 || t.h < 2, bri = !!t.target && !popup, pwr = !!t.power && !popup;
      const top = (t.label || pwr) ? (pwr ? 36 : 24) : 0, cw = w - 20, ch = h - 20;
      const d = Math.max(30, Math.min(cw - (bri ? 44 : 0), ch - top)), wx = 10 + (bri ? (cw - 44 - d) / 2 : (cw - d) / 2), wy = 10 + top + (ch - top - d) / 2;
      let mk = '';
      if (hex) {   // Markierung wie auf dem Panel: Winkel = Farbton, Abstand = Sättigung
        const r = parseInt(hex.slice(1, 3), 16) / 255, g = parseInt(hex.slice(3, 5), 16) / 255, b = parseInt(hex.slice(5, 7), 16) / 255;
        const mx = Math.max(r, g, b), mn = Math.min(r, g, b), dd = mx - mn;
        let hu = 0;
        if (dd) hu = mx === r ? 60 * (((g - b) / dd) % 6) : mx === g ? 60 * ((b - r) / dd + 2) : 60 * ((r - g) / dd + 4);
        if (hu < 0) hu += 360;
        const sat = mx ? dd / mx : 0, R = d / 2 - 1, a = hu * Math.PI / 180, ms = d >= 120 ? 22 : d >= 60 ? 16 : 12;
        mk = `<div class="whm" style="width:${ms}px;height:${ms}px;left:${wx + d / 2 + Math.sin(a) * sat * R - ms / 2}px;top:${wy + d / 2 - Math.cos(a) * sat * R - ms / 2}px;background:${hex}"></div>`;
      }
      const bv = toNum(v[t.target]);
      const pv = v[t.power], isOn = !t.power || (t.powerOn ? String(pv) === t.powerOn : isTrue(pv));
      const dim = isOn ? '' : 'opacity:.35;';
      inner = `${label.replace('class="lb"', 'class="lb" style="top:10px;bottom:auto"')}<div class="wh" style="${dim}left:${wx}px;top:${wy}px;width:${d}px;height:${d}px"></div>${mk.replace('class="whm" style="', `class="whm" style="${dim}`)}` +
        (pwr ? `<div class="whp${isOn ? ' on' : ''}">${ico('power')}</div>` : '') +
        (bri ? `<div class="whb" style="top:${wy + 5}px;height:${d - 10}px"><i style="height:${bv == null ? 50 : Math.max(0, Math.min(100, (bv - (t.min ?? 0)) / ((t.max ?? 100) - (t.min ?? 0)) * 100))}%"></i></div><div class="st" style="font-size:16px;${pwr ? 'right:60px;top:16px' : ''}">${bv == null ? '' : Math.round(Math.max(0, Math.min(100, (bv - (t.min ?? 0)) / ((t.max ?? 100) - (t.min ?? 0)) * 100))) + ' %'}</div>` : '');
      break;
    }
    case 'color': {
      const col = v[t.state];
      const sw = col && /^#?[0-9a-f]{6}$/i.test(col) ? (col[0] === '#' ? col : '#' + col) : '#808080';
      inner = `<div class="ic">${ico(t.icon)}</div><div class="sw" style="background:${sw}"></div>${label}`;
      break;
    }
    case 'chart': {
      const L = chartLines(t), multi = L.length > 1, dec = t.decimals ?? 1;
      const perRow = Math.max(1, Math.floor((w - 20) / 120)), rows = Math.ceil(L.length / perRow), per = Math.ceil(L.length / rows);
      const legH = multi ? rows * 20 + 4 : 0, ch = Math.max(20, h - 20 - 30 - legH);
      const lines = L.map((l, k) => {
        const pts = Array.from({ length: 24 }, (_, i) => `${i / 23 * (w - 20)},${ch / 2 + Math.sin(i / 3 + k * 1.3) * ch / (4 + k)}`).join(' ');
        return `<polyline points="${pts}" fill="none" stroke="${l.color}" stroke-width="2" stroke-dasharray="4 4"/>`;
      }).join('');
      const raw = v[t.state];
      inner = `<div class="th-top" style="font-size:${lbPx}px;font-weight:400"><span style="opacity:.75">${esc(t.label || '')}</span>${multi ? '' : `<span class="ist" style="font-size:${vpx(20)}px;font-weight:600">${raw == null ? '–' : esc(fmt(raw, dec, t.unit))}</span>`}</div>
        <svg class="chart" width="${w - 20}" height="${ch}" style="opacity:.55;top:40px;bottom:auto">${lines}</svg>` +
        (multi ? `<div class="chleg">${L.map((l, k) => `<span style="width:${100 / per}%"><i style="background:${l.color}"></i>${esc(l.name || 'Linie ' + (k + 1))} ${v[l.state] == null ? '–' : esc(fmt(v[l.state], dec, l.unit))}</span>`).join('')}</div>` : '');
      break;
    }
    case 'thermostat': {
      const dec = t.decimals ?? 1, u0 = t.unit ?? '°C', unit = narrow && u0.startsWith('°') ? '°' : u0;
      const ist = v[t.state] == null ? '–' : fmt(v[t.state], dec, unit);
      const modes = (t.modes || 'OFF=Aus;HEAT=Heizen;AUTO=Auto;ECO=Eco').split(/[;\n]/).map(x => x.split('=')).filter(x => x[0].trim());
      const pw = t.power ? v[t.power] : null, pwOff = pw != null && pw !== '' && !(t.powerOn ? String(pw) === t.powerOn : isTrue(pw));
      const md = t.mode ? v[t.mode] : null, mEntry = md != null ? modes.find(x => x[0].trim().toLowerCase() === String(md).toLowerCase()) : null;
      const off = pwOff || (md != null && (String(md).toLowerCase() === 'off' || (mEntry && (mEntry[1] || '').trim().toLowerCase() === 'aus')));
      const modeTxt = pwOff ? 'aus' : !t.mode ? 'an' : md == null ? '–' : mEntry ? (mEntry[1] || mEntry[0]).trim() : String(md);
      const soll = off ? 'aus' : v[t.target] == null ? '–' : fmt(v[t.target], dec, unit);
      if (narrow) {
        const sp = fitPx(soll, vpx(28), w - 20, fixed)[0];
        inner = narrowTop(ist, t.icon, 0, 20, false, true) + `<div class="th-soll" style="font-size:${sp}px;line-height:${sp + 4}px;${off ? 'color:inherit;opacity:.55' : ''}">${esc(soll)}</div>`;
        break;
      }
      const bs = t.h >= 2 ? 64 : 46, big2 = t.h >= 2 && t.w >= 2, sp = vpx(big2 ? 48 : 28);
      inner = `<div class="th-top" style="font-size:${fsz(LBL_PX, t.labelSize, 20)}px">${ico(t.icon)}<span>${esc(t.label || '')}</span><span class="ist" style="font-size:${t.h >= 2 ? 28 : 20}px">${esc(ist)}</span></div>
        <div class="th-btn" data-th="-1" style="left:10px;width:${bs}px;height:${bs - 8}px">${ico('minus')}</div>
        <div class="th-btn" data-th="1" style="right:10px;width:${bs}px;height:${bs - 8}px">${ico('plus')}</div>
        ${t.h >= 2 ? `<div class="th-cap" style="bottom:${sp + 24}px">Soll</div>` : ''}
        ${t.h >= 2 && (t.mode || t.power) ? `<div class="th-mode">${esc(modeTxt)}</div>` : ''}
        <div class="th-soll" style="font-size:${sp}px;line-height:${sp + 8}px;${off ? 'color:inherit;opacity:.55' : ''}">${esc(soll)}</div>`;
      break;
    }
    case 'clock': {
      const d = new Date(), hm = d.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' });
      const dl = d.toLocaleDateString('de-DE', { weekday: 'long', day: 'numeric', month: 'long' });
      let fs = vpx(h >= 90 ? 48 : 28), dp = fsz(LBL_PX, t.labelSize, 20), dt = dl;
      if (narrow || t.w < 2) {
        fs = fitPx(hm, fs, w - 12, fixed)[0];
        let f = fitPx(dl, dp, w - 12, !!t.labelSize);
        if (!f[1]) { dt = `${dl.slice(0, 2)} ${d.getDate()}.${d.getMonth() + 1}.`; f = fitPx(dt, dp, w - 12, !!t.labelSize); }
        dp = f[0];
      }
      inner = t.w >= 3 && fs < 96
        ? `<div class="va" style="left:14px;top:${h / 2 - fs * .65}px;font-size:${fs}px">${hm}</div><div style="position:absolute;right:14px;top:${h / 2 - dp * .65}px;font-size:${dp}px;opacity:.75">${dt}</div>`
        : `<div class="va" style="left:0;right:0;text-align:center;top:${h / 2 - fs * .75 - 12}px;font-size:${fs}px">${hm}</div><div style="position:absolute;left:0;right:0;bottom:8px;text-align:center;font-size:${dp}px;opacity:.75">${dt}</div>`;
      break;
    }
    case 'text':
      inner = `<div class="tx" style="font-size:${fsz(LBL_PX, t.labelSize, big ? 20 : 16)}px">${esc(t.text || '')}</div>`;
      break;
    case 'timer': {   // wie timerBuild()/timerRefresh() in GuiSched.cpp
      const lines = Math.max(1, Math.floor((h - 20 - 32) / 24)), list = schedEntries();
      let rows = [];
      for (const e of list) {
        const nx = e.next ? schedTsText(e.next.ts) : e.on ? '–' : 'aus', a = e.next ? ' ' + schedActText(e.t, e.next.a) : '';
        if (t.w >= 2) rows.push(`${nx} · ${e.t.label || 'Kachel'}${a}`); else rows.push(nx, (e.t.label || 'Kachel') + a);
        if (rows.length >= lines) break;
      }
      if (!list.length) rows = ['keine Zeitpläne'];
      inner = `<div class="th-top" style="font-size:16px;font-weight:400">${ico('timer-outline')}<span style="opacity:.75">${esc(t.label || 'Zeitschaltuhr')}</span></div>
        <div class="tmr">${rows.slice(0, lines).map(r => `<div>${esc(r)}</div>`).join('')}</div>`;
      break;
    }
  }
  if (SCHED_TYPES.includes(t.type) && schedActive(t)) inner += `<div class="sch" title="Zeitplan aktiv">${ico('clock-outline')}</div>`;
  const on = cls.includes(' on'), stateful = t.type === 'switch' || ((t.type === 'button' || t.type === 'scene') && t.fb);
  const ic = on ? (tc.own ? `--ic:${tc.icon};` : '') : `--ic:${stateful ? tc.iconOff : tc.icon};`;
  let bg = '';
  if (t.color && !cls.includes(' on')) bg = `background:${t.color};`;
  else if ((t.type === 'clock' || t.type === 'text') && !t.bg) bg = 'background:transparent;box-shadow:none;';
  return `<div class="${cls}" style="left:${G.x(t.col)}px;top:${G.y(t.row)}px;width:${w}px;height:${h}px;${bg}${on ? '' : `color:${tc.txt};`}${ic}${fill}">${inner}${isLocked(t) ? `<div class="lk">${ico('lock')}</div>` : ''}<div class="rs"></div></div>`;
}

function hexRgba(hex, a) { const n = parseInt(hex.slice(1), 16); return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${a})`; }
function renderPreview() {
  if (!S.layout || S.tab !== 'designer') return;
  const pv = $('#pv'), G = geo(), p = curPage(), th = theme(), acc = th.accent || '#7ac143', light = th.mode === 'light';
  const pb = !isQuick() && p.bg, pbUrl = pb && pb !== '-' ? (S.bgUrls || {})[pb] : null;
  const bgUrl = pb === '-' ? null : pbUrl || genBg();
  const anyBg = genBg() || S.layout.pages.some(x => x.bg && x.bg !== '-' && (S.bgUrls || {})[x.bg]);
  const useBg = !!bgUrl, opa = anyBg ? (th.tileOpa ?? 100) / 100 : 1;
  S.pvOpa = opa;
  pv.classList.toggle('light', light);
  pv.style.setProperty('--acc', acc);
  pv.style.setProperty('--tile', hexRgba(light ? '#ffffff' : '#262a33', opa));
  pv.style.setProperty('--btn', light ? '#e3e7ec' : '#3a404d');
  pv.style.backgroundImage = useBg ? `url(${bgUrl})` : '';
  if (isQuick()) {   // Vorschau des Schnellmenüs
    let q = `<div style="position:absolute;inset:0;background:${light ? '#f4f5f7' : '#1b1e24'}"></div>
      <div style="position:absolute;left:16px;right:16px;top:16px;height:26px;display:flex;align-items:center;gap:10px;opacity:.8">${ico('brightness-5')}<div class="sl" style="position:relative;left:0;right:0;flex:1;height:16px"><i style="width:80%"></i><b style="left:80%"></b></div><span style="font-size:20px">80 %</span></div>
      <div style="position:absolute;left:16px;right:16px;top:66px;height:76px;display:flex;gap:8px;opacity:.8">${['spray-bottle|Putzmodus', 'monitor-off|Bildschirm aus', 'wifi-cog|WLAN'].map(x => { const [i, l] = x.split('|'); return `<div style="flex:1;background:var(--btn);border-radius:14px;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:6px;font-size:16px"><span style="width:24px;height:24px;display:inline-block">${ico(i)}</span>${l}</div>`; }).join('')}</div>
      <div style="position:absolute;left:16px;right:16px;top:266px;height:176px;background:var(--tile);border-radius:14px;opacity:.6;padding:14px;font-size:16px;line-height:34px">WLAN · IP · Adapter · Firmware</div>`;
    for (let c = 0; c < 4; c++) if (occupied(p.tiles, -1)[0][c] < 0) q += `<div class="cell" data-c="${c}" data-r="0" style="left:${G.x(c)}px;top:${G.y(0)}px;width:${G.cw}px;height:${G.ch}px"></div>`;
    q += p.tiles.map(t => tileHtml(t, G)).join('');
    pv.innerHTML = q;
    pv.querySelectorAll('.tile').forEach((el, i) => { if (i === S.tile) el.classList.add('sel'); el.dataset.i = i; });
    pv.querySelectorAll('.cell').forEach(c => c.onclick = () => addTile(+c.dataset.c, 0));
    return;
  }
  let html = `<div class="pvh" style="${useBg ? 'opacity:.92' : ''}"><span class="ti">${esc(p.title || '')}</span>${S.layout.pages.length > 1 ? `<span class="dots">${S.layout.pages.map((_, i) => `<i class="${i === S.page ? 'a' : ''}"></i>`).join('')}</span>` : ''}
    <span class="hi">${ico(S.status?.adapter ? 'link-variant' : 'link-variant-off')}${ico('wifi-strength-4')}</span><span>${new Date().toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' })}</span></div>`;
  const occ = occupied(p.tiles, -1);
  for (let r = 0; r < G.rows; r++) for (let c = 0; c < G.cols; c++)
    if (occ[r][c] < 0) html += `<div class="cell" data-c="${c}" data-r="${r}" style="left:${G.x(c)}px;top:${G.y(r)}px;width:${G.cw}px;height:${G.ch}px"></div>`;
  html += p.tiles.map(t => tileHtml(t, G)).join('');
  pv.innerHTML = html;
  const els = pv.querySelectorAll('.tile');
  els.forEach((el, i) => { if (i === S.tile) el.classList.add('sel'); el.dataset.i = i; });
  pv.querySelectorAll('.cell').forEach(c => c.onclick = () => addTile(+c.dataset.c, +c.dataset.r));
}

function addTile(col, row) {
  const p = curPage();
  p.tiles.push({ type: 'switch', col, row, w: 1, h: 1, label: 'Neu', icon: 'lightbulb', state: '' });
  S.tile = p.tiles.length - 1;
  insShow('props'); renderPreview(); renderProps(); setDirty();
}

// Ziehen und Größe ändern
(function dragInit() {
  const pv = $('#pv');
  let drag = null;
  pv.addEventListener('pointerdown', e => {
    const el = e.target.closest('.tile'); if (!el) return;
    const i = +el.dataset.i, t = curPage().tiles[i];
    if (e.target.closest('.th-btn')) {   // Thermostat-Tasten in der Vorschau bedienen
      const dir = +e.target.closest('.th-btn').dataset.th, cur = toNum(S.values[t.target]) ?? 20, st = t.step ?? .5;
      const nv = Math.min(t.max ?? 30, Math.max(t.min ?? 5, Math.round((cur + dir * st) / st) * st));
      wsSend({ t: 'set', id: t.target, val: String(+nv.toFixed(2)) });
      return;
    }
    insShow('props');
    if (S.tile !== i) { S.tile = i; renderPreview(); renderProps(); }
    const rect = pv.getBoundingClientRect(), sc = rect.width / PV.W;
    drag = { i, mode: e.target.classList.contains('rs') ? 'size' : 'move', x0: e.clientX, y0: e.clientY, sc, t0: { ...t }, moved: false };
    pv.setPointerCapture(e.pointerId);
  });
  pv.addEventListener('pointermove', e => {
    if (!drag) return;
    const G = geo(), t = curPage().tiles[drag.i];
    const dx = (e.clientX - drag.x0) / drag.sc, dy = (e.clientY - drag.y0) / drag.sc;
    if (Math.abs(dx) + Math.abs(dy) > 6) drag.moved = true;
    let n = { ...drag.t0 };
    if (drag.mode === 'move') { n.col = drag.t0.col + Math.round(dx / (G.cw + PV.GAP)); n.row = drag.t0.row + Math.round(dy / (G.ch + PV.GAP)); }
    else { n.w = Math.max(1, drag.t0.w + Math.round(dx / (G.cw + PV.GAP))); n.h = isQuick() ? 1 : Math.max(1, drag.t0.h + Math.round(dy / (G.ch + PV.GAP))); }
    if (isQuick()) n.row = 0;
    if ((n.col !== t.col || n.row !== t.row || n.w !== t.w || n.h !== t.h) && fits(curPage().tiles, drag.i, n.col, n.row, n.w, n.h)) {
      Object.assign(t, { col: n.col, row: n.row, w: n.w, h: n.h }); renderPreview(); setDirty();
    }
  });
  const end = () => { drag = null; };
  pv.addEventListener('pointerup', end); pv.addEventListener('pointercancel', end);
})();

// ---- Eigenschaften ----
// ---- Zeitpläne (ausgeführt vom ioBroker-Adapter, siehe GuiSched.cpp) ----
const SCHED_TYPES = ['switch', 'button', 'scene', 'slider', 'shutter', 'thermostat', 'wheel'];
const SCHED_DAYS = ['Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa', 'So'];
const SCHED_MAX = 8;
const schedSid = () => Math.floor(Math.random() * 0xffffff).toString(16).padStart(6, '0');
const schedActive = t => !!(t.sched && t.sched.on !== false && (t.sched.rules || []).length);
function schedNum(t) {   // Zahlenbereich wie numRange() am Panel, sonst null
  if (t.type === 'slider') return { min: t.min ?? 0, max: t.max ?? 100, step: t.step || 1, unit: t.unit || '' };
  if (t.type === 'thermostat' && t.target) return { min: t.min ?? 5, max: t.max ?? 30, step: t.step || 0.5, unit: t.unit ?? '°C' };
  if (t.type === 'shutter' && t.target) return { min: 0, max: 100, step: 5, unit: '% offen' };
  return null;
}
function schedFixed(t) {
  switch (t.type) {
    case 'switch': return [['on', 'an'], ['off', 'aus']];
    case 'button': case 'scene': return [['trig', 'auslösen']];
    case 'shutter': return [...(t.up || t.target ? [['up', 'auf']] : []), ...(t.down || t.target ? [['down', 'ab']] : [])];
    case 'thermostat': case 'wheel': return t.power ? [['on', 'an'], ['off', 'aus']] : [];
  }
  return [];
}
function schedActText(t, a) {
  const f = schedFixed(t).find(x => x[0] === a); if (f) return f[1];
  if (a === 'on') return 'an'; if (a === 'off') return 'aus'; if (a === 'trig') return 'auslösen';
  if (typeof a === 'string' && a[0] === '#') return 'Farbe';
  const n = schedNum(t); return String(a).replace('.', ',') + (n && n.unit ? ' ' + n.unit : '');
}
function schedDaysText(m) {
  m &= 127; if (m === 127) return 'täglich'; if (m === 31) return 'Mo–Fr'; if (m === 96) return 'Sa, So'; if (!m) return 'nie';
  const out = [];
  for (let i = 0; i < 7;) {
    if (!(m & (1 << i))) { i++; continue; }
    let j = i; while (j + 1 < 7 && (m & (1 << (j + 1)))) j++;
    out.push(j - i >= 2 ? `${SCHED_DAYS[i]}–${SCHED_DAYS[j]}` : j > i ? `${SCHED_DAYS[i]}, ${SCHED_DAYS[j]}` : SCHED_DAYS[i]);
    i = j + 1;
  }
  return out.join(', ');
}
function schedTsText(ts) {
  if (!ts) return '';
  const d = new Date(ts * 1000), now = new Date(), d0 = new Date(now.getFullYear(), now.getMonth(), now.getDate()).valueOf();
  const hm = d.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' }), days = Math.floor((d.valueOf() - d0) / 864e5);
  if (days === 0) return 'heute ' + hm; if (days === 1) return 'morgen ' + hm;
  if (days > 1 && days < 7) return SCHED_DAYS[(d.getDay() + 6) % 7] + ' ' + hm;
  return d.toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit' }) + ' ' + hm;
}
function schedEntries() {   // alle Kacheln mit Zeitplan (Seiten, nicht Schnellmenü), nächste Schaltung zuerst
  const n = (S.sched && S.sched.n) || {}, out = [];
  (S.layout.pages || []).forEach(p => (p.tiles || []).forEach(t => {
    if (!SCHED_TYPES.includes(t.type) || !t.sched || !(t.sched.rules || []).length) return;
    const on = t.sched.on !== false && !((S.sched && S.sched.off) || []).includes(t.sched.sid);
    out.push({ t, on, next: on ? n[t.sched.sid] : null });
  }));
  return out.sort((a, b) => (!a.next !== !b.next ? (a.next ? -1 : 1) : (a.next ? a.next.ts - b.next.ts : 0)));
}
function schedHtml(t) {
  const s = t.sched || {}, rules = s.rules || [], num = schedNum(t), fixed = schedFixed(t), nx = s.sid && S.sched && S.sched.n ? S.sched.n[s.sid] : null;
  let status = '';
  if (!S.sched) status = '';
  else if (!S.sched.adapter) status = '<div class="hint warn">Adapter nicht verbunden. Geschaltet wird im ioBroker-Adapter (ab 0.7.0), sobald er das Layout kennt.</div>';
  else if (S.sched.note) status = `<div class="hint warn">${esc(S.sched.note)}</div>`;
  else if (s.sid && (S.sched.off || []).includes(s.sid)) status = '<div class="hint warn">Dieser Zeitplan ist im Adapter gesperrt (Notfallebene) – freigeben in den Adapter-Einstellungen, Reiter „Zeitpläne“.</div>';
  else if (!S.sched.known) status = '<div class="hint warn">Der Adapter meldet keine Zeitpläne – Adapter ab Version 0.7.0 nötig.</div>';
  const act = (r, i) => {
    const a = r.a, isNum = typeof a === 'number', isCol = typeof a === 'string' && a[0] === '#';
    const opts = fixed.map(([k, l]) => `<option value="${k}" ${a === k ? 'selected' : ''}>${l}</option>`).join('') +
      (num ? `<option value="#num" ${isNum ? 'selected' : ''}>Wert …</option>` : '') + (t.type === 'wheel' ? `<option value="#col" ${isCol ? 'selected' : ''}>Farbe …</option>` : '');
    return `<select data-sr="${i}" data-sf="a">${opts}</select>` +
      (isNum ? `<input type="number" step="${num.step}" min="${num.min}" max="${num.max}" data-sr="${i}" data-sf="num" value="${a}"><span class="muted small">${esc(num.unit)}</span>` : '') +
      (isCol ? `<input type="color" data-sr="${i}" data-sf="col" value="${a}">` : '');
  };
  const row = (r, i) => {
    const k = r.k || 't';
    return `<div class="srule">
      <div class="sdays">${SCHED_DAYS.map((d, j) => `<label class="sday ${(r.d ?? 127) & (1 << j) ? 'on' : ''}"><input type="checkbox" data-sr="${i}" data-sf="d" data-day="${j}" ${(r.d ?? 127) & (1 << j) ? 'checked' : ''}>${d}</label>`).join('')}
        <button type="button" class="small ghost danger" data-srdel="${i}" title="Regel löschen">✕</button></div>
      <div class="swhen"><select data-sr="${i}" data-sf="k"><option value="t" ${k === 't' ? 'selected' : ''}>um</option><option value="sr" ${k === 'sr' ? 'selected' : ''}>Sonnenaufgang</option><option value="ss" ${k === 'ss' ? 'selected' : ''}>Sonnenuntergang</option></select>
        ${k === 't' ? `<input type="time" data-sr="${i}" data-sf="t" value="${esc(r.t || '07:00')}">` : `<input type="number" step="5" min="-240" max="240" data-sr="${i}" data-sf="o" value="${r.o || 0}" title="Versatz in Minuten, z. B. -15 = 15 min vorher"><span class="muted small">min</span>`}
        <span class="sarrow">→</span>${act(r, i)}</div></div>`;
  };
  const canAct = fixed.length || num || t.type === 'wheel';
  return `<h4>Zeitplan</h4>
    ${canAct ? '' : '<div class="hint warn">Für diese Kachel gibt es noch nichts zu schalten – erst die Datenpunkte eintragen (z. B. „Ein/Aus“ oder „Soll-Temperatur“).</div>'}
    <label class="chk"><input type="checkbox" id="schOn" ${s.on !== false ? 'checked' : ''}> Zeitplan aktiv</label>
    <label class="chk"><input type="checkbox" id="schEdit" ${s.edit !== false ? 'checked' : ''}> am Panel änderbar (lange auf die Kachel drücken)</label>
    ${rules.map(row).join('')}
    <div class="btnrow"><button type="button" class="small ghost" id="schAdd" ${rules.length >= SCHED_MAX || !canAct ? 'disabled' : ''}>+ Regel</button>
    ${nx ? `<span class="muted small">nächste: ${esc(schedTsText(nx.ts))} · ${esc(schedActText(t, nx.a))}</span>` : ''}</div>
    ${status}
    <div class="hint">Geschaltet wird im ioBroker-Adapter – auch wenn das Panel aus ist. Sonnenzeiten nach dem Standort in den ioBroker-Systemeinstellungen. Änderungen gelten nach „Speichern“.</div>`;
}
function bindSched(box, t) {
  const ensure = () => { t.sched = t.sched || {}; if (!t.sched.sid) t.sched.sid = schedSid(); t.sched.rules = t.sched.rules || []; return t.sched; };
  const done = (redraw) => { if (t.sched && !t.sched.rules.length && t.sched.on !== false && t.sched.edit !== false) delete t.sched; if (redraw) { const g = box.querySelector('#schedGrp'); g.innerHTML = schedHtml(t); bindSched(box, t); } renderPreview(); setDirty(); };
  const q = sel => box.querySelector(sel);
  if (!q('#schOn')) return;
  q('#schOn').onchange = e => { ensure().on = e.target.checked; if (e.target.checked) delete t.sched.on; done(false); };
  q('#schEdit').onchange = e => { ensure().edit = e.target.checked; if (e.target.checked) delete t.sched.edit; done(false); };
  q('#schAdd').onclick = () => {
    const s = ensure(), fixed = schedFixed(t), num = schedNum(t);
    s.rules.push({ d: 127, k: 't', t: '07:00', a: fixed.length ? fixed[0][0] : num ? +(((num.min + num.max) / 2) / num.step).toFixed(0) * num.step : '#ff8000' });
    done(true);
  };
  box.querySelectorAll('[data-srdel]').forEach(b => b.onclick = () => { ensure().rules.splice(+b.dataset.srdel, 1); done(true); });
  box.querySelectorAll('[data-sr]').forEach(inp => {
    const r = ensure().rules[+inp.dataset.sr], f = inp.dataset.sf;
    inp.onchange = () => {
      let redraw = false;
      if (f === 'd') { r.d = ((r.d ?? 127) ^ (1 << +inp.dataset.day)) & 127; inp.closest('.sday').classList.toggle('on', inp.checked); }
      if (f === 'k') { r.k = inp.value; if (r.k === 't') { r.t = r.t || '07:00'; delete r.o; } else { r.o = r.o || 0; delete r.t; } redraw = true; }
      if (f === 't') r.t = inp.value || '00:00';
      if (f === 'o') r.o = Math.max(-240, Math.min(240, Math.round(+inp.value || 0)));
      if (f === 'a') {
        const num = schedNum(t);
        r.a = inp.value === '#num' ? (num ? num.min : 0) : inp.value === '#col' ? '#ff8000' : inp.value; redraw = true;
      }
      if (f === 'num') r.a = +inp.value;
      if (f === 'col') r.a = inp.value;
      done(redraw);
    };
  });
}
async function schedPoll() {   // nächste Schaltzeiten vom Panel (der Adapter meldet sie)
  clearTimeout(schedPoll.t);
  if (S.tab !== 'designer') return;
  try { S.sched = await api('/api/sched'); } catch (e) { S.sched = null; }
  renderPreview();
  if (S.tile >= 0 && $('#schedGrp')) { const t = curPage().tiles[S.tile]; if (t && document.activeElement?.closest('#schedGrp') == null) { $('#schedGrp').innerHTML = schedHtml(t); bindSched($('#props'), t); } }
  schedPoll.t = setTimeout(schedPoll, 60000);
}

function field(key, label, opt = {}) {
  const t = curPage().tiles[S.tile], v = t[key] ?? '';
  const hint = opt.hint ? `<div class="hint">${opt.hint}</div>` : '';
  if (opt.type === 'check') return `<label class="chk"><input type="checkbox" data-k="${key}" ${v ? 'checked' : ''}> ${label}</label>${hint}`;
  if (opt.options) return `<label>${label}<select data-k="${key}">${Object.entries(opt.options).map(([k, n]) => `<option value="${k}" ${String(k) === String(v) ? 'selected' : ''}>${n}</option>`).join('')}</select></label>${hint}`;
  if (opt.area) return `<label>${label}<textarea data-k="${key}" rows="${opt.area}" placeholder="${esc(opt.ph || '')}">${esc(v)}</textarea></label>${hint}`;
  if (ID_KEYS.includes(key) && !opt.num) return `<label>${label}<span class="idrow"><input data-k="${key}" value="${esc(v)}" placeholder="${esc(opt.ph || '')}"><button type="button" class="small ghost" data-pick="${key}" title="Datenpunkt aus ioBroker auswählen">Auswählen</button></span></label>${hint}`;
  return `<label>${label}<input data-k="${key}" ${opt.num ? 'type="number" step="any"' : ''} value="${esc(v)}" placeholder="${esc(opt.ph || '')}"></label>${hint}`;
}
const ID_KEYS = ['state', 'target', 'fb', 'ct', 'mode', 'power', 'up', 'down', 'stop', 'lock', 'trig', 'rest', 'open', 'fault'];
const REDRAW_KEYS = ['mode', 'power', 'fb', 'lock'];   // weitere Felder hängen davon ab, ob etwas eingetragen ist
const MODE_PRESETS = {
  'Alexa/Smart Home': 'OFF=Aus;HEAT=Heizen;AUTO=Auto;ECO=Eco',
  'Zigbee': 'off=Aus;heat=Heizen;auto=Auto',
  'Homematic IP': '0=Auto;1=Manuell;2=Urlaub',
};
const VALUE_SIZED = ['value', 'switch', 'thermostat', 'slider', 'shutter', 'chart', 'clock', 'alarm'];
function renderProps() {
  const box = $('#props'), p = curPage();
  if (S.tile < 0 || !p.tiles[S.tile]) S.tile = -1;
  $('#insTabs a[data-ins=props]').textContent = S.tile >= 0 ? 'Kachel' : isQuick() ? 'Schnellmenü' : 'Seite';
  if (S.tile < 0 && isQuick()) {
    box.innerHTML = `<div class="igrp"><h4>Schnellmenü</h4><p class="muted small">Bis zu 4 Kacheln, die im Schnellmenü des Panels erscheinen (von der Kopfzeile herunterziehen oder antippen). Freies Feld anklicken für eine neue Kachel. Die Kacheln sind immer eine Zeile hoch.</p></div>`;
    return;
  }
  if (S.tile < 0) {
    const n = S.layout.pages.length;
    box.innerHTML = `<div class="igrp"><h4>Seite</h4>
      <label>Titel<input id="pTitle" value="${esc(p.title || '')}"></label>
      <label>Icon</label><div class="icsel">${ico(p.icon)}<button class="small ghost" id="pIcon">${esc(p.icon || 'wählen')}</button></div>
      <label>Hintergrund<select id="pBg"><option value="">wie im Reiter Design</option><option value="-">kein Bild</option>${(S.bgs || []).map(n => `<option value="${esc(n)}">${esc(n)}</option>`).join('')}</select></label></div>
      <div class="igrp"><h4>Reihenfolge</h4>
      <div class="btnrow"><button class="small ghost" id="pLeft" ${S.page ? '' : 'disabled'}>← nach vorn</button><button class="small ghost" id="pRight" ${S.page < n - 1 ? '' : 'disabled'}>nach hinten →</button></div>
      <div class="hint">Oder den Reiter oben an die gewünschte Stelle ziehen.</div>
      <p class="muted small">${p.tiles.length === 1 ? '1 Kachel' : p.tiles.length + ' Kacheln'}. Kachel anklicken zum Bearbeiten.</p>
      <button class="small ghost danger" id="pDel" ${n < 2 ? 'disabled' : ''}>Seite löschen</button></div>`;
    $('#pTitle').oninput = e => { p.title = e.target.value; renderPageList(); renderPreview(); setDirty(); };
    $('#pIcon').onclick = () => pickIcon(n => { p.icon = n; renderDesigner(); });
    $('#pBg').value = p.bg || '';
    $('#pBg').onchange = e => { if (e.target.value) p.bg = e.target.value; else delete p.bg; renderPreview(); setDirty(); };
    $('#pLeft').onclick = () => movePageTo(S.page, S.page - 1);
    $('#pRight').onclick = () => movePageTo(S.page, S.page + 1);
    $('#pDel').onclick = () => { if (confirm('Seite „' + (p.title || '') + '“ löschen?')) { const k = S.page + 1; S.layout.pages.splice(S.page, 1); remapGoto(n => n === k ? 0 : n > k ? n - 1 : n); S.page = Math.max(0, S.page - 1); renderDesigner(); } };
    return;
  }
  const t = p.tiles[S.tile];
  const ID = 'ioBroker-ID, z. B. 0_userdata.0.licht';
  let h = field('type', 'Typ', { options: TYPES });
  if (t.type !== 'text' && t.type !== 'clock') h += field('label', 'Beschriftung', t.type === 'goto' ? { ph: S.layout.pages[t.page - 1]?.title || 'Titel der Seite' } : {});
  const twoIcons = t.type === 'switch' || t.type === 'button' || t.type === 'scene';
  const stateful = t.type === 'switch' || (twoIcons && t.fb);   // Zustand „an/aus“ bekannt
  switch (t.type) {
    case 'value': h += field('state', 'Datenpunkt', { ph: ID }) + `<div class="row2">${field('unit', 'Einheit', { ph: '°C, %, W' })}${field('decimals', 'Nachkomma', { num: 1, ph: 'wie geliefert' })}</div>` +
      field('map', 'Textzuordnung', { ph: 'true=Offen;false=Zu', hint: 'Optional: Werte durch Texte ersetzen, Paare mit ; trennen' }); break;
    case 'switch': h += field('state', 'Datenpunkt', { ph: ID }) + `<div class="row2">${field('onValue', 'Wert „an“', { ph: 'true' })}${field('offValue', 'Wert „aus“', { ph: 'false' })}</div>` +
      field('map', 'Statustext', { ph: 'true=An;false=Aus' }); break;
    case 'button': h += field('state', 'Datenpunkt', { ph: ID }) + field('value', 'Gesendeter Wert', { ph: 'true' }) +
      field('fb', 'Rückmeldung (optional)', { ph: 'ID, die „aktiv“ anzeigt' }) + field('fbValue', 'Aktiv bei Wert', { ph: 'true' }); break;
    case 'scene': h += field('actions', 'Aktionen', { area: 4, ph: '0_userdata.0.licht=false\nhm-rpc.0.rollo.LEVEL=0', hint: 'Je Zeile <code>ID=Wert</code>. <code>page=2</code> wechselt zur Seite 2.' }) +
      field('fb', 'Rückmeldung (optional)', { ph: 'ID, die „aktiv“ anzeigt' }) + field('fbValue', 'Aktiv bei Wert', { ph: 'true' }); break;
    case 'goto': h += field('page', 'Seite', { options: { ...(S.layout.pages[t.page - 1] ? {} : { '': 'bitte wählen …' }), ...Object.fromEntries(S.layout.pages.map((x, i) => [i + 1, `${i + 1}. ${esc(x.title || 'Seite')}`])) } }) +
      '<div class="hint">Antippen öffnet die Seite. Ohne eigene Beschriftung oder Icon gelten Titel und Icon der Seite.</div>'; break;
    case 'alarm': h += field('state', 'Befehl', { ph: 'ID, die scharf/unscharf schaltet' }) + field('fb', 'Rückmeldung: Zustand', { ph: 'ID, die den Zustand meldet' }) +
      (t.fb && t.fb === t.state ? '<div class="hint warn">Befehl und Rückmeldung sind derselbe Datenpunkt. Zum Ausprobieren geht das, eine echte Bestätigung der Anlage ist es nicht.</div>' : '') + alarmHtml(t); break;
    case 'image': h += field('state', 'Datenpunkt mit dem Bild', { ph: 'ID, z. B. …deviceImageURL', hint: 'Enthält eine Adresse (<code>https://…/bild.png</code>), eine Datei in ioBroker (<code>/vis.0/main/bild.png</code>) oder das Bild selbst (<code>data:image/…</code>). JPEG und PNG.' }) +
      field('fit', 'Darstellung', { options: { '': 'ganz zeigen', cover: 'Kachel ausfüllen (Ränder abschneiden)' } }) +
      field('every', 'Neu laden alle … Sekunden', { num: 1, ph: 'nur bei Änderung', hint: 'Für Kameras und Karten, deren Adresse gleich bleibt. Mindestens 5, geladen wird nur, solange das Bild zu sehen ist.' }) +
      '<div class="hint">Das Bild holt der ioBroker-Adapter (ab 0.6.0) und schickt es passend verkleinert ans Panel.</div>'; break;
    case 'slider': h += field('state', 'Datenpunkt', { ph: ID }) +
      `<div class="row2">${field('min', 'Minimum', { num: 1, ph: '0' })}${field('max', 'Maximum', { num: 1, ph: '100' })}</div>
       <div class="row2">${field('step', 'Schritt', { num: 1, ph: '1' })}${field('decimals', 'Nachkomma', { num: 1, ph: 'auto' })}</div>` + field('unit', 'Einheit', { ph: '%' }); break;
    case 'shutter': h += field('state', 'Position (Ist)', { ph: ID }) + field('target', 'Position setzen (optional)', { ph: 'ID, z. B. …LEVEL', hint: 'Mit Sollposition öffnet ein Tipp auf die Kachel einen Regler.' }) +
      field('up', 'Auf (optional)', { ph: 'ID für Auf' }) + field('down', 'Ab (optional)', { ph: 'ID für Ab' }) + field('stop', 'Stopp (optional)', { ph: 'ID für Stopp' }) +
      `<div class="row2">${field('upValue', 'Wert Auf', { ph: 'true' })}${field('downValue', 'Wert Ab', { ph: 'true' })}</div>` + field('stopValue', 'Wert Stopp', { ph: 'true' }) +
      field('invert', 'Datenpunkt zählt „geschlossen“ (100 = zu)', { type: 'check' }); break;
    case 'wheel': h += field('state', 'Farbe (#RRGGBB)', { ph: 'ID, z. B. …color' }) + field('target', 'Helligkeit (optional)', { ph: 'ID, z. B. …brightness' }) +
      `<div class="row2">${field('min', 'Helligkeit min', { num: 1, ph: '0' })}${field('max', 'Helligkeit max', { num: 1, ph: '100' })}</div>` +
      '<div class="hint">Bereich des Datenpunkts, z. B. WLED 0–255. Angezeigt wird immer in Prozent.</div>' +
      field('power', 'Ein/Aus (optional)', { ph: 'ID, z. B. wled.0.….on' }) +
      (t.power ? `<div class="row2">${field('powerOn', 'Wert „ein“', { ph: 'true' })}${field('powerOff', 'Wert „aus“', { ph: 'false' })}</div>` : '') +
      field('popup', 'Immer als Fenster öffnen (Antippen statt direkt auf der Kachel)', { type: 'check' }) +
      '<div class="hint">Kleine Kacheln (1×1, 2×1, 1×2) öffnen beim Antippen immer ein Fenster mit großem Kreis, Helligkeit, Ein/Aus und Farbvorlagen.</div>' +
      '<div class="hint">Farbton rundherum, Sättigung nach außen (Mitte weiß). Am besten 2×2 oder größer; mit Helligkeit erscheint rechts ein Regler.</div>'; break;
    case 'color': h += field('state', 'Farbe (#RRGGBB, optional)', { ph: 'ID, z. B. …color' }) + field('ct', 'Farbtemperatur (optional)', { ph: 'ID, z. B. …colortemp' }) +
      `<div class="row2">${field('ctMin', 'min. K', { num: 1, ph: '2000' })}${field('ctMax', 'max. K', { num: 1, ph: '6500' })}</div>` +
      field('ctMired', 'Farbtemperatur in Mired statt Kelvin', { type: 'check' }); break;
    case 'chart': h += chartLinesHtml(t, ID) + field('hours', 'Zeitraum', { options: { 1: '1 Stunde', 3: '3 Stunden', 6: '6 Stunden', 12: '12 Stunden', 24: '24 Stunden', 168: '7 Tage (ioBroker-Adapter oder SD-Karte)', 720: '30 Tage (ioBroker-Adapter oder SD-Karte)', 8760: '1 Jahr (ioBroker-Adapter)' } }) +
      `<div class="row2">${field('decimals', 'Nachkomma', { num: 1, ph: '1' })}<span></span></div>
       <div class="row2">${field('min', chartRight(t) ? 'Linke Skala min' : 'Achse min', { num: 1, ph: 'auto' })}${field('max', chartRight(t) ? 'Linke Skala max' : 'Achse max', { num: 1, ph: 'auto' })}</div>` +
      (chartRight(t) ? `<div class="row2">${field('min2', 'Rechte Skala min', { num: 1, ph: 'auto' })}${field('max2', 'Rechte Skala max', { num: 1, ph: 'auto' })}</div>` : '') +
      `<div class="hint">Das Panel zeichnet die Werte selbst auf. Der ioBroker-Adapter (ab 0.5.0) speichert sie zusätzlich alle 5 Minuten, ein Jahr und länger; mit SD-Karte sind es 30 Tage. Am Panel öffnet Antippen ein großes Diagramm; zwei Finger auseinander/zusammen ändern den Zeitraum.</div>`; break;
    case 'thermostat': h += field('state', 'Ist-Temperatur', { ph: ID }) + field('target', 'Soll-Temperatur', { ph: ID }) +
      `<div class="row2">${field('step', 'Schritt', { num: 1, ph: '0.5' })}${field('decimals', 'Nachkomma', { num: 1, ph: '1' })}</div>
       <div class="row2">${field('min', 'Minimum', { num: 1, ph: '5' })}${field('max', 'Maximum', { num: 1, ph: '30' })}</div>` + field('unit', 'Einheit', { ph: '°C' }) +
      `<h4 class="sub">Betrieb (optional)</h4><div class="hint" style="margin-top:0">Antippen der Kachel öffnet ein Fenster mit Sollwert, Ein/Aus und Betriebsart.</div>` +
      field('power', 'Ein / Aus', { ph: 'ID, z. B. …powerState' }) +
      (t.power ? `<div class="row2">${field('powerOn', 'Wert „an“', { ph: 'true' })}${field('powerOff', 'Wert „aus“', { ph: 'false' })}</div>` : '') +
      field('mode', 'Betriebsart', { ph: 'ID, z. B. …thermostatMode' }) +
      (t.mode ? field('modes', 'Betriebsarten', { area: 2, ph: 'OFF=Aus;HEAT=Heizen;AUTO=Auto;ECO=Eco', hint: 'Wert=Anzeige, mit ; getrennt. Vorlagen: ' +
        Object.keys(MODE_PRESETS).map(k => `<a data-preset="${k}">${k}</a>`).join(' · ') + '. Ein Wert „off“ oder die Anzeige „Aus“ gilt als ausgeschaltet.' }) : ''); break;
    case 'clock': h += field('bg', 'mit Hintergrund', { type: 'check' }); break;
    case 'text': h += field('text', 'Text', { area: 2 }) + field('bg', 'mit Hintergrund', { type: 'check' }); break;
    case 'timer': h += '<div class="hint">Zeigt die nächsten Schaltzeiten aller Kacheln mit Zeitplan. Antippen öffnet am Panel die Übersicht: Zeitpläne ein- und ausschalten, bearbeiten und neue anlegen. Einen Zeitplan bekommt jede Kachel vom Typ Schalter, Taster, Szene, Schieberegler, Rollladen, Thermostat oder Farbkreis – hier im Designer bei der Kachel oder am Panel durch langes Drücken.</div>'; break;
  }
  // ---- Aussehen ----
  let look = '';
  const hasIcon = !['clock', 'text', 'chart', 'wheel', 'alarm', 'image', 'timer'].includes(t.type);
  const iconBtn = (id, v, none) => `<div class="icsel">${v ? ico(v) : ''}<button type="button" class="small ghost" id="${id}">${esc(v || 'wählen')}</button>${v ? `<button type="button" class="small ghost" id="${id}X" title="Icon entfernen">✕</button>` : `<span class="muted small">${none}</span>`}</div>`;
  if (hasIcon) look += `<label>${stateful && t.iconOff ? 'Icon bei „an“' : 'Icon'}</label>${iconBtn('tIcon', t.icon, t.type === 'goto' ? 'wie die Seite' : 'keins')}`;
  if (stateful) look += `<label>Icon bei „aus“</label>${iconBtn('tIconOff', t.iconOff, 'dasselbe')}`;
  const auto = tileColors(t), cf = [];
  const color = (k, name, def, hint) => `<label>${name}<span class="cfield ${t[k] ? 'set' : ''}"><input type="color" data-color="${k}" value="${t[k] || def}"><span>${t[k] ? esc(t[k]) : hint}</span>${t[k] ? `<button type="button" class="small ghost" data-cx="${k}" title="auf Standard zurücksetzen">✕</button>` : ''}</span></label>`;
  if (!['clock', 'text'].includes(t.type)) cf.push(color('color', 'Hintergrund', S.layout.theme?.mode === 'light' ? '#ffffff' : '#262a33', 'Standard'));
  cf.push(color('textColor', 'Schrift', auto.txt, 'automatisch'));
  if (hasIcon) cf.push(color('iconColor', stateful ? 'Icon bei „an“' : 'Icon', stateful ? '#14200a' : auto.icon, stateful ? 'Standard' : 'wie Schrift'));
  if (stateful) cf.push(color('iconOffColor', 'Icon bei „aus“', auto.iconOff, t.iconColor ? 'wie bei „an“' : 'wie Schrift'));
  look += `<h5>Farben</h5><div class="row2">${cf.join('')}</div>`;
  look += `<h5>Schriftgröße</h5><div class="row2">${field('labelSize', t.type === 'clock' ? 'Datum' : t.type === 'text' ? 'Text' : 'Beschriftung', { options: SIZE_LBL })}${VALUE_SIZED.includes(t.type) ? field('valueSize', t.type === 'clock' ? 'Uhrzeit' : 'Wert', { options: SIZE_VAL }) : ''}</div>`;
  // ---- Bedienung ----
  let use = '';
  if (t.type === 'alarm') {
    const off = (t.alarmModes || alarmDefault()).filter(m => m.k === 'off').map(alarmPinRef), open = off.some(p => p === '-' || (p === '=' && !S.settings?.alarmPinSet));
    use += (open ? '<div class="hint warn">Unscharf schalten geht ohne PIN. Entweder oben eine eigene PIN vergeben oder unter <a data-tabgo="settings">Einstellungen</a> → Zugang die Standard-PIN setzen.</div>'
      : '<div class="hint">Nach 5 falschen Eingaben sperrt das Panel diese PIN, erst 1 Minute, dann immer länger.</div>') +
      (S.settings?.webPassSet ? '' : '<div class="hint warn">Ohne Passwort für die Web-Oberfläche kann jeder im Netz die PINs ändern.</div>') +
      field('stay', 'Bei Alarm nicht auf diese Seite springen', { type: 'check' });
  }
  if (twoIcons) use += field('confirm', 'Vor dem Auslösen nachfragen', { type: 'check' });
  use += field('longAction', 'Langes Drücken', { area: 2, ph: 'page=1\noder ID=Wert', hint: 'Optional, je Zeile <code>ID=Wert</code> oder <code>page=2</code>.' });
  use += field('lock', 'Sperren über Datenpunkt', { ph: 'ID, z. B. 0_userdata.0.urlaub' }) +
    (t.lock ? field('lockValue', 'gesperrt bei Wert', { ph: 'true' }) : '') +
    '<div class="hint">Solange der Datenpunkt diesen Wert hat, ist die Kachel abgedunkelt und reagiert nicht.</div>';
  h = `<div class="ihead"><span class="muted small">Spalte ${t.col + 1}, Zeile ${t.row + 1} · ${t.w} × ${t.h}</span><span class="btnrow"><button type="button" class="small ghost" id="tDup">Duplizieren</button><button type="button" class="small ghost danger" id="tDel">Löschen</button><button type="button" class="small ghost" id="tDesel">Fertig</button></span></div>
    <div class="igrp"><h4>Inhalt</h4>${h}</div>${SCHED_TYPES.includes(t.type) ? `<div class="igrp" id="schedGrp">${schedHtml(t)}</div>` : ''}<div class="igrp"><h4>Aussehen</h4>${look}</div><div class="igrp"><h4>Bedienung</h4>${use}</div>`;
  box.innerHTML = h;
  if (SCHED_TYPES.includes(t.type)) bindSched(box, t);
  box.querySelectorAll('[data-k]').forEach(inp => {
    const k = inp.dataset.k;
    const upd = () => {
      let v = inp.type === 'checkbox' ? inp.checked : inp.value;
      if (inp.type === 'number') v = inp.value === '' ? undefined : +inp.value;
      if (k === 'hours' || k === 'page') v = +v || undefined;
      if (v === '' || v === undefined || v === false) delete t[k]; else t[k] = v;
      if (k === 'type' && v === 'goto') {
        if (t.label === 'Neu') delete t.label;
        if (t.icon === 'lightbulb') delete t.icon;
        if (!S.layout.pages[t.page - 1] && S.layout.pages.length > 1) t.page = S.page === 0 ? 2 : 1;
      }
      if (k === 'type' && v === 'alarm') { if (t.label === 'Neu') t.label = 'Alarmanlage'; delete t.icon; delete t.iconOff; }
      if (k === 'type' && v === 'image') { if (t.label === 'Neu') delete t.label; delete t.icon; delete t.iconOff; }
      if (k === 'page') renderProps();
      if (k === 'type' || (REDRAW_KEYS.includes(k) && !!v !== !!inp.dataset.had)) renderProps();
      renderPreview(); setDirty();
    };
    if (inp.value) inp.dataset.had = '1';
    inp.oninput = REDRAW_KEYS.includes(k) ? null : upd;
    inp.onchange = t.type === 'alarm' && (k === 'state' || k === 'fb') ? () => { upd(); renderProps(); } : upd;   // Hinweis „derselbe Datenpunkt“
  });
  box.querySelectorAll('[data-pick]').forEach(b => b.onclick = () => openPicker(t, b.dataset.pick, b.closest('label').firstChild.textContent.trim()));
  if (t.type === 'chart') bindChartLines(box, t);
  if (t.type === 'alarm') bindAlarm(box, t);
  box.querySelectorAll('[data-preset]').forEach(a => a.onclick = () => { t.modes = MODE_PRESETS[a.dataset.preset]; renderProps(); renderPreview(); setDirty(); });
  const q = s => box.querySelector(s);
  if (q('#tIcon')) q('#tIcon').onclick = () => pickIcon(n => { t.icon = n; renderProps(); renderPreview(); setDirty(); });
  if (q('#tIconX')) q('#tIconX').onclick = () => { delete t.icon; renderProps(); renderPreview(); setDirty(); };
  if (q('#tIconOff')) q('#tIconOff').onclick = () => pickIcon(n => { t.iconOff = n; renderProps(); renderPreview(); setDirty(); });
  if (q('#tIconOffX')) q('#tIconOffX').onclick = () => { delete t.iconOff; renderProps(); renderPreview(); setDirty(); };
  box.querySelectorAll('[data-color]').forEach(i => { i.oninput = e => { t[i.dataset.color] = e.target.value; renderPreview(); setDirty(); }; i.onchange = () => renderProps(); });
  box.querySelectorAll('[data-cx]').forEach(b => b.onclick = e => { e.preventDefault(); delete t[b.dataset.cx]; renderProps(); renderPreview(); setDirty(); });
  q('#tDel').onclick = () => { p.tiles.splice(S.tile, 1); S.tile = -1; renderPreview(); renderProps(); setDirty(); };
  q('#tDesel').onclick = () => { S.tile = -1; renderPreview(); renderProps(); };
  q('#tDup').onclick = () => {
    const G = geo();
    for (let r = 0; r < G.rows; r++) for (let c = 0; c < G.cols; c++)
      if (fits(p.tiles, -1, c, r, t.w, t.h)) {
        const n = { ...structuredClone(t), col: c, row: r };
        if (n.sched) n.sched.sid = schedSid();   // eigener Zeitplan, nicht derselbe
        p.tiles.push(n); S.tile = p.tiles.length - 1; renderPreview(); renderProps(); setDirty(); return;
      }
    alert('Kein freier Platz für eine Kopie auf dieser Seite.');
  };
}

// ---- Verlauf: bis zu 5 Linien (die erste ist state/unit, weitere in t.lines) ----
const LINE_COLORS = ['', '#4fc3f7', '#ffb74d', '#e57373', '#ba68c8'];
const MAX_LINES = 5;
function accentColor() { return (S.layout.theme && S.layout.theme.accent) || '#7ac143'; }
function chartLines(t) {
  // alle Linien einheitlich: {state, name, unit, color, axis}
  const L = [{ state: t.state || '', name: t.name || '', unit: t.unit || '', color: t.lineColor || accentColor(), axis: '' }];
  (t.lines || []).forEach((l, i) => L.push({ state: l.state || '', name: l.name || '', unit: l.unit ?? t.unit ?? '', color: l.color || LINE_COLORS[i + 1] || '#cccccc', axis: l.axis || '' }));
  return L;
}
function chartRight(t) { return (t.lines || []).some(l => l.axis === 'r'); }
// ---- Alarmanlage: Schaltzustände mit Befehl, Rückmeldung und Text (wie alarmModes() in GuiAlarm.cpp) ----
const ALARM_KINDS = { off: 'unscharf', away: 'extern scharf', home: 'intern scharf', night: 'Nacht' };
const ALARM_TEXT = { off: 'Unscharf', away: 'Extern scharf', home: 'Intern scharf', night: 'Nachtruhe' };
const ALARM_ICON = { off: 'shield-off-outline', away: 'shield-lock', home: 'shield-home', night: 'shield-moon' };
const alarmDefault = () => [{ k: 'off', cmd: '0' }, { k: 'away', cmd: '1' }, { k: 'home', cmd: '2' }, { k: 'night', cmd: '3' }];
function alarmModes(t) {
  let m = (t.alarmModes || []).filter(x => (x.cmd ?? '') !== ''); if (!m.length) m = alarmDefault();
  return m.map(x => ({ kind: x.k || 'away', cmd: String(x.cmd), fb: String(x.fb || x.cmd), label: x.label || ALARM_TEXT[x.k || 'away'] }));
}
const inList = (list, v) => String(list || '').split(',').some(p => p.trim() && p.trim().toLowerCase() === String(v).toLowerCase());
// „wird scharf“: eigener Wert oder die Vorgabe 9, solange kein Schaltzustand die 9 selbst benutzt
const ALARM_ARMING = '9';
const isArming = (t, raw, m) => !!raw && (t.arming ? inList(t.arming, raw) : !m && raw === ALARM_ARMING);
function alarmListText(raw, one) {
  const v = String(raw ?? '').trim(); if (!v || ['false', 'null', '[]', '-', '–', 'keine', 'none', 'nein'].includes(v.toLowerCase())) return '';
  const n = toNum(v); if (n != null) return n ? `${Math.trunc(n)} ${one}` : ''; return isTrue(v) ? one : v;
}
function alarmView(t, txt) {
  const v = S.values, raw = String(v[t.fb] ?? '').trim(), rest = Math.max(0, toNum(v[t.rest]) || 0), m = raw ? alarmModes(t).find(x => inList(x.fb, raw)) : null;
  const fault = alarmListText(v[t.fault], 'Störung'), open = alarmListText(v[t.open], 'offen'), red = '#d9534f', wait = '#f0a030';
  const r = { icon: 'shield-outline', color: txt, text: '–', sub: fault ? 'Störung' : open ? (open.length <= 10 ? open : 'offen') : '', subColor: fault ? red : wait };
  if (t.trig && isTrue(v[t.trig])) return { ...r, icon: 'shield-alert', text: 'ALARM', sub: '', fill: '#d32f2f', fg: '#ffffff' };
  if (!t.fb) { r.text = 'Rückmeldung fehlt'; r.brief = 'einrichten'; }
  else if (isArming(t, raw, m) || (m && m.kind === 'off' && rest)) Object.assign(r, { icon: 'shield-sync', text: rest ? `scharf in ${Math.trunc(rest)} s` : 'wird scharf …', fill: wait, fg: '#14181d' });
  else if (m && rest) Object.assign(r, { icon: 'shield-alert', text: `noch ${Math.trunc(rest)} s`, fill: wait, fg: '#14181d' });
  else if (m) Object.assign(r, { icon: ALARM_ICON[m.kind] || ALARM_ICON.away, text: m.label, color: m.kind === 'off' ? '#5cb85c' : red });
  else if (raw) r.text = 'Zustand ' + raw;
  return r;
}
// PIN je Zustand: im Layout steht nur '=' (Standard-PIN), '-' (keine) oder die Kennung einer eigenen PIN. Neue PINs
// warten in S.pins, bis gespeichert wird, und gehen dann getrennt ans Panel (AlarmPins.h).
const alarmPinRef = m => m.pin || (m.k === 'off' ? '=' : '-');
const isOwnPin = p => p !== '=' && p !== '-';
const pinKnown = p => !!(S.pins?.[p] || S.pinIds?.includes(p));
function alarmPinHtml(t, m, i) {
  const p = alarmPinRef(m), own = isOwnPin(p), o = (v, n) => `<option value="${v}" ${(own ? '#' : p) === v ? 'selected' : ''}>${n}</option>`;
  const fresh = own && S.pins?.[p];
  return `<label>PIN<select data-ampin="${i}">${o('-', 'keine')}${o('=', 'Standard')}${o('#', 'eigene')}</select></label>` +
    (own ? `<input data-amown="${i}" inputmode="numeric" maxlength="8" autocomplete="off" title="Eigene PIN, 1 bis 8 Ziffern" value="${fresh ? esc(fresh) : ''}" placeholder="${pinKnown(p) ? 'gesetzt' : 'Ziffern eingeben'}">`
      : `<span class="muted small">${p === '=' && !S.settings?.alarmPinSet ? 'nicht gesetzt' : ''}</span>`) +
    (own && !pinKnown(p) ? `<div class="hint warn">${p === '?' ? 'Bitte eine PIN eingeben.' : 'Diese PIN kennt das Panel nicht (Layout importiert?). Bitte neu eingeben, sonst bleibt der Zustand gesperrt.'}</div>` : '');
}
function newPin(v) {
  const id = Array.from(crypto.getRandomValues(new Uint8Array(8)), b => 'abcdefghijkmnpqrstuvwxyz23456789'[b % 32]).join('');
  (S.pins ||= {})[id] = v; return id;
}
const alarmTiles = () => [...S.layout.pages.flatMap(p => p.tiles), ...(S.layout.quick?.tiles || [])].filter(t => t.type === 'alarm');
function alarmHtml(t) {
  const list = t.alarmModes || alarmDefault();
  return `<h4 class="sub">Schaltzustände</h4>
    ${list.map((m, i) => `<div class="almode"><select data-am="${i}" data-f="k" title="Art">${Object.entries(ALARM_KINDS).map(([k, n]) => `<option value="${k}" ${k === m.k ? 'selected' : ''}>${n}</option>`).join('')}</select>` +
    `<input data-am="${i}" data-f="label" title="Text auf der Kachel" value="${esc(m.label || '')}" placeholder="${esc(ALARM_TEXT[m.k])}"><button type="button" class="small ghost" data-amdel="${i}" title="Zustand entfernen" ${list.length < 2 ? 'disabled' : ''}>✕</button>` +
    `<label>Befehl<input data-am="${i}" data-f="cmd" value="${esc(m.cmd ?? '')}"></label><label>Rückmeldung<input data-am="${i}" data-f="fb" value="${esc(m.fb || '')}" placeholder="${esc(m.cmd ?? '')}"></label>` +
    alarmPinHtml(t, m, i) + `</div>`).join('')}
    <div class="almode arming"><b>wird scharf</b><label>Rückmeldung<input data-k="arming" value="${esc(t.arming || '')}" placeholder="${ALARM_ARMING}"></label>
      <div class="hint">Meldet die Anlage während der Zeit zum Verlassen. Wird nur angezeigt, deshalb ohne Befehl und PIN.</div></div>
    ${list.length < 6 ? '<button type="button" class="small ghost" id="amAdd">+ Zustand</button>' : ''}
    <div class="hint">„Befehl“ wird gesendet, an „Rückmeldung“ erkennt die Kachel den Zustand (leer = derselbe Wert, mehrere mit Komma).</div>
    ${list.some(m => m.k === 'off') ? '' : '<div class="hint warn">Es gibt keinen Zustand „unscharf“.</div>'}
    <h4 class="sub">Weitere Rückmeldungen (optional)</h4>
    ${field('trig', 'Alarm ausgelöst', { ph: 'ID, true = Alarm' })}${field('rest', 'Restzeit in Sekunden', { ph: 'ID, Countdown beim Gehen und Kommen' })}
    ${field('open', 'Offene Melder', { ph: 'ID, Anzahl oder Namen' })}${field('fault', 'Störung', { ph: 'ID, true, Anzahl oder Text' })}`;
}
function bindAlarm(box, t) {
  const list = () => t.alarmModes || (t.alarmModes = alarmDefault());
  box.querySelectorAll('[data-am]').forEach(i => i.onchange = () => {
    const m = list()[+i.dataset.am], f = i.dataset.f; if (!m) return;
    if (i.value.trim() === '' && f !== 'cmd') delete m[f]; else m[f] = i.value.trim();
    renderProps(); renderPreview(); setDirty();
  });
  box.querySelectorAll('[data-ampin]').forEach(x => x.onchange = () => {
    const m = list()[+x.dataset.ampin]; m.pin = x.value === '#' ? '?' : x.value;
    renderProps(); setDirty(); if (x.value === '#') $(`[data-amown="${x.dataset.ampin}"]`)?.focus();
  });
  box.querySelectorAll('[data-amown]').forEach(x => x.onchange = () => {
    const v = x.value.trim(), m = list()[+x.dataset.amown]; if (!v) return renderProps();
    if (!/^\d{1,8}$/.test(v)) { alert('Die PIN besteht nur aus Ziffern, höchstens 8 Stellen.'); return renderProps(); }
    m.pin = newPin(v); renderProps(); setDirty();   // immer eine neue Kennung: eine duplizierte Kachel behält so ihre alte PIN
  });
  box.querySelectorAll('[data-amdel]').forEach(b => b.onclick = () => { list().splice(+b.dataset.amdel, 1); renderProps(); renderPreview(); setDirty(); });
  const add = box.querySelector('#amAdd'); if (add) add.onclick = () => { list().push({ k: 'away', cmd: '' }); renderProps(); renderPreview(); setDirty(); };
}
function chartLinesHtml(t, ID) {
  const extra = t.lines || [];
  const col1 = t.lineColor || accentColor();
  let h = `<h4 class="sub">Linien <span class="muted small">(${1 + extra.length} von ${MAX_LINES})</span></h4>
    <div class="lineed"><div class="lhead"><span class="ldot" style="background:${col1}"></span><b>Linie 1</b><span class="muted small">linke Skala</span></div>
    ${field('state', 'Datenpunkt', { ph: ID })}
    <div class="row2">${field('name', 'Name', { ph: extra.length ? 'z. B. Innen' : 'wie Beschriftung' })}${field('unit', 'Einheit', { ph: '°C' })}</div>
    <label>Farbe<div class="row"><input type="color" id="lc1" value="${col1}"><button class="small ghost" id="lc1x">Akzentfarbe</button></div></label></div>`;
  extra.forEach((l, i) => {
    const col = l.color || LINE_COLORS[i + 1];
    h += `<div class="lineed" data-li="${i}"><div class="lhead"><span class="ldot" style="background:${col}"></span><b>Linie ${i + 2}</b>
      <button type="button" class="small ghost danger" data-ldel>Entfernen</button></div>
      <label>Datenpunkt<span class="idrow"><input data-lk="state" value="${esc(l.state || '')}" placeholder="${esc(ID)}"><button type="button" class="small ghost" data-lpick title="Datenpunkt aus ioBroker auswählen">Auswählen</button></span></label>
      <div class="row2"><label>Name<input data-lk="name" value="${esc(l.name || '')}" placeholder="z. B. Außen"></label><label>Einheit<input data-lk="unit" value="${esc(l.unit ?? '')}" placeholder="${esc(t.unit || 'wie Linie 1')}"></label></div>
      <div class="row2"><label>Farbe<input type="color" data-lk="color" value="${col}"></label>
      <label>Skala<select data-lk="axis"><option value="">links</option><option value="r" ${l.axis === 'r' ? 'selected' : ''}>rechts (eigene Skala)</option></select></label></div></div>`;
  });
  if (1 + extra.length < MAX_LINES) h += `<button type="button" class="small ghost" id="lAdd">+ Linie hinzufügen</button>`;
  if (extra.length) h += `<div class="hint">Gleiche Einheiten teilen sich eine Skala. Werte mit ganz anderem Bereich (z. B. % neben °C) auf die rechte Skala legen.</div>`;
  return h;
}
function bindChartLines(box, t) {
  const done = (full) => { if (full) renderProps(); renderPreview(); setDirty(); };
  const c1 = box.querySelector('#lc1');
  if (c1) {
    c1.oninput = e => { t.lineColor = e.target.value; box.querySelector('.lineed .ldot').style.background = e.target.value; done(); };
    box.querySelector('#lc1x').onclick = () => { delete t.lineColor; done(true); };
  }
  box.querySelectorAll('.lineed[data-li]').forEach(el => {
    const i = +el.dataset.li, l = t.lines[i];
    el.querySelectorAll('[data-lk]').forEach(inp => {
      const k = inp.dataset.lk;
      const upd = () => {
        const v = inp.value;
        if (v === '' && k !== 'unit') delete l[k]; else l[k] = v;
        if (k === 'unit' && v === '') delete l.unit;
        if (k === 'color') el.querySelector('.ldot').style.background = v;
        done(k === 'axis');
      };
      inp.oninput = k === 'axis' ? null : upd; inp.onchange = upd;
    });
    el.querySelector('[data-ldel]').onclick = () => { t.lines.splice(i, 1); if (!t.lines.length) { delete t.lines; delete t.min2; delete t.max2; } done(true); };
    el.querySelector('[data-lpick]').onclick = () => openPicker(t, 'state', `Linie ${i + 2}`, l);
  });
  const add = box.querySelector('#lAdd');
  if (add) add.onclick = () => {
    t.lines = t.lines || [];
    if (1 + t.lines.length >= MAX_LINES) return;
    t.lines.push({ state: '' });
    done(true);
    const last = box.querySelectorAll('.lineed[data-li] [data-lk="state"]');
    if (last.length) last[last.length - 1].focus();
  };
}

// ---- Datenpunkt-Auswahl: Suche im ioBroker-Objektbaum über Panel und Adapter ----
// Was die Kachel an diesem Feld erwartet: Typ und ob der Datenpunkt beschreibbar sein muss
function expectFor(type, key) {
  const W = { write: true };
  const m = {
    'switch.state': { type: 'boolean', write: true }, 'thermostat.power': { type: 'boolean', write: true },
    'slider.state': { type: 'number', write: true }, 'thermostat.target': { type: 'number', write: true },
    'shutter.target': { type: 'number', write: true }, 'color.ct': { type: 'number', write: true },
    'thermostat.state': { type: 'number' }, 'shutter.state': { type: 'number' }, 'chart.state': { type: 'number' },
    'color.state': { type: 'string', write: true }, 'wheel.state': { type: 'string', write: true }, 'wheel.target': { type: 'number', write: true }, 'wheel.power': { type: 'boolean', write: true }, 'thermostat.mode': W, 'button.state': W,
    'image.state': { type: 'string' }, 'alarm.state': W, 'alarm.rest': { type: 'number' }, 'alarm.trig': { type: 'boolean' },
    'shutter.up': W, 'shutter.down': W, 'shutter.stop': W,
  };
  return m[type + '.' + key] || {};
}
const TYPE_DE = { number: 'Zahl', boolean: 'Logik', string: 'Text', mixed: 'gemischt', json: 'JSON', object: 'Objekt', array: 'Liste' };
const P = { req: 0, list: [], sel: -1, fit: true, timer: null };
function fitOf(d, ex) {
  if (ex.write && d.write === false) return { ok: false, why: 'nur lesbar' };
  if (ex.type && d.type && d.type !== 'mixed' && d.type !== ex.type) return { ok: false, why: `${TYPE_DE[d.type] || d.type}, erwartet ${TYPE_DE[ex.type]}` };
  return { ok: true };
}
function openPicker(tile, key, label, line) {
  P.tile = tile; P.key = key; P.line = line || null; P.ex = expectFor(tile.type, key); P.sel = -1; P.list = [];
  const exTxt = [P.ex.type ? TYPE_DE[P.ex.type] : 'beliebiger Typ', P.ex.write ? 'beschreibbar' : ''].filter(Boolean).join(', ');
  $('#dpSub').innerHTML = `Kachel „${esc(tile.label || TYPES[tile.type] || tile.type)}“ · Feld <b>${esc(label)}</b> · erwartet: ${esc(exTxt)}`;
  // Vorschlag für die Suche: aktuelle ID, sonst die Beschriftung der Kachel
  $('#dpQ').value = (P.line ? P.line.state : tile[key]) || (P.line ? P.line.name || '' : tile.label || '').toLowerCase();
  $('#dpFit').classList.toggle('on', P.fit);
  $('#dpPick').classList.remove('hidden');
  $('#dpQ').focus(); $('#dpQ').select();
  pickerQuery();
}
function pickerQuery() {
  clearTimeout(P.timer);
  P.timer = setTimeout(() => {
    if (!S.ws || S.ws.readyState !== 1) { pickerResult({ error: 'Keine Verbindung zum Panel (WebSocket).' }); return; }
    P.req++;
    $('#dpCount').textContent = 'suche …';
    wsSend({ t: 'objq', req: P.req, q: $('#dpQ').value.trim(), room: $('#dpRoom').value, adapter: $('#dpAdapter').value,
      type: P.fit ? P.ex.type || '' : '', write: P.fit ? !!P.ex.write : false });
  }, 250);
}
function pickerResult(m) {
  if (m.req !== undefined && m.req !== P.req) return;   // veraltete Antwort
  if (m.error) { P.list = []; $('#dpList').innerHTML = `<div class="muted" style="padding:20px 18px">${esc(m.error)}</div>`; $('#dpDetail').innerHTML = ''; $('#dpCount').textContent = ''; $('#dpOk').disabled = true; return; }
  P.list = m.list || [];
  const fillSel = (el, vals, first) => { const cur = el.value; el.innerHTML = `<option value="">${first}</option>` + (vals || []).map(v => `<option ${v === cur ? 'selected' : ''}>${esc(v)}</option>`).join(''); };
  if (m.rooms) fillSel($('#dpRoom'), m.rooms, 'Alle Räume');
  if (m.adapters) fillSel($('#dpAdapter'), m.adapters, 'Alle Adapter');
  const cur = P.line ? P.line.state : P.tile[P.key];
  P.sel = P.list.findIndex(d => d.id === cur);
  if (P.sel < 0 && P.list.length === 1) P.sel = 0;
  pickerDraw();
  $('#dpCount').textContent = `${P.list.length}${m.more ? '+' : ''} Datenpunkte${m.more ? ' – Suche eingrenzen für mehr' : ''}`;
}
function pickerDraw() {
  const tc = t => ['number', 'string', 'boolean'].includes(t) ? t : 'other';
  $('#dpList').innerHTML = P.list.map((d, i) => {
    const f = fitOf(d, P.ex);
    return `<button type="button" class="dprow ${i === P.sel ? 'sel' : ''} ${f.ok ? '' : 'unfit'}" data-i="${i}"><span style="min-width:0"><b>${esc(d.name || d.id)}</b><code>${esc(d.id)}</code></span>
      <span><span class="tag ${tc(d.type)}">${esc(TYPE_DE[d.type] || d.type || '?')}</span></span><span class="v">${esc(fmtVal(d))}</span></button>`;
  }).join('') || '<div class="muted" style="padding:20px 18px">Nichts gefunden. Suchbegriff kürzen oder „nur passende“ ausschalten.</div>';
  $$('#dpList .dprow').forEach(b => { b.onclick = () => { P.sel = +b.dataset.i; pickerDraw(); }; b.ondblclick = () => { P.sel = +b.dataset.i; pickerApply(); }; });
  const d = P.list[P.sel];
  $('#dpOk').disabled = !d;
  if (!d) { $('#dpDetail').innerHTML = '<span class="muted">Datenpunkt in der Liste anklicken.</span>'; return; }
  const f = fitOf(d, P.ex), range = typeof d.min === 'number' || typeof d.max === 'number' ? `${d.min ?? '…'}–${d.max ?? '…'}${d.unit ? ' ' + d.unit : ''}` : '–';
  $('#dpDetail').innerHTML = `<div class="muted small" style="text-transform:uppercase;letter-spacing:.05em">Auswahl</div><b style="font-size:17px">${esc(d.name || d.id)}</b>
    <div class="id">${esc(d.id)}</div>
    <dl><div><dt>Typ</dt><dd>${esc(TYPE_DE[d.type] || d.type || '?')}</dd></div><div><dt>Rolle</dt><dd>${esc(d.role || '–')}</dd></div>
    <div><dt>Aktueller Wert</dt><dd>${esc(fmtVal(d))}</dd></div><div><dt>Bereich</dt><dd>${esc(range)}</dd></div>
    <div><dt>Raum</dt><dd>${esc(d.room || '–')}</dd></div><div><dt>Schreibbar</dt><dd>${d.write === false ? 'nein' : 'ja'}</dd></div></dl>
    <div class="dpnote ${f.ok ? 'ok' : 'warn'}">${f.ok ? 'Passt zur Kachel.' : 'Passt nicht: ' + esc(f.why) + '.'}</div>
    ${f.ok && (d.unit || range !== '–') ? '<div class="muted small">Einheit und Grenzen werden übernommen, wenn die Kachel noch keine hat.</div>' : ''}`;
}
function fmtVal(d) {
  if (d.val === null || d.val === undefined) return '–';
  if (typeof d.val === 'boolean') return d.val ? 'an' : 'aus';
  return String(d.val) + (d.unit && typeof d.val === 'number' ? ' ' + d.unit : '');
}
function pickerApply() {
  const d = P.list[P.sel]; if (!d) return;
  const t = P.tile;
  if (P.line) {   // weitere Linie im Verlauf
    const l = P.line;
    l.state = d.id;
    if (d.unit && l.unit === undefined && d.unit !== (t.unit || '')) l.unit = d.unit;
    if (!l.name && (d.name || d.chan)) l.name = d.name || d.chan;
    $('#dpPick').classList.add('hidden');
    renderProps(); renderPreview(); setDirty();
    return;
  }
  t[P.key] = d.id;
  if (['state', 'target'].includes(P.key)) {
    if (d.unit && !t.unit && ['value', 'slider', 'thermostat', 'chart'].includes(t.type)) t.unit = d.unit;
    if (['slider', 'thermostat', 'chart'].includes(t.type)) {
      if (typeof d.min === 'number' && t.min === undefined) t.min = d.min;
      if (typeof d.max === 'number' && t.max === undefined) t.max = d.max;
    }
  }
  if (!t.label && d.chan) t.label = d.chan;
  $('#dpPick').classList.add('hidden');
  renderProps(); renderPreview(); setDirty();
}
$('#dpQ').oninput = pickerQuery;
$('#dpRoom').onchange = pickerQuery; $('#dpAdapter').onchange = pickerQuery;
$('#dpFit').onclick = () => { P.fit = !P.fit; $('#dpFit').classList.toggle('on', P.fit); pickerQuery(); };
$('#dpOk').onclick = pickerApply;
$('#dpClose').onclick = $('#dpCancel').onclick = () => $('#dpPick').classList.add('hidden');
$('#dpPick').onclick = e => { if (e.target.id === 'dpPick') $('#dpPick').classList.add('hidden'); };
$('#dpQ').onkeydown = e => {
  if (e.key === 'Enter' && P.list[P.sel]) pickerApply();
  if (e.key === 'ArrowDown' || e.key === 'ArrowUp') { e.preventDefault(); P.sel = Math.max(0, Math.min(P.list.length - 1, P.sel + (e.key === 'ArrowDown' ? 1 : -1))); pickerDraw(); }
  if (e.key === 'Escape') $('#dpPick').classList.add('hidden');
};

// ---- Icon-Auswahl ----
let iconCb = null;
function pickIcon(cb) { iconCb = cb; $('#iconSearch').value = ''; drawIcons(); $('#iconPick').classList.remove('hidden'); $('#iconSearch').focus(); }
function drawIcons() {
  const q = $('#iconSearch').value.trim().toLowerCase();
  const names = [...Object.keys(UICONS).map(n => 'u:' + n), ...Object.keys(ICONS)].filter(n => n.includes(q));
  $('#iconGrid').innerHTML = names.map(n => `<a data-n="${n}">${ico(n)}<span>${n.startsWith('u:') ? n.slice(2) + ' (eigen)' : n}</span></a>`).join('');
  $$('#iconGrid a').forEach(a => a.onclick = () => { $('#iconPick').classList.add('hidden'); iconCb && iconCb(a.dataset.n); });
}
$('#iconSearch').oninput = drawIcons;
$('#iconClose').onclick = () => $('#iconPick').classList.add('hidden');
$('#iconPick').onclick = e => { if (e.target.id === 'iconPick') $('#iconPick').classList.add('hidden'); };

// ---- Bilder: Umrechnung im Browser, das Panel speichert nur Rohdaten ----
function loadImg(file) {
  return new Promise((res, rej) => { const i = new Image(); i.onload = () => res(i); i.onerror = () => rej(new Error('Bild nicht lesbar')); i.src = URL.createObjectURL(file); });
}
async function uploadBlob(url, blob) {
  const fd = new FormData(); fd.append('file', blob, 'data.bin');
  const r = await fetch(url, { method: 'POST', body: fd });
  const j = await r.json().catch(() => ({}));
  if (!r.ok || j.ok === false) throw new Error(j.error || 'HTTP ' + r.status);
}
function a8ToUrl(a8, n) {   // Alpha-Maske -> PNG (weiß mit Alpha)
  const c = document.createElement('canvas'); c.width = c.height = n;
  const x = c.getContext('2d'), d = x.createImageData(n, n);
  for (let i = 0; i < n * n; i++) { d.data[i * 4] = d.data[i * 4 + 1] = d.data[i * 4 + 2] = 255; d.data[i * 4 + 3] = a8[i]; }
  x.putImageData(d, 0, 0); return c.toDataURL();
}
function rgb565ToUrl(buf) {
  const c = document.createElement('canvas'); c.width = SCR.W; c.height = SCR.H;
  const x = c.getContext('2d'), d = x.createImageData(SCR.W, SCR.H), u = new Uint16Array(buf);
  for (let i = 0; i < u.length; i++) { const p = u[i]; d.data[i * 4] = (p >> 11) * 255 / 31; d.data[i * 4 + 1] = ((p >> 5) & 63) * 255 / 63; d.data[i * 4 + 2] = (p & 31) * 255 / 31; d.data[i * 4 + 3] = 255; }
  x.putImageData(d, 0, 0); return c.toDataURL('image/jpeg', .85);
}
// allgemeiner Hintergrund: Bild von picsum.photos (wenn an und geladen), sonst das eigene, wenn „verwenden“
function genBg(any) {
  if (S.settings && S.settings.pxOn && S.pxUrl) return S.pxUrl;
  return (any || theme().bgImage) ? S.bgUrl : null;
}
// ---- picsum.photos am Panel ----
let pxTimer = null, pxShown = null;
function pxFill() {
  const s = S.settings || {};
  const src = s.pxOn ? 'px' : theme().bgImage ? 'own' : 'none', gb = genBg(true);
  $('#bgSrc').value = src;
  $('#bgBox').classList.toggle('hidden', src === 'none');
  $('#bgBox').style.backgroundImage = gb && src !== 'none' ? `url(${gb})` : '';
  $('#bgBox').textContent = gb ? '' : 'noch kein Bild';
  $('#ownBox').classList.toggle('hidden', src !== 'own');
  $('#pxChange').value = s.pxChange ?? 60; $('#pxGray').checked = !!s.pxGray;
  $('#pxBlur').value = [0, 2, 6].includes(s.pxBlur) ? s.pxBlur : s.pxBlur > 3 ? 6 : s.pxBlur ? 2 : 0;
  $('#pxDark').value = s.pxDark ?? 30; $('#vPxDark').textContent = $('#pxDark').value + ' %';
  $('#pxBox').classList.toggle('hidden', !s.pxOn);
}
function pxTime(t) { return new Date(t * 1000).toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' }); }
async function pxPoll() {
  clearTimeout(pxTimer);
  if (S.tab !== 'designer' || !S.settings || !S.settings.pxOn) return;
  let st;
  try { st = await api('/api/picsum'); } catch (e) { $('#pxInfo').textContent = 'Status nicht abrufbar'; pxTimer = setTimeout(pxPoll, 10000); return; }
  const parts = [];
  if (st.wait) parts.push('<span class="muted">' + esc(st.wait) + '</span>');
  else if (st.busy) parts.push('<span class="muted">lädt …</span>');
  if (st.id !== undefined) parts.push(`Foto <a href="https://picsum.photos/id/${st.id}/info" target="_blank" rel="noopener">#${st.id}</a>${st.author ? ' von ' + esc(st.author) : ''}`);
  if (st.loaded) parts.push('geladen ' + pxTime(st.loaded));
  if (st.next) parts.push(st.next * 1000 <= Date.now() ? 'neues Bild fällig' : 'nächstes ' + pxTime(st.next));
  if (st.error) parts.push('<span class="err">' + esc(st.error) + '</span>');
  else if (!st.online) parts.push('<span class="err">kein WLAN</span>');
  if (st.id === undefined && !st.busy && !st.error) parts.push('<span class="muted">noch kein Bild</span>');
  $('#pxInfo').innerHTML = parts.join(' · ');
  const toIob = !st.sd && S.status?.store?.on;
  $('#pxSave').disabled = st.id === undefined || !(st.sd || toIob);
  $('#pxSave').title = st.sd ? 'speichert auf der SD-Karte' : toIob ? 'speichert in ioBroker' : 'weder SD-Karte noch ioBroker-Adapter ab 0.5.0';
  $('#pxSave').dataset.iob = toIob ? (st.id ?? '') : '';
  const key = st.id === undefined ? null : `${st.id}/${st.loaded}/${S.settings.pxDark}/${S.settings.pxBlur}/${S.settings.pxGray}`;
  if (key && key !== pxShown && !st.busy) {
    try {
      const r = await fetch('/api/picsum/img', { cache: 'no-store' });
      if (r.ok) { S.pxUrl = rgb565ToUrl(await r.arrayBuffer()); pxShown = key; renderDesigner(); }
    } catch (e) {}
  }
  pxTimer = setTimeout(pxPoll, st.busy || !key || key !== pxShown ? 1500 : 15000);
}
let pxSaveT = null;
let pxWait = {};
function pxStore(o, delay = 200) {
  Object.assign(S.settings, o); Object.assign(pxWait, o);
  clearTimeout(pxSaveT);
  pxSaveT = setTimeout(async () => {
    o = pxWait; pxWait = {};
    try { await api('/api/settings', { json: o }); } catch (e) { $('#pxInfo').innerHTML = '<span class="err">nicht gespeichert: ' + esc(e.message) + '</span>'; }
    setTimeout(pxPoll, 600);
  }, delay);
}
$('#pxChange').onchange = e => pxStore({ pxChange: +e.target.value });
$('#pxBlur').onchange = e => pxStore({ pxBlur: +e.target.value });
$('#pxGray').onchange = e => pxStore({ pxGray: e.target.checked });
$('#pxDark').oninput = e => $('#vPxDark').textContent = e.target.value + ' %';
$('#pxDark').onchange = e => pxStore({ pxDark: +e.target.value });
$('#pxNext').onclick = async () => {
  try { await api('/api/picsum', { json: { next: true } }); $('#pxInfo').innerHTML = '<span class="muted">lädt …</span>'; setTimeout(pxPoll, 1500); }
  catch (e) { alert(e.message); }
};
$('#pxSave').onclick = async () => {
  const id = $('#pxSave').dataset.iob;
  if (id) {
    try { const r = await iob('picsave', { id }); $('#pxInfo').innerHTML = '<span class="ok">' + esc(r.msg) + '</span>'; setTimeout(pxPoll, 4000); }
    catch (e) { alert('Speichern fehlgeschlagen: ' + e.message); }
    return;
  }
  try { const r = await api('/api/picsum', { json: { save: true } }); $('#pxInfo').innerHTML = '<span class="ok">gespeichert: ' + esc(r.file) + '</span>'; setTimeout(pxPoll, 4000); }
  catch (e) { alert('Speichern fehlgeschlagen: ' + e.message); }
};

async function loadBg() {
  try { const r = await fetch('/api/bg'); S.bgUrl = r.ok ? rgb565ToUrl(await r.arrayBuffer()) : null; } catch (e) { S.bgUrl = null; }
}
async function loadUserIcons() {
  try {
    const names = await api('/api/icons');
    for (const k of Object.keys(UICONS)) if (!names.includes(k)) delete UICONS[k];
    await Promise.all(names.map(async n => { if (UICONS[n]) return; const r = await fetch('/api/icons/' + n); if (r.ok) UICONS[n] = a8ToUrl(new Uint8Array(await r.arrayBuffer()), 40); }));
  } catch (e) {}
}
function renderUserIcons() {
  const n = Object.keys(UICONS);
  $('#uiconList').innerHTML = n.map(k => `<div title="${k}">${ico('u:' + k)}<b data-del="${k}" title="löschen">×</b></div>`).join('');
  $$('#uiconList [data-del]').forEach(b => b.onclick = async () => {
    if (!confirm('Icon „' + b.dataset.del + '“ löschen? Kacheln, die es verwenden, zeigen dann kein Icon.')) return;
    await api('/api/icons/' + b.dataset.del + '/delete', { method: 'POST' });
    delete UICONS[b.dataset.del]; renderDesigner();
  });
}
$('#bgPick').onclick = () => $('#bgFile').click();
$('#bgFile').onchange = async e => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  try {
    const img = await loadImg(f), c = document.createElement('canvas'); c.width = SCR.W; c.height = SCR.H;
    const x = c.getContext('2d'), s = Math.max(SCR.W / img.width, SCR.H / img.height);
    x.drawImage(img, (SCR.W - img.width * s) / 2, (SCR.H - img.height * s) / 2, img.width * s, img.height * s);
    x.fillStyle = `rgba(0,0,0,${$('#bgDark').value / 100})`; x.fillRect(0, 0, SCR.W, SCR.H);
    const d = x.getImageData(0, 0, SCR.W, SCR.H).data, out = new Uint16Array(SCR.W * SCR.H);
    for (let i = 0; i < out.length; i++) out[i] = ((d[i * 4] >> 3) << 11) | ((d[i * 4 + 1] >> 2) << 5) | (d[i * 4 + 2] >> 3);
    $('#bgBox').textContent = 'lädt hoch …';
    await uploadBlob('/api/bg', new Blob([out.buffer]));
    S.bgUrl = c.toDataURL('image/jpeg', .85);
    theme().bgImage = true;
    renderDesigner();
    if (JSON.stringify(S.layout) !== S.saved) $('#dirty').textContent = 'Bild hochgeladen – Layout noch speichern';
  } catch (x) { alert('Hochladen fehlgeschlagen: ' + x.message); renderDesigner(); }
};
$('#bgDel').onclick = async () => {
  if (!confirm('Hintergrundbild vom Panel löschen?')) return;
  await api('/api/bg/delete', { method: 'POST' }); S.bgUrl = null; delete theme().bgImage; renderDesigner();
};
$('#uiPick').onclick = () => $('#uiFile').click();
$('#uiFile').onchange = async e => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  const def = f.name.replace(/\.[^.]+$/, '').toLowerCase().replace(/[^a-z0-9_-]+/g, '-').slice(0, 24);
  const name = (prompt('Name für das Icon (a–z, 0–9, - und _):', def) || '').trim();
  if (!name) return;
  if (!/^[a-z0-9_-]{1,24}$/i.test(name)) return alert('Name ungültig');
  try {
    const img = await loadImg(f), N = 40, c = document.createElement('canvas'); c.width = c.height = N;
    const x = c.getContext('2d'), s = Math.min(N / img.width, N / img.height) || 1;
    x.drawImage(img, (N - img.width * s) / 2, (N - img.height * s) / 2, img.width * s, img.height * s);
    const d = x.getImageData(0, 0, N, N).data, a8 = new Uint8Array(N * N);
    let transparent = false;
    for (let i = 0; i < N * N; i++) if (d[i * 4 + 3] < 250) { transparent = true; break; }
    // mit Transparenz: Alpha übernehmen; ohne: dunkle Bildteile werden zum Icon
    for (let i = 0; i < N * N; i++) a8[i] = transparent ? d[i * 4 + 3] : 255 - Math.round((d[i * 4] + d[i * 4 + 1] + d[i * 4 + 2]) / 3);
    await uploadBlob('/api/icons/' + name, new Blob([a8]));
    UICONS[name] = a8ToUrl(a8, N);
    renderDesigner();
  } catch (x) { alert('Hochladen fehlgeschlagen: ' + x.message); }
};

// ---- Hintergrundbilder für einzelne Seiten (/bg/<name>.rgb565) ----
async function loadPageBgs() {
  try {
    S.bgs = await api('/api/bgs'); S.bgUrls = S.bgUrls || {};
    await Promise.all(S.bgs.map(async n => { if (S.bgUrls[n]) return; const r = await fetch('/api/bgs/' + n); if (r.ok) S.bgUrls[n] = rgb565ToUrl(await r.arrayBuffer()); }));
  } catch (e) { S.bgs = []; }
}
function renderPageBgs() {
  const l = S.bgs || [];
  $('#pbgList').innerHTML = l.map(n => `<div title="${esc(n)}" style="background-image:url(${S.bgUrls[n] || ''})"><span>${esc(n)}</span><b data-del="${esc(n)}" title="löschen">×</b></div>`).join('') || '<span class="muted small" style="grid-column:1/-1">noch keine</span>';
  $$('#pbgList [data-del]').forEach(b => b.onclick = async () => {
    const n = b.dataset.del;
    if (!confirm('Seitenbild „' + n + '“ löschen?')) return;
    await api('/api/bgs/' + n + '/delete', { method: 'POST' });
    S.layout.pages.forEach(p => { if (p.bg === n) delete p.bg; });
    await loadPageBgs(); renderDesigner();
  });
}
function imgToRgb565(img, dark) {   // Bildschirm ausfüllen, optional abdunkeln
  const c = document.createElement('canvas'); c.width = SCR.W; c.height = SCR.H;
  const x = c.getContext('2d'), s = Math.max(SCR.W / img.width, SCR.H / img.height);
  x.drawImage(img, (SCR.W - img.width * s) / 2, (SCR.H - img.height * s) / 2, img.width * s, img.height * s);
  x.fillStyle = `rgba(0,0,0,${dark})`; x.fillRect(0, 0, SCR.W, SCR.H);
  const d = x.getImageData(0, 0, SCR.W, SCR.H).data, out = new Uint16Array(SCR.W * SCR.H);
  for (let i = 0; i < out.length; i++) out[i] = ((d[i * 4] >> 3) << 11) | ((d[i * 4 + 1] >> 2) << 5) | (d[i * 4 + 2] >> 3);
  return { blob: new Blob([out.buffer]), url: c.toDataURL('image/jpeg', .85) };
}
function askPageBgName(file) {   // Name für ein Seitenbild erfragen, null = abgebrochen oder ungültig
  const def = file.split('/').pop().replace(/\.[^.]+$/, '').toLowerCase().replace(/[^a-z0-9_-]+/g, '-').slice(0, 24);
  const name = (prompt('Name für das Seitenbild (a–z, 0–9, - und _):', def) || '').trim();
  if (!name) return null;
  if (!/^[a-z0-9_-]{1,24}$/i.test(name)) { alert('Name ungültig'); return null; }
  if ((S.bgs || []).length >= 8 && !S.bgs.includes(name)) { alert(`Höchstens 8 Seitenbilder (je ${Math.round(SCR.W * SCR.H * 2 / 1024)} kB im internen Speicher).`); return null; }
  return name;
}
async function pageBgAdded(name) {
  await loadPageBgs();
  if (!isQuick() && curPage() && !curPage().bg) { curPage().bg = name; S.tile = -1; setDirty(); }
  renderDesigner();
}
// ---- Bild aus ioBroker wählen (Bilder der Diashow im Adapter) ----
const IM = { off: 0, n: 24, total: 0, list: [], sel: -1, page: false, run: 0, thumbs: {} };
function imOpen(page) {
  if (!S.status?.store?.on) return alert('Kein ioBroker-Adapter ab 0.5.2 verbunden.');
  Object.assign(IM, { off: 0, sel: -1, page, list: [] });
  $('#imTitle').textContent = page ? 'Seitenbild aus ioBroker' : 'Hintergrundbild aus ioBroker';
  $('#imQ').value = ''; $('#imList').innerHTML = '';
  $('#imPick').classList.remove('hidden'); $('#imQ').focus();
  imLoad();
}
function imClose() { IM.run++; $('#imPick').classList.add('hidden'); }
async function imLoad() {
  const run = ++IM.run;
  IM.sel = -1; $('#imOk').disabled = true; $('#imInfo').textContent = 'lade …';
  try {
    const r = await iob('images', { q: $('#imQ').value.trim(), off: IM.off, n: IM.n }, 20000);
    if (run !== IM.run) return;
    IM.list = r.list; IM.total = r.total;
  } catch (e) {
    if (run !== IM.run) return;
    IM.list = []; IM.total = 0;
    $('#imInfo').innerHTML = `<span class="err">${e.message === 'unbekannte Anfrage' ? 'Der ioBroker-Adapter ist zu alt, nötig ist 0.5.2.' : esc(e.message)}</span>`;
    $('#imList').innerHTML = ''; $('#imPrev').disabled = $('#imNext').disabled = true;
    return;
  }
  $('#imInfo').textContent = IM.total ? `${IM.off + 1}–${IM.off + IM.list.length} von ${IM.total}` : '';
  $('#imPrev').disabled = !IM.off; $('#imNext').disabled = IM.off + IM.list.length >= IM.total;
  $('#imList').innerHTML = IM.list.map((x, i) => `<button type="button" data-i="${i}" title="${esc(x.name)}"><i style="aspect-ratio:${SCR.W}/${SCR.H}"></i><span>${esc(x.name.split('/').pop())}</span></button>`).join('') ||
    `<p class="muted">${$('#imQ').value.trim() ? 'Nichts gefunden.' : 'Noch keine Bilder. In den Einstellungen der Adapter-Instanz unter „Diashow“ hochladen.'}</p>`;
  $$('#imList button').forEach(b => {
    b.onclick = () => { IM.sel = +b.dataset.i; $$('#imList button').forEach(x => x.classList.toggle('sel', x === b)); $('#imOk').disabled = false; };
    b.ondblclick = () => { b.onclick(); imApply(); };
  });
  // Vorschaubilder nacheinander: der Adapter rechnet jedes beim ersten Mal erst um
  const tw = SCR.W === SCR.H ? 128 : 160, th = Math.round(tw * SCR.H / SCR.W);
  for (let i = 0; i < IM.list.length; i++) {
    const k = IM.list[i].key;
    let err = '';
    if (!IM.thumbs[k]) try { IM.thumbs[k] = 'data:image/jpeg;base64,' + (await iob('thumb', { key: k, w: tw, h: th })).img; } catch (e) { err = e.message; }
    if (run !== IM.run) return;
    const el = $(`#imList [data-i="${i}"] i`);
    if (err) { el.classList.add('bad'); el.textContent = err; } else el.style.backgroundImage = `url(${IM.thumbs[k]})`;
  }
}
async function imApply() {
  const x = IM.list[IM.sel]; if (!x || IM.busy) return;
  const page = IM.page ? askPageBgName(x.name) : '';
  if (page === null) return;
  IM.run++; IM.busy = true;
  $('#imOk').disabled = true; $('#imInfo').textContent = 'wird aufs Panel übertragen …';
  try {
    await iob('bgset', { key: x.key, dark: +$('#bgDark').value, page });
    if (page) { delete S.bgUrls[page]; await pageBgAdded(page); }
    else {
      await loadBg();
      theme().bgImage = true; setDirty();
      renderDesigner();
    }
    imClose();
  } catch (e) { $('#imInfo').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; $('#imOk').disabled = false; }
  IM.busy = false;
}
let imT = null;
$('#imQ').oninput = () => { clearTimeout(imT); imT = setTimeout(() => { IM.off = 0; imLoad(); }, 300); };
$('#imPrev').onclick = () => { IM.off = Math.max(0, IM.off - IM.n); imLoad(); };
$('#imNext').onclick = () => { IM.off += IM.n; imLoad(); };
$('#imOk').onclick = imApply;
$('#imClose').onclick = imClose;
$('#imPick').onclick = e => { if (e.target.id === 'imPick') imClose(); };
document.addEventListener('keydown', e => { if (e.key === 'Escape' && !$('#imPick').classList.contains('hidden')) imClose(); });
$('#bgIob').onclick = () => imOpen(false);
$('#pbgIob').onclick = () => imOpen(true);

$('#pbgPick').onclick = () => $('#pbgFile').click();
$('#pbgFile').onchange = async e => {
  const f = e.target.files[0]; e.target.value = ''; if (!f) return;
  const name = askPageBgName(f.name);
  if (!name) return;
  try {
    const r = imgToRgb565(await loadImg(f), $('#bgDark').value / 100);
    await uploadBlob('/api/bgs/' + name, r.blob);
    S.bgUrls[name] = r.url;
    await pageBgAdded(name);
  } catch (x) { alert('Hochladen fehlgeschlagen: ' + x.message); }
};

$('#saveBtn').onclick = async () => {
  $('#saveBtn').disabled = true;
  try {
    const refs = alarmTiles().flatMap(t => t.alarmModes || []).map(m => m.pin);
    if (refs.includes('?')) throw new Error('Bei einer Alarm-Kachel ist „eigene PIN“ gewählt, aber noch keine eingegeben.');
    const pins = Object.fromEntries(Object.entries(S.pins || {}).filter(([id]) => refs.includes(id)));
    if (Object.keys(pins).length) await api('/api/alarm/pins', { json: pins });
    S.saving = true;
    const r = await api('/api/layout', { json: S.layout }).finally(() => { S.saving = false; });
    S.rev = r.rev;
    S.pins = {}; await loadPinIds();
    await loadLayout();
    setTimeout(refreshShot, 800);
  } catch (e) { alert('Speichern fehlgeschlagen: ' + e.message); setDirty(); }
};
$('#discardBtn').onclick = () => {
  S.pins = {}; S.tile = -1;
  if (S.staleLayout) { loadLayout(); return; }   // am Panel geändert: neuen Stand holen
  S.layout = JSON.parse(S.saved); renderDesigner();
};
// Layout wurde am Panel geändert (z. B. ein Zeitplan): ohne eigene Änderungen still neu laden, sonst Bescheid geben
function layoutChangedElsewhere(rev) {
  const dirty = JSON.stringify(S.layout) !== S.saved;
  if (!dirty) { const pg = S.page, tl = S.tile; loadLayout().then(() => { S.page = Math.min(pg, S.layout.pages.length - 1); S.tile = tl; renderDesigner(); }); return; }
  S.staleLayout = true;
  $('#dirty').textContent = 'am Panel geändert – Speichern überschreibt das, Verwerfen lädt den neuen Stand';
  $('#dirty').classList.remove('hidden'); $('#discardBtn').disabled = false;
  S.rev = rev;
}
$('#exportBtn').onclick = () => {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([JSON.stringify(S.layout, null, 1)], { type: 'application/json' }));
  a.download = (S.status?.hostname || 'wandpanel') + '-layout.json'; a.click();
};
$('#importBtn').onclick = () => $('#importFile').click();
$('#importFile').onchange = async e => {
  const f = e.target.files[0]; if (!f) return;
  try { const j = JSON.parse(await f.text()); if (!Array.isArray(j.pages)) throw new Error('pages fehlt'); j.grid = j.grid || { cols: 4, rows: 4 }; S.layout = j; S.page = 0; S.tile = -1; renderDesigner(); }
  catch (x) { alert('Datei ungültig: ' + x.message); }
  e.target.value = '';
};
window.addEventListener('beforeunload', e => { if (S.layout && JSON.stringify(S.layout) !== S.saved) { e.preventDefault(); e.returnValue = ''; } });

let assetsLoaded = false;
async function loadLayout() {
  if (!assetsLoaded) { assetsLoaded = true; await Promise.all([loadBg(), loadUserIcons(), loadPageBgs(), loadBootImg(), loadPinIds()]); }
  const l = await api('/api/layout');
  S.layout = l;
  alarmTiles().forEach(t => { if (t.pinArm) { (t.alarmModes ||= alarmDefault()).forEach(m => { if (m.k !== 'off') m.pin ||= '='; }); } delete t.pinArm; });   // Schalter aus 0.23.0
  theme(); saver();   // leere Bereiche anlegen, bevor verglichen wird
  S.saved = JSON.stringify(S.layout);
  S.staleLayout = false;
  $('#dirty').textContent = 'ungespeicherte Änderungen';
  try { S.rev = (await api('/api/status')).layoutRev; } catch (e) { }
  renderDesigner(); renderValues(); renderPageBtns();
}

// ---------------- Matrix-Regen ----------------
let mxLoaded = false;
const MX_KIND = { wandpanel: 'Wandpanel', statusdisplay: 'Statusdisplay', bedienteil: 'Bedienteil', iobroker: 'ioBroker' };
async function mxPoll(first) {
  if (S.tab !== 'overview' || document.hidden) return;
  let m;
  try { m = await api('/api/matrix'); } catch (e) { $('#mxState').textContent = ''; return; }
  if (first || !mxLoaded) {
    try {
      const s = S.settings || await api('/api/settings');
      const dur = String(s.mxDur ?? 60);
      if (![...$('#mxDur').options].some(o => o.value === dur)) $('#mxDur').add(new Option(dur + ' s', dur));
      $('#mxDur').value = dur; $('#mxColor').value = s.mxColor || '#00ff41';
      $('#mxSpeed').value = s.mxSpeed || 100; $('#mxDensity').value = s.mxDensity || 60; $('#mxText').value = s.mxText || '';
      mxLabels(); mxLoaded = true;
    } catch (e) { }
  }
  const run = m.running ? `läuft${m.saver ? ' als Bildschirmschoner' : ''} · ${esc(m.src || '')}${m.dur ? ` · ${Math.max(0, m.t)} von ${m.dur} s` : ''}${m.fps ? ` · ${String(m.fps).replace('.', ',')} Bilder/s (${String(m.ms).replace('.', ',')} ms je Bild)` : ''}` : 'aus';
  $('#mxState').innerHTML = '· ' + run + (m.udp ? '' : ' · <span class="err">kein Netz</span>') + (m.timeValid ? '' : ' · <span class="err">keine Uhrzeit, nur ungefähr synchron</span>');
  const P = m.peers || [];
  $('#mxPeers tbody').innerHTML = P.length ? P.map(p => `<tr><td><b>${esc(p.src)}</b><br><span class="muted">${esc(MX_KIND[p.kind] || p.kind || '')}${p.ver ? ' ' + esc(p.ver) : ''}</span></td>
    <td>${esc(p.grp === '*' ? 'alle' : p.grp || '')}</td><td class="muted">${esc(p.ip)}<br>vor ${p.age} s</td></tr>`).join('')
    : '<tr><td class="muted">noch keine gemeldet</td></tr>';
}
function mxLabels() {
  $('#vMxSpeed').textContent = $('#mxSpeed').value + ' %';
  $('#vMxDensity').textContent = $('#mxDensity').value + ' %';
}
['#mxSpeed', '#mxDensity'].forEach(id => $(id).oninput = mxLabels);
async function mxCmd(cmd, scope) {
  const o = { cmd, scope };
  if (cmd === 'start') Object.assign(o, { dur: +$('#mxDur').value, spd: +$('#mxSpeed').value, dens: +$('#mxDensity').value, col: $('#mxColor').value, txt: $('#mxText').value, save: true });
  try { await api('/api/matrix', { json: o }); if (S.settings && cmd === 'start') Object.assign(S.settings, { mxDur: o.dur, mxSpeed: o.spd, mxDensity: o.dens, mxColor: o.col, mxText: o.txt }); setTimeout(mxPoll, 700); }
  catch (e) { alert(e.message); }
}
$('#mxStart').onclick = () => mxCmd('start', 'all');
$('#mxLocal').onclick = () => mxCmd('start', 'local');
$('#mxStop').onclick = () => mxCmd('stop', 'all');
setInterval(mxPoll, 3000);

// ---------------- Einstellungen ----------------
const SET_FIELDS = ['pinDots', 'name', 'hostname', 'ssid', 'ntp', 'tz', 'webUser', 'brightness', 'dimBrightness', 'dimAfter', 'offAfter', 'homeAfter', 'rotation', 'decimalComma', 'pclkMHz', 'bounceLines', 'relays', 'relayInvert', 'buzzerPin', 'buzzerPassive', 'clickSound', 'blFreq', 'blMin', 'blMax', 'blFade', 'palmAction', 'palmPage', 'palmActions', 'palmPoints', 'palmSize', 'mxEnabled', 'mxBroadcast', 'mxNet', 'mxGroup', 'mxSize', 'wifiFile'];
async function loadSettings() {
  try {
    const s = S.settings = await api('/api/settings');
    for (const k of SET_FIELDS) { const el = $('#s_' + k); if (!el) continue; if (el.type === 'checkbox') el.checked = !!s[k]; else el.value = s[k] ?? ''; }
    $('#s_hostname').placeholder = s.hostnameDefault;
    $('#s_wifiPass').value = ''; $('#s_webPass').value = ''; $('#s_apiKey').value = '';
    $('#webPassInfo').textContent = s.webPassSet ? 'Ein Passwort ist gesetzt. Leer lassen = unverändert, ein Leerzeichen = Passwort entfernen.' : 'Kein Passwort gesetzt – die Oberfläche ist im Netz frei erreichbar.';
    $('#s_menuPin').value = ''; $('#s_alarmPin').value = '';
    $('#alarmPinInfo').textContent = s.alarmPinSet ? 'Eine Standard-PIN ist gesetzt. Ein Leerzeichen eintragen = PIN entfernen. Vergessene PIN einfach überschreiben.' : 'Keine Standard-PIN. Nur Ziffern, bis 8 Stellen. Eigene PINs je Kachel und Zustand setzt du im Designer.';
    $('#menuPinInfo').textContent = s.menuPinSet ? 'Eine PIN ist gesetzt. Ein Leerzeichen eintragen = PIN entfernen.' : 'Keine PIN – WLAN und Update sind am Panel frei zugänglich. Nur Ziffern, bis 8 Stellen.';
    $('#apiKeyInfo').textContent = s.apiKeySet ? 'Ein Schlüssel ist gesetzt. Ein Leerzeichen eintragen = Schlüssel entfernen.' : 'Kein Schlüssel gesetzt – der Adapter verbindet sich ohne.';
    $('#userBox').classList.toggle('hidden', !s.webPassSet);
    $('#userName').textContent = s.webUser;
    ['brightness', 'dimBrightness', 'blMin', 'blMax'].forEach(k => $('#v_' + k).textContent = $('#s_' + k).value + ' %');
    palmVis();
    uiFill(); bgApply();
  } catch (e) { $('#setMsg').textContent = 'Laden fehlgeschlagen: ' + e.message; }
}
['brightness', 'dimBrightness'].forEach(k => $('#s_' + k).oninput = e => $('#v_' + k).textContent = e.target.value + ' %');
// Beleuchtung abgleichen: Rohwert direkt am Panel zeigen (gedrosselt)
let blT = 0;
function blTest(duty) {
  const now = Date.now(); if (now - blT < 120) return; blT = now;
  api('/api/display', { json: { blTest: +duty, blFreq: +$('#s_blFreq').value } }).catch(() => {});
}
['blMin', 'blMax'].forEach(k => {
  $('#s_' + k).oninput = e => { $('#v_' + k).textContent = e.target.value + ' %'; blTest(e.target.value); };
  $('#s_' + k).onchange = e => { blT = 0; blTest(e.target.value); };   // letzter Wert beim Loslassen
});
$('#s_blFreq').onchange = () => { blT = 0; blTest($('#s_blMin').value); };
function palmVis() {
  const a = $('#s_palmAction').value;
  $('#palmPageBox').classList.toggle('hidden', a !== 'page');
  $('#palmActBox').classList.toggle('hidden', a !== 'actions');
}
$('#s_palmAction').onchange = palmVis;
document.addEventListener('click', e => { const a = e.target.closest('[data-tabgo]'); if (a) { e.preventDefault(); showTab(a.dataset.tabgo); } });

// ---- Touch-Test: GT911 live abfragen ----
let ttTimer = null;
$('#touchTest').ontoggle = () => {
  clearInterval(ttTimer); ttTimer = null;
  if ($('#touchTest').open) ttTimer = setInterval(touchPoll, 200);
};
let ttMax = { n: 0, size: 0, large: false };
async function touchPoll() {
  if (!$('#touchTest').open || document.hidden) return;
  let t;
  try { t = await api('/api/touch'); } catch (e) { $('#ttInfo').textContent = e.message; return; }
  const c = $('#ttCanvas'), x = c.getContext('2d'), k = c.width / SCR.W;
  x.fillStyle = '#16191d'; x.fillRect(0, 0, c.width, c.height);
  x.strokeStyle = '#3a4048'; x.strokeRect(0.5, 0.5, c.width - 1, c.height - 1);
  (t.points || []).forEach((p, i) => {
    x.beginPath(); x.fillStyle = i ? 'rgba(232,234,237,.55)' : 'rgba(122,193,67,.8)';
    x.arc(p.x * k, p.y * k, Math.max(5, Math.min(60, Math.sqrt(p.s || 1) * 2.2)), 0, 7); x.fill();
  });
  if (t.n) { ttMax.n = Math.max(ttMax.n, t.n); ttMax.size = Math.max(ttMax.size, t.maxSize); ttMax.large ||= t.large; }
  const st = S.settings || {}, pts = +$('#s_palmPoints').value || st.palmPoints || 3, sz = +$('#s_palmSize').value || 0;
  const palm = t.n && (t.large || t.n >= pts || (sz && t.maxSize >= sz));
  $('#ttInfo').innerHTML = `<table class="list small"><tr><td>Punkte</td><td><b>${t.n}</b></td><td class="muted">max ${ttMax.n}</td></tr>
    <tr><td>Größte Fläche</td><td><b>${t.maxSize}</b></td><td class="muted">max ${ttMax.size}</td></tr>
    <tr><td>Großfläche (Chip)</td><td><b>${t.large ? 'ja' : 'nein'}</b></td><td class="muted">${ttMax.large ? 'schon gesehen' : ''}</td></tr>
    <tr><td>Flächen je Punkt</td><td colspan="2">${(t.points || []).map(p => p.s).join(', ') || '–'}</td></tr></table>
    <div style="margin-top:6px">${t.n ? (palm ? '<span class="ok">würde als Patschen zählen</span>' : 'kein Patschen') : 'nichts berührt'} · <a id="ttReset">Maxima zurücksetzen</a></div>`;
  $('#ttReset').onclick = () => ttMax = { n: 0, size: 0, large: false };
}

$('#genKey').onclick = () => { const a = new Uint8Array(12); crypto.getRandomValues(a); $('#s_apiKey').value = [...a].map(b => b.toString(16).padStart(2, '0')).join(''); };
$('#scanBtn').onclick = async () => {
  $('#scanBtn').disabled = true; $('#scanRes').textContent = 'suche …';
  try {
    const l = (await api('/api/wifi/scan')).sort((a, b) => b.rssi - a.rssi);
    $('#scanRes').innerHTML = l.map(n => `<a data-s="${esc(n.ssid)}">${esc(n.ssid)} <span class="muted">${n.rssi} dBm${n.open ? ', offen' : ''}</span></a>`).join('') || 'keine Netze gefunden';
    $$('#scanRes a').forEach(a => a.onclick = () => { $('#s_ssid').value = a.dataset.s; $('#s_wifiPass').focus(); });
  } catch (e) { $('#scanRes').textContent = 'Fehler: ' + e.message; }
  $('#scanBtn').disabled = false;
};
$('#setSave').onclick = async () => {
  const o = {};
  for (const k of SET_FIELDS) { const el = $('#s_' + k); if (!el) continue; o[k] = el.type === 'checkbox' ? el.checked : (el.value === 'true' || el.value === 'false') ? el.value === 'true' : (el.type === 'number' || el.type === 'range' || (el.tagName === 'SELECT' && !el.dataset.str)) ? +el.value : el.value; }
  for (const k of ['wifiPass', 'webPass', 'apiKey', 'menuPin', 'alarmPin']) { const v = $('#s_' + k).value; if (v !== '') o[k] = v.trim() === '' ? '' : v; }
  try {
    const r = await api('/api/settings', { json: o });
    $('#setMsg').innerHTML = '<span class="ok">Gespeichert.</span>' + (r.restart ? ' Das Panel startet wegen der Bildausgabe neu …' : r.reconnect ? ' WLAN verbindet neu – die Seite ist evtl. kurz nicht erreichbar.' : '');
    if (r.restart) { setTimeout(() => location.reload(), 8000); return; }
    if (o.webPass !== undefined && o.webPass !== '') setTimeout(() => location.reload(), 600);
    else loadSettings();
  } catch (e) { $('#setMsg').innerHTML = '<span class="err">Fehler: ' + esc(e.message) + '</span>'; }
};
$('#logout').onclick = () => {
  const x = new XMLHttpRequest(); x.open('GET', '/api/status', true, 'abmelden', 'x' + Date.now());
  x.onloadend = () => location.reload(); x.send();
};

// ---------------- Oberfläche: Hintergrundbild von picsum.photos ----------------
// Das Bild lädt der Browser direkt aus dem Internet, das Panel selbst lädt nichts.
const BG = { salt: '', cur: '', url: '' };
function bgTrans(t) {
  t = Math.max(0, Math.min(100, +t || 0)) / 100;   // 0 = Bild kaum zu sehen, 100 = kräftig, Karten durchscheinend
  const r = document.documentElement.style;
  r.setProperty('--bgdim', (.88 - .78 * t).toFixed(3));
  r.setProperty('--cardA', (.96 - .42 * t).toFixed(3));
}
function bgApply(c) {
  c = c || S.settings;
  const b = document.body;
  if (!c || !c.uiBg) { b.classList.remove('hasbg'); BG.url = ''; return; }
  bgTrans(c.uiTrans ?? 30);
  const d = devicePixelRatio || 1, w = Math.min(2560, Math.round(innerWidth * d)), h = Math.min(1600, Math.round(innerHeight * d));
  const local = Date.now() - new Date().getTimezoneOffset() * 60000;   // „täglich“ wechselt um Mitternacht Ortszeit
  const seed = c.uiPin ? c.uiPin : c.uiChange > 0 && !BG.salt ? 'wp' + Math.floor(local / (c.uiChange * 60000)) : 'r' + (BG.salt || Math.random().toString(36).slice(2, 12));
  BG.cur = seed;
  const q = []; if (c.uiGray) q.push('grayscale'); if (c.uiBlur) q.push('blur=' + c.uiBlur);
  const url = `https://picsum.photos/seed/${seed}/${w}/${h}` + (q.length ? '?' + q.join('&') : '');
  if (url === BG.url) { b.classList.add('hasbg'); return; }
  BG.url = url;
  const img = new Image();
  img.onload = () => { if (BG.url !== url) return; document.documentElement.style.setProperty('--bgimg', `url("${url}")`); b.classList.add('hasbg'); };
  img.onerror = () => { if (BG.url === url) b.classList.remove('hasbg'); };   // kein Internet: normaler Hintergrund
  img.src = url;
}
function uiFill() {
  const s = S.settings || {};
  $('#ui_bg').checked = !!s.uiBg; $('#ui_change').value = s.uiChange ?? 60; $('#ui_blur').value = s.uiBlur ?? 0;
  $('#ui_gray').checked = !!s.uiGray; $('#ui_trans').value = s.uiTrans ?? 30; $('#ui_pin').checked = !!s.uiPin;
  if (![...$('#ui_blur').options].some(o => o.value == s.uiBlur)) $('#ui_blur').value = s.uiBlur > 3 ? 6 : s.uiBlur ? 2 : 0;
  $('#ui_transV').textContent = $('#ui_trans').value + ' %';
  uiUpd();
}
function uiUpd() {
  const on = $('#ui_bg').checked;
  ['#ui_blur', '#ui_gray', '#ui_next', '#ui_trans', '#ui_pin'].forEach(k => $(k).disabled = !on);
  $('#ui_change').disabled = !on || $('#ui_pin').checked;
}
let uiT = null, uiSeq = 0;
function uiSave(delay = 300) {
  clearTimeout(uiT);
  $('#uiState').innerHTML = '<span class="muted">· speichert …</span>';
  uiT = setTimeout(async () => {
    const o = { uiBg: $('#ui_bg').checked, uiChange: +$('#ui_change').value, uiBlur: +$('#ui_blur').value, uiGray: $('#ui_gray').checked,
      uiTrans: +$('#ui_trans').value, uiPin: $('#ui_pin').checked ? BG.cur : '' };
    const my = ++uiSeq;
    try {
      await api('/api/settings', { json: o });
      Object.assign(S.settings || (S.settings = {}), o);
      if (my === uiSeq) { $('#uiState').innerHTML = '<span class="ok">· ✓ gespeichert</span>'; setTimeout(() => { if (my === uiSeq) $('#uiState').textContent = ''; }, 2500); }
    } catch (e) { $('#uiState').innerHTML = '<span class="err">· nicht gespeichert: ' + esc(e.message) + '</span>'; }
  }, delay);
}
function uiLocal() {   // sofort im eigenen Browser zeigen, unabhängig vom Speichern
  const c = Object.assign({}, S.settings, { uiBg: $('#ui_bg').checked, uiChange: +$('#ui_change').value, uiBlur: +$('#ui_blur').value,
    uiGray: $('#ui_gray').checked, uiTrans: +$('#ui_trans').value, uiPin: $('#ui_pin').checked ? BG.cur : '' });
  bgApply(c);
}
['#ui_bg', '#ui_change', '#ui_blur', '#ui_gray', '#ui_pin'].forEach(k => $(k).addEventListener('change', () => { uiUpd(); uiLocal(); uiSave(); }));
$('#ui_trans').oninput = e => { $('#ui_transV').textContent = e.target.value + ' %'; bgTrans(e.target.value); };
$('#ui_trans').onchange = () => uiSave(150);
$('#ui_next').onclick = () => {
  BG.salt = Math.random().toString(36).slice(2, 12);
  if ($('#ui_pin').checked) { $('#ui_pin').checked = false; uiUpd(); uiLocal(); uiSave(); }   // festes Bild wieder freigeben
  else uiLocal();
};
let bgRs = 0;
addEventListener('resize', () => { clearTimeout(bgRs); bgRs = setTimeout(() => bgApply(), 800); });
// stündlich/täglich: beim nächsten Wechsel auch in einem offenen Fenster umschalten
setInterval(() => { if (!BG.salt && !document.hidden) bgApply(); }, 60000);

// ---------------- System ----------------
$('#fwBtn').onclick = () => {
  const f = $('#fwFile').files[0]; if (!f) return alert('Bitte zuerst eine .bin-Datei wählen.');
  const fd = new FormData(); fd.append('fw', f, f.name);
  const x = new XMLHttpRequest();
  x.open('POST', '/api/update'); x.setRequestHeader('X-File-Size', f.size);
  $('#fwBar').classList.remove('hidden'); $('#fwBtn').disabled = true; $('#fwMsg').textContent = 'wird hochgeladen …';
  x.upload.onprogress = e => { $('#fwBar i').style.width = (e.loaded / e.total * 100) + '%'; };
  x.onload = () => {
    if (x.status === 200) { $('#fwMsg').innerHTML = '<span class="ok">Update erfolgreich – Panel startet neu …</span>'; setTimeout(() => location.reload(), 9000); }
    else { let m = x.responseText; try { m = JSON.parse(m).error; } catch (e) {} $('#fwMsg').innerHTML = '<span class="err">' + esc(m) + '</span>'; $('#fwBtn').disabled = false; }
  };
  x.onerror = () => { $('#fwMsg').innerHTML = '<span class="err">Verbindung abgebrochen</span>'; $('#fwBtn').disabled = false; };
  x.send(fd);
};
$('#otaCheck').onclick = async () => {
  try { await api('/api/update/github', { json: { action: 'check' } }); $('#otaMsg').textContent = 'prüfe …'; setTimeout(pollStatus, 2500); }
  catch (e) { $('#otaMsg').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; }
};
$('#otaInstall').onclick = async () => {
  if (!confirm('Version ' + S.status.ota.latest + ' installieren? Das Panel startet danach neu.')) return;
  try {
    await api('/api/update/github', { json: { action: 'install' } });
    $('#otaMsg').textContent = 'Download läuft – das Panel zeigt den Fortschritt und startet danach neu …';
    $('#otaInstall').classList.add('hidden');
    $('#otaBar').classList.remove('hidden');
    const t0 = Date.now(), v0 = S.status.version;
    const iv = setInterval(async () => {   // warten bis das Panel mit neuer Version zurück ist
      try { const s = await api('/api/status'); if (s.version !== v0) { clearInterval(iv); location.reload(); } }
      catch (e) { $('#otaMsg').textContent = 'Panel startet neu …'; }
      if (Date.now() - t0 > 180000) { clearInterval(iv); $('#otaMsg').innerHTML = '<span class="err">Keine Rückmeldung – Panel prüfen</span>'; }
    }, 3000);
  } catch (e) { $('#otaMsg').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; }
};
$('#restartBtn').onclick = async () => { if (!confirm('Panel neu starten?')) return; await api('/api/restart', { method: 'POST' }); setTimeout(() => location.reload(), 7000); };
$('#resetLayoutBtn').onclick = async () => { if (!confirm('Alle Seiten durch die Vorgabe ersetzen?')) return; await api('/api/layout/reset', { method: 'POST' }); await loadLayout(); };

// ---------------- Dateien ----------------
const F = { fs: 'sd', path: '/', data: null, busy: false };
const joinPath = (d, n) => (d === '/' ? '' : d) + '/' + n;
const fileUrl = (path, dl) => `/api/files/get?fs=${F.fs}&path=${encodeURIComponent(path)}${dl ? '&dl=1' : ''}`;
const isImg = n => /\.(jpe?g|png)$/i.test(n), isText = n => /\.(txt|log|json|sha256|csv)$/i.test(n);
const inSlides = () => F.fs === 'sd' && F.path.toLowerCase() === '/wandpanel/diashow';
$$('#fsSeg a').forEach(a => a.onclick = () => { F.fs = a.dataset.fs; F.path = '/'; loadFiles(); });
async function loadFiles() {
  $$('#fsSeg a').forEach(a => a.classList.toggle('active', a.dataset.fs === F.fs));
  $('#fMsg').textContent = '';
  try { F.data = await api(`/api/files?fs=${F.fs}&path=${encodeURIComponent(F.path)}`); F.err = null; }
  catch (e) {
    F.data = null; F.err = e.message;
    if (F.path !== '/' && /nicht gefunden/.test(e.message)) { F.path = '/'; return loadFiles(); }
  }
  renderFiles();
}
function renderFiles() {
  const parts = F.path.split('/').filter(Boolean);
  $('#fCrumbs').innerHTML = `<a data-p="/">${F.fs === 'sd' ? 'SD-Karte' : 'Intern'}</a>` + parts.map((p, i) => ` / <a data-p="/${parts.slice(0, i + 1).join('/')}">${esc(p)}</a>`).join('');
  $$('#fCrumbs a').forEach(a => a.onclick = () => { F.path = a.dataset.p; loadFiles(); });
  $('#fMount').classList.toggle('hidden', F.fs !== 'sd');
  const d = F.data, tb = $('#fTbl tbody');
  $('#fFree').textContent = d ? `${gb(d.used)} von ${gb(d.total)} belegt` : '';
  ['#fMkdir', '#fUpBtn'].forEach(id => $(id).disabled = !d);
  // Hinweise je nach Ordner
  let hint = '';
  if (!d) hint = F.fs === 'sd' ? `<b>${esc(F.err || 'keine SD-Karte')}</b> – Karte (FAT32 oder exFAT) einstecken und „Karte einlesen“ drücken.` : esc(F.err || '');
  else if (F.fs === 'int') hint = 'Interner Speicher des Panels: <code>layout.json</code>, Hintergrundbilder und Icons. Änderungen hier wirken sofort auf das Panel – Löschen nur, wenn du weißt, was die Datei tut.';
  else if (inSlides()) hint = `Bilder für die Diashow im Bildschirmschoner (nur JPEG). <label class="chk" style="display:inline-flex;margin:0 0 0 8px"><input type="checkbox" id="fShrink" ${F.shrink !== false ? 'checked' : ''}> beim Hochladen auf 480×480 verkleinern</label> – spart Platz und Zeit, das Panel zeigt ohnehin nur 480×480.`;
  else if (F.path === '/') hint = 'Ordner <code>wandpanel</code>: <code>diashow</code> (Bilder für den Bildschirmschoner), <code>sicherung</code>, <code>verlauf</code> (Diagramme), <code>protokoll</code>. Hauptordner: <code>Wandpanel-x.y.z.bin</code> für Updates, <code>wifi.txt</code> zur WLAN-Einrichtung.' +
    (d.entries.some(e => e.name === 'wandpanel' && e.dir) ? '' : ' <a id="fMkSlides">Ordner für die Diashow anlegen</a>');
  $('#fHint').innerHTML = hint; $('#fHint').classList.toggle('hidden', !hint);
  const sh = $('#fShrink'); if (sh) sh.onchange = e => F.shrink = e.target.checked;
  const mk = $('#fMkSlides'); if (mk) mk.onclick = async () => { await api('/api/files/op', { json: { op: 'mkdir', fs: 'sd', path: '/wandpanel/diashow' } }); F.path = '/wandpanel/diashow'; loadFiles(); };
  if (!d) { tb.innerHTML = ''; return; }
  const list = [...d.entries].sort((a, b) => (b.dir - a.dir) || a.name.localeCompare(b.name, 'de', { numeric: true }));
  let rows = F.path !== '/' ? `<tr class="dir"><td><a data-up="1">${ico('folder')} ..</a></td><td></td><td></td><td></td></tr>` : '';
  rows += list.map((e, i) => {
    const path = joinPath(F.path, e.name), t = e.time ? new Date(e.time * 1000).toLocaleString('de-DE', { dateStyle: 'short', timeStyle: 'short' }) : '';
    const fwBin = F.fs === 'sd' && /wandpanel.*\d+\.\d+\.\d+.*\.bin$/i.test(e.name) && !/factory/i.test(e.name);
    const name = e.dir ? `<a data-open="${i}">${ico('folder')} ${esc(e.name)}</a>` :
      (isImg(e.name) || isText(e.name) || /\.(rgb565|a8)$/.test(e.name)) ? `<a data-view="${i}">${esc(e.name)}</a>` : esc(e.name);
    return `<tr class="${e.dir ? 'dir' : ''}"><td>${name}</td><td>${e.dir ? '' : fsize(e.size)}</td><td class="muted">${t}</td><td class="fact">
      ${fwBin ? `<button class="small" data-inst="${i}">Installieren</button>` : ''}
      ${e.dir ? '' : `<a class="btn small ghost" href="${fileUrl(path, 1)}" download>Laden</a>`}
      <button class="small ghost" data-ren="${i}">Umbenennen</button><button class="small ghost danger" data-del="${i}">Löschen</button></td></tr>`;
  }).join('');
  if (!list.length) rows += '<tr><td colspan="4" class="muted">Ordner ist leer</td></tr>';
  if (d.truncated) rows += '<tr><td colspan="4" class="muted">… nur die ersten 500 Einträge</td></tr>';
  tb.innerHTML = rows;
  const ent = i => list[+i], pth = i => joinPath(F.path, list[+i].name);
  tb.querySelectorAll('[data-up]').forEach(a => a.onclick = () => { F.path = F.path.replace(/\/[^/]+$/, '') || '/'; loadFiles(); });
  tb.querySelectorAll('[data-open]').forEach(a => a.onclick = () => { F.path = pth(a.dataset.open); loadFiles(); });
  tb.querySelectorAll('[data-view]').forEach(a => a.onclick = () => viewFile(pth(a.dataset.view), ent(a.dataset.view)));
  tb.querySelectorAll('[data-del]').forEach(b => b.onclick = async () => {
    const e = ent(b.dataset.del);
    if (!confirm(`${e.dir ? 'Ordner' : 'Datei'} „${e.name}“ ${e.dir ? 'samt Inhalt ' : ''}löschen?`)) return;
    await fileOp({ op: 'delete', path: pth(b.dataset.del) });
  });
  tb.querySelectorAll('[data-ren]').forEach(b => b.onclick = async () => {
    const e = ent(b.dataset.ren), n = (prompt('Neuer Name:', e.name) || '').trim();
    if (!n || n === e.name) return;
    if (/[\/\\]/.test(n)) return alert('Name darf keinen Schrägstrich enthalten');
    await fileOp({ op: 'rename', path: pth(b.dataset.ren), to: joinPath(F.path, n) });
  });
  tb.querySelectorAll('[data-inst]').forEach(b => b.onclick = () => installFromSd(pth(b.dataset.inst)));
}
async function fileOp(o) {
  try { await api('/api/files/op', { json: { fs: F.fs, ...o } }); } catch (e) { alert('Fehler: ' + e.message); }
  loadFiles();
}
$('#fMkdir').onclick = async () => {
  const n = (prompt('Name des neuen Ordners:') || '').trim();
  if (!n) return; if (/[\/\\]/.test(n)) return alert('Name darf keinen Schrägstrich enthalten');
  await fileOp({ op: 'mkdir', path: joinPath(F.path, n) });
};
$('#fMount').onclick = async () => {
  $('#fMsg').textContent = 'lese Karte ein …';
  try { const r = await api('/api/sd/mount', { method: 'POST' }); $('#fMsg').innerHTML = r.ok ? '<span class="ok">Karte eingebunden.</span>' : '<span class="err">Keine Karte erkannt.</span>'; } catch (e) {}
  F.path = '/'; await loadFiles();
};
function viewFile(path, e) {
  const box = document.createElement('div'); box.className = 'modal';
  box.innerHTML = `<div class="mbox fview"><div class="mhead"><b>${esc(e.name)}</b><span class="grow"></span><a class="btn small ghost" href="${fileUrl(path, 1)}" download>Herunterladen</a><button class="ghost" data-x>Schließen</button></div><div class="fprev">lädt …</div></div>`;
  document.body.appendChild(box);
  const close = () => box.remove();
  box.onclick = ev => { if (ev.target === box || ev.target.dataset.x !== undefined) close(); };
  const body = box.querySelector('.fprev');
  if (isImg(e.name)) body.innerHTML = `<img src="${fileUrl(path)}" alt="">`;
  else if (isText(e.name)) fetch(fileUrl(path)).then(r => r.text()).then(t => { body.innerHTML = `<pre>${esc(t.length > 200000 ? t.slice(-200000) : t)}</pre>`; const pre = body.querySelector('pre'); pre.scrollTop = pre.scrollHeight; });
  else fetch(fileUrl(path)).then(r => r.arrayBuffer()).then(b => {
    const url = e.name.endsWith('.a8') ? a8ToUrl(new Uint8Array(b), 40) : b.byteLength === SCR.W * SCR.H * 2 ? rgb565ToUrl(b) : null;
    body.innerHTML = url ? `<img src="${url}" alt="" style="${e.name.endsWith('.a8') ? 'width:120px;background:#555;image-rendering:pixelated' : ''}">` : 'keine Vorschau';
  });
}
// Bild für die Diashow auf Bildschirmgröße (ausgefüllt) als JPEG umrechnen
async function shrinkJpeg(file) {
  const img = await loadImg(file), c = document.createElement('canvas'); c.width = SCR.W; c.height = SCR.H;
  const x = c.getContext('2d'), s = Math.max(SCR.W / img.width, SCR.H / img.height);
  x.imageSmoothingQuality = 'high';
  x.drawImage(img, (SCR.W - img.width * s) / 2, (SCR.H - img.height * s) / 2, img.width * s, img.height * s);
  const blob = await new Promise(r => c.toBlob(r, 'image/jpeg', 0.88));
  return new File([blob], file.name.replace(/\.[^.]+$/, '') + '.jpg', { type: 'image/jpeg' });
}
function xhrUpload(url, file, onp) {
  return new Promise((res, rej) => {
    const fd = new FormData(); fd.append('file', file, file.name);
    const x = new XMLHttpRequest(); x.open('POST', url);
    x.upload.onprogress = e => onp && onp(e.loaded / e.total);
    x.onload = () => { let j = {}; try { j = JSON.parse(x.responseText); } catch (e) {} x.status === 200 && j.ok !== false ? res() : rej(new Error(j.error || 'HTTP ' + x.status)); };
    x.onerror = () => rej(new Error('Verbindung abgebrochen'));
    x.send(fd);
  });
}
async function uploadFiles(files) {
  if (!F.data || F.busy || !files.length) return;
  F.busy = true; $('#fBar').classList.remove('hidden');
  const dir = F.path, fsn = F.fs; let ok = 0;
  for (let i = 0; i < files.length; i++) {
    let f = files[i];
    try {
      if (inSlides()) {
        if (!/^image\//.test(f.type)) throw new Error('kein Bild');
        if (F.shrink !== false || !/jpe?g$/i.test(f.name)) { $('#fMsg').textContent = `${f.name}: wird verkleinert …`; f = await shrinkJpeg(f); }
      }
      $('#fMsg').textContent = `${i + 1}/${files.length}: ${f.name}`;
      await xhrUpload(`/api/files/upload?fs=${fsn}&path=${encodeURIComponent(dir)}`, f, p => $('#fBar i').style.width = ((i + p) / files.length * 100) + '%');
      ok++;
    } catch (e) { alert(`${f.name}: ${e.message}`); }
  }
  F.busy = false; $('#fBar').classList.add('hidden'); $('#fBar i').style.width = '0';
  await loadFiles();
  $('#fMsg').innerHTML = `<span class="ok">${ok} von ${files.length} Datei(en) hochgeladen.</span>`;
}
$('#fUpBtn').onclick = () => $('#fUpFile').click();
$('#fUpFile').onchange = e => { const l = [...e.target.files]; e.target.value = ''; uploadFiles(l); };
const drop = $('#fDrop');
['dragenter', 'dragover'].forEach(ev => drop.addEventListener(ev, e => { if (!F.data) return; e.preventDefault(); drop.classList.add('over'); }));
['dragleave', 'drop'].forEach(ev => drop.addEventListener(ev, e => { e.preventDefault(); drop.classList.remove('over'); }));
drop.addEventListener('drop', e => uploadFiles([...e.dataTransfer.files]));

// ---------------- System: SD-Karte, Sicherung, Update von SD, Ereignisse ----------------
async function loadSystemExtras() {
  loadIob(); loadBackups(); loadSdUpdates(); loadEvents();
}
async function loadIob() {
  const on = S.status?.store?.on, info = $('#iobInfo'), tbl = $('#iobTbl');
  $('#iobNow').disabled = !on;
  if (!on) { info.innerHTML = '<span class="err">Kein ioBroker-Adapter ab 0.5.0 verbunden.</span>'; tbl.innerHTML = ''; return; }
  try {
    const r = await iob('backups', {}, 10000);
    if (!r.ok) { info.innerHTML = '<span class="err">Die Datenbank des Adapters ist nicht verfügbar – siehe ioBroker-Log.</span>'; tbl.innerHTML = ''; $('#iobNow').disabled = true; return; }
    info.innerHTML = `<span class="ok">Verbunden mit ${esc(r.instance)}</span> – ${r.auto ? 'automatische Sicherung an' : 'automatische Sicherung ist im Adapter aus'}, ${r.slides} ${r.slides === 1 ? 'Bild' : 'Bilder'} für die Diashow`;
    const fmtT = t => new Date(t).toLocaleString('de-DE', { dateStyle: 'short', timeStyle: 'short' });
    tbl.innerHTML = r.list.map((x, i) => `<tr><td><b>${fmtT(x.ts)}</b>${x.kind === 'manual' ? ' <span class="muted">von Hand</span>' : ''}<div class="muted" style="word-break:normal;overflow-wrap:break-word">${[x.same ? '' : `anderes Panel: ${esc(x.name || x.serial)}`, 'Firmware ' + esc(x.version), x.files + ' Dateien', fsize(x.size), x.secrets ? 'mit Passwörtern' : 'ohne Passwörter'].filter(Boolean).join(' · ')}</div></td>
      <td class="fact"><button class="small ghost" data-iob="${i}">Zurückspielen</button></td></tr>`).join('') || '<tr><td class="muted">Noch keine Sicherung.</td></tr>';
    $$('#iobTbl [data-iob]').forEach(b => b.onclick = async () => {
      const x = r.list[+b.dataset.iob];
      if (!confirm(`Sicherung ${x.same ? '' : `von „${x.name}“ `}vom ${fmtT(x.ts)} zurückspielen? Seiten, Bilder und Einstellungen werden ersetzt, WLAN${x.same ? '' : ', Name und Hostname'} bleiben. Das Panel startet danach neu.`)) return;
      try {
        await iob('restore', { id: x.id });
        $('#iobMsg').textContent = 'Wird zurückgespielt – das Panel zeigt den Fortschritt und startet danach neu …';
        const up = S.status.uptime, t0 = Date.now();
        const iv = setInterval(() => { if (S.status.uptime < up) { clearInterval(iv); location.reload(); } else if (Date.now() - t0 > 120000) { clearInterval(iv); $('#iobMsg').innerHTML = '<span class="err">Keine Rückmeldung – siehe Anzeige am Panel und ioBroker-Log</span>'; } }, 1000);
      } catch (e) { $('#iobMsg').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; }
    });
  } catch (e) { info.innerHTML = '<span class="err">' + esc(e.message) + '</span>'; }
}
$('#iobNow').onclick = async () => {
  $('#iobNow').disabled = true; $('#iobMsg').textContent = 'sichere …';
  try { const r = await iob('backup'); $('#iobMsg').innerHTML = '<span class="ok">' + esc(r.msg) + '</span>'; }
  catch (e) { $('#iobMsg').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; }
  loadIob();
};
async function loadBackups() {
  try {
    const b = await api('/api/backup'), sd = S.status?.sd;
    $('#sdInfo').innerHTML = b.sd ? `<span class="ok">SD-Karte eingebunden</span>${sd && sd.total ? ` – ${gb(sd.used)} von ${gb(sd.total)} belegt` : ''}` : '<span class="err">Keine SD-Karte erkannt.</span> <a id="sdMount2">Karte einlesen</a>';
    const m2 = $('#sdMount2'); if (m2) m2.onclick = async () => { await api('/api/sd/mount', { method: 'POST' }); await pollStatus(); loadSystemExtras(); };
    $('#autoBak').checked = !!b.auto;
    $('#bakNow').disabled = !b.sd;
    const fmtT = t => t ? new Date(t * 1000).toLocaleString('de-DE', { dateStyle: 'short', timeStyle: 'short' }) : '';
    $('#bakTbl').innerHTML = b.list.length ? b.list.map((x, i) =>
      `<tr><td><b>${x.auto ? 'automatisch' : esc(x.name)}</b><div class="muted">${[esc(x.device || ''), x.sameDevice ? '' : 'anderes Panel', esc(x.firmware || ''), fmtT(x.time)].filter(Boolean).join(' · ')}</div></td>
      <td class="fact"><button class="small ghost" data-res="${i}">Zurückspielen</button><button class="small ghost danger" data-bdel="${i}">Löschen</button></td></tr>`).join('') :
      (b.sd ? '<tr><td class="muted">Noch keine Sicherung auf der Karte.</td></tr>' : '');
    $$('#bakTbl [data-bdel]').forEach(btn => btn.onclick = async () => {
      const x = b.list[+btn.dataset.bdel]; if (!confirm('Sicherung „' + x.name + '“ löschen?')) return;
      await api('/api/backup', { json: { action: 'delete', name: x.name } }); loadBackups();
    });
    $$('#bakTbl [data-res]').forEach(btn => btn.onclick = () => showRestore(b.list[+btn.dataset.res]));
  } catch (e) { $('#sdInfo').textContent = 'Fehler: ' + e.message; }
}
function showRestore(x) {
  const box = $('#bakRestore');
  box.innerHTML = `<b>„${esc(x.auto ? 'automatisch' : x.name)}“ zurückspielen</b>${x.sameDevice ? '' : `<div class="small">Die Sicherung stammt von einem anderen Panel (${esc(x.device || x.serial || '')}).</div>`}
    <label class="chk"><input type="checkbox" id="rFiles" checked> Seiten, Bilder und Icons</label>
    <label class="chk"><input type="checkbox" id="rSet" checked> Einstellungen (Anzeige, Zugang, Hardware)</label>
    <label class="chk"><input type="checkbox" id="rWifi" checked> WLAN-Zugang</label>
    <label class="chk"><input type="checkbox" id="rId" ${x.sameDevice ? 'checked' : ''}> Name und Hostname${x.sameDevice ? '' : ' (beim Klonen meist aus, sonst gibt es den Namen doppelt)'}</label>
    <div class="btnrow"><button class="ghost" id="rCancel">Abbrechen</button><button id="rGo">Zurückspielen und neu starten</button></div>`;
  box.classList.remove('hidden');
  $('#rCancel').onclick = () => box.classList.add('hidden');
  $('#rGo').onclick = async () => {
    const o = { action: 'restore', name: x.name, files: $('#rFiles').checked, settings: $('#rSet').checked, wifi: $('#rWifi').checked, identity: $('#rId').checked };
    $('#rGo').disabled = true; $('#bakMsg').textContent = 'wird zurückgespielt …';
    try { await api('/api/backup', { json: o }); $('#bakMsg').innerHTML = '<span class="ok">Fertig – das Panel startet neu …</span>'; setTimeout(() => location.reload(), 12000); }
    catch (e) { $('#bakMsg').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; $('#rGo').disabled = false; }
  };
}
$('#bakNow').onclick = async () => {
  $('#bakNow').disabled = true; $('#bakMsg').textContent = 'sichere …';
  try { await api('/api/backup', { json: { action: 'create' } }); $('#bakMsg').innerHTML = '<span class="ok">Sicherung angelegt.</span>'; }
  catch (e) { $('#bakMsg').innerHTML = '<span class="err">' + esc(e.message) + '</span>'; }
  $('#bakNow').disabled = false; loadBackups();
};
$('#autoBak').onchange = async e => { try { await api('/api/settings', { json: { autoBackup: e.target.checked } }); } catch (x) { alert(x.message); } };
async function loadSdUpdates() {
  try {
    const u = await api('/api/update/sd');
    $('#sdUpdTbl').innerHTML = !u.sd ? '<tr><td class="muted">Keine SD-Karte.</td></tr>' : !u.files.length ? '<tr><td class="muted">Keine Firmware-Datei auf der Karte.</td></tr>' :
      u.files.map((f, i) => `<tr><td>${esc(f.path)}<div class="muted">${fsize(f.size)}${f.verified ? ' · mit Prüfsumme' : ''}</div></td><td>${esc(f.version)} ${f.newer ? '<span class="ok">neuer</span>' : f.version === u.current ? '<span class="muted">installiert</span>' : '<span class="muted">älter</span>'}</td>
      <td class="fact"><button class="small ${f.newer ? '' : 'ghost'}" data-sdi="${i}">Installieren</button></td></tr>`).join('');
    $$('#sdUpdTbl [data-sdi]').forEach(b => b.onclick = () => installFromSd(u.files[+b.dataset.sdi].path));
  } catch (e) { $('#sdUpdTbl').innerHTML = `<tr><td class="err">${esc(e.message)}</td></tr>`; }
}
async function installFromSd(path) {
  if (!confirm(`Firmware „${path.split('/').pop()}“ von der SD-Karte installieren? Das Panel startet danach neu.`)) return;
  const msg = $('#sdUpdMsg'), fm = $('#fMsg');
  try {
    await api('/api/update/sd', { json: { path } });
    [msg, fm].forEach(m => m.textContent = 'wird installiert – das Panel zeigt den Fortschritt und startet danach neu …');
    const t0 = Date.now(), v0 = S.status.version;
    const iv = setInterval(async () => {
      try { const s = await api('/api/status'); if (s.version !== v0) { clearInterval(iv); location.reload(); } else if (s.ota && s.ota.state === 'failed') { clearInterval(iv); [msg, fm].forEach(m => m.innerHTML = '<span class="err">' + esc(s.ota.error || 'fehlgeschlagen') + '</span>'); } }
      catch (e) { [msg, fm].forEach(m => m.textContent = 'Panel startet neu …'); }
      if (Date.now() - t0 > 180000) clearInterval(iv);
    }, 2500);
  } catch (e) { alert(e.message); }
}
async function loadEvents() {
  try {
    const l = await api('/api/events');
    $('#evList').innerHTML = l.length ? l.slice().reverse().map(x => { const k = x.indexOf('  '); return `<div><span class="muted">${esc(x.slice(0, k))}</span> ${esc(x.slice(k + 2))}</div>`; }).join('') : '<span class="muted">keine</span>';
  } catch (e) { $('#evList').textContent = e.message; }
}
$('#evRefresh').onclick = loadEvents;

// ---------------- Start ----------------
(async function init() {
  showTab(location.hash.slice(1) || 'overview');
  try { S.settings = await api('/api/settings'); $('#userBox').classList.toggle('hidden', !S.settings.webPassSet); $('#userName').textContent = S.settings.webUser; uiFill(); bgApply(); pxPoll(); } catch (e) {}
  await pollStatus();
  try { await loadLayout(); } catch (e) {}
  wsConnect();
  setInterval(pollStatus, 3000);
  setInterval(() => { if (S.tab === 'designer' && !$('#props').contains(document.activeElement)) renderPreview(); }, 30000);
  refreshShot();
})();
