/* Simulazione della centralina per l'anteprima. NON va nel firmware.
   Imita il comportamento previsto del firmware: programma, temporanea di 1 ora, vacanza,
   differenziale, sicurezze. La casa si scalda e si raffredda in modo accelerato. */
(function () {
'use strict';
var MIN = 60000;
var s = {
  connected: true, now: Date.now(), timeOk: true,
  temp: 20.1, hum: 54, batt: 86, lastSeen: Date.now() - 6000, bleRssi: -74,
  heating: false, mode: 'auto', manualSet: 20, override: null,
  levels: { G: 20.5, R: 18, N: 17 },
  program: '0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2330N|0000N0800G2330N|0000N0800G2230N',
  vacanza: { until: 0, temp: 12 },
  settings: { ist: 0.3, maxOn: 4, timeout: 5, riserva: 17 },
  fault: null,
  tgOn: true, tgCmd: true, tg: { a: 1, k: 1, q: 0, n: 14, e: 0, r: 0, c: '18:12 · accendi 21', z: 0, u: '21:00 · 📊 Oggi: caldaia accesa 3 h 05 min · minima 17,2 °C · massima 20,8 °C · media 19,6 °C · pila 86 %.' },
  diag: { net: 'casa', wifi: -63, ip: '192.168.1.57', heap: 186000, block: 94000, uptime: 2 * 86400 + 5 * 3600, onToday: 2 * 3600 + 25 * 60, version: 'prototipo 0.1 (dati simulati)' }
};
var flags = { muto: false, noTime: false, maxOn: false, off: false };
var T = window.Termostato, STEP = 300;

/* 24 ore di storico finto: segue il programma, la casa scalda ~1,3°/h e perde ~0,5°/h */
(function buildHistory() {
  var n = 288, end = Math.floor(Date.now() / (STEP * 1000)) * STEP * 1000;
  var prog = T.parseProgram(s.program), temp = 17.4, heat = false, t = [], sv = [], h = [];
  for (var i = 0; i < n; i++) {
    var d = new Date(end - (n - 1 - i) * STEP * 1000);
    var set = s.levels[T.levelAt(prog[(d.getDay() + 6) % 7], d.getHours() * 60 + d.getMinutes())];
    if (temp < set - s.settings.ist) heat = true; else if (temp >= set) heat = false;
    temp += (heat ? 0.11 : -0.042) + (Math.random() - 0.5) * 0.03;
    t.push(+temp.toFixed(1)); sv.push(set); h.push(heat ? 1 : 0);
  }
  s.temp = t[n - 1]; s.heating = heat;
  s.history = { step: STEP, end: end, t: t, s: sv, h: h };
})();
function addSample(now) {
  var H = s.history;
  if (now - H.end < STEP * 1000) return;
  H.end += STEP * 1000;
  H.t.push(flags.muto ? null : +s.temp.toFixed(1)); H.s.push(T.target(s).t); H.h.push(s.heating && !s.fault ? 1 : 0);
  H.t.shift(); H.s.shift(); H.h.shift();
}
var cb = null;

function emit() { s.now = Date.now(); if (cb) cb(JSON.parse(JSON.stringify(s))); }

function evaluate() {
  var now = s.now = Date.now();
  if (s.override && s.override.until <= now) s.override = null;
  if (s.mode === 'vacanza' && s.vacanza.until <= now) s.mode = 'auto';
  s.timeOk = !flags.noTime;
  s.connected = !flags.off;
  var muto = now - s.lastSeen > s.settings.timeout * MIN;
  if (muto) s.fault = { code: 'muto' };
  else if (s.temp < 0 || s.temp > 45) s.fault = { code: 'scala' };
  else if (flags.maxOn) s.fault = { code: 'maxon' };
  else s.fault = null;
  var t = window.Termostato.target(s).t;
  if (s.fault || t == null) s.heating = false;
  else if (s.temp < t - s.settings.ist) s.heating = true;
  else if (s.temp >= t) s.heating = false;
}

function tick() {
  var now = Date.now();
  if (!flags.muto && now - s.lastSeen > 10000) {
    s.lastSeen = now;
    s.temp = +(s.temp + (s.heating ? 0.06 : -0.025)).toFixed(2);
    s.hum = Math.min(70, Math.max(35, s.hum + (Math.random() - 0.5)));
    s.bleRssi = -74 + Math.round((Math.random() - 0.5) * 6);
  }
  if (s.heating) s.diag.onToday += 2;
  s.diag.uptime += 2;
  s.diag.heap = 186000 + Math.round((Math.random() - 0.5) * 4000);
  s.diag.wifi = -63 + Math.round((Math.random() - 0.5) * 4);
  evaluate(); addSample(now); emit();
}

function cmd(c, a) {
  if (flags.off) return;
  var now = Date.now();
  if (c === 'mode') { s.mode = a; s.override = null; flags.maxOn = false; }
  else if (c === 'manual') s.manualSet = a;
  else if (c === 'override') s.override = { temp: a, until: now + 60 * MIN };
  else if (c === 'cancelOverride') s.override = null;
  else if (c === 'set') { var k = a.key.split('.'); (k[0] === 'lv' ? s.levels : s.settings)[k[1]] = a.value; }
  else if (c === 'program') s.program = a;
  else if (c === 'vacation') { s.mode = 'vacanza'; s.vacanza = { until: a.until, temp: a.temp }; s.override = null; }
  else if (c === 'endVacation') s.mode = 'auto';
  else if (c === 'tgCmd') s.tgCmd = a;
  else if (c === 'tg') { s.tgOn = a; s.tg.a = a ? 1 : 0; }
  else if (c === 'tgTest') { var d = new Date(now); s.tg.n++; s.tg.u = ('0' + d.getHours()).slice(-2) + ':' + ('0' + d.getMinutes()).slice(-2) + ' · 👋 Messaggio di prova dal termostato: le notifiche funzionano.'; }
  evaluate(); emit();
}

function simCard() {
  function b(k, label) { return '<button type="button" data-act="sim" data-v="' + k + '" aria-pressed="' + !!flags[k] + '">' + label + '</button>'; }
  return '<div class="t-card t-sim"><h2>Simulazione</h2><p class="t-note" style="margin:0 0 10px">Solo in anteprima: prova le sicurezze come se succedessero davvero.</p>' +
    '<div class="t-chips">' + b('muto', 'Termometro muto') + b('noTime', 'Senza ora') + b('maxOn', 'Tempo massimo') + b('off', 'Centralina scollegata') + '</div></div>';
}
function onAction(act, v) {
  if (act !== 'sim') return;
  flags[v] = !flags[v];
  if (v === 'muto') s.lastSeen = flags.muto ? Date.now() - (s.settings.timeout + 1) * MIN : Date.now();
  evaluate(); emit();
}

window.TermostatoBackend = {
  connect: function (f) { cb = f; evaluate(); emit(); setInterval(tick, 2000); },
  send: cmd,
  extraCard: simCard,
  onAction: onAction
};
})();
