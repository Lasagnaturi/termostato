r"""Finta centralina: risponde come il web_server v3 di ESPHome del firmware vero, per provare la
pagina e gli scenari sul PC senza hardware. La regolazione è quella VERA: firmware/termostato_logica.h
compilata in test/ponte_logica.exe (lo fa .\strumenti.ps1 finta).

    .\strumenti.ps1 finta                 http://localhost:8080, come il firmware normale
    .\strumenti.ps1 finta --banco         con le entità «Prova …» del firmware di banco (firmware/banco.yaml)
    opzioni: --porta N   --wifi-s N (durata di «Prova Wi-Fi spento», 120 come sul banco)

Riproduce (vedi esphome/components/web_server/web_server.cpp):
  GET  /                      pagina d'avvio con /0.css e /0.js (i nostri file in web/)
  GET  /events                eventi "ping" e "state" {"id":"sensor/Temperatura","value":..,"state":..}
  GET  /{dominio}/{nome}      stato di un'entità
  POST /{dominio}/{nome}/{azione}   corpo application/x-www-form-urlencoded (value= / option=)
Scorciatoie per provare la pagina a mano (non esistono sul dispositivo vero):
  POST /finta/muto  /finta/ora  /finta/scala   accendono e spengono il guasto corrispondente.

Come il firmware di banco: il tempo della logica può essere accelerato e l'ora spostata (ora_ms() e
ora_logica() di termostato_globali.h), la temperatura iniettata passa dalla stessa strada del termometro.
La casa è simulata: si scalda di 1,5 °C/h con la caldaia accesa e si raffredda piano.
"""

from __future__ import annotations

import argparse
import json
import os
import queue
import random
import subprocess
import threading
import time
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit

RADICE = Path(__file__).resolve().parent.parent
WEB = RADICE / "web"
DIARIO = RADICE / "test" / "finta_diario.bin"  # «memoria permanente» del diario (ignorata da git)
PONTE = Path(os.environ.get("FINTA_PONTE") or RADICE / "test" / "ponte_logica.exe")  # per provare una logica modificata
PASSO_STORICO = 600  # come termo::Storico::PASSO_S
MASCHERA = 0xFFFFFFFF
MODI = ["Automatico", "Manuale", "Spento", "Vacanza"]
PREDEFINITO = (
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|"
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0800G2300N|0000N0800G2230N"
)
NUMERI = {  # nome: (minimo, massimo, passo, valore iniziale, unità, nome nel ponte) — come termostato.yaml
    "Giorno": (5, 30, 0.5, 20.5, "°C", "giorno"),
    "Ridotta": (5, 30, 0.5, 18.0, "°C", "ridotta"),
    "Notte": (5, 30, 0.5, 17.0, "°C", "notte"),
    "Manuale": (5, 30, 0.5, 20.0, "°C", "manuale"),
    "Temperatura vacanza": (5, 20, 0.5, 12.0, "°C", "vacanza"),
    "Differenziale": (0.1, 1, 0.1, 0.3, "°C", "isteresi"),
    "Tempo massimo acceso": (0, 8, 1, 4.0, "h", "max"),
    "Termometro muto dopo": (2, 30, 1, 5.0, "min", "muto"),
    "Temperatura senza ora": (5, 25, 0.5, 17.0, "°C", "riserva"),
}
PROVA_NUMERI = {  # come firmware/banco.yaml
    "Prova temperatura": (-20, 60, 0.1), "Prova rampa": (-20, 20, 0.1),
    "Prova rumore": (0, 1, 0.05), "Prova velocità": (1, 600, 1),
}


PILA = 86  # batteria del termometro finto (%)
CHAT = 12345  # chat «mia» della finta centralina (POST /finta/telegram usa questa se non se ne dà un'altra)
AZIONI = ["niente", "stato", "aiuto", "accendi", "automatico", "spento", "temporanea", "manuale_t",
          "non_ora", "fuori_limiti", "non_capito", "programmata", "annulla_programmata", "riepilogo"]  # come termo::Azione
NESSUNA = "2000-01-01 00:00:00"  # «Accensione programmata» vuota


def decimali(passo: float) -> int:
    return 0 if passo >= 1 else 1 if passo >= 0.1 else 2


