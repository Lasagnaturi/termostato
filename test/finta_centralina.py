r"""Finta centralina: risponde come il web_server v3 di ESPHome del firmware vero, per provare la
pagina sul PC senza hardware. Solo libreria standard di Python.

    .\strumenti.ps1 finta        poi http://localhost:8080

Riproduce (vedi esphome/components/web_server/web_server.cpp):
  GET  /                      pagina d'avvio con /0.css e /0.js (i nostri file in web/)
  GET  /events                eventi "ping" e "state" {"id":"sensor/Temperatura","value":..,"state":..}
  POST /{dominio}/{nome}/{azione}   corpo application/x-www-form-urlencoded (value= / option=)
Comandi della simulazione (non esistono sul dispositivo vero):
  POST /finta/muto  /finta/ora  /finta/scala   accendono e spengono il guasto corrispondente.

La regolazione qui è una copia semplificata di firmware/termostato_logica.h: serve a muovere i
numeri; la logica vera si prova con test/test_logica.cpp.
"""

from __future__ import annotations

import json
import math
import queue
import random
import sys
import threading
import time
from datetime import datetime, timedelta
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

RADICE = Path(__file__).resolve().parent.parent
WEB = RADICE / "web"
PORTA = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
PASSO_STORICO = 300
B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
MODI = {"Automatico": "auto", "Manuale": "manuale", "Spento": "spento", "Vacanza": "vacanza"}
PREDEFINITO = (
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|"
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0800G2300N|0000N0800G2230N"
)
NUMERI = {  # nome: (minimo, massimo, passo, valore, unità)
    "Giorno": (5, 30, 0.5, 20.5, "°C"),
    "Ridotta": (5, 30, 0.5, 18.0, "°C"),
    "Notte": (5, 30, 0.5, 17.0, "°C"),
    "Manuale": (5, 30, 0.5, 20.0, "°C"),
    "Temperatura vacanza": (5, 20, 0.5, 12.0, "°C"),
    "Differenziale": (0.1, 1, 0.1, 0.3, "°C"),
    "Tempo massimo acceso": (0, 8, 1, 4.0, "h"),
    "Termometro muto dopo": (2, 30, 1, 5.0, "min"),
    "Temperatura senza ora": (5, 25, 0.5, 17.0, "°C"),
}


def leggi_programma(testo: str):
    giorni = testo.split("|")
    if len(giorni) != 7:
        return None
    out = []
    for g in giorni:
        if not g or len(g) % 5 or len(g) > 30:
            return None
        fasce = []
        for i in range(0, len(g), 5):
            h, m, l = int(g[i : i + 2]), int(g[i + 2 : i + 4]), g[i + 4]
            if h > 23 or m > 59 or l not in "GRN":
                return None
            minuto = h * 60 + m
            if (not fasce and minuto != 0) or (fasce and minuto <= fasce[-1][0]):
                return None
            fasce.append((minuto, l))
        out.append(fasce)
    return out


