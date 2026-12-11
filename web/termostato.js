/* Cronotermostato: interfaccia web.
   Nel firmware: servito da web_server (css_include / js_include), sostituisce la pagina standard.
   Nell'anteprima: simulazione.js fornisce window.TermostatoBackend con dati finti;
   altrimenti si collega a ESPHome (funzione esphome() in fondo; provala con .\strumenti.ps1 finta).

   Contratto con il backend:
     backend.connect(cb)   cb(stato) a ogni aggiornamento
     backend.send(cmd, a)  comandi: mode · manual · override · cancelOverride · set · program
                           · vacation · endVacation · schedule {at, temp} · cancelSchedule
     backend.days(k)       Promise con i 32 giorni del blocco k (null = non arrivato), vedi «Analisi»
   Stato (decisioni in CLAUDE.md): (temp, hum, batt, lastSeen, bleRssi, heating, mode, manualSet, override,
          levels{G,R,N}, program, vacanza{until,temp}, sched{at,temp} (accensione programmata, at 0 = nessuna),
          settings{ist,maxOn,timeout,riserva},
          timeOk, now, fault, diag, connected, history, today) */
(function () {
'use strict';

/* La pagina di web_server v3 non ha il tag viewport: senza, il telefono la impagina larga 980 px e la
   rimpicciolisce. Lo mettiamo subito, prima di disegnare (l'anteprima lo ha già nel suo HTML). */
if (!document.querySelector('meta[name="viewport"]')) {
  var vp = document.createElement('meta');
  vp.name = 'viewport';
  vp.content = 'width=device-width, initial-scale=1, viewport-fit=cover';
  (document.head || document.documentElement).appendChild(vp);
}

/* Icone: nella scheda del browser (SVG) e per la scorciatoia sulla schermata Home (PNG 192 px: iPhone e
   Android non usano l'SVG). Dentro la pagina perché web_server non serve file nostri. PNG = web/icona.py. */
(function () {
  var h = document.head || document.documentElement;
  var png = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAMAAAADACAMAAABlApw1AAAASFBMVEX///////7//v7//fz//Pv//Pr+8ez5u572j2DzZybyXRfyWhTyWhPyWhLyWRLyWBHyWBDyVxDyVw/yVw7yVQzyUQfxTAHxSgDtOzn8AAAGj0lEQVR42u2dUZujKgyGI6hodZGq4P//pxvajgW3rXYmHfGc5Gb3mXqRV0BICB/QH9yAARiAARiAARiAARiAARiAARiAARiAARiAARiAAf57AAbtfFSATrfdiDa0Wh8QQGvrJntC05NzfWuOBaCNc3WlVOlNVXU/jfpIANqOlSrgbmVVO2OOAmC0q0v0WuZSeMN/PIL9SCN8AEAPUyVByixoAZEDqJNtjwCgbatASFgY/qWspjZ9ANNrBdHb/zIJRUXfBuQAelJQwENDgtrqxAG0q5757wnKbjRJA2hbgxDPACAH5dqkAYwtMwnPTQJ1JwLyDvTKf/xRuZQBWqf8F/+5ZaKsg1Fw1u3duv0BOlsXInsF4EfBfTLQg5vu9r2+Bb/agxAgU7Oj2p5xvTcbrpb2BmgnleWvAQSUp1sf0rYqw59KZc3uXUittYAQX5OZ72+QBwZh79oFwIynAgSs9CG4rYi0W0zZUkYDfB+AcjOAf3gx5c1sBwGol82VZ0cC6PuhXCy6c1m9/yndD6D1y75ryHa14luz9I4t4L9ZkX1nDO8JcO5tdU1bXK1qvjMX7wiAKyFnh3G42ei+FfTvCYBzQRflkvrDASS2nGYABvh1gMQisrcBUovI3gVILiJ7EyC9iOwBQCaWaa4ZIM2ILAa4plhyedSIzP+3LAuIoA4UkWEqV9WnU409PfD0OBEZZhFPk8Vt1slWcE93HSYiQ//t2Gjc6G41bjlJcbCIDPuPHb7caaZ7xu4oEZnMq2AnwAzzDweJyDCDGL5NzDlCfqiIbLEVg5PWwSKyPJ5VnwGku5xmAAb4HYB0I7JtAAlHZJsAUo7ItgAkHZFtAEg7ItsAkHZEtg6QeES2BSDpiGzLIE46ItsAkHZEtqUFko7ItgAkHZFtmokTj8gmjsgYgAEYgAEYgAEYgAEYgAEYgAEYgAEY4NcA6k0ALlUAPfbbWuCUJkA32KoQsAIghaptOyQIgP4rELAG4MsoatekB6C9/wWsA+BvlARUACby/yWAryWqyQYyGYCdC2pWAS4EVKdyiQB8TVYBrwBEvBtW2u6cEADutuRF6GLxbwvI5aHWJh2A82jiild0tnJ/IoAyPqouBdF8BjTHcKNDoF5CYrFbhKsMBdEz2XyqdX8AfL8yz8KCXWWXVQNmdFhYIJ+Okl0BgpK+i/+ofzHof9WGbB099q19+Y8AoGfFXNeKBd8FLjcfedbaLuxpRE0ANCMgD8Zv9ez7ov1Yl8EooGgCoBgBeay78PS9trjau7cVzcIaKOaA+2u9VBybF/Nd0FhS4GyWAIAOD9LL/PUaQdt7gUTmj9d3+wNEJetChfPXinADDpefy3wAgZaE2O7SOcRFjYmfryeAQI1k7tYYq5j+vHnOwAGjB7M7QOTRqvrOH1fJO2/x8+UEaQtsSJmEhVoCCGYCID12kq+Oysvz82kOgiUpJUCgm7Kty1EkuRjgfwfQJAcQfFXEBh05M6oHR7J2/Iy+6VAo4bMJ+OMAzXsTmY9+xDtd7jcmsixYG6zNAz6BlENKANH6cn2BfB7LMAP884jm52MAUz7zWdXVfJXPcNGGZEChTjj7JMRKp8ARc5cylKJOIB6I1f1wGE/6ZX8rZi1SHALNkEZQHx3jfiGKimKqQVqCRvoSKDKjYbLk1be9WWTAKHLs0NOmJdAt1Y0PX6xpp/BBIuFLINleLWPHOvvgU/Sn9/5nwZkfkk0OoNkdgCi3hfLGelGLrhuHYshSROKvOpX0etwEV3ljN7b6pvVtdNvbKU5OZ5JIQBiIdEYj+Q7phb5PkxtHf8jTjHYaaiXDViLLrlNtMS22yHymyGvGN/6Q53jRxoDFFk5JJH9MA2DOY7RJCdf9JBS+91ZeukykZC7JtimBTK65XEiNiqBXxfowkBXPc/B77RM/IPDN4A95yqUMbyYJK1aATvAYCVb0amfRHsKSIbpij2Yjgd+CJSx5ogMYkEC90i3/2gIvK0rtbMqCp9b6w4X5KwTp86HJlpzhUTY/3z5H8J9SNdqmT1c8vnEn/9nPH9ygIDyXqqdeJ33/QDtOtbreIDILnGW3e0TQfUd+BQT9FRYe4esOF3k77X8VLaicpb8T6AO3oHgEW19O2t66/uUunXayn7jS6CMX6Zi2w3uMNC7iLoZSZ845vJKpP9BdTHiT1DCOV+URlDrTWp8PdxvWGQXOrqovxvR8oRoDMAADMAADMAADMAADMAADMAADMAADxPYXpQz3sQ/JKE4AAAAASUVORK5CYII=';
  var add = function (tag, at) {
    var e = document.createElement(tag);
    for (var k in at) e.setAttribute(k, at[k]);
    h.appendChild(e);
  };
  /* ESPHome mette <link rel=icon href=data:> (icona vuota): si toglie, altrimenti vince quella */
  Array.prototype.forEach.call(document.querySelectorAll('link[rel~="icon"]'), function (l) { l.remove(); });
  {
    add('link', { rel: 'icon', type: 'image/svg+xml', href: "data:image/svg+xml,<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'><rect width='64' height='64' rx='14' fill='%23f2570f'/><rect x='26' y='10' width='12' height='34' rx='6' fill='%23fff'/><circle cx='32' cy='46' r='10' fill='%23fff'/><rect x='29.5' y='22' width='5' height='24' rx='2.5' fill='%23f2570f'/><circle cx='32' cy='46' r='6' fill='%23f2570f'/><path d='M42 16h4M42 22h4M42 28h4' stroke='%23fff' stroke-width='3' stroke-linecap='round'/></svg>" });
    add('link', { rel: 'icon', type: 'image/png', sizes: '192x192', href: png });
  }
  add('link', { rel: 'apple-touch-icon', href: png });
  add('meta', { name: 'apple-mobile-web-app-title', content: 'Termostato' });
  add('meta', { name: 'application-name', content: 'Termostato' });
  add('meta', { name: 'theme-color', content: '#f2570f' });
})();

/* ---------- programma: testo <-> fasce ---------- */
var LV = { G: 'Giorno', R: 'Ridotta', N: 'Notte' };
var DAYS = ['Lun', 'Mar', 'Mer', 'Gio', 'Ven', 'Sab', 'Dom'];
var DAYS_L = ['Lunedì', 'Martedì', 'Mercoledì', 'Giovedì', 'Venerdì', 'Sabato', 'Domenica'];
var MAX_SLOTS = 8;

/* Fascia = orario + livello: "HHq" (q = quarto d'ora 0…3, "062G" = 06:30 Giorno) oppure la forma
   vecchia "HHMM" ("0630G"), come leggi_programma nel firmware. Si scrive sempre la forma corta:
   8 fasce × 7 giorni stanno così nei 255 caratteri di un testo di ESPHome. */
function parseProgram(txt) {
  var days = String(txt || '').split('|');
  var out = [];
  for (var d = 0; d < 7; d++) {
    var s = days[d] || '', slots = [], re = /(\d{3,4})([GRN])/g, x;
    while ((x = re.exec(s))) {
      var t = x[1], h = +t.substr(0, 2), m = t.length === 4 ? +t.substr(2, 2) : +t[2] * 15;
      if (h < 24 && m < 60) slots.push({ m: h * 60 + m, l: x[2] });
    }
    out.push(normalize(slots));
  }
  return out;
}
function serialize(prog) {
  return prog.map(function (day) {
    return day.map(function (p) { return pad(p.m / 60 | 0) + ((p.m % 60) / 15 | 0) + p.l; }).join('');
  }).join('|');
}
/* ordina, arrotonda a 15 min, prima fascia alle 00:00, unisce livelli uguali consecutivi */
function normalize(slots) {
  var a = slots.map(function (p) { return { m: Math.min(1425, Math.round(p.m / 15) * 15), l: p.l }; });
  a.sort(function (x, y) { return x.m - y.m; });
  var out = [];
  a.forEach(function (p) {
    if (out.length && out[out.length - 1].m === p.m) out[out.length - 1] = p;
    else out.push(p);
  });
  if (!out.length) out.push({ m: 0, l: 'N' });
  out[0].m = 0;
  return out.filter(function (p, i) { return i === 0 || p.l !== out[i - 1].l; }).slice(0, MAX_SLOTS);
}
function levelAt(day, m) {
  var l = day[0].l;
  day.forEach(function (p) { if (p.m <= m) l = p.l; });
  return l;
}
function dayIdx(date) { return (date.getDay() + 6) % 7; }
function minOf(date) { return date.getHours() * 60 + date.getMinutes(); }
function nextChange(prog, now) {
  var d = new Date(now), day = dayIdx(d), m = minOf(d), cur = levelAt(prog[day], m);
  for (var k = 0; k < 8; k++) {
    var slots = prog[(day + k) % 7];
    for (var i = 0; i < slots.length; i++) {
      var p = slots[i];
      if (k === 0 && p.m <= m) continue;
      if (p.l !== cur) {
        var at = new Date(d); at.setDate(d.getDate() + k); at.setHours(0, p.m, 0, 0);
        return { at: at, l: p.l, days: k };
      }
    }
  }
  return null;
}
/* temperatura richiesta e motivo (la stessa regola sta nel firmware) */
function target(s) {
  if (s.mode === 'spento') return { t: null, src: 'spento' };
  if (s.mode === 'vacanza') return { t: s.vacanza.temp, src: 'vacanza' };
  if (s.mode === 'manuale') return { t: s.manualSet, src: 'manuale' };
  if (s.override && s.override.until > s.now) return { t: s.override.temp, src: 'temp' };
  if (!s.timeOk) return { t: s.settings.riserva, src: 'riserva' };
  var d = new Date(s.now), l = levelAt(parseProgram(s.program)[dayIdx(d)], minOf(d));
  return { t: s.levels[l], src: 'prog', l: l };
}

/* ---------- formati ---------- */
function pad(n) { return (n < 10 ? '0' : '') + n; }
function fT(t) { return t == null || isNaN(t) ? '--' : (+t).toFixed(1).replace('.', ','); }
function fDeg(t) { return fT(t) + '°'; }
function fHM(m) { return pad(m / 60 | 0) + ':' + pad(m % 60); }
function fClock(ts) { var d = new Date(ts); return pad(d.getHours()) + ':' + pad(d.getMinutes()); }
function fDate(ts) {
  var d = new Date(ts);
  return d.toLocaleDateString('it-IT', { weekday: 'short', day: 'numeric', month: 'short' }) + ', ' + fClock(ts);
}
function fAgo(ms) {
  var s = Math.max(0, Math.round(ms / 1000));
  if (s < 60) return s + ' s fa';
  if (s < 3600) return Math.round(s / 60) + ' min fa';
  return Math.round(s / 3600) + ' h fa';
}
function fUptime(s) {
  var d = s / 86400 | 0, h = s % 86400 / 3600 | 0, m = s % 3600 / 60 | 0;
  return d ? d + ' g ' + h + ' h' : h ? h + ' h ' + m + ' min' : m + ' min';
}
function fSignal(r) {
  if (r == null) return '--';
  var q = r > -60 ? 'ottimo' : r > -70 ? 'buono' : r > -80 ? 'discreto' : 'debole';
  return q + ' (' + r + ' dBm)';
}
function esc(v) {
  return String(v).replace(/[&<>"']/g, function (c) { return '&#' + c.charCodeAt(0) + ';'; });
}
function toLocalInput(ts) {
  var d = new Date(ts);
  return d.getFullYear() + '-' + pad(d.getMonth() + 1) + '-' + pad(d.getDate()) + 'T' + fClock(ts);
}

/* ---------- icone ---------- */
var IC = {
  casa: '<path d="M3 11l9-7 9 7v9a1 1 0 0 1-1 1h-5v-6h-6v6H4a1 1 0 0 1-1-1z"/>',
  programma: '<rect x="3" y="5" width="18" height="16" rx="2"/><path d="M3 10h18M8 3v4M16 3v4"/>',
  vacanza: '<rect x="3" y="7" width="18" height="13" rx="2"/><path d="M9 7V5a1 1 0 0 1 1-1h4a1 1 0 0 1 1 1v2M3 13h18"/>',
  impostazioni: '<path d="M4 6h9M19 6h1M4 12h3M13 12h7M4 18h11M21 18h-1"/><circle cx="16" cy="6" r="2.5"/><circle cx="10" cy="12" r="2.5"/><circle cx="18" cy="18" r="2.5"/>',
  alert: '<path d="M12 3l10 18H2z"/><path d="M12 10v5M12 18v.5"/>',
  info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v6M12 7.5v.5"/>',
  chev: '<path d="M9 6l6 6-6 6"/>',
  trash: '<path d="M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3"/>',
  analisi: '<path d="M3 3v18h18"/><path d="M7 15l4-5 3 3 5-7"/>',
  minus: '<path d="M5 12h14"/>',
  plus: '<path d="M12 5v14M5 12h14"/>',
  sveglia: '<circle cx="12" cy="13" r="8"/><path d="M12 9v4l2.5 2M5 3L2 6M19 3l3 3"/>'
};
function icon(n) {
  return '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">' + IC[n] + '</svg>';
}
var FLAME = '<svg class="flame" viewBox="0 0 24 24" aria-hidden="true"><path fill="currentColor" d="M12 2c1 4 6 6.5 6 12a6 6 0 0 1-12 0c0-3 1.7-4.8 3-6 .3 2.3 1.6 3.4 2.8 3.4C10.6 8 12 5.2 12 2z"/></svg>';

/* ---------- stato dell'interfaccia ---------- */
var S = null;                 // ultimo stato dal backend
var backend = null;
var ui = { later: null, tab: 'casa', range: 24, per: 'sett', off: 0, bar: -1, csv: false, scrub: false, lastHtml: '', ro: null, edit: null, vacUntil: null, vacTemp: 12, pressing: false, dirty: false };
var pend = {};                // modifiche in attesa di invio (1,5 s dopo l'ultimo tocco)
var root, main, sheet, toastT;

function setPend(key, v, fn) {
  var p = pend[key] || (pend[key] = {});
  p.v = v; p.sent = 0; clearTimeout(p.t);
  p.t = setTimeout(function () { p.sent = Date.now(); fn(v); }, 1500);
  render(true);
}
function pv(key, real) {
  var p = pend[key];
  if (!p) return real;
  if (p.sent && (real === p.v || Date.now() - p.sent > 4000)) { delete pend[key]; return real; }
  return p.v;
}
function send(cmd, arg) { if (backend) backend.send(cmd, arg); }
function toast(msg) {
  var t = document.getElementById('t-toast');
  if (!t) { t = document.createElement('div'); t.id = 't-toast'; t.className = 't-toast'; t.setAttribute('role', 'status'); document.body.appendChild(t); }
  t.textContent = msg; t.hidden = false;
  clearTimeout(toastT); toastT = setTimeout(function () { t.hidden = true; }, 2200);
}

/* valori regolabili con − / + */
var SPEC = {
  'lv.G': { min: 5, max: 30, step: 0.5, f: fDeg },
  'lv.R': { min: 5, max: 30, step: 0.5, f: fDeg },
  'lv.N': { min: 5, max: 30, step: 0.5, f: fDeg },
  'set.ist': { min: 0.1, max: 1, step: 0.1, f: fDeg },
  'set.maxOn': { min: 0, max: 8, step: 1, f: function (v) { return v ? v + ' h' : 'Disattivato'; } },
  'set.timeout': { min: 2, max: 30, step: 1, f: function (v) { return v + ' min'; } },
  'set.riserva': { min: 5, max: 25, step: 0.5, f: fDeg },
  'vac.temp': { min: 5, max: 20, step: 0.5, f: fDeg, local: true },
  'acc.temp': { min: 5, max: 30, step: 0.5, f: fDeg, local: true }
};
function realVal(key) {
  var k = key.split('.');
  if (k[0] === 'lv') return S.levels[k[1]];
  if (k[0] === 'set') return S.settings[k[1]];
  if (k[0] === 'acc') return ui.later ? ui.later.temp : 21;
  return ui.vacTemp;
}
function val(key) { return pv(key, realVal(key)); }
function clampStep(key, v) {
  var sp = SPEC[key];
  v = Math.min(sp.max, Math.max(sp.min, Math.round(v / sp.step) * sp.step));
  return +v.toFixed(1);
}
function stepper(key, label) {
  var sp = SPEC[key], v = val(key);
  return '<div class="t-step">' +
    '<button type="button" data-act="step" data-key="' + key + '" data-d="-1" aria-label="Diminuisci ' + label + '"' + (v <= sp.min ? ' disabled' : '') + '>' + icon('minus') + '</button>' +
    '<output>' + sp.f(v) + '</output>' +
    '<button type="button" data-act="step" data-key="' + key + '" data-d="1" aria-label="Aumenta ' + label + '"' + (v >= sp.max ? ' disabled' : '') + '>' + icon('plus') + '</button></div>';
}

/* barra di un giorno */
function bar(day, markMin) {
  var h = day.map(function (p, i) {
    var end = i + 1 < day.length ? day[i + 1].m : 1440;
    return '<i class="lv-' + p.l + '" style="width:' + ((end - p.m) / 14.4) + '%" title="' + LV[p.l] + ' ' + fHM(p.m) + '–' + fHM(end % 1440) + '"></i>';
  }).join('');
  if (markMin != null) h += '<span class="mark" style="left:' + (markMin / 14.4) + '%"></span>';
  return '<div class="t-bar" aria-hidden="true">' + h + '</div>';
}
var HOURS = '<div class="t-hours"><span>0</span><span>6</span><span>12</span><span>18</span><span>24</span></div>';

/* ---------- avvisi ---------- */
function faultText(code) {   // codici del campo "g" di Stato (termostato_logica.h)
  if (code === 'muto') return ['Termometro muto', 'Nessun dato da più di ' + S.settings.timeout + ' minuti: caldaia spenta per sicurezza. Controlla la pila del termometro.'];
  if (code === 'scala') return ['Temperatura fuori scala', 'Il valore letto non è credibile: caldaia spenta per sicurezza.'];
  if (code === 'maxon') return ['Tempo massimo superato', 'Caldaia accesa per più di ' + S.settings.maxOn + ' ore di fila: spenta per sicurezza. Riparte cambiando modalità.'];
  return ['Sicurezza attiva', 'Caldaia spenta per sicurezza.'];
}
function alerts() {
  var h = '';
  if (S.banco) h += '<div class="t-alert" role="alert">' + icon('alert') + '<div><b>FIRMWARE DI PROVA</b>Solo per il banco: non collegare il relè alla caldaia.</div></div>';
  if (!S.connected) h += '<div class="t-alert" role="alert">' + icon('alert') + '<div><b>Centralina non raggiungibile</b>I dati mostrati potrebbero essere vecchi.</div></div>';
  if (S.fault) { var f = faultText(S.fault.code); h += '<div class="t-alert" role="alert">' + icon('alert') + '<div><b>' + f[0] + '</b>' + esc(f[1]) + '</div></div>'; }
  if (!S.timeOk && S.mode === 'auto') h += '<div class="t-alert info">' + icon('info') + '<div><b>Ora non sincronizzata</b>Il programma è sospeso: tengo ' + fDeg(S.settings.riserva) + ' finché torna Internet.</div></div>';
  return h;
}

/* ---------- Casa ---------- */
var DMIN = 5, DMAX = 30, R0 = 84;
function ang(t) { return 135 + 270 * (Math.min(DMAX, Math.max(DMIN, t)) - DMIN) / (DMAX - DMIN); }
function pt(a, r) { var x = a * Math.PI / 180; return [100 + r * Math.cos(x), 100 + r * Math.sin(x)]; }
function arc(a0, a1) {
  var p0 = pt(a0, R0), p1 = pt(a1, R0);
  return 'M' + p0[0].toFixed(2) + ' ' + p0[1].toFixed(2) + 'A' + R0 + ' ' + R0 + ' 0 ' + (a1 - a0 > 180 ? 1 : 0) + ' 1 ' + p1[0].toFixed(2) + ' ' + p1[1].toFixed(2);
}
function viewCasa() {
  var tg = target(S), prog = parseProgram(S.program), now = new Date(S.now);
  var auto = S.mode === 'auto', man = S.mode === 'manuale';
  var set = tg.t;
  if (man) set = pv('man', S.manualSet);
  if (auto) { var po = pv('ovr', tg.src === 'temp' ? S.override.temp : undefined); if (po !== undefined) set = po; }
  var pendOvr = auto && pend.ovr && !pend.ovr.sent;
  var stale = !S.fault && S.lastSeen && S.now - S.lastSeen > 90000;
  var on = S.heating && !S.fault;
  var canAdj = (auto || man) && !S.fault;

  var svg = '<svg viewBox="0 0 200 200" aria-hidden="true">' +
    '<path class="trk" d="' + arc(135, 405) + '" fill="none" stroke-width="12" stroke-linecap="round"/>';
  if (set != null && !S.fault) {
    svg += '<path class="arc" d="' + arc(135, Math.max(136, ang(set))) + '" fill="none" stroke-width="12" stroke-linecap="round"/>';
    var k = pt(ang(set), R0);
    svg += '<circle class="knob" cx="' + k[0].toFixed(1) + '" cy="' + k[1].toFixed(1) + '" r="9"/>';
  }
  if (S.temp != null && !(S.fault && S.fault.code === 'muto')) { var c = pt(ang(S.temp), R0 - 17); svg += '<circle class="now" cx="' + c[0].toFixed(1) + '" cy="' + c[1].toFixed(1) + '" r="3.5"/>'; }
  svg += '</svg>';

  var setLine = S.fault ? 'Caldaia bloccata' : set == null ? 'Caldaia spenta' : 'Impostata <b>' + fDeg(set) + '</b>';
  var chip = S.fault ? '<span class="t-chip">' + icon('alert') + 'Sicurezza attiva</span>'
    : on ? '<span class="t-chip on">' + FLAME + 'Riscaldamento acceso</span>'
    : set == null ? '' : '<span class="t-chip">Caldaia ferma</span>';

  var why;
  if (S.fault) why = 'Comandi sospesi finché il problema non è risolto';
  else if (S.mode === 'spento') why = '<b>Spento</b><br>la caldaia non si accende';
  else if (S.mode === 'vacanza') why = '<b>Vacanza</b><br>fino a ' + fDate(S.vacanza.until);
  else if (man) why = '<b>Manuale</b><br>fissa finché non cambi';
  else if (pendOvr) why = '<b>Temporanea</b><br>per 1 ora';
  else if (tg.src === 'temp') why = '<b>Temporanea</b><br>fino alle ' + fClock(S.override.until) + '<br><button type="button" class="t-link" data-act="resume">Riprendi programma</button>';
  else if (tg.src === 'riserva') why = '<b>Riserva</b><br>ora non disponibile';
  else {
    var nx = nextChange(prog, S.now);
    why = '<b>' + LV[tg.l] + '</b>' + (nx ? '<br>fino ' + (nx.days ? 'a ' + DAYS[dayIdx(nx.at)].toLowerCase() + ' ' : 'alle ') + fClock(nx.at) +
      '<br>poi ' + LV[nx.l] + ' ' + fDeg(S.levels[nx.l]) : '');
  }

  var h = alerts() +
    '<div class="t-dial' + (on ? ' on' : '') + '">' + svg +
    '<div class="t-mid"><span class="lbl">In casa</span>' +
    '<div class="t-big" aria-live="polite">' + fT(S.fault && S.fault.code === 'muto' ? null : S.temp) + '<sup>°</sup></div>' +
    '<div class="t-set">' + setLine + '</div>' + chip + '</div></div>' +
    '<div class="t-pm"><button type="button" data-act="adj" data-d="-1" aria-label="Abbassa di mezzo grado"' + (canAdj ? '' : ' disabled') + '>' + icon('minus') + '</button>' +
    '<div class="why">' + why + '</div>' +
    '<button type="button" data-act="adj" data-d="1" aria-label="Alza di mezzo grado"' + (canAdj ? '' : ' disabled') + '>' + icon('plus') + '</button></div>' +
    '<div class="t-seg" role="group" aria-label="Modalità">' +
    [['auto', 'Automatico'], ['manuale', 'Manuale'], ['spento', 'Spento']].map(function (m) {
      return '<button type="button" data-act="mode" data-v="' + m[0] + '" aria-pressed="' + (S.mode === m[0]) + '">' + m[1] + '</button>';
    }).join('') + '</div>' +
    laterCard() +
    '<div class="t-stats"><div><small>Umidità</small><b>' + (S.hum == null ? '--' : Math.round(S.hum) + '%') + '</b></div>' +
    '<div><small>Batteria</small><b>' + (S.batt == null ? '--' : S.batt + '%') + '</b></div>' +
    '<div><small>Letto</small><b' + (stale ? ' class="t-ko"' : '') + '>' + (S.lastSeen ? fAgo(S.now - S.lastSeen) : '--') + '</b></div></div>' +
    '<div class="t-card"><h2>Oggi · ' + DAYS_L[dayIdx(now)] + '</h2>' + bar(prog[dayIdx(now)], minOf(now)) + HOURS +
    '<p class="t-note">' + prog[dayIdx(now)].map(function (p) { return fHM(p.m) + ' ' + LV[p.l]; }).join(' · ') + '</p></div>';
  return h;
}

/* ---------- Accendi più tardi (accensione programmata: a quell'ora passa a Manuale) ---------- */
function schedAt() { return S.sched && S.sched.at > 1704067200000 ? S.sched.at : 0; }   // prima del 2024 = nessuna
function fWhen(ts) {   // «alle 18:30», «domani alle 07:00», «ven 26 dic, 07:00»
  var d = new Date(ts), t = new Date(S.now);
  var g = Math.round((new Date(d.getFullYear(), d.getMonth(), d.getDate()) - new Date(t.getFullYear(), t.getMonth(), t.getDate())) / 86400000);
  return g === 0 ? 'alle ' + fClock(ts) : g === 1 ? 'domani alle ' + fClock(ts) : fDate(ts);
}
function cap(s) { return s.charAt(0).toUpperCase() + s.slice(1); }
function laterCard() {
  var at = schedAt();
  if (at) {
    return '<div class="t-alert info t-later">' + icon('sveglia') + '<div><b>' + cap(fWhen(at)) + ' si accende</b>' +
      'Passa a Manuale ' + fDeg(S.sched.temp) + '</div>' +
      '<button type="button" class="t-link" data-act="laterno">Annulla</button></div>';
  }
  return '<button type="button" class="t-btn t-laterbtn" data-act="later"' + (S.timeOk ? '' : ' disabled') + '>' +
    icon('sveglia') + 'Accendi più tardi…</button>' +
    (S.timeOk ? '' : '<p class="t-note">Per programmare un\'accensione serve l\'ora: la centralina non è sincronizzata.</p>');
}
function openLater() {
  ui.later = { tra: 60, alle: '', temp: clampT(S.manualSet != null ? S.manualSet : 21) };
  renderSheet();
}
function laterAt() {
  var l = ui.later;
  if (l.alle) {
    var p = l.alle.split(':'), d = new Date(S.now);
    d.setHours(+p[0], +p[1], 0, 0);
    if (d.getTime() <= S.now) d.setDate(d.getDate() + 1);
    return d.getTime();
  }
  return Math.round((S.now + l.tra * 60000) / 60000) * 60000;
}
function renderLater() {
  var l = ui.later, at = laterAt();
  var chips = [30, 60, 120, 180].map(function (m) {
    return '<button type="button" data-act="latertra" data-v="' + m + '" aria-pressed="' + (!l.alle && l.tra === m) + '">' +
      (m < 60 ? 'Tra mezz\'ora' : m === 60 ? 'Tra un\'ora' : 'Tra ' + m / 60 + ' ore') + '</button>';
  }).join('');
  sheet.innerHTML = '<div role="dialog" aria-modal="true" aria-label="Accendi più tardi"><div class="t-grab"></div>' +
    '<h2>Accendi più tardi</h2>' +
    '<p class="t-note" style="margin-top:0">All\'ora scelta passa a <b>Manuale</b>, come se lo premessi tu, e resta così finché non cambi modalità.</p>' +
    '<div class="t-chips">' + chips + '</div>' +
    '<div class="t-field"><label for="t-later-at">Oppure alle</label>' +
    '<input id="t-later-at" type="time" data-act="lateralle" value="' + l.alle + '"></div>' +
    '<div class="t-row"><span>Temperatura</span>' + stepper('acc.temp', 'temperatura') + '</div>' +
    '<p class="t-sum">' + cap(fWhen(at)) + ' (tra ' + fDur((at - S.now) / 60000) + ') passa a Manuale ' + fDeg(l.temp) + '</p>' +
    (schedAt() ? '<p class="t-note">Sostituisce quella già programmata (' + fWhen(schedAt()) + ').</p>' : '') +
    (S.timeOk ? '' : '<p class="t-note t-ko">Serve l\'ora: la centralina non è sincronizzata.</p>') +
    '<div class="t-actions"><button type="button" class="t-btn" data-act="close">Annulla</button>' +
    '<button type="button" class="t-btn pri" data-act="laterok"' + (S.timeOk ? '' : ' disabled') + '>Programma</button></div></div>';
  sheet.hidden = false;
}

/* ---------- Programma ---------- */
function viewProgramma() {
  var prog = parseProgram(S.program), now = new Date(S.now), today = dayIdx(now);
  var rows = prog.map(function (day, i) {
    return '<button type="button" class="t-day' + (i === today ? ' today' : '') + '" data-act="edit" data-day="' + i + '" aria-label="Modifica ' + DAYS_L[i] + '">' +
      '<b>' + DAYS[i] + '</b>' + bar(day, i === today ? minOf(now) : null) + icon('chev') + '</button>';
  }).join('');
  return alerts() +
    '<div class="t-card"><h2>Settimana</h2><div class="t-week">' + rows + HOURS + '</div>' +
    '<p class="t-note">Tocca un giorno per cambiare orari e livelli.</p></div>' +
    '<div class="t-card"><h2>Temperature dei livelli</h2>' +
    ['G', 'R', 'N'].map(function (l) {
      var sub = { G: 'quando siete in casa', R: 'casa vuota di giorno', N: 'mentre dormite' }[l];
      return '<div class="t-lv"><span class="t-dot lv-' + l + '"></span><span><b>' + LV[l] + '</b><small>' + sub + '</small></span>' + stepper('lv.' + l, LV[l]) + '</div>';
    }).join('') +
    '<p class="t-note">Cambiando un livello si aggiorna tutta la settimana.</p></div>';
}

/* foglio di modifica di un giorno */
function openEdit(d) {
  var prog = parseProgram(S.program);
  ui.edit = { day: d, slots: prog[d].map(function (p) { return { m: p.m, l: p.l }; }), copy: {} };
  renderSheet();
}
function renderSheet() {
  if (ui.later) { renderLater(); return; }
  var e = ui.edit;
  if (!e) { sheet.hidden = true; sheet.innerHTML = ''; return; }
  var old = sheet.firstChild, top = old ? old.scrollTop : 0;
  var preview = normalize(e.slots);
  var slots = e.slots.map(function (p, i) {
    return '<div class="t-slot"><input type="time" step="900" value="' + fHM(p.m) + '" data-act="time" data-i="' + i + '" aria-label="Inizio fascia ' + (i + 1) + '"' + (i === 0 ? ' disabled' : '') + '>' +
      '<div class="t-seg" role="group" aria-label="Livello">' + ['G', 'R', 'N'].map(function (l) {
        return '<button type="button" class="lv-' + l + '" data-act="lvl" data-i="' + i + '" data-v="' + l + '" aria-pressed="' + (p.l === l) + '">' + LV[l] + '</button>';
      }).join('') + '</div>' +
      (i === 0 ? '<span></span>' : '<button type="button" class="t-del" data-act="del" data-i="' + i + '" aria-label="Elimina fascia">' + icon('trash') + '</button>') + '</div>';
  }).join('');
  var chips = DAYS.map(function (n, i) {
    return '<button type="button" data-act="copy" data-day="' + i + '" aria-pressed="' + (i === e.day || !!e.copy[i]) + '"' + (i === e.day ? ' disabled' : '') + '>' + n + '</button>';
  }).join('');
  sheet.innerHTML = '<div role="dialog" aria-modal="true" aria-label="' + DAYS_L[e.day] + '"><div class="t-grab"></div>' +
    '<h2>' + DAYS_L[e.day] + '</h2>' + bar(preview) + HOURS +
    '<div style="margin-top:8px">' + slots + '</div>' +
    '<button type="button" class="t-btn" data-act="add" style="width:100%;margin-top:8px"' + (e.slots.length >= MAX_SLOTS ? ' disabled' : '') + '>+ Aggiungi fascia</button>' +
    '<p class="t-note">Ogni fascia vale fino all\'inizio della successiva. Massimo ' + MAX_SLOTS + ' al giorno, a passi di 15 minuti.</p>' +
    '<h2 style="font-size:17px;margin-top:18px">Copia anche su</h2><div class="t-chips">' + chips + '</div>' +
    '<div class="t-quick" style="margin-top:8px"><button type="button" class="t-link" data-act="copyset" data-v="0,1,2,3,4">Lun–Ven</button>' +
    '<button type="button" class="t-link" data-act="copyset" data-v="5,6">Sab–Dom</button>' +
    '<button type="button" class="t-link" data-act="copyset" data-v="0,1,2,3,4,5,6">Tutti</button>' +
    '<button type="button" class="t-link" data-act="copyset" data-v="">Nessuno</button></div>' +
    '<div class="t-actions"><button type="button" class="t-btn" data-act="close">Annulla</button>' +
    '<button type="button" class="t-btn pri" data-act="save">Salva</button></div></div>';
  sheet.hidden = false;
  sheet.firstChild.scrollTop = top;
}
function saveEdit() {
  var e = ui.edit, prog = parseProgram(S.program), slots = normalize(e.slots), n = 1;
  prog[e.day] = slots;
  Object.keys(e.copy).forEach(function (d) { if (e.copy[d]) { prog[+d] = slots.slice(); n++; } });
  send('program', serialize(prog));
  ui.edit = null; renderSheet(); render();
  toast(n > 1 ? 'Programma salvato su ' + n + ' giorni' : 'Programma salvato');
}

/* ---------- Vacanza ---------- */
function viewVacanza() {
  if (S.mode === 'vacanza') {
    return alerts() + '<div class="t-card t-hero">' + icon('vacanza') +
      '<div>In vacanza, tengo</div><div class="t-big">' + fT(S.vacanza.temp) + '<sup>°</sup></div>' +
      '<div>fino a <b>' + fDate(S.vacanza.until) + '</b></div>' +
      '<p class="t-note">Poi torna il programma automatico.</p>' +
      '<button type="button" class="t-btn pri" data-act="endvac" style="margin-top:14px;width:100%">Termina vacanza</button></div>';
  }
  if (ui.vacUntil == null) ui.vacUntil = quick(1);
  var ok = ui.vacUntil > S.now + 30 * 60000;
  return alerts() + '<div class="t-card"><h2>Vado via</h2>' +
    '<div class="t-field"><label for="t-vac-until">Rientro</label>' +
    '<input id="t-vac-until" type="datetime-local" data-act="vacuntil" value="' + toLocalInput(ui.vacUntil) + '"></div>' +
    '<div class="t-quick"><button type="button" class="t-btn" data-act="vacq" data-v="1">Domani sera</button>' +
    '<button type="button" class="t-btn" data-act="vacq" data-v="3">Tra 3 giorni</button>' +
    '<button type="button" class="t-btn" data-act="vacq" data-v="7">Tra una settimana</button></div>' +
    '<div class="t-row"><span>Temperatura durante l\'assenza</span>' + stepper('vac.temp', 'temperatura vacanza') + '</div>' +
    (ok ? '' : '<p class="t-note t-ko">Il rientro deve essere tra almeno mezz\'ora.</p>') +
    '<button type="button" class="t-btn hot" data-act="startvac" style="width:100%;margin-top:12px"' + (ok ? '' : ' disabled') + '>Attiva vacanza</button>' +
    '<p class="t-note">Metti il rientro un paio d\'ore prima dell\'arrivo: la casa ha il tempo di scaldarsi. Poi torna il programma automatico.</p></div>';
}
function quick(days) { var d = new Date(S.now); d.setDate(d.getDate() + days); d.setHours(18, 0, 0, 0); return d.getTime(); }

/* ---------- Impostazioni ---------- */
function viewImpostazioni() {
  var dg = S.diag || {};
  function row(k, v, cls) { return '<div class="t-row"><span>' + k + '</span><span class="v' + (cls ? ' ' + cls : '') + '">' + v + '</span></div>'; }
  function stepRow(key, k, note) { return '<div class="t-row"><span>' + k + (note ? '<br><small class="t-note" style="margin:0">' + note + '</small>' : '') + '</span>' + stepper(key, k) + '</div>'; }
  var h = alerts() +
    '<div class="t-card"><h2>Regolazione</h2>' +
    stepRow('set.ist', 'Differenziale', 'si accende sotto la temperatura di questo valore') +
    stepRow('set.maxOn', 'Tempo massimo acceso', 'poi spegne e avvisa') +
    stepRow('set.timeout', 'Termometro muto dopo', 'senza dati la caldaia resta spenta') +
    stepRow('set.riserva', 'Temperatura senza ora', 'se manca l\'ora dopo un riavvio') + '</div>' +
    '<div class="t-card"><h2>Termometro</h2>' +
    row('Ultimo dato', S.lastSeen ? fAgo(S.now - S.lastSeen) : '--', S.fault && S.fault.code === 'muto' ? 't-ko' : '') +
    row('Segnale Bluetooth', fSignal(S.bleRssi)) +
    row('Batteria', S.batt == null ? '--' : S.batt + '%') +
    row('Umidità', S.hum == null ? '--' : Math.round(S.hum) + '%') + '</div>' +
    '<div class="t-card"><h2>Centralina</h2>' +
    row('Rete', dg.net === 'riserva' ? 'Rete di riserva' : 'Wi-Fi di casa') +
    row('Segnale Wi-Fi', fSignal(dg.wifi)) +
    row('Indirizzo', esc(dg.ip || '--')) +
    row('Ora', S.timeOk ? 'sincronizzata · ' + fClock(S.now) : 'non disponibile', S.timeOk ? 't-ok' : 't-ko') +
    row('Relè', S.heating && !S.fault ? 'chiuso (caldaia accesa)' : 'aperto') +
    row('Acceso oggi', S.today ? fDur(S.today.s / 60) : '--') +
    row('Memoria libera', dg.heap == null ? '--' : Math.round(dg.heap / 1024) + ' KB' +
      (dg.block == null ? '' : ' · blocco più grande ' + Math.round(dg.block / 1024) + ' KB')) +
    row('In funzione da', dg.uptime == null ? '--' : fUptime(dg.uptime)) +
    row('Versione', esc(dg.version || '--')) + '</div>' + tgCard();
  if (backend && backend.extraCard) h += backend.extraCard();
  return h;
}

/* Notifiche Telegram: solo se la centralina le ha (S.tg = JSON del text_sensor «Telegram») */
function tgCard() {
  var g = S.tg;
  if (!g) return '';
  var on = !!S.tgOn, stato, cls = '';
  if (!g.k) { stato = 'non configurate'; cls = 't-ko'; }
  else if (!on) stato = 'spente';
  else if (g.e) {
    stato = (g.e === -1 ? 'rete non raggiungibile' : g.e === -2 ? 'nessuna risposta' : 'errore ' + g.e + (g.d ? ' (' + esc(g.d) + ')' : '')) +
      (g.r ? ' · riprova tra ' + Math.max(1, Math.round(g.r / 60)) + ' min' : '');
    cls = 't-ko';
  }
  else if (g.q) stato = g.q === 1 ? '1 messaggio in attesa' : g.q + ' messaggi in attesa';
  else { stato = 'a posto · ' + g.n + (g.n === 1 ? ' inviato' : ' inviati'); cls = 't-ok'; }
  return '<div class="t-card"><h2>Notifiche Telegram</h2>' +
    '<div class="t-row"><span>Avvisi e riepilogo delle 21</span><div class="t-seg" role="group" aria-label="Notifiche">' +
    '<button type="button" data-act="tg" data-v="1" aria-pressed="' + on + '">Attive</button>' +
    '<button type="button" data-act="tg" data-v="0" aria-pressed="' + !on + '">Spente</button></div></div>' +
    '<div class="t-row' + (g.d && g.e ? ' t-long' : '') + '"><span>Stato</span><span class="v ' + cls + '">' + stato + '</span></div>' +
    '<div class="t-row t-long"><span>Ultimo avviso</span><span class="v">' + (g.u ? esc(g.u) : '--') + '</span></div>' +
    '<div class="t-row"><span>Comandi dalla chat<br><small class="t-note" style="margin:0">«accendi», «auto», «spento», «21,5», «stato»</small></span>' +
    '<div class="t-seg" role="group" aria-label="Comandi da Telegram">' +
    '<button type="button" data-act="tgcmd" data-v="1" aria-pressed="' + !!S.tgCmd + '">Sì</button>' +
    '<button type="button" data-act="tgcmd" data-v="0" aria-pressed="' + !S.tgCmd + '">No</button></div></div>' +
    (S.tgCmd ? '<div class="t-row t-long"><span>Ultimo comando</span><span class="v">' + (g.c ? esc(g.c) : '--') + '</span></div>' : '') +
    (g.z ? '<div class="t-row"><span>Messaggi da sconosciuti</span><span class="v t-ko">' + g.z + (g.z === 1 ? ' ignorato' : ' ignorati') + '</span></div>' : '') +
    (g.k ? '' : '<p class="t-note">Servono il token del bot e il numero della chat in <code>secrets.yaml</code>, poi ricaricare il firmware.</p>') +
    '<button type="button" class="t-btn" data-act="tgtest" style="width:100%;margin-top:12px"' + (g.k && on ? '' : ' disabled') + '>Manda un messaggio di prova</button></div>';
}
/* Riepilogo su richiesta (scheda Analisi): grafico a caratteri degli ultimi giorni in RAM, mandato in chat */
function tgRecapCard() {
  var g = S.tg;
  if (!g) return '';
  return '<div class="t-card"><h2>Riepilogo su Telegram</h2>' +
    '<p class="t-note">Manda nella chat i giorni che la centralina ha in memoria (fino a 7), un carattere per ora: ' +
    'temperatura e caldaia accesa. Utile prima di spegnerla o aggiornarla, perché al riavvio si azzerano.</p>' +
    '<button type="button" class="t-btn" data-act="tgrecap" style="width:100%;margin-top:4px"' + (g.k ? '' : ' disabled') + '>Invia riepilogo</button>' +
    (g.k ? '' : '<p class="t-note">Telegram non è ancora configurato (vedi Impostazioni).</p>') + '</div>';
}

/* ---------- Analisi: ultime ore ----------
   Storico dalla centralina: { step: secondi tra due punti, end: ora dell'ultimo punto (ms),
   t: temperature, s: impostate (null = spento), h: caldaia accesa 0/1 }, il più vecchio per primo. */
function histPoints(hours) {
  var H = S.history;
  if (!H || !H.t || !H.t.length) return [];
  var n = H.t.length, k = Math.min(n, Math.round(hours * 3600 / H.step)), out = [];
  for (var i = n - k; i < n; i++) out.push({ ts: H.end - (n - 1 - i) * H.step * 1000, t: H.t[i], s: H.s[i], h: H.h[i] });
  return out;
}
function readout(p, last) {
  if (!p) return '';
  var oggi = new Date(p.ts).toDateString() === new Date().toDateString();
  var quando = oggi ? 'alle ' + fClock(p.ts) :
    new Date(p.ts).toLocaleDateString('it-IT', { weekday: 'short', day: 'numeric' }) + ' alle ' + fClock(p.ts);
  return '<b>' + fDeg(p.t) + '</b> ' + (last ? 'adesso' : quando) +
    ' · impostata ' + (p.s == null ? 'spento' : fDeg(p.s)) + (p.h ? ' · <span class="t-hotx">caldaia accesa</span>' : '');
}
function chartCard() {
  var pts = histPoints(ui.range);
  var seg = '<div class="t-seg" role="group" aria-label="Periodo">' + [6, 24, 72, 168].map(function (h) {
    return '<button type="button" data-act="range" data-v="' + h + '" aria-pressed="' + (ui.range === h) + '">' +
      (h <= 24 ? h + ' h' : h / 24 + ' g') + '</button>';
  }).join('') + '</div>';
  if (pts.length < 2) return '<div class="t-card"><div class="t-gh"><h2>Ultimi giorni</h2>' + seg + '</div>' +
    '<p class="t-note">Ancora pochi dati: la centralina registra un punto ogni 10 minuti.</p></div>';
  var tv = pts.map(function (p) { return p.t; }).filter(function (x) { return x != null; });
  var on = pts.filter(function (p) { return p.h; }).length * S.history.step;
  var avg = tv.reduce(function (a, b) { return a + b; }, 0) / tv.length;
  var span = pts.length * S.history.step;
  return '<div class="t-card"><div class="t-gh"><h2>Ultimi giorni</h2>' + seg + '</div>' +
    '<div class="t-read" id="t-read" aria-live="polite">' + readout(pts[pts.length - 1], true) + '</div>' +
    '<div class="t-fig" id="t-fig" role="img" aria-label="Temperatura delle ultime ' + ui.range + ' ore"></div>' +
    '<div class="t-legend"><span><i class="ln"></i>In casa</span><span><i class="ds"></i>Impostata</span><span><i class="bd"></i>Caldaia accesa</span></div>' +
    '<p class="t-note">Trascina il dito sul grafico per leggere un orario.</p></div>' +
    '<div class="t-stats t-four"><div><small>Minima</small><b>' + fDeg(Math.min.apply(null, tv)) + '</b></div>' +
    '<div><small>Massima</small><b>' + fDeg(Math.max.apply(null, tv)) + '</b></div>' +
    '<div><small>Media</small><b>' + fDeg(avg) + '</b></div>' +
    '<div><small>Caldaia accesa</small><b>' + fUptime(on) + ' <small style="display:inline">(' + Math.round(on / span * 100) + '%)</small></b></div></div>' +
    '<p class="t-note">Dati tenuti in memoria dalla centralina: un punto ogni 10 minuti per 7 giorni, si azzerano se si riavvia.</p>';
}
/* ---------- Analisi ----------
   Oggi (S.today, dal text_sensor Oggi), le ultime 24 ore (Storico) e lo storico giornaliero: la
   centralina tiene un riassunto al giorno in blocchi di 32 giorni (indice = data / 32), chiesti uno
   alla volta con backend.days(indice) e tenuti qui. Date = giorni dal 1/1/1970 (data locale). */
var MONTHS = ['gen', 'feb', 'mar', 'apr', 'mag', 'giu', 'lug', 'ago', 'set', 'ott', 'nov', 'dic'];
var MONTHS_L = ['gennaio', 'febbraio', 'marzo', 'aprile', 'maggio', 'giugno', 'luglio', 'agosto', 'settembre', 'ottobre', 'novembre', 'dicembre'];
var dayCache = {}, dayLoading = {}, dayFail = {}, dayQueue = [], dayBusy = false, todaySeen = null;

function dnum(dt) { return Math.round(Date.UTC(dt.getFullYear(), dt.getMonth(), dt.getDate()) / 86400000); }
function ddate(n) { return new Date(1970, 0, 1 + n); }
function todayNum() { return S.today && S.today.d > 0 ? S.today.d : dnum(new Date(S.now)); }
function fDur(min) {
  min = Math.round(min || 0);
  if (min >= 6000) return Math.round(min / 60) + ' h';
  var h = min / 60 | 0, m = min % 60;
  return h ? h + ' h ' + pad(m) + ' min' : m + ' min';
}
function fDay(n) {
  return ddate(n).toLocaleDateString('it-IT', { weekday: 'short', day: 'numeric', month: 'short' });
}
/* "<indice>;" + 9 caratteri per giorno (vedi Diario::testo_blocco nel firmware) */
function decodeDays(txt) {
  var p = String(txt).split(';');
  if (p.length < 2 || !/^\d+$/.test(p[0]) || p[1].length < 9 * 32) return null;
  var A = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_', out = [];
  for (var k = 0; k < 32; k++) {
    var s = p[1].substr(9 * k, 9), bits = 0, nb = 0, i = 0;
    var take = function (n) {
      while (nb < n) { bits = bits * 64 + Math.max(0, A.indexOf(s[i++])); nb += 6; }
      var d = Math.pow(2, nb - n), v = Math.floor(bits / d);
      bits -= v * d; nb -= n;
      return v;
    };
    var t = function (v) { return v === 1023 ? null : (v - 100) / 10; };
    var m = take(11), n = take(10), lo = t(take(10)), hi = t(take(10)), me = t(take(10));
    out.push(m === 2047 ? null : { m: m, n: n, lo: lo, hi: hi, me: me });
  }
  return { idx: +p[0], days: out };
}
/* un giorno: undefined = non ancora arrivato dalla centralina, null = nessun dato */
function dayRec(n) {
  var t = todayNum(), o = S.today;
  if (n === t && o && o.d === t) return { m: o.s / 60, n: o.n, lo: o.lo, hi: o.hi, me: o.me };
  if (n > t || !o || o.p < 0 || n < o.p) return null;
  var b = dayCache[Math.floor(n / 32)];
  return b ? b[n % 32] : undefined;
}
function needDays(a, b) {
  var t = todayNum(), p = S.today && S.today.p >= 0 ? S.today.p : t;
  a = Math.max(a, p); b = Math.min(b, t - 1);   // oggi viene da S.today
  for (var k = Math.floor(a / 32); a <= b && k <= Math.floor(b / 32); k++) loadBlock(k);
}
function loadBlock(k) {
  if (dayCache[k] || dayLoading[k] || !backend || !backend.days) return;
  if (dayFail[k] && Date.now() - dayFail[k] < 20000) return;
  dayLoading[k] = true;
  dayQueue.push(k);
  pumpDays();
}
function pumpDays() {
  if (dayBusy || !dayQueue.length) return;
  var k = dayQueue.shift();
  dayBusy = true;
  backend.days(k).then(function (d) {
    dayBusy = false;
    delete dayLoading[k];
    if (d) dayCache[k] = d; else dayFail[k] = Date.now();
    if (ui.tab === 'analisi') render();
    pumpDays();
  });
}
/* giorno nuovo: il blocco di ieri ha un giorno in più */
function syncToday() {
  var d = S.today ? S.today.d : null;
  if (d === todaySeen) return;
  if (todaySeen > 0) delete dayCache[Math.floor(todaySeen / 32)];
  if (d > 0) delete dayCache[Math.floor(d / 32)];
  todaySeen = d;
}
function sumRange(a, b) {
  var r = { min: 0, days: 0, n: 0, me: 0, mc: 0, loaded: true };
  for (var d = a; d <= b; d++) {
    var x = dayRec(d);
    if (x === undefined) { r.loaded = false; continue; }
    if (!x) continue;
    r.min += x.m; r.days++; r.n += x.n;
    if (x.me != null) { r.me += x.me; r.mc++; }
  }
  r.me = r.mc ? r.me / r.mc : null;
  return r;
}
/* periodo: settimana (lun–dom), mese o anno; off = quanti periodi indietro */
function period(kind, off) {
  var t = todayNum(), td = ddate(t), items = [], a, b, title;
  if (kind === 'sett') {
    a = t - dayIdx(td) + 7 * off; b = a + 6;
    for (var i = 0; i < 7; i++) items.push({ a: a + i, b: a + i, label: DAYS[i], long: fDay(a + i) });
    var da = ddate(a), db = ddate(b);
    title = da.getDate() + (da.getMonth() !== db.getMonth() ? ' ' + MONTHS[da.getMonth()] : '') + ' – ' + db.getDate() + ' ' + MONTHS[db.getMonth()] +
      (db.getFullYear() !== td.getFullYear() ? ' ' + db.getFullYear() : '');
  } else if (kind === 'mese') {
    var f = new Date(td.getFullYear(), td.getMonth() + off, 1), l = new Date(f.getFullYear(), f.getMonth() + 1, 0);
    a = dnum(f); b = dnum(l);
    for (var d = a; d <= b; d++) {
      var g = d - a + 1;
      items.push({ a: d, b: d, label: g === 1 || g % 5 === 0 ? String(g) : '', long: fDay(d) });
    }
    title = MONTHS_L[f.getMonth()] + ' ' + f.getFullYear();
  } else {
    var y = td.getFullYear() + off;
    a = dnum(new Date(y, 0, 1)); b = dnum(new Date(y, 11, 31));
    for (var m = 0; m < 12; m++)
      items.push({ a: dnum(new Date(y, m, 1)), b: dnum(new Date(y, m + 1, 0)), label: MONTHS[m].charAt(0).toUpperCase(), long: MONTHS_L[m] + ' ' + y, month: true });
    title = String(y);
  }
  return { a: a, b: b, items: items, title: title };
}
var PREV = { sett: 'la settimana prima', mese: 'il mese prima', anno: "l'anno prima" };

function viewAnalisi() {
  syncToday();
  return alerts() + todayCard() + chartCard() + tgRecapCard() + historyCard();
}
function todayCard() {
  var o = S.today;
  if (!o) return '<div class="t-card"><h2>Oggi</h2><p class="t-note">In attesa dei dati dalla centralina…</p></div>';
  var m = o.s / 60, avg = o.n && m >= 1 ? m / o.n : null;
  var h = '<div class="t-card"><h2>Oggi</h2><div class="t-stats">' +
    '<div><small>Caldaia accesa</small><b>' + fDur(m) + '</b>' + (o.i >= 0 ? '<small>ieri ' + fDur(o.i) + '</small>' : '') + '</div>' +
    '<div><small>Accensioni</small><b>' + o.n + '</b>' + (avg != null ? '<small>in media ' + fDur(avg) + '</small>' : '') + '</div>' +
    '<div><small>Media in casa</small><b>' + fDeg(o.me) + '</b>' + (o.lo != null ? '<small>' + fDeg(o.lo) + ' – ' + fDeg(o.hi) + '</small>' : '') + '</div>' +
    '</div>';
  if (o.d < 0) h += '<p class="t-note">Ora non ancora disponibile: il conteggio è della giornata in corso.</p>';
  else if (o.dl > 0) h += '<p class="t-note">Conteggio dalle ' + fHM(o.dl) + ' (la centralina era spenta o si è riavviata).</p>';
  if (o.n >= 6 && avg < 8)
    h += '<p class="t-note">Accensioni brevi e frequenti: si può provare ad allargare il differenziale (Impostazioni).</p>';
  return h + '</div>';
}
function historyCard() {
  var t = todayNum(), P = period(ui.per, ui.off), Q = period(ui.per, ui.off - 1);
  needDays(Q.a, P.b);
  var sums = P.items.map(function (it) { return sumRange(it.a, Math.min(it.b, t)); });
  var tot = sumRange(P.a, Math.min(P.b, t)), prev = sumRange(Q.a, Q.b);
  var max = 60;
  sums.forEach(function (s) { if (s.min > max) max = s.min; });
  var seg = '<div class="t-seg" role="group" aria-label="Periodo">' + [['sett', 'Settimana'], ['mese', 'Mese'], ['anno', 'Anno']].map(function (p) {
    return '<button type="button" data-act="per" data-v="' + p[0] + '" aria-pressed="' + (ui.per === p[0]) + '">' + p[1] + '</button>';
  }).join('') + '</div>';
  var nav = '<div class="t-pnav"><button type="button" class="t-btn" data-act="off" data-v="-1" aria-label="Periodo precedente">‹</button>' +
    '<b>' + esc(P.title) + '</b><button type="button" class="t-btn" data-act="off" data-v="1" aria-label="Periodo successivo"' + (ui.off >= 0 ? ' disabled' : '') + '>›</button></div>';
  var bars = '<div class="t-bars' + (P.items.length > 12 ? ' many' : '') + '">' + P.items.map(function (it, k) {
    var s = sums[k], fut = it.a > t, hpc = s.days ? Math.max(2, s.min / max * 100) : 0;
    return '<button type="button" class="t-bar' + (fut ? ' fut' : '') + (ui.bar === k ? ' sel' : '') + '" data-act="bar" data-v="' + k + '"' +
      ' aria-label="' + esc(it.long) + ': ' + (s.days ? fDur(s.min) : 'nessun dato') + '"><em><i style="height:' + hpc.toFixed(1) + '%"></i></em><span>' + it.label + '</span></button>';
  }).join('') + '</div>';
  var rd;
  if (ui.bar >= 0 && ui.bar < P.items.length) {
    var it = P.items[ui.bar], s = sums[ui.bar], x = it.month ? null : dayRec(it.a);
    rd = '<b>' + esc(it.long) + '</b> · ' + (!s.days ? 'nessun dato' :
      (s.min < 0.5 ? 'caldaia mai accesa' : 'caldaia accesa ' + fDur(s.min) + (it.month ? ' (' + fDur(s.min / s.days) + ' al giorno)' : '')) +
      ' · ' + s.n + (s.n === 1 ? ' accensione' : ' accensioni') +
      (it.month ? (s.me != null ? ' · media ' + fDeg(s.me) : '') : x && x.lo != null ? ' · ' + fDeg(x.lo) + ' / ' + fDeg(x.me) + ' / ' + fDeg(x.hi) : ''));
  } else {
    rd = 'Tocca una barra per i dettagli.';
  }
  var h = '<div class="t-card"><h2>Storico</h2>' + seg + nav + bars + '<div class="t-read">' + rd + '</div>';
  if (!S.today || S.today.p < 0) h += '<p class="t-note">Ancora nessun giorno registrato.</p>';
  else if (!tot.loaded || !prev.loaded) h += '<p class="t-note">Carico i giorni dalla centralina…</p>';
  h += '</div><div class="t-stats t-four">' +
    '<div><small>Caldaia accesa</small><b>' + fDur(tot.min) + '</b></div>' +
    '<div><small>Al giorno</small><b>' + (tot.days ? fDur(tot.min / tot.days) : '--') + '</b></div>' +
    '<div><small>Accensioni</small><b>' + tot.n + '</b></div>' +
    '<div><small>Media in casa</small><b>' + fDeg(tot.me) + '</b></div></div>';
  var full = sumRange(P.a, Math.min(P.b, t - 1));   // giorni finiti: oggi non è ancora completo
  // confronto solo se il periodo prima è registrato quasi tutto (all'inizio dello storico non lo è)
  if (full.days && prev.days >= 0.8 * (Q.b - Q.a + 1) && prev.min > 0) {
    var dlt = Math.round(((full.min / full.days) / (prev.min / prev.days) - 1) * 100);
    h += '<p class="t-note">Rispetto a ' + PREV[ui.per] + ': ' + (dlt > 0 ? '+' : dlt < 0 ? '−' : '') + Math.abs(dlt) + ' % di ore al giorno' +
      ' (' + fDur(full.min / full.days) + ' contro ' + fDur(prev.min / prev.days) + (P.b >= t ? ', oggi escluso' : '') + ').</p>';
  }
  h += '<div class="t-card"><h2>Scarica i dati</h2><p class="t-note">Un file CSV (si apre con Excel) con tutti i giorni salvati e gli ultimi 7 giorni, un punto ogni 10 minuti.</p>' +
    '<button type="button" class="t-btn" data-act="csv"' + (ui.csv ? ' disabled' : '') + '>' + (ui.csv ? 'Preparo il file…' : 'Scarica dati (CSV)') + '</button>' +
    '<p class="t-note">La centralina tiene un riassunto al giorno per circa 10 anni (salvato a mezzanotte) e salva la giornata in corso ogni 15 minuti.</p></div>';
  return h;
}
function downloadCsv() {
  var t = todayNum(), p = S.today && S.today.p >= 0 ? S.today.p : t, fine = Date.now() + 120000;
  ui.csv = true; render(true);
  (function wait() {
    needDays(p, t);
    if (!sumRange(p, t).loaded && Date.now() < fine) { setTimeout(wait, 400); return; }
    var num = function (v, dec) { return v == null ? '' : (+v).toFixed(dec).replace('.', ','); };
    var ymd = function (dt) { return dt.getFullYear() + '-' + pad(dt.getMonth() + 1) + '-' + pad(dt.getDate()); };
    var L = ['Data;Caldaia accesa (min);Caldaia accesa (ore);Accensioni;Minima (°C);Media (°C);Massima (°C)'], miss = 0;
    for (var d = p; d <= t; d++) {
      var r = dayRec(d);
      if (r === undefined) miss++;
      if (!r) continue;
      L.push([ymd(ddate(d)), Math.round(r.m), num(r.m / 60, 2), r.n, num(r.lo, 1), num(r.me, 1), num(r.hi, 1)].join(';'));
    }
    L.push('', 'Ultimi 7 giorni (un punto ogni 10 minuti)', 'Ora;Temperatura (°C);Impostata (°C);Caldaia accesa');
    histPoints(168).forEach(function (q) {
      var dt = new Date(q.ts);
      L.push([ymd(dt) + ' ' + fClock(q.ts), num(q.t, 1), num(q.s, 1), q.h ? 1 : 0].join(';'));
    });
    var blob = new Blob(['﻿' + L.join('\r\n') + '\r\n'], { type: 'text/csv;charset=utf-8' });
    var a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = 'termostato-' + ymd(new Date()) + '.csv';
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(function () { URL.revokeObjectURL(a.href); }, 10000);
    ui.csv = false; render(true);
    toast(miss ? 'File salvato, ma ' + miss + ' giorni non sono arrivati dalla centralina' : 'File salvato');
  })();
}

function mountChart() {
  var fig = document.getElementById('t-fig');
  if (ui.ro) ui.ro.disconnect();
  if (!fig) return;
  ui.ro = new ResizeObserver(function () { drawChart(fig); });
  ui.ro.observe(fig);
  function pick(ev) {
    var g = fig._g; if (!g) return;
    var r = fig.getBoundingClientRect(), x = ev.clientX - r.left, best = 0;
    g.pts.forEach(function (p, i) { if (Math.abs(g.x(p.ts) - x) < Math.abs(g.x(g.pts[best].ts) - x)) best = i; });
    showPoint(fig, best);
  }
  fig.addEventListener('pointerdown', function (ev) { ui.scrub = true; pick(ev); });
  fig.addEventListener('pointermove', function (ev) { if (ui.scrub || ev.pointerType === 'mouse') pick(ev); });
  function end() { ui.scrub = false; showPoint(fig, -1); }
  fig.addEventListener('pointerup', end);
  fig.addEventListener('pointercancel', end);
  fig.addEventListener('pointerleave', end);
}
function showPoint(fig, i) {
  var g = fig._g, cur = fig.querySelector('.cur'), rd = document.getElementById('t-read');
  if (!g || !cur) return;
  var last = i < 0; if (last) i = g.pts.length - 1;
  var p = g.pts[i];
  cur.setAttribute('transform', 'translate(' + g.x(p.ts).toFixed(1) + ',0)');
  cur.querySelector('circle').setAttribute('cy', p.t == null ? -99 : g.y(p.t).toFixed(1));
  cur.style.opacity = last ? 0 : 1;
  if (rd) rd.innerHTML = readout(p, last);
}
function drawChart(fig) {
  var pts = histPoints(ui.range);
  var W = fig.clientWidth, H = fig.clientHeight;
  if (!W || pts.length < 2) return;
  var L = 30, R = 8, T = 8, B = 22, step = S.history.step * 1000;
  var t1 = pts[pts.length - 1].ts, t0 = t1 - ui.range * 3600000;
  var vals = [];
  pts.forEach(function (p) { if (p.t != null) vals.push(p.t); if (p.s != null) vals.push(p.s); });
  var lo = Math.floor(Math.min.apply(null, vals) - 0.3), hi = Math.ceil(Math.max.apply(null, vals) + 0.3);
  if (hi - lo < 3) { lo -= 1; hi = lo + 4; }
  var x = function (ts) { return L + (ts - t0) / (t1 - t0) * (W - L - R); };
  var y = function (v) { return T + (hi - v) / (hi - lo) * (H - T - B); };
  var h = '';
  /* fasce con caldaia accesa */
  for (var i = 0; i < pts.length; i++) {
    if (!pts[i].h) continue;
    var j = i; while (j + 1 < pts.length && pts[j + 1].h) j++;
    var xa = Math.max(L, x(pts[i].ts - step / 2)), xb = Math.min(W - R, x(pts[j].ts + step / 2));
    h += '<rect class="bd" x="' + xa.toFixed(1) + '" y="' + T + '" width="' + Math.max(1, xb - xa).toFixed(1) + '" height="' + (H - T - B) + '"/>';
    i = j;
  }
  /* griglia e scale */
  var ys = hi - lo > 8 ? 2 : 1;
  for (var v = lo; v <= hi; v += ys) {
    h += '<line class="gl" x1="' + L + '" x2="' + (W - R) + '" y1="' + y(v).toFixed(1) + '" y2="' + y(v).toFixed(1) + '"/>' +
      '<text x="' + (L - 6) + '" y="' + (y(v) + 4).toFixed(1) + '" text-anchor="end">' + v + '°</text>';
  }
  /* asse del tempo: ore fino a 24 h; oltre, una riga a mezzanotte con il giorno (e una senza scritta
     a mezzogiorno per 3 giorni) */
  var hs = ui.range <= 6 ? 1 : ui.range <= 12 ? 2 : ui.range <= 24 ? 4 : 12;
  if (W < 340 && hs < 4) hs *= 2;
  var d0 = new Date(t0); d0.setMinutes(0, 0, 0);
  for (var tt = d0.getTime() + 3600000; tt < t1; tt += 3600000) {
    var dt = new Date(tt), hh = dt.getHours();
    if (hh % hs) continue;
    var lbl = ui.range <= 24 ? pad(hh) + ':00' :
      hh === 0 ? dt.toLocaleDateString('it-IT', { weekday: 'short' }) + (ui.range <= 72 ? ' ' + dt.getDate() : '') : '';
    if (ui.range > 72 && hh !== 0) continue;
    h += '<line class="gl v" x1="' + x(tt).toFixed(1) + '" x2="' + x(tt).toFixed(1) + '" y1="' + T + '" y2="' + (H - B) + '"/>' +
      (lbl ? '<text x="' + x(tt).toFixed(1) + '" y="' + (H - 6) + '" text-anchor="middle">' + lbl + '</text>' : '');
  }
  /* impostata (a gradini) e temperatura */
  var ds = '', ln = '', pen = false, pen2 = false;
  pts.forEach(function (p, k) {
    if (p.s == null) pen = false;
    else { var px = x(p.ts).toFixed(1), py = y(p.s).toFixed(1); ds += pen ? 'H' + px + 'V' + py : 'M' + px + ' ' + py; pen = true; }
    if (p.t == null) pen2 = false;
    else { ln += (pen2 ? 'L' : 'M') + x(p.ts).toFixed(1) + ' ' + y(p.t).toFixed(1); pen2 = true; }
  });
  h += '<path class="ds" d="' + ds + '"/><path class="ln" d="' + ln + '"/>';
  var lp = pts[pts.length - 1];
  if (lp.t != null) h += '<circle class="dot" cx="' + x(lp.ts).toFixed(1) + '" cy="' + y(lp.t).toFixed(1) + '" r="4"/>';
  h += '<g class="cur" style="opacity:0"><line x1="0" x2="0" y1="' + T + '" y2="' + (H - B) + '"/><circle r="5" cy="-99"/></g>';
  fig.innerHTML = '<svg width="' + W + '" height="' + H + '" aria-hidden="true">' + h + '</svg>';
  fig._g = { pts: pts, x: x, y: y };
}

/* ---------- disegno ---------- */
var TABS = [['casa', 'Casa'], ['programma', 'Programma'], ['analisi', 'Analisi'], ['vacanza', 'Vacanza'], ['impostazioni', 'Impostazioni']];
function render(force) {
  if (!S) return;
  var ae = document.activeElement;
  if (!force && (ui.pressing || (ae && main.contains(ae) && ae.tagName === 'INPUT'))) { ui.dirty = true; return; }
  ui.dirty = false;
  var v = { casa: viewCasa, programma: viewProgramma, analisi: viewAnalisi, vacanza: viewVacanza, impostazioni: viewImpostazioni }[ui.tab];
  var html = v();
  if (html !== ui.lastHtml) { ui.lastHtml = html; main.innerHTML = html; if (ui.tab === 'analisi') mountChart(); }
  root.querySelector('.t-conn').className = 't-conn' + (S.connected ? '' : ' off');
  root.querySelector('.t-conn span').textContent = S.connected ? (S.timeOk ? fClock(S.now) : 'collegato') : 'non collegato';
}
function renderNav() {
  root.querySelector('.t-nav').innerHTML = TABS.map(function (t) {
    return '<button type="button" data-act="tab" data-v="' + t[0] + '"' + (ui.tab === t[0] ? ' aria-current="page"' : '') + '>' + icon(t[0]) + t[1] + '</button>';
  }).join('');
}

/* ---------- azioni ---------- */
function onClick(ev) {
  var b = ev.target.closest('[data-act]');
  ui.pressing = false;
  if (!b || b.disabled || !S) return;
  var act = b.getAttribute('data-act'), v = b.getAttribute('data-v'), i = +b.getAttribute('data-i');
  if (act === 'tab') { ui.tab = v; renderNav(); render(true); window.scrollTo(0, 0); }
  else if (act === 'mode') { send('mode', v); }
  else if (act === 'adj') {
    var d = +b.getAttribute('data-d') * 0.5;
    if (S.mode === 'manuale') setPend('man', clampT(pv('man', S.manualSet) + d), function (x) { send('manual', x); });
    else if (S.mode === 'auto') {
      var tg = target(S), base = pv('ovr', tg.src === 'temp' ? S.override.temp : tg.t);
      setPend('ovr', clampT(base + d), function (x) { send('override', x); });
    }
  }
  else if (act === 'resume') { delete pend.ovr; send('cancelOverride'); }
  else if (act === 'step') {
    var key = b.getAttribute('data-key'), nv = clampStep(key, val(key) + (+b.getAttribute('data-d')) * SPEC[key].step);
    if (key === 'acc.temp') { ui.later.temp = nv; renderSheet(); }
    else if (SPEC[key].local) { ui.vacTemp = nv; render(true); }
    else setPend(key, nv, function (x) { send('set', { key: key, value: x }); });
  }
  else if (act === 'edit') openEdit(+b.getAttribute('data-day'));
  else if (act === 'lvl') { ui.edit.slots[i].l = v; renderSheet(); }
  else if (act === 'del') { ui.edit.slots.splice(i, 1); renderSheet(); }
  else if (act === 'add') {
    var s = ui.edit.slots, last = s[s.length - 1];
    s.push({ m: Math.min(1425, last.m + 60), l: last.l === 'G' ? 'N' : 'G' }); renderSheet();
  }
  else if (act === 'copy') { var dd = b.getAttribute('data-day'); ui.edit.copy[dd] = !ui.edit.copy[dd]; renderSheet(); }
  else if (act === 'copyset') {
    ui.edit.copy = {};
    (v ? v.split(',') : []).forEach(function (x) { if (+x !== ui.edit.day) ui.edit.copy[x] = true; });
    renderSheet();
  }
  else if (act === 'close') { ui.edit = null; ui.later = null; renderSheet(); }
  else if (act === 'later') openLater();
  else if (act === 'latertra') { ui.later.tra = +v; ui.later.alle = ''; renderSheet(); }
  else if (act === 'laterok') {
    var at = laterAt(), lt = ui.later.temp;
    send('schedule', { at: at, temp: lt });
    ui.later = null; renderSheet();
    toast(cap(fWhen(at)) + ' passa a Manuale ' + fDeg(lt));
  }
  else if (act === 'laterno') { send('cancelSchedule'); toast('Accensione programmata tolta'); }
  else if (act === 'save') saveEdit();
  else if (act === 'vacq') { ui.vacUntil = quick(+v); render(true); }
  else if (act === 'startvac') { send('vacation', { until: ui.vacUntil, temp: ui.vacTemp }); toast('Vacanza attivata'); }
  else if (act === 'endvac') { send('endVacation'); ui.vacUntil = null; toast('Bentornato: programma automatico'); }
  else if (act === 'range') { ui.range = +v; render(true); }
  else if (act === 'per') { ui.per = v; ui.off = 0; ui.bar = -1; render(true); }
  else if (act === 'off') { ui.off = Math.min(0, ui.off + +v); ui.bar = -1; render(true); }
  else if (act === 'bar') { ui.bar = ui.bar === +v ? -1 : +v; render(true); }
  else if (act === 'csv') { if (!ui.csv) downloadCsv(); }
  else if (act === 'tg') { S.tgOn = v === '1'; render(true); send('tg', v === '1'); }
  else if (act === 'tgcmd') { S.tgCmd = v === '1'; render(true); send('tgCmd', v === '1'); }
  else if (act === 'tgtest') { send('tgTest'); toast('Messaggio di prova in partenza'); }
  else if (act === 'tgrecap') { send('tgRecap'); toast('Riepilogo in partenza'); }
  else if (backend && backend.onAction) backend.onAction(act, v);
}
function clampT(t) { return Math.min(30, Math.max(5, Math.round(t * 2) / 2)); }
function onChange(ev) {
  var t = ev.target, act = t.getAttribute('data-act');
  if (act === 'time' && ui.edit) {
    var p = t.value.split(':'); if (p.length < 2) return;
    ui.edit.slots[+t.getAttribute('data-i')].m = Math.round((+p[0] * 60 + +p[1]) / 15) * 15 % 1440;
    renderSheet();
  } else if (act === 'lateralle' && ui.later) {
    ui.later.alle = t.value;
    renderSheet();
  } else if (act === 'vacuntil') {
    var ts = new Date(t.value).getTime(); if (!isNaN(ts)) ui.vacUntil = ts;
    t.blur(); render();
  }
}

/* ---------- avvio ---------- */
function start() {
  /* nel firmware la pagina standard di ESPHome viene sostituita */
  document.title = 'Termostato';
  Array.prototype.slice.call(document.querySelectorAll('esp-app')).forEach(function (el) { el.remove(); });
  root = document.createElement('div'); root.className = 't-app';
  root.innerHTML = '<header class="t-head"><h1>Termostato</h1><div class="t-conn off"><i></i><span>collegamento…</span></div></header>' +
    '<main id="t-main"><p class="t-note">Collegamento alla centralina…</p></main><nav class="t-nav" aria-label="Sezioni"></nav>';
  sheet = document.createElement('div'); sheet.className = 't-sheet'; sheet.hidden = true;
  document.body.appendChild(root); document.body.appendChild(sheet);
  main = root.querySelector('#t-main');
  renderNav();
  document.addEventListener('click', onClick);
  document.addEventListener('change', onChange);
  sheet.addEventListener('click', function (e) { if (e.target === sheet) { ui.edit = null; ui.later = null; renderSheet(); } });
  document.addEventListener('keydown', function (e) { if (e.key === 'Escape' && ui.edit) { ui.edit = null; renderSheet(); } });
  main.addEventListener('pointerdown', function () { ui.pressing = true; });
  document.addEventListener('pointerup', function () { ui.pressing = false; if (ui.dirty) setTimeout(render, 0); });
  document.addEventListener('pointercancel', function () { ui.pressing = false; });
  main.addEventListener('focusout', function () { if (ui.dirty) setTimeout(render, 0); });

  backend = window.TermostatoBackend || esphome();   // anteprima: simulazione.js; centralina: ESPHome
  backend.connect(function (st) { S = st; render(); });
}

/* ---------- collegamento a ESPHome (web_server v3) ----------
   Stati: EventSource su /events, eventi "state" con id "dominio/Nome entità" (nomi dello YAML).
   Comandi: POST /dominio/Nome/azione con corpo form (value= / option=). */
function esphome() {
  var st = {
    temp: null, hum: null, batt: null, lastSeen: null, bleRssi: null, heating: false, mode: 'auto',
    manualSet: 20, override: null, levels: { G: 20.5, R: 18, N: 17 }, program: '', vacanza: { until: 0, temp: 12 },
    sched: { at: 0, temp: 21 }, settings: { ist: 0.3, maxOn: 4, timeout: 5, riserva: 17 }, timeOk: false, now: Date.now(), fault: null,
    diag: {}, connected: false, history: null, today: null, tg: null, tgOn: false, tgCmd: false
  };
  var MODE_IN = { Automatico: 'auto', Manuale: 'manuale', Spento: 'spento', Vacanza: 'vacanza' };
  var MODE_OUT = { auto: 'Automatico', manuale: 'Manuale', spento: 'Spento', vacanza: 'Vacanza' };
  var NUM = {   // number: dove va nello stato · chiave del comando 'set'
    'Giorno': ['levels', 'G', 'lv.G'], 'Ridotta': ['levels', 'R', 'lv.R'], 'Notte': ['levels', 'N', 'lv.N'],
    'Differenziale': ['settings', 'ist', 'set.ist'], 'Tempo massimo acceso': ['settings', 'maxOn', 'set.maxOn'],
    'Termometro muto dopo': ['settings', 'timeout', 'set.timeout'], 'Temperatura senza ora': ['settings', 'riserva', 'set.riserva'],
    'Temperatura vacanza': ['vacanza', 'temp']
  };
  var SENS = {
    'Temperatura': function (v) { st.temp = v; }, 'Umidità': function (v) { st.hum = v; },
    'Batteria termometro': function (v) { st.batt = v; }, 'Segnale termometro': function (v) { st.bleRssi = v; },
    'Segnale Wi-Fi': function (v) { st.diag.wifi = v; }, 'In funzione da': function (v) { st.diag.uptime = v; },
    'Memoria libera': function (v) { st.diag.heap = v; }, 'Blocco libero più grande': function (v) { st.diag.block = v; }
  };
  var cb, es, last = 0, ready = false, queued = false;

  function num(v) { var x = parseFloat(v); return isFinite(x) ? x : null; }
  function localTs(txt) {   // "2026-12-24 18:00:00" (ora locale della centralina)
    var p = String(txt).split(/[- :]/).map(Number);
    return p.length < 6 || !p[0] ? 0 : new Date(p[0], p[1] - 1, p[2], p[3], p[4], p[5]).getTime();
  }
  function localTxt(ts) {
    var d = new Date(ts);
    return d.getFullYear() + '-' + pad(d.getMonth() + 1) + '-' + pad(d.getDate()) + ' ' + pad(d.getHours()) + ':' + pad(d.getMinutes()) + ':00';
  }
  function history(txt) {
    var p = String(txt).split(';');
    if (p.length < 3) return null;
    var A = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
    var c = function (i) { return A.indexOf(p[2][i]) * 64 + A.indexOf(p[2][i + 1]); };
    var H = { step: +p[0] || 600, end: +p[1] ? +p[1] * 1000 : Date.now(), t: [], s: [], h: [] };
    for (var i = 0; i + 4 <= p[2].length; i += 4) {
      var t = c(i), r = c(i + 2);
      H.t.push(t === 4095 ? null : (t - 100) / 10);
      H.s.push(r >> 1 === 2047 ? null : ((r >> 1) - 100) / 10);
      H.h.push(r & 1);
    }
    return H;
  }
  function stato(txt) {
    var j; try { j = JSON.parse(txt); } catch (e) { return; }
    var now = Date.now();
    st.mode = j.m || st.mode;
    st.timeOk = !!j.o;
    st.lastSeen = j.a >= 0 ? now - j.a * 1000 : null;
    st.override = j.f === 'temp' && j.r != null ? { temp: j.r, until: now + (j.tr || 0) * 1000 } : null;
    st.fault = j.g ? { code: j.g } : null;
    ready = true;
  }
  function apply(d) {
    var id = String(d.id || ''), k = id.indexOf('/'), dom = id.slice(0, k), name = id.slice(k + 1), v = d.value;
    if (name.indexOf('Prova ') === 0) st.banco = true;   // entità che esistono solo nel firmware di banco
    if (dom === 'sensor' && SENS[name]) SENS[name](num(v));
    else if (dom === 'binary_sensor' && name === 'Caldaia accesa') st.heating = !!v;
    else if (dom === 'text_sensor') {
      if (name === 'Stato') stato(v);
      else if (name === 'Storico') st.history = history(v);
      else if (name === 'Oggi') { try { st.today = JSON.parse(v); } catch (x) { st.today = null; } }
      else if (name === 'Giorni') daysGot(v);
      else if (name === 'Indirizzo IP') st.diag.ip = v;
      else if (name === 'Rete Wi-Fi') st.diag.net = v ? 'casa' : 'riserva';
      else if (name === 'Versione') st.diag.version = v;
      else if (name === 'Telegram') { try { st.tg = JSON.parse(v); } catch (x) { st.tg = null; } }
    }
    else if (dom === 'switch' && name === 'Notifiche Telegram') st.tgOn = !!v;
    else if (dom === 'switch' && name === 'Comandi da Telegram') st.tgCmd = !!v;
    else if (dom === 'select' && name === 'Modalità') st.mode = MODE_IN[v] || st.mode;
    else if (dom === 'text' && name === 'Programma') st.program = v;
    else if (dom === 'datetime' && name === 'Fine vacanza') st.vacanza.until = localTs(v);
    else if (dom === 'datetime' && name === 'Accensione programmata') st.sched.at = localTs(v);
    else if (dom === 'number' && name === 'Temperatura programmata') { if (num(v) != null) st.sched.temp = num(v); }
    else if (dom === 'number' && name === 'Manuale') { if (num(v) != null) st.manualSet = num(v); }
    else if (dom === 'number' && NUM[name]) { if (num(v) != null) st[NUM[name][0]][NUM[name][1]] = num(v); }
  }
  function emit() {   // un solo disegno per raffica di eventi
    if (queued || !cb || !ready) return;
    queued = true;
    setTimeout(function () { queued = false; st.now = Date.now(); cb(st); }, 30);
  }
  function open() {
    if (es) es.close();
    es = new EventSource('/events');
    last = Date.now();
    es.addEventListener('ping', function () { last = Date.now(); st.connected = true; emit(); });
    es.addEventListener('state', function (e) {
      last = Date.now(); st.connected = true;
      try { apply(JSON.parse(e.data)); } catch (x) { return; }
      emit();
    });
    es.onerror = function () { st.connected = false; emit(); };
  }
  /* ESPHome manda un ping ogni 10 s: senza notizie per 25 s la connessione è morta, si riapre */
  setInterval(function () {
    if (Date.now() - last > 25000) { st.connected = false; emit(); open(); }
    else emit();   // aggiorna orologio, «ultimo dato» e tempo rimasto della temporanea
  }, 5000);

  function post(dom, name, action, args) {
    return fetch('/' + dom + '/' + encodeURIComponent(name) + '/' + action, {
      method: 'POST', body: new URLSearchParams(args || {}), credentials: 'same-origin'
    }).then(function (r) { if (!r.ok) throw new Error(r.status); return true; })
      .catch(function () { toast('Comando non arrivato alla centralina'); return false; });
  }
  function setNum(name, v) { return post('number', name, 'set', { value: String(v) }); }

  /* Giorni salvati: si chiede un blocco con «Blocco giorni» e la risposta arriva in «Giorni»
     (che inizia con l'indice). Una richiesta alla volta; senza risposta in 4 s si richiede (3 volte). */
  var dq = [], dw = null;
  function daysNext() {
    if (dw || !dq.length) return;
    dw = dq.shift();
    dw.tries = 0;
    daysAsk();
  }
  function daysAsk() {
    var w = dw;
    w.tries++;
    fetch('/number/' + encodeURIComponent('Blocco giorni') + '/set', {
      method: 'POST', body: new URLSearchParams({ value: String(w.k) }), credentials: 'same-origin'
    }).catch(function () {});
    clearTimeout(w.timer);
    w.timer = setTimeout(function () {
      if (dw !== w) return;
      if (w.tries < 3) { daysAsk(); return; }
      dw = null; w.res(null); daysNext();
    }, 4000);
  }
  function daysGot(txt) {
    var g = decodeDays(txt);
    if (!g || !dw || g.idx !== dw.k) return;
    var w = dw;
    clearTimeout(w.timer);
    dw = null;
    w.res(g.days);
    daysNext();
  }
  function setMode(m) { return post('select', 'Modalità', 'set', { option: MODE_OUT[m] }); }

  return {
    connect: function (f) { cb = f; open(); },
    days: function (k) { return new Promise(function (res) { dq.push({ k: k, res: res }); daysNext(); }); },
    send: function (cmd, a) {
      if (cmd === 'mode') setMode(a);
      else if (cmd === 'manual') setNum('Manuale', a);
      else if (cmd === 'override') setNum('Temporanea', a);
      else if (cmd === 'cancelOverride') post('button', 'Riprendi programma', 'press');
      else if (cmd === 'program') post('text', 'Programma', 'set', { value: a });
      else if (cmd === 'set') {
        for (var n in NUM) if (NUM[n][2] === a.key) setNum(n, a.value);
      }
      else if (cmd === 'vacation')   // in ordine: prima temperatura e fine, poi la modalità (si ferma al primo errore)
        setNum('Temperatura vacanza', a.temp)
          .then(function (ok) { return ok && post('datetime', 'Fine vacanza', 'set', { value: localTxt(a.until) }); })
          .then(function (ok) { return ok && setMode('vacanza'); });
      else if (cmd === 'endVacation') setMode('auto');
      else if (cmd === 'schedule')   // prima la temperatura, poi l'ora (si ferma al primo errore)
        setNum('Temperatura programmata', a.temp)
          .then(function (ok) { return ok && post('datetime', 'Accensione programmata', 'set', { value: localTxt(a.at) }); });
      else if (cmd === 'cancelSchedule') post('button', 'Annulla accensione programmata', 'press');
      else if (cmd === 'tg') post('switch', 'Notifiche Telegram', a ? 'turn_on' : 'turn_off');
      else if (cmd === 'tgCmd') post('switch', 'Comandi da Telegram', a ? 'turn_on' : 'turn_off');
      else if (cmd === 'tgTest') post('button', 'Messaggio di prova Telegram', 'press');
      else if (cmd === 'tgRecap') post('button', 'Invia riepilogo Telegram', 'press');
    }
  };
}

window.Termostato = { parseProgram: parseProgram, serialize: serialize, normalize: normalize, target: target, levelAt: levelAt, decodeDays: decodeDays };
if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start); else setTimeout(start, 0);
})();