class Ponte:
    """La logica vera, in un processo a parte (test/ponte_logica.cpp)."""

    def __init__(self) -> None:
        if not PONTE.exists():
            raise SystemExit(f"Manca {PONTE.name}: avviare con .\\strumenti.ps1 finta (lo compila)")
        self.p = subprocess.Popen([str(PONTE)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1,
                                  encoding="utf-8")  # i testi delle notifiche hanno accenti ed emoji

    def __call__(self, riga: str) -> str:
        self.p.stdin.write(riga + "\n")
        return self.p.stdout.readline().strip()

    def chiudi(self) -> None:
        self.p.kill()


class Prova:
    """Come struct Prova di termostato_globali.h."""

    def __init__(self) -> None:
        self.vel, self.reale0, self.virt0 = 1, 0, 0
        self.ora_finta, self.epoch0, self.epoch_ms = False, 0, 0
        self.senza_ora = False
        self.temp_finta, self.t, self.rampa_h, self.rumore, self.t_ms = False, float("nan"), 0.0, 0.0, 0
        self.muto = False
        self.ora_testo = ""


class Centralina:
    def __init__(self, banco: bool, wifi_s: int) -> None:
        self.banco, self.wifi_s = banco, wifi_s
        self.lock = threading.RLock()
        self.clienti: list[queue.Queue] = []
        # salvati in memoria (restore_value): sopravvivono al riavvio
        self.num = {k: v[3] for k, v in NUMERI.items()}
        self.modo = "Automatico"
        self.programma = PREDEFINITO
        self.fine_vacanza = "2026-01-01 00:00:00"
        self.acc_dt, self.acc_t = NESSUNA, 21.0  # accensione programmata (salvata)
        self.casa, self.umid = 19.6, 54.0
        self.offline_fino = 0.0
        self.riavvio_a = 0.0
        self.ponte: Ponte | None = None
        self.tg_attive = True             # switch Notifiche Telegram (salvato)
        self.tg_comandi = True            # switch Comandi da Telegram (salvato)
        self.tg_arrivo: list[dict] = []   # messaggi «scritti nella chat», presi al prossimo giro
        self.tg_inviati: list[str] = []   # messaggi «mandati a Telegram» (GET /finta/telegram)
        self.tg_n = 0
        self.tg_motivo = "è tornata la corrente"
        self.diario_nuovo = True          # alla prima accensione: 400 giorni passati inventati
        self.blocco_giorni, self.giorni_txt, self.oggi_txt, self.oggi_data = 0.0, "", "", None
        self._avvio()
        self._storico_finto()
        self.stati = self._tutti_gli_stati()

    # ------------------------------------------------------------ avvio (anche dopo «Prova riavvio»)
    def _avvio(self) -> None:
        if self.ponte:
            self.ponte.chiudi()
        self.ponte = Ponte()
        self.boot = time.monotonic()
        self.prova = Prova()
        for nome, v in NUMERI.items():
            self.ponte(f"imp {v[5]} {self.num[nome]}")
        self.ponte(f"prog {self.programma}")
        self.ponte(f"fine {self._epoch_locale(self.fine_vacanza)}")
        self.ponte(f"modo {MODI.index(self.modo)}")
        self.ponte(f"acc {self._epoch_locale(self.acc_dt)} {self.acc_t}")
        # notifiche: finte ma «configurate»; i messaggi si stampano invece di andare a Telegram
        self.ponte("tg_conf 1")
        self.ponte(f"tg_chat {CHAT}")
        self.ponte(f"tg_attive {int(self.tg_attive)}")
        self.ponte(f"tg_avvio {self.tg_motivo}")
        self.tg_motivo = "riavvio comandato o aggiornamento"
        if self.diario_nuovo:
            DIARIO.unlink(missing_ok=True)
        self.ponte(f"diario_avvio {DIARIO}")
        if self.diario_nuovo:
            oggi = (datetime.now().date() - datetime(1970, 1, 1).date()).days
            self.ponte(f"diario_finto {oggi} 400")
            self.diario_nuovo = False
        self.rele = False                 # restore_mode: ALWAYS_OFF
        self.lettura, self.letta, self.lettura_ms = False, float("nan"), 0
        self.temp_pubblicata: float | None = None
        self.stato_txt, self.tmp_attiva = "", False
        self.storico_txt = ""             # lo storico è in RAM: perso (il diario no)
        self.conta = 0
        self.regola()

    @staticmethod
    def _epoch_locale(testo: str) -> int:
        try:
            return int(datetime.strptime(testo, "%Y-%m-%d %H:%M:%S").timestamp())
        except ValueError:
            return 0

    # ------------------------------------------------------------ tempo, come termostato_globali.h
    def millis(self) -> int:
        return int((time.monotonic() - self.boot) * 1000) & MASCHERA

    def ora_ms(self) -> int:
        p = self.prova
        return (p.virt0 + ((self.millis() - p.reale0) & MASCHERA) * p.vel) & MASCHERA

    def prova_velocita(self, v: int) -> None:
        adesso = self.ora_ms()
        self.prova.reale0, self.prova.virt0, self.prova.vel = self.millis(), adesso, max(1, v)

    def ora_logica(self) -> tuple[bool, int]:
        p = self.prova
        if p.senza_ora:
            return False, 0
        if p.ora_finta:
            return True, p.epoch0 + ((self.ora_ms() - p.epoch_ms) & MASCHERA) // 1000
        return True, int(time.time())

    # ------------------------------------------------------------ termometro e regolazione
    def lettura_termometro(self, v: float, da_prova: bool = False) -> None:
        self.temp_pubblicata = v
        p = self.prova
        if p.muto or (p.temp_finta and not da_prova):  # termometro_accetta()
            return
        self.lettura, self.letta, self.lettura_ms = True, v, self.ora_ms()
        self.regola()

    def regola(self) -> None:
        valida, epoch = self.ora_logica()
        giorno = minuto = 0
        data = -1
        if valida:
            d = datetime.fromtimestamp(epoch)
            giorno, minuto = d.weekday(), d.hour * 60 + d.minute
            data = (d.date() - datetime(1970, 1, 1).date()).days
        t = "nan" if self.letta != self.letta else f"{self.letta:.6f}"
        r = self.ponte(f"passo {self.ora_ms()} {int(valida)} {giorno} {minuto} {epoch if valida else 0} "
                       f"{int(self.lettura)} {t} {self.lettura_ms} {PILA} {data}")
        txt, tmp, acc, man = r.rsplit(" ", 3)
        j = json.loads(txt)
        self.rele = bool(j["c"])
        self.tmp_attiva = tmp == "1"
        self.ultimo = j
        # la logica ha cambiato da sola: le entità seguono, come nel firmware
        if acc == "1":  # accensione programmata: la sua temperatura diventa la Manuale
            self.num["Manuale"] = float(man)
        if acc != "0":  # fatta o saltata: non c'è più
            self.acc_dt = NESSUNA
            self.ponte("acc 0 nan")
        modo = {"auto": "Automatico", "manuale": "Manuale", "spento": "Spento", "vacanza": "Vacanza"}[j["m"]]
        if modo != self.modo:  # vacanza finita → Automatico, accensione programmata → Manuale
            self.modo = modo  # solo l'entità: la logica è già lì (non è una scelta, il blocco resta)
        # come il firmware: Stato e Caldaia accesa escono a ogni passo della regolazione, non una volta al secondo
        if txt != self.stato_txt and hasattr(self, "stati"):
            self._subito("text_sensor/Stato", {"value": txt, "state": txt})
            self._subito("binary_sensor/Caldaia accesa", {"value": self.rele, "state": "ON" if self.rele else "OFF"})
        self.stato_txt = txt
        # Oggi: ogni minuto (ciclo) e subito quando cambia il giorno, come il firmware
        oggi = json.loads(self.ponte("oggi"))
        if oggi["d"] != self.oggi_data:
            self.oggi_data = oggi["d"]
            self.aggiorna_oggi()

    def aggiorna_oggi(self) -> None:
        self.oggi_txt = self.ponte("oggi")
        if hasattr(self, "stati"):
            self._subito("text_sensor/Oggi", {"value": self.oggi_txt, "state": self.oggi_txt})

    def _subito(self, id_: str, v: dict) -> None:
        if self.stati.get(id_) != v:
            self.stati[id_] = v
            self.invia("state", {"id": id_, **v})

    # ------------------------------------------------------------ storico (con la classe Storico vera)
    def _storico_finto(self) -> None:
        fine = int(time.time()) // PASSO_STORICO * PASSO_STORICO
        t, acceso = 17.4, False
        prog = {"G": self.num["Giorno"], "R": self.num["Ridotta"], "N": self.num["Notte"]}
        giorni = [[(int(g[i:i + 2]) * 60 + int(g[i + 2:i + 4]), g[i + 4]) for i in range(0, len(g), 5)]
                  for g in PREDEFINITO.split("|")]
        n = 7 * 24 * 3600 // PASSO_STORICO  # 7 giorni, come termo::Storico::N
        for i in range(n):
            e = fine - (n - 1 - i) * PASSO_STORICO
            d = datetime.fromtimestamp(e)
            r = prog[[l for (m, l) in giorni[d.weekday()] if m <= d.hour * 60 + d.minute][-1]]
            acceso = t < r - 0.3 or (acceso and t < r)
            t += (0.22 if acceso else -0.084) + (random.random() - 0.5) * 0.05
            self.storico_txt = self.ponte(f"storico {t:.2f} {r} {int(acceso)} {e}")
        self.casa = t
        self.storico_fine = fine

    def punto_storico(self) -> None:
        guasto = self.ultimo.get("g") in ("muto", "scala")
        r = self.ultimo.get("r")
        valida, epoch = self.ora_logica()
        t = "nan" if guasto or self.temp_pubblicata is None else f"{self.temp_pubblicata:.2f}"
        self.storico_txt = self.ponte(f"storico {t} {'nan' if r is None else r} {int(self.rele)} {epoch if valida else 0}")

    # ------------------------------------------------------------ entità come le pubblica ESPHome
    def _tutti_gli_stati(self) -> dict[str, dict]:
        s: dict[str, dict] = {}

        def sensore(nome, v, dec, um):
            nullo = v is None or v != v
            s[f"sensor/{nome}"] = {"value": None if nullo else v,
                                   "state": "NA" if nullo else f"{v:.{dec}f}{' ' + um if um else ''}"}

        def testo(dominio, nome, v):
            s[f"{dominio}/{nome}"] = {"value": v, "state": v}

        def numero(nome, v, passo, um=""):
            val = "NaN" if v is None or v != v else f"{v:.{decimali(passo)}f}"
            s[f"number/{nome}"] = {"value": val, "state": "NA" if val == "NaN" else f"{val}{' ' + um if um else ''}"}

        def binario(dominio, nome, v):
            s[f"{dominio}/{nome}"] = {"value": bool(v), "state": "ON" if v else "OFF"}

        sensore("Temperatura", self.temp_pubblicata, 1, "°C")
        sensore("Umidità", round(self.umid), 0, "%")
        sensore("Batteria termometro", PILA, 0, "%")
        sensore("Segnale termometro", -74, 0, "dBm")
        sensore("Segnale Wi-Fi", -63, 0, "dBm")
        sensore("In funzione da", int(time.monotonic() - self.boot), 0, "s")
        sensore("Memoria libera", 182000 + random.randint(-2000, 2000), 0, "B")
        binario("binary_sensor", "Caldaia accesa", self.rele)
        testo("text_sensor", "Stato", self.stato_txt)
        testo("text_sensor", "Storico", self.storico_txt)
        testo("text_sensor", "Oggi", self.oggi_txt)
        testo("text_sensor", "Giorni", self.giorni_txt)
        numero("Blocco giorni", self.blocco_giorni, 1)
        testo("text_sensor", "Indirizzo IP", "192.168.1.57")
        testo("text_sensor", "Rete Wi-Fi", "CasaMia")
        testo("text_sensor", "Versione", "2026.11.2 (finta centralina)")
        testo("select", "Modalità", self.modo)
        testo("text", "Programma", self.programma)
        testo("datetime", "Fine vacanza", self.fine_vacanza)
        testo("datetime", "Accensione programmata", self.acc_dt)
        numero("Temperatura programmata", self.acc_t, 0.5, "°C")
        s["button/Annulla accensione programmata"] = {}
        for nome, v in NUMERI.items():
            numero(nome, self.num[nome], v[2], v[4])
        numero("Temporanea", self.ultimo.get("r") if self.tmp_attiva else None, 0.5)
        s["button/Riprendi programma"] = {}
        binario("switch", "Notifiche Telegram", self.tg_attive)
        binario("switch", "Comandi da Telegram", self.tg_comandi)
        sensore("Blocco libero più grande", 96000 + random.randint(-1000, 1000), 0, "B")
        s["button/Messaggio di prova Telegram"] = {}
        s["button/Invia riepilogo Telegram"] = {}
        testo("text_sensor", "Telegram", self.ponte(f"tg_stato {self.millis()}"))
        if self.banco:
            p = self.prova
            valida, epoch = self.ora_logica()
            testo("text_sensor", "Prova orologio",
                  datetime.fromtimestamp(epoch).strftime("%Y-%m-%d %H:%M:%S") if valida else "")
            numero("Prova temperatura", p.t if p.temp_finta else None, 0.1)
            numero("Prova rampa", p.rampa_h, 0.1)
            numero("Prova rumore", p.rumore, 0.05)
            numero("Prova velocità", p.vel, 1)
            testo("text", "Prova ora", p.ora_testo)
            binario("switch", "Prova termometro muto", p.muto)
            binario("switch", "Prova senza ora", p.senza_ora)
            binario("binary_sensor", "Prova contatto relè", self.rele)
            for b in ("Prova temperatura assente", "Prova Wi-Fi spento", "Prova riavvio", "Prova fine"):
                s[f"button/{b}"] = {}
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

    def offline(self) -> bool:
        return time.monotonic() < self.offline_fino

    # ------------------------------------------------------------ ciclo di un secondo
    def ciclo(self) -> None:
        ultimo_ms = self.ora_ms()
        ultimo_storico = time.monotonic()
        while True:
            time.sleep(1)
            with self.lock:
                if self.riavvio_a and time.monotonic() >= self.riavvio_a:
                    self.riavvio_a = 0.0
                    self.offline_fino = time.monotonic() + 4
                    self._avvio()
                    ultimo_ms = self.ora_ms()
                ms = self.ora_ms()
                ore = ((ms - ultimo_ms) & MASCHERA) / 3600000
                ultimo_ms = ms
                self.conta += 1
                # la casa (tempo della logica: con il tempo accelerato si scalda in fretta)
                self.casa += (1.5 if self.rele else -0.4) * ore
                self.umid = min(70, max(35, self.umid + random.random() - 0.5))
                p = self.prova
                if p.temp_finta and not p.muto:  # come l'interval di 1 s di banco.yaml
                    p.t += p.rampa_h * (((ms - p.t_ms) & MASCHERA) / 3600000)
                    p.t_ms = ms
                    v = p.t + (p.rumore * (random.random() * 2 - 1) if p.rumore > 0 else 0)
                    self.lettura_termometro(v, da_prova=True)
                elif not p.temp_finta and self.conta % 3 == 0:  # il termometro vero trasmette spesso
                    self.lettura_termometro(round(self.casa + (random.random() - 0.5) * 0.04, 2))
                self.regola()
                if self.conta % 5 == 0 and not self.offline():  # come l'interval di 5 s del firmware
                    m = self.ponte(f"tg_invia {self.millis()}")
                    if m != "-":
                        m = m.replace("\\n", "\n")
                        print("[Telegram] " + m.replace("\n", "\n    "), flush=True)
                        self.tg_inviati = (self.tg_inviati + [m])[-30:]
                        self.tg_n += 1
                        self.ponte(f"tg_esito 1 {self.millis()} 200")
                if self.tg_comandi and self.tg_arrivo and not self.offline():  # come getUpdates
                    self.tg_comando(self.tg_arrivo.pop(0))
                if self.conta % 60 == 0:  # come l'interval di 60 s del firmware
                    self.aggiorna_oggi()
                if time.monotonic() - ultimo_storico >= PASSO_STORICO:
                    ultimo_storico = time.monotonic()
                    self.punto_storico()
                self.pubblica()
                if self.conta % 10 == 0:
                    self.invia("ping", {"uptime": int(time.monotonic() - self.boot)})

    # ------------------------------------------------------------ comandi da Telegram (come la lambda del firmware)
    def tg_comando(self, msg: dict) -> None:
        adesso = int(time.time())
        r = self.ponte(f"tg_comando {msg['chat']} {int(msg['bot'])} {adesso - msg['ritardo']} {adesso} "
                       + msg["testo"].replace("\n", " "))
        print(f"[Telegram ←] {msg['testo']}  ({r})", flush=True)
        if r in ("estraneo", "scaduto"):
            return
        codice, t, tra, alle, domani = r.split(" ")
        azione = AZIONI[int(codice)]
        if azione in ("accendi", "manuale_t") and t != "nan":
            self.num["Manuale"] = float(t)
            self.ponte(f"imp manuale {t}")
        if azione == "temporanea":
            self.ponte(f"tmp {t} {self.ora_ms()}")
        if azione == "programmata":  # come la pagina: temperatura, poi l'ora (sull'orologio della logica)
            valida, epoch = self.ora_logica()
            if valida:
                d = datetime.fromtimestamp(epoch)
                m = int(self.ponte(f"minuti {tra} {alle} {domani} {d.hour * 60 + d.minute}"))
                q = datetime.fromtimestamp(epoch + 60 * m)
                if int(alle) >= 0:
                    q = q.replace(hour=int(alle) // 60, minute=int(alle) % 60, second=0)
                self.acc_t = self.num["Manuale"] if t == "nan" else float(t)
                self.acc_dt = q.strftime("%Y-%m-%d %H:%M:%S")
                self.ponte(f"acc {self._epoch_locale(self.acc_dt)} {self.acc_t}")
        if azione == "annulla_programmata":
            self.acc_dt = NESSUNA
            self.ponte("acc 0 nan")
        nuovo = {"accendi": "Manuale", "automatico": "Automatico", "spento": "Spento"}.get(azione)
        if nuovo:
            self.modo = nuovo
            self.ponte(f"modo {MODI.index(nuovo)}")
        self.regola()
        self.ponte(f"tg_risposta {codice} {t}")
        self.pubblica()

    # ------------------------------------------------------------ comandi
    def comando(self, dominio: str, nome: str, azione: str, arg: dict[str, str]) -> int:
        with self.lock:
            p = self.prova
            if dominio == "finta":  # scorciatoie per la prova a mano
                if nome == "muto":
                    p.muto = not p.muto
                    if p.muto:
                        self.lettura_ms = (self.ora_ms() - 3600000) & MASCHERA
                elif nome == "ora":
                    p.senza_ora = not p.senza_ora
                elif nome == "scala":
                    p.temp_finta, p.t, p.t_ms = (not p.temp_finta), 99.0, self.ora_ms()
                elif nome == "telegram":  # un messaggio «scritto nella chat»
                    self.tg_arrivo.append({"testo": arg.get("testo", ""), "chat": int(arg.get("chat") or CHAT),
                                           "bot": arg.get("bot") == "1", "ritardo": int(arg.get("ritardo") or 0)})
                    return 200
                else:
                    return 404
            elif dominio == "select" and nome == "Modalità" and azione == "set":
                if arg.get("option") not in MODI:
                    return 404
                self.modo = arg["option"]
                self.ponte(f"modo {MODI.index(self.modo)}")
            elif dominio == "number" and azione == "set" and nome == "Blocco giorni":
                try:  # risposta in «Giorni», pubblicata sempre (anche se uguale), come ESPHome
                    v = int(float(arg.get("value", "")))
                except ValueError:
                    return 409
                if not 0 <= v <= 4095:
                    return 200
                self.blocco_giorni, self.giorni_txt = float(v), self.ponte(f"giorni {v}")
                for k, dati in (("number/Blocco giorni", {"value": str(v), "state": str(v)}),
                                ("text_sensor/Giorni", {"value": self.giorni_txt, "state": self.giorni_txt})):
                    self.stati[k] = dati
                    self.invia("state", {"id": k, **dati})
            elif dominio == "number" and azione == "set" and nome == "Temperatura programmata":
                try:
                    v = float(arg.get("value", ""))
                except ValueError:
                    return 409
                if 5 <= v <= 30:
                    self.acc_t = v
                    self.ponte(f"acc {self._epoch_locale(self.acc_dt)} {v}")
            elif dominio == "number" and azione == "set" and (nome in NUMERI or nome == "Temporanea"
                                                              or (self.banco and nome in PROVA_NUMERI)):
                try:
                    v = float(arg.get("value", ""))
                except ValueError:
                    return 409
                mi, ma = (5, 30) if nome == "Temporanea" else (NUMERI.get(nome) or PROVA_NUMERI[nome])[:2]
                if not mi <= v <= ma:  # ESPHome rifiuta i valori fuori dai limiti
                    return 200
                if nome == "Temporanea":
                    self.ponte(f"tmp {v} {self.ora_ms()}")
                elif nome == "Prova temperatura":
                    p.temp_finta, p.t, p.t_ms = True, v, self.ora_ms()
                elif nome == "Prova rampa":
                    p.rampa_h = v
                elif nome == "Prova rumore":
                    p.rumore = v
                elif nome == "Prova velocità":
                    self.prova_velocita(int(v))
                else:
                    self.num[nome] = v
                    self.ponte(f"imp {NUMERI[nome][5]} {v}")
            elif dominio == "text" and nome == "Programma" and azione == "set":
                if self.ponte(f"prog {arg.get('value', '') or '-'}") == "ok":
                    self.programma = arg["value"]
            elif dominio == "datetime" and nome == "Fine vacanza" and azione == "set":
                v = arg.get("value", "")
                e = self._epoch_locale(v)
                if not e:
                    return 409
                self.fine_vacanza = datetime.fromtimestamp(e).strftime("%Y-%m-%d %H:%M:%S")
                self.ponte(f"fine {e}")
            elif dominio == "datetime" and nome == "Accensione programmata" and azione == "set":
                e = self._epoch_locale(arg.get("value", ""))
                if not e:
                    return 409
                self.acc_dt = datetime.fromtimestamp(e).strftime("%Y-%m-%d %H:%M:%S")
                self.ponte(f"acc {e} {self.acc_t}")
            elif dominio == "button" and nome == "Annulla accensione programmata" and azione == "press":
                self.acc_dt = NESSUNA
                self.ponte("acc 0 nan")
            elif dominio == "button" and nome == "Riprendi programma" and azione == "press":
                self.ponte("annulla")
            elif dominio == "button" and nome == "Messaggio di prova Telegram" and azione == "press":
                self.ponte("tg_prova")
            elif dominio == "button" and nome == "Invia riepilogo Telegram" and azione == "press":
                self.ponte("tg_riepilogo")
            elif dominio == "switch" and nome == "Comandi da Telegram":
                if azione not in ("turn_on", "turn_off", "toggle"):
                    return 404
                self.tg_comandi = (not self.tg_comandi) if azione == "toggle" else azione == "turn_on"
            elif dominio == "switch" and nome == "Notifiche Telegram":
                if azione not in ("turn_on", "turn_off", "toggle"):
                    return 404
                self.tg_attive = (not self.tg_attive) if azione == "toggle" else azione == "turn_on"
                self.ponte(f"tg_attive {int(self.tg_attive)}")
            elif self.banco and dominio == "text" and nome == "Prova ora" and azione == "set":
                v = arg.get("value", "")
                p.ora_testo = v
                try:
                    p.epoch0 = int(datetime.strptime(v.strip(), "%Y-%m-%d %H:%M").timestamp())
                    p.ora_finta, p.epoch_ms = True, self.ora_ms()
                except ValueError:
                    p.ora_finta = False
            elif self.banco and dominio == "switch" and nome in ("Prova termometro muto", "Prova senza ora"):
                if azione not in ("turn_on", "turn_off", "toggle"):
                    return 404
                attr = "muto" if "muto" in nome else "senza_ora"
                setattr(p, attr, (not getattr(p, attr)) if azione == "toggle" else azione == "turn_on")
            elif self.banco and dominio == "button" and azione == "press" and nome == "Prova temperatura assente":
                p.temp_finta, p.t, p.t_ms = True, float("nan"), self.ora_ms()
            elif self.banco and dominio == "button" and azione == "press" and nome == "Prova Wi-Fi spento":
                self.offline_fino = time.monotonic() + 0.3 + self.wifi_s
            elif self.banco and dominio == "button" and azione == "press" and nome == "Prova riavvio":
                self.riavvio_a = time.monotonic() + 0.3
            elif self.banco and dominio == "button" and azione == "press" and nome == "Prova fine":
                self.prova_velocita(1)
                p.ora_finta = p.senza_ora = p.temp_finta = p.muto = False
                p.t, p.rampa_h, p.rumore, p.ora_testo = float("nan"), 0.0, 0.0, ""
            else:
                return 404
            self.regola()
            self.pubblica()
            return 200


C: Centralina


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

    def _irraggiungibile(self) -> bool:  # Wi-Fi spento o riavvio: la connessione cade senza risposta
        if C.offline():
            self.close_connection = True
            return True
        return False

    def do_GET(self) -> None:
        if self._irraggiungibile():
            return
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
        if percorso == "/finta/telegram":  # messaggi «mandati a Telegram», per le prove
            with C.lock:
                return self._manda(200, json.dumps({"n": C.tg_n, "ultimi": C.tg_inviati}, ensure_ascii=False).encode(),
                                   "application/json")
        id_ = unquote(percorso.strip("/"))
        with C.lock:
            if id_ in C.stati:
                return self._manda(200, json.dumps({"id": id_, **C.stati[id_]}, ensure_ascii=False).encode(),
                                   "application/json")
        self._manda(404)

    def _eventi(self) -> None:
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        q: queue.Queue = queue.Queue()
        with C.lock:
            config = {"title": "Termostato", "comment": "", "ota": False, "log": True, "lang": "en",
                      "uptime": int(time.monotonic() - C.boot)}
            q.put(f"retry: 30000\nevent: ping\ndata: {json.dumps(config)}\n\n".encode())
            for k, v in C.stati.items():  # all'apertura: tutte le entità con i dettagli
                dominio, nome = k.split("/", 1)
                q.put(f"event: state\ndata: {json.dumps({'id': k, 'domain': dominio, 'name': nome, **v}, ensure_ascii=False)}\n\n".encode())
            C.clienti.append(q)
        try:
            while not C.offline():
                try:
                    msg = q.get(timeout=0.5)
                except queue.Empty:
                    continue
                self.wfile.write(msg)
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass
        finally:
            with C.lock:
                C.clienti.remove(q)
            self.close_connection = True

    def do_POST(self) -> None:
        if self._irraggiungibile():
            return
        u = urlsplit(self.path)
        lunghezza = int(self.headers.get("Content-Length") or 0)
        corpo = self.rfile.read(lunghezza).decode() if lunghezza else ""
        arg = {k: v[0] for k, v in parse_qs(u.query, keep_blank_values=True).items()}
        if "x-www-form-urlencoded" in (self.headers.get("Content-Type") or ""):
            arg.update({k: v[0] for k, v in parse_qs(corpo, keep_blank_values=True).items()})
        parti = [unquote(p) for p in u.path.strip("/").split("/")]
        if len(parti) == 2 and parti[0] == "finta":
            parti.append("")
        if len(parti) != 3:
            return self._manda(404)
        self._manda(C.comando(parti[0], parti[1], parti[2], arg))


def main() -> None:
    global C
    a = argparse.ArgumentParser(description="Finta centralina")
    a.add_argument("--porta", type=int, default=8080)
    a.add_argument("--banco", action="store_true", help="entità «Prova …» del firmware di banco")
    a.add_argument("--wifi-s", type=int, default=120, help="durata di «Prova Wi-Fi spento»")
    o = a.parse_args()
    C = Centralina(o.banco, o.wifi_s)
    threading.Thread(target=C.ciclo, daemon=True).start()
    server = ThreadingHTTPServer(("127.0.0.1", o.porta), Gestore)
    server.daemon_threads = True
    print(f"Finta centralina{' di banco' if o.banco else ''} su http://127.0.0.1:{o.porta}  (Ctrl+C per fermare)",
          flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        C.ponte.chiudi()


if __name__ == "__main__":
    main()