class Centralina:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.clienti: list[queue.Queue] = []
        self.avvio = time.monotonic()
        self.num = {k: v[3] for k, v in NUMERI.items()}
        self.modo = "Automatico"
        self.programma = PREDEFINITO
        self.prog = leggi_programma(PREDEFINITO)
        self.fine_vacanza = datetime(2026, 1, 1)
        self.tmp: tuple[float, float] | None = None  # (temperatura, scadenza monotonic)
        self.rele = False
        self.acceso_da = 0.0
        self.blocco = False
        self.muto = self.senza_ora = self.scala = False
        self.ultimo_dato = time.monotonic()
        self.acceso_oggi = 2 * 3600 + 25 * 60
        self.temp, self.umid = 20.1, 54.0
        self.storico: list[tuple[float | None, float | None, bool]] = []
        self.storico_fine = 0
        self.ultimo_stato: dict = {}
        self._storico_finto()
        self.stati = self._tutti_gli_stati()

    # ------------------------------------------------------------ regolazione (copia semplificata)
    def _richiesta(self, adesso: datetime):
        m = MODI[self.modo]
        if m == "spento":
            return None, "", ""
        if m == "vacanza":
            return self.num["Temperatura vacanza"], "vacanza", ""
        if m == "manuale":
            return self.num["Manuale"], "manuale", ""
        if self.tmp:
            return self.tmp[0], "temp", ""
        if self.senza_ora:
            return self.num["Temperatura senza ora"], "riserva", ""
        giorno, minuto = adesso.weekday(), adesso.hour * 60 + adesso.minute
        livello = [l for (mm, l) in self.prog[giorno] if mm <= minuto][-1]
        return self.num[{"G": "Giorno", "R": "Ridotta", "N": "Notte"}[livello]], "prog", livello

    def regola(self) -> None:
        ora = time.monotonic()
        adesso = datetime.now()
        if self.tmp and ora >= self.tmp[1]:
            self.tmp = None
        if self.modo == "Vacanza" and not self.senza_ora and adesso >= self.fine_vacanza:
            self.modo = "Automatico"
        r, fonte, livello = self._richiesta(adesso)
        eta = ora - self.ultimo_dato
        guasto = ""
        if eta > self.num["Termometro muto dopo"] * 60:
            guasto = "muto"
        elif self.scala:
            guasto = "scala"
        vuole = self.rele
        if guasto or r is None:
            vuole = False
        elif self.blocco:
            vuole, guasto = False, "maxon"
        elif self.rele:
            vuole = self.temp < r
        else:
            vuole = self.temp < r - self.num["Differenziale"]
        if vuole and not self.rele:
            self.acceso_da = ora
        elif vuole and self.num["Tempo massimo acceso"] > 0 and ora - self.acceso_da >= self.num["Tempo massimo acceso"] * 3600:
            vuole, self.blocco, guasto = False, True, "maxon"
        self.rele = vuole
        tr = int(self.tmp[1] - ora) if self.tmp else 0
        self.ultimo_stato = {"m": MODI[self.modo], "f": fonte, "l": livello, "r": r, "g": guasto,
                             "c": int(vuole), "tr": max(0, tr), "o": int(not self.senza_ora), "a": int(eta)}

    def stato_testo(self) -> str:
        s = dict(self.ultimo_stato)
        s["r"] = None if s["r"] is None else round(s["r"], 1)
        return json.dumps(s, separators=(",", ":"))

    # ------------------------------------------------------------ storico (stesso formato del firmware)
    def _storico_finto(self) -> None:
        fine = int(time.time()) // PASSO_STORICO * PASSO_STORICO
        t, acceso = 17.4, False
        for i in range(288):
            d = datetime.fromtimestamp(fine - (287 - i) * PASSO_STORICO)
            livello = [l for (mm, l) in self.prog[d.weekday()] if mm <= d.hour * 60 + d.minute][-1]
            r = self.num[{"G": "Giorno", "R": "Ridotta", "N": "Notte"}[livello]]
            acceso = t < r - 0.3 or (acceso and t < r)
            t += (0.11 if acceso else -0.042) + (random.random() - 0.5) * 0.03
            self.storico.append((round(t, 1), r, acceso))
        self.storico_fine = fine
        self.temp = self.storico[-1][0]

    def storico_testo(self) -> str:
        def cod(v, nullo):
            return nullo if v is None else round(v * 10) + 100

        out = [f"{PASSO_STORICO};{self.storico_fine};"]
        for t, r, c in self.storico:
            for v in (cod(t, 4095), cod(r, 2047) * 2 + int(c)):
                out.append(B64[(v >> 6) & 63] + B64[v & 63])
        return "".join(out)

    # ------------------------------------------------------------ entità come le pubblica ESPHome
    def _tutti_gli_stati(self) -> dict[str, dict]:
        self.regola()
        s: dict[str, dict] = {}

        def sensore(nome, v, dec, um):
            stato = "NA" if v is None else f"{v:.{dec}f}{' ' + um if um else ''}"
            s[f"sensor/{nome}"] = {"value": v, "state": stato}

        def testo(dominio, nome, v):
            s[f"{dominio}/{nome}"] = {"value": v, "state": v}

        sensore("Temperatura", self.temp, 1, "°C")
        sensore("Umidità", round(self.umid), 0, "%")
        sensore("Batteria termometro", 86, 0, "%")
        sensore("Segnale termometro", -74, 0, "dBm")
        sensore("Segnale Wi-Fi", -63, 0, "dBm")
        sensore("In funzione da", int(time.monotonic() - self.avvio) + 2 * 86400, 0, "s")
        sensore("Memoria libera", 182000 + random.randint(-2000, 2000), 0, "B")
        sensore("Caldaia accesa oggi", self.acceso_oggi, 0, "s")
        s["binary_sensor/Caldaia accesa"] = {"value": self.rele, "state": "ON" if self.rele else "OFF"}
        testo("text_sensor", "Stato", self.stato_testo())
        testo("text_sensor", "Storico", self.storico_testo())
        testo("text_sensor", "Indirizzo IP", "192.168.1.57")
        testo("text_sensor", "Rete Wi-Fi", "" if self.senza_ora else "CasaMia")
        testo("text_sensor", "Versione", "2026.11.2 (finta centralina)")
        testo("select", "Modalità", self.modo)
        testo("text", "Programma", self.programma)
        testo("datetime", "Fine vacanza", self.fine_vacanza.strftime("%Y-%m-%d %H:%M:%S"))
        for nome, (mi, ma, passo, _, um) in NUMERI.items():
            dec = 1 if passo < 1 else 0
            val = f"{self.num[nome]:.{dec}f}"
            s[f"number/{nome}"] = {"value": val, "state": f"{val} {um}"}
        t = f"{self.tmp[0]:.1f}" if self.tmp else "NaN"
        s["number/Temporanea"] = {"value": t, "state": "NA" if not self.tmp else t}
        s["button/Riprendi programma"] = {}
        return s

    def pubblica(self) -> None:
        nuovi = self._tutti_gli_stati()
        for k, v in nuovi.items():
            if self.stati.get(k) != v:
                self.invia("state", {"id": k, **v})
        self.stati = nuovi

    def invia(self, evento: str, dati: dict) -> None:
        msg = f"event: {evento}\ndata: {json.dumps(dati, ensure_ascii=False)}\n\n".encode()
        for q in list(self.clienti):
            q.put(msg)

    # ------------------------------------------------------------ ciclo: casa che si scalda e si raffredda
    def ciclo(self) -> None:
        conta = 0
        while True:
            time.sleep(2)
            with self.lock:
                conta += 1
                if not self.muto and conta % 5 == 0:  # un dato ogni 10 s
                    self.temp = round(self.temp + (0.06 if self.rele else -0.025), 2)
                    self.umid = min(70, max(35, self.umid + random.random() - 0.5))
                    self.ultimo_dato = time.monotonic()
                if self.rele:
                    self.acceso_oggi += 2
                if time.time() - self.storico_fine >= PASSO_STORICO:
                    self.storico_fine += PASSO_STORICO
                    self.storico = self.storico[1:] + [
                        (None if self.muto else round(self.temp, 1), self.ultimo_stato.get("r"), self.rele)]
                self.pubblica()
                if conta % 5 == 0:
                    self.invia("ping", {"uptime": int(time.monotonic() - self.avvio)})

    # ------------------------------------------------------------ comandi
    def comando(self, dominio: str, nome: str, azione: str, arg: dict[str, str]) -> int:
        with self.lock:
            if dominio == "finta":
                if nome == "muto":
                    self.muto = not self.muto
                    self.ultimo_dato = time.monotonic() - (3600 if self.muto else 0)
                elif nome == "ora":
                    self.senza_ora = not self.senza_ora
                elif nome == "scala":
                    self.scala = not self.scala
                else:
                    return 404
            elif dominio == "select" and nome == "Modalità" and azione == "set":
                if arg.get("option") not in MODI:
                    return 404
                self.modo, self.tmp, self.blocco = arg["option"], None, False
            elif dominio == "number" and azione == "set" and (nome in NUMERI or nome == "Temporanea"):
                try:
                    v = float(arg.get("value", ""))
                except ValueError:
                    return 409
                if nome == "Temporanea":
                    if self.modo == "Automatico":
                        self.tmp = (v, time.monotonic() + 3600)
                else:
                    mi, ma, passo, _, _ = NUMERI[nome]
                    self.num[nome] = min(ma, max(mi, round(v / passo) * passo))
            elif dominio == "text" and nome == "Programma" and azione == "set":
                p = leggi_programma(arg.get("value", ""))
                if p:  # come il firmware: un programma non valido viene ignorato
                    self.programma, self.prog = arg["value"], p
            elif dominio == "datetime" and nome == "Fine vacanza" and azione == "set":
                try:
                    self.fine_vacanza = datetime.strptime(arg.get("value", ""), "%Y-%m-%d %H:%M:%S")
                except ValueError:
                    return 409
            elif dominio == "button" and nome == "Riprendi programma" and azione == "press":
                self.tmp = None
            else:
                return 404
            self.pubblica()
            return 200


C = Centralina()


class Gestore(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):  # una riga per comando, niente rumore per gli eventi
        if self.command == "POST":
            print(f"{self.command} {unquote(self.path)} → {args[1] if len(args) > 1 else ''}", flush=True)

    def _manda(self, codice: int, corpo: bytes = b"", tipo: str = "text/plain") -> None:
        self.send_response(codice)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(corpo)))
        self.end_headers()
        self.wfile.write(corpo)

    def do_GET(self) -> None:
        percorso = urlsplit(self.path).path
        if percorso == "/":
            # come build_index_html() di ESPHome con css_url/js_url vuoti
            html = ("<!DOCTYPE html><html><head><meta charset=UTF-8><link rel=icon href=data:>"
                    "<link rel=stylesheet href=/0.css></head><body><script type=module src=/0.js></script>"
                    "<esp-app></esp-app></body></html>")
            return self._manda(200, html.encode(), "text/html")
        if percorso == "/0.css":
            return self._manda(200, (WEB / "termostato.css").read_bytes(), "text/css")
        if percorso == "/0.js":
            return self._manda(200, (WEB / "termostato.js").read_bytes(), "text/javascript")
        if percorso == "/events":
            return self._eventi()
        id_ = unquote(percorso.strip("/"))
        with C.lock:
            if id_ in C.stati:
                return self._manda(200, json.dumps({"id": id_, **C.stati[id_]}).encode(), "application/json")
        self._manda(404)

    def _eventi(self) -> None:
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        q: queue.Queue = queue.Queue()
        with C.lock:
            config = {"title": "Termostato", "comment": "", "ota": False, "log": True, "lang": "en",
                      "uptime": int(time.monotonic() - C.avvio)}
            q.put(f"retry: 30000\nevent: ping\ndata: {json.dumps(config)}\n\n".encode())
            for k, v in C.stati.items():  # all'apertura: tutte le entità con i dettagli
                dominio, nome = k.split("/", 1)
                q.put(f"event: state\ndata: {json.dumps({'id': k, 'domain': dominio, 'name': nome, **v}, ensure_ascii=False)}\n\n".encode())
            C.clienti.append(q)
        try:
            while True:
                self.wfile.write(q.get())
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass
        finally:
            with C.lock:
                C.clienti.remove(q)

    def do_POST(self) -> None:
        u = urlsplit(self.path)
        lunghezza = int(self.headers.get("Content-Length") or 0)
        corpo = self.rfile.read(lunghezza).decode() if lunghezza else ""
        arg = {k: v[0] for k, v in parse_qs(u.query).items()}
        if "x-www-form-urlencoded" in (self.headers.get("Content-Type") or ""):
            arg.update({k: v[0] for k, v in parse_qs(corpo).items()})
        parti = [unquote(p) for p in u.path.strip("/").split("/")]
        if len(parti) == 2 and parti[0] == "finta":
            parti.append("")
        if len(parti) != 3:
            return self._manda(404)
        self._manda(C.comando(parti[0], parti[1], parti[2], arg))


def main() -> None:
    threading.Thread(target=C.ciclo, daemon=True).start()
    server = ThreadingHTTPServer(("127.0.0.1", PORTA), Gestore)
    server.daemon_threads = True
    print(f"Finta centralina su http://localhost:{PORTA}  (Ctrl+C per fermare)")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
