r"""Scenari automatici sul banco di prova: firmware di banco (firmware/banco.yaml) oppure finta
centralina con --banco. Il tempo della logica viene accelerato (Prova velocità), quindi ore e
giorni passano in secondi; ogni scenario dice «passato» o «fallito» con il motivo.

    .\strumenti.ps1 finta --banco                        (in un'altra finestra) poi:
    .\strumenti.ps1 banco                                tutti gli scenari sulla finta centralina
    .\strumenti.ps1 banco http://termostato-banco.local utente     sulla centralina di banco
    opzioni: --solo isteresi,muto   --contatto (relè collegato a GPIO5)   --senza-wifi   --elenco

Le impostazioni trovate all'inizio vengono rimesse alla fine (anche con Ctrl+C).
IL RELÈ NON DEVE ESSERE COLLEGATO ALLA CALDAIA: la caldaia si accenderebbe e spegnerebbe di continuo.
"""

from __future__ import annotations

import argparse
import getpass
import json
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import date

PREDEFINITO = (
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|"
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0800G2300N|0000N0800G2230N"
)
STANDARD = {  # impostazioni da cui partono gli scenari (quelle predefinite del firmware)
    "Giorno": 20.5, "Ridotta": 18, "Notte": 17, "Manuale": 20, "Temperatura vacanza": 12,
    "Differenziale": 0.3, "Tempo massimo acceso": 4, "Termometro muto dopo": 5, "Temperatura senza ora": 17,
}


# ------------------------------------------------------------------ collegamento alla centralina
class Centralina:
    def __init__(self, base: str, opener) -> None:
        self.base, self.opener = base, opener
        self.stati: dict[str, dict] = {}
        self.collegato = False
        self.uptime: int | None = None
        self.connessioni = 0
        self.storia: list[tuple[float, int, float | None]] = []  # (istante, caldaia 0/1, temperatura che l'ha decisa)
        self.violazioni: list[str] = []
        self.orologi: list[str] = []                             # «Prova orologio» nell'ordine in cui arriva
        self._c = None
        self.fine = False
        threading.Thread(target=self._eventi, daemon=True).start()

    def _eventi(self) -> None:
        while not self.fine:
            try:
                with self.opener.open(self.base + "/events", timeout=15) as r:
                    self.stati = {}       # niente valori vecchi da prima di un riavvio o di un buco di rete
                    self.uptime = None
                    self.connessioni += 1
                    self.collegato = True
                    evento = ""
                    for grezza in r:
                        riga = grezza.decode("utf-8", "replace").strip()
                        if riga.startswith("event:"):
                            evento = riga[6:].strip()
                        elif riga.startswith("data:") and evento == "state":
                            self._stato(json.loads(riga[5:]))
                        elif riga.startswith("data:") and evento == "ping":
                            # secondi dall'avvio: arriva subito e ogni 10 s («In funzione da» solo ogni minuto)
                            self.uptime = json.loads(riga[5:]).get("uptime", self.uptime)
            except (OSError, ValueError):
                pass
            self.collegato = False
            time.sleep(1)

    def _stato(self, d: dict) -> None:
        self.stati[d["id"]] = d
        if d["id"] == "text_sensor/Prova orologio":
            self.orologi.append(d.get("value") or "")
        elif d["id"] == "text_sensor/Stato":
            try:
                s = json.loads(d["value"])
            except ValueError:
                return
            c = s.get("c")
            # regole che valgono sempre, controllate su OGNI stato ricevuto, in tutti gli scenari
            if c == 1 and s.get("g"):
                self.violazioni.append(f"caldaia accesa con avviso «{s.get('g')}»")
            if c == 1 and s.get("m") == "spento":
                self.violazioni.append("caldaia accesa in Spento")
            if c == 1 and s.get("r") is None:
                self.violazioni.append("caldaia accesa senza temperatura richiesta")
            if c != self._c:  # la temperatura che ha deciso è nello Stato (il sensore arriva dopo)
                self.storia.append((time.time(), c, s.get("t")))
                self._c = c

    # --- letture
    def val(self, id_: str):
        return self.stati.get(id_, {}).get("value")

    def stato(self) -> dict:
        try:
            return json.loads(self.val("text_sensor/Stato") or "{}")
        except ValueError:
            return {}

    def numero(self, nome: str) -> float:
        try:
            return float(self.val(f"number/{nome}"))
        except (TypeError, ValueError):
            return float("nan")

    def orologio(self) -> str:
        return self.val("text_sensor/Prova orologio") or ""

    # --- comandi
    def _post(self, dominio: str, nome: str, azione: str, **arg) -> int:
        u = f"{self.base}/{dominio}/{urllib.parse.quote(nome)}/{azione}"
        for _ in range(3):
            try:
                req = urllib.request.Request(u, data=urllib.parse.urlencode(arg).encode(), method="POST")
                with self.opener.open(req, timeout=10) as r:
                    return r.status
            except urllib.error.HTTPError as e:
                return e.code
            except OSError:
                time.sleep(1)
        return 0

    def imposta(self, nome: str, v) -> int:
        return self._post("number", nome, "set", value=str(v))

    def testo(self, nome: str, v: str) -> int:
        return self._post("text", nome, "set", value=v)

    def modalita(self, m: str) -> int:
        return self._post("select", "Modalità", "set", option=m)

    def premi(self, nome: str) -> int:
        return self._post("button", nome, "press")

    def interruttore(self, nome: str, acceso: bool) -> int:
        return self._post("switch", nome, "turn_on" if acceso else "turn_off")

    def fine_vacanza(self, v: str) -> int:
        return self._post("datetime", "Fine vacanza", "set", value=v)

    def accensione(self, v: str) -> int:
        return self._post("datetime", "Accensione programmata", "set", value=v)

    def programmata(self) -> str:
        """Ora dell'accensione programmata ("" = nessuna: 1/1/2000)."""
        v = self.val("datetime/Accensione programmata") or ""
        return "" if v.startswith("2000-") else v

    def attendi(self, cond, limite: float) -> tuple[bool, float]:
        t0 = time.time()
        while time.time() - t0 < limite:
            try:
                if cond():
                    return True, time.time() - t0
            except (KeyError, TypeError, ValueError):
                pass
            time.sleep(0.1)
        return False, time.time() - t0


# ------------------------------------------------------------------ risultati
class Esiti:
    def __init__(self) -> None:
        self.righe: list[tuple[str, str, bool, str]] = []
        self.scenario = ""

    def verifica(self, descrizione: str, ok: bool, dettaglio: str = "") -> bool:
        self.righe.append((self.scenario, descrizione, ok, dettaglio))
        print(f"   {'ok ' if ok else 'NO '} {descrizione}{'  (' + dettaglio + ')' if dettaglio else ''}", flush=True)
        return ok


E = Esiti()
OPZ: argparse.Namespace


def prepara(c: Centralina, vel: int = 60, ora: str | None = None, temp: float | None = None, modo: str = "Manuale") -> None:
    """Punto di partenza comune: niente iniezioni, impostazioni standard, poi quelle chieste."""
    c.premi("Prova fine")
    c.interruttore("Prova termometro muto", False)
    c.interruttore("Prova senza ora", False)
    for nome, v in STANDARD.items():
        if abs(c.numero(nome) - v) > 1e-3:
            c.imposta(nome, v)
    if c.val("text/Programma") != PREDEFINITO:
        c.testo("Programma", PREDEFINITO)
    c.imposta("Prova velocità", vel)
    if ora:
        c.testo("Prova ora", ora)
    if temp is not None:
        c.imposta("Prova temperatura", temp)
    c.modalita(modo)
    time.sleep(1.5)


def caldaia(c: Centralina, accesa: bool, limite: float = 4) -> tuple[bool, float]:
    return c.attendi(lambda: c.stato().get("c") == int(accesa), limite)


def contatto(c: Centralina) -> None:
    if OPZ.contatto:
        time.sleep(1)
        rele = c.val("binary_sensor/Caldaia accesa")
        E.verifica("il contatto del relè segue la caldaia", c.val("binary_sensor/Prova contatto relè") == rele,
                   f"caldaia {'accesa' if rele else 'spenta'}")


# ------------------------------------------------------------------ scenari
def isteresi(c: Centralina) -> None:
    """Temperatura che scende e risale piano attorno a 20 °C (Manuale, differenziale 0,3)."""
    prepara(c, vel=60, temp=20.5)
    E.verifica("a 20,5 °C la caldaia è spenta", caldaia(c, False)[0])
    n = len(c.storia)
    c.imposta("Prova rampa", -3)  # −3 °C all'ora = −0,05 °C al secondo a velocità 60
    ok, s = caldaia(c, True, 40)
    t = c.storia[-1][2] if ok and len(c.storia) > n else None
    E.verifica("scendendo si accende tra 19,55 e 19,70 °C", ok and t is not None and 19.55 <= t <= 19.70,
               f"accesa a {t} °C dopo {s:.0f} s")
    contatto(c)
    c.imposta("Prova rampa", 3)
    ok, s = caldaia(c, False, 40)
    t = c.storia[-1][2] if ok else None
    E.verifica("salendo si spegne a 20,0 °C (fino a 20,1)", ok and t is not None and 20.0 <= t <= 20.1,
               f"spenta a {t} °C dopo {s:.0f} s")
    contatto(c)
    c.imposta("Prova rampa", 0)
    c.imposta("Prova temperatura", 19.85)
    c.imposta("Prova rumore", 0.1)  # dati tra 19,75 e 19,95: dentro il differenziale
    time.sleep(1.5)
    n = len(c.storia)
    time.sleep(20)
    E.verifica("con il rumore nel differenziale nessun accendi-spegni", len(c.storia) == n,
               f"{len(c.storia) - n} cambi in 20 s")
    c.imposta("Prova rumore", 0)


def programma(c: Centralina) -> None:
    """Passaggi del programma, giorni della settimana, ora legale."""
    prepara(c, vel=60, ora="2026-12-07 06:28", temp=19, modo="Automatico")  # lunedì
    E.verifica("lunedì 06:28 → Notte", c.attendi(lambda: c.stato().get("l") == "N", 4)[0], c.orologio())
    ok, _ = c.attendi(lambda: c.stato().get("l") == "G", 10)
    c.attendi(lambda: c.orologio()[11:16] >= "06:30", 2)  # «Prova orologio» esce una volta al secondo
    ora = c.orologio()
    E.verifica("lunedì alle 06:30 passa a Giorno (20,5 °C)", ok and ora[11:16] >= "06:30" and c.stato().get("r") == 20.5,
               f"alle {ora[11:16]}")
    for quando, livello, testo in (("2026-12-12 07:00", "N", "sabato 07:00 → Notte (il sabato Giorno parte alle 08:00)"),
                                   ("2026-12-12 08:00", "G", "sabato 08:00 → Giorno"),
                                   ("2026-12-13 23:00", "N", "domenica 23:00 → Notte"),
                                   ("2026-12-09 12:00", "R", "mercoledì 12:00 → Ridotta (18 °C)")):
        c.testo("Prova ora", quando)
        E.verifica(testo, c.attendi(lambda: c.stato().get("l") == livello, 4)[0], c.orologio())
    c.testo("Prova ora", "2026-12-11 22:28")  # venerdì
    ok, _ = c.attendi(lambda: c.stato().get("l") == "N", 10)
    c.attendi(lambda: c.orologio()[11:16] >= "22:30", 2)
    E.verifica("venerdì alle 22:30 passa a Notte", ok and c.orologio()[11:16] >= "22:30", c.orologio()[11:16])

    # ora legale: 28/3/2027 alle 02:00 le lancette vanno alle 03:00
    n = len(c.orologi)
    c.testo("Prova ora", "2027-03-28 01:58")
    ok, _ = c.attendi(lambda: c.orologio()[11:13] == "03", 10)
    ore = {o[11:13] for o in c.orologi[n:] if o.startswith("2027-03-28")}
    E.verifica("ora legale (marzo): dalle 01:5x si passa alle 03:00, le 02 non esistono", ok and "02" not in ore,
               f"ore viste: {sorted(ore)}")
    # ora solare: 31/10/2027 alle 03:00 le lancette tornano alle 02:00
    c.imposta("Prova velocità", 300)
    n = len(c.orologi)
    c.testo("Prova ora", "2027-10-31 01:58")
    def tornata():
        v = [o[11:16] for o in c.orologi[n:] if o.startswith("2027-10-31")]
        return any(b < a and a[:2] == "02" for a, b in zip(v, v[1:]))
    ok, s = c.attendi(tornata, 40)
    E.verifica("ora solare (ottobre): dopo le 02:59 si torna alle 02:00", ok, f"dopo {s:.0f} s")
    E.verifica("…e la regolazione continua (domenica notte → Notte)", c.stato().get("l") == "N" and c.stato().get("o") == 1)


def temporanea(c: Centralina) -> None:
    """− / + in Automatico: un'ora, poi il programma; Riprendi; non vale fuori da Automatico."""
    prepara(c, vel=60, ora="2026-12-07 10:00", temp=18.5, modo="Automatico")  # lunedì Ridotta 18 °C
    E.verifica("lunedì 10:00 → Ridotta 18 °C, caldaia spenta a 18,5 °C",
               c.attendi(lambda: c.stato().get("r") == 18.0 and c.stato().get("c") == 0, 4)[0])
    c.imposta("Temporanea", 21)
    ok, _ = c.attendi(lambda: c.stato().get("f") == "temp" and c.stato().get("c") == 1, 4)
    tr = c.stato().get("tr", 0)
    E.verifica("temporanea 21 °C: caldaia accesa, un'ora davanti", ok and 3300 <= tr <= 3600, f"rimangono {tr} s")
    ok, s = c.attendi(lambda: c.stato().get("f") == "prog", 90)
    E.verifica("dopo un'ora (60 s a velocità 60) torna al programma", ok and 50 <= s <= 75, f"dopo {s:.0f} s")
    E.verifica("…e la caldaia si spegne (18,5 °C > 18 °C)", caldaia(c, False)[0])
    c.imposta("Temporanea", 21)
    c.attendi(lambda: c.stato().get("f") == "temp", 4)
    c.premi("Riprendi programma")
    E.verifica("«Riprendi programma» annulla subito la temporanea", c.attendi(lambda: c.stato().get("f") == "prog", 4)[0])
    c.imposta("Temporanea", 22)
    c.attendi(lambda: c.stato().get("f") == "temp", 4)
    c.modalita("Automatico")
    E.verifica("scegliere di nuovo Automatico annulla la temporanea", c.attendi(lambda: c.stato().get("f") == "prog", 4)[0])
    c.modalita("Manuale")
    c.imposta("Temporanea", 25)
    time.sleep(2)
    E.verifica("in Manuale la temporanea non vale", c.stato().get("f") == "manuale" and c.stato().get("r") == 20.0)


def ultimo_avviso(c: Centralina) -> str | None:
    """Ultimo avviso deciso dalle notifiche (text_sensor Telegram); None se il firmware non le ha."""
    v = c.val("text_sensor/Telegram")
    if v is None:
        return None
    try:
        return json.loads(v).get("u", "")
    except ValueError:
        return ""


def avviso(c: Centralina, prima: str | None, parola: str, descrizione: str, limite: float = 6) -> None:
    """Verifica che sia stato deciso un nuovo avviso con `parola` (inviato davvero solo se Telegram è configurato)."""
    if prima is None:
        return
    ok, _ = c.attendi(lambda: (ultimo_avviso(c) or "") != prima and parola in (ultimo_avviso(c) or ""), limite)
    E.verifica(f"notifica: {descrizione}", ok, ultimo_avviso(c) or "")


def muto(c: Centralina) -> None:
    """Termometro che smette di trasmettere e poi riprende."""
    prepara(c, vel=60, temp=18)
    E.verifica("Manuale 20 °C a 18 °C: caldaia accesa", caldaia(c, True)[0])
    prima = ultimo_avviso(c)
    c.interruttore("Prova termometro muto", True)
    ok, s = c.attendi(lambda: c.stato().get("g") == "muto", 20)
    E.verifica("dopo 5 minuti senza dati (5 s) avviso «muto»", ok and 3.5 <= s <= 9, f"dopo {s:.1f} s")
    E.verifica("…e caldaia spenta", caldaia(c, False, 2)[0])
    avviso(c, prima, "Termometro muto", "«termometro muto»")
    contatto(c)
    prima = ultimo_avviso(c)
    c.interruttore("Prova termometro muto", False)
    ok, s = c.attendi(lambda: c.stato().get("g") == "" and c.stato().get("c") == 1, 5)
    E.verifica("tornati i dati riparte da sola", ok, f"dopo {s:.1f} s")
    avviso(c, prima, "di nuovo regolare", "«termometro di nuovo regolare» dopo un minuto")


def fuori_scala(c: Centralina) -> None:
    """Valori non credibili dal termometro."""
    prepara(c, vel=60, temp=18)
    E.verifica("caldaia accesa a 18 °C", caldaia(c, True)[0])
    for v, testo in ((50, "50 °C"), (-10, "−10 °C"), (45.5, "45,5 °C"), (None, "nessun valore (NaN)")):
        prima = ultimo_avviso(c)
        if v is None:
            c.premi("Prova temperatura assente")
        else:
            c.imposta("Prova temperatura", v)
        ok, _ = c.attendi(lambda: c.stato().get("g") == "scala" and c.stato().get("c") == 0, 4)
        E.verifica(f"{testo} → avviso «fuori scala» e caldaia spenta", ok)
        if v == 50:  # i successivi entro 30 minuti (30 s qui) sono taciuti apposta
            avviso(c, prima, "valore impossibile (50,0 °C)", "«valore impossibile» dopo un minuto")
        c.imposta("Prova temperatura", 18)
        E.verifica("…tornato 18 °C riparte", c.attendi(lambda: c.stato().get("g") == "" and c.stato().get("c") == 1, 4)[0])
    c.imposta("Prova temperatura", -4.9)
    time.sleep(2)
    E.verifica("−4,9 °C è ancora un valore credibile (limite −5…45)", c.stato().get("g") == "")


def tempo_massimo(c: Centralina) -> None:
    """Temperatura che non si raggiunge mai: blocco dopo il tempo massimo."""
    prepara(c, vel=120, temp=15)
    c.imposta("Tempo massimo acceso", 1)
    E.verifica("caldaia accesa a 15 °C", caldaia(c, True)[0])
    prima = ultimo_avviso(c)
    ok, s = c.attendi(lambda: c.stato().get("g") == "maxon", 60)
    E.verifica("dopo 1 ora accesa (30 s a velocità 120) blocco «tempo massimo»", ok and 24 <= s <= 40, f"dopo {s:.0f} s")
    avviso(c, prima, "accesa per 1 ora di fila", "«tempo massimo»")
    E.verifica("…caldaia spenta", caldaia(c, False, 2)[0])
    contatto(c)
    time.sleep(8)
    E.verifica("resta spenta e bloccata", c.stato().get("c") == 0 and c.stato().get("g") == "maxon")
    c.modalita("Manuale")
    E.verifica("scegliendo di nuovo la modalità si sblocca e riparte",
               c.attendi(lambda: c.stato().get("g") == "" and c.stato().get("c") == 1, 4)[0])
    # un cambio di modalità fatto dalla centralina (fine vacanza) non è una scelta: il blocco resta
    c.imposta("Prova velocità", 600)
    c.testo("Prova ora", "2026-12-07 10:00")
    c.fine_vacanza("2026-12-07 11:30:00")
    c.modalita("Vacanza")
    c.imposta("Prova temperatura", 5)
    ok, _ = c.attendi(lambda: c.stato().get("m") == "vacanza" and c.stato().get("g") == "maxon", 20)
    E.verifica("bloccata anche in Vacanza", ok)
    ok, _ = c.attendi(lambda: c.stato().get("m") == "auto", 20)
    time.sleep(2)
    E.verifica("finita la vacanza da sola resta bloccata (Automatico, caldaia spenta)",
               ok and c.stato().get("g") == "maxon" and c.stato().get("c") == 0, c.orologio()[11:16])
    c.modalita("Automatico")
    E.verifica("…e si sblocca scegliendo la modalità", c.attendi(lambda: c.stato().get("g") == "", 4)[0])
    c.imposta("Tempo massimo acceso", STANDARD["Tempo massimo acceso"])


def vacanza(c: Centralina) -> None:
    """Vacanza fino a una data e ora, poi Automatico; senza ora resta in vacanza."""
    prepara(c, vel=60, ora="2026-12-07 10:00", temp=11, modo="Automatico")
    c.fine_vacanza("2026-12-07 10:03:00")
    c.modalita("Vacanza")
    ok, _ = c.attendi(lambda: c.stato().get("m") == "vacanza" and c.stato().get("r") == 12.0 and c.stato().get("c") == 1, 4)
    E.verifica("in vacanza tiene 12 °C (caldaia accesa a 11 °C)", ok)
    prima = ultimo_avviso(c)
    ok, s = c.attendi(lambda: c.stato().get("m") == "auto", 12)
    avviso(c, prima, "Vacanza finita", "«vacanza finita»")
    E.verifica("alle 10:03 torna in Automatico", ok and c.val("select/Modalità") == "Automatico", f"alle {c.orologio()[11:16]}")
    E.verifica("…con il programma (Ridotta 18 °C)", c.attendi(lambda: c.stato().get("f") == "prog" and c.stato().get("r") == 18.0, 3)[0])
    c.testo("Prova ora", "2026-12-07 10:00")
    c.modalita("Vacanza")
    c.attendi(lambda: c.stato().get("m") == "vacanza", 4)
    c.interruttore("Prova senza ora", True)
    time.sleep(6)
    E.verifica("senza ora la vacanza continua (non si sa se è finita)", c.stato().get("m") == "vacanza")
    c.interruttore("Prova senza ora", False)
    E.verifica("tornata l'ora (ormai passate le 10:03) finisce", c.attendi(lambda: c.stato().get("m") == "auto", 4)[0])


def accensione(c: Centralina) -> None:
    """Accensione programmata: all'ora passa a Manuale; in ritardo si salta; si annulla."""
    prepara(c, vel=60, ora="2026-12-07 10:00", temp=18, modo="Spento")
    c.imposta("Temperatura programmata", 22)
    c.accensione("2026-12-07 10:03:00")
    ok, _ = c.attendi(lambda: c.programmata() == "2026-12-07 10:03:00", 4)
    E.verifica("programmata alle 10:03 (Spento, caldaia spenta)", ok and c.stato().get("c") == 0)
    prima = ultimo_avviso(c)
    ok, _ = c.attendi(lambda: c.val("select/Modalità") == "Manuale", 12)
    E.verifica("alle 10:03 passa a Manuale", ok, f"alle {c.orologio()[11:16]}")
    ok, _ = c.attendi(lambda: c.numero("Manuale") == 22 and c.stato().get("r") == 22.0 and c.stato().get("c") == 1, 15)
    E.verifica("…a 22 °C (salvata come Manuale), caldaia accesa a 18 °C", ok)
    E.verifica("…e l'accensione programmata non c'è più", c.attendi(lambda: c.programmata() == "", 4)[0],
               c.val("datetime/Accensione programmata") or "")
    avviso(c, prima, "Accensione programmata: Manuale 22", "«accensione programmata»")

    c.imposta("Manuale", STANDARD["Manuale"])
    c.modalita("Spento")
    c.testo("Prova ora", "2026-12-07 10:00")
    c.accensione("2026-12-07 10:03:00")
    c.attendi(lambda: c.programmata() == "2026-12-07 10:03:00", 4)
    c.interruttore("Prova senza ora", True)
    c.imposta("Prova velocità", 600)
    time.sleep(5)  # 50 minuti senza ora: l'accensione resta in attesa
    E.verifica("senza ora non scatta (resta in attesa)",
               c.val("select/Modalità") == "Spento" and c.programmata() == "2026-12-07 10:03:00")
    prima = ultimo_avviso(c)
    c.imposta("Prova velocità", 60)
    c.interruttore("Prova senza ora", False)
    ok, _ = c.attendi(lambda: c.programmata() == "", 6)
    E.verifica("tornata l'ora con più di 30 minuti di ritardo → saltata, resta Spento",
               ok and c.val("select/Modalità") == "Spento", c.orologio()[11:16])
    avviso(c, prima, "saltata", "«accensione saltata»")

    c.testo("Prova ora", "2026-12-07 10:00")
    c.accensione("2026-12-07 10:02:00")
    c.attendi(lambda: c.programmata() != "", 4)
    c.premi("Annulla accensione programmata")
    E.verifica("«Annulla accensione programmata» la toglie", c.attendi(lambda: c.programmata() == "", 4)[0])
    time.sleep(4)
    E.verifica("…e alle 10:02 non succede nulla", c.val("select/Modalità") == "Spento", c.orologio()[11:16])
    c.accensione("2027-10-31 12:00:00")  # dopo il ritorno all'ora solare: si rilegge uguale
    E.verifica("data e ora rilette uguali (ora solare)",
               c.attendi(lambda: c.programmata() == "2027-10-31 12:00:00", 4)[0], c.programmata())
    c.premi("Annulla accensione programmata")
    c.attendi(lambda: c.programmata() == "", 4)


def senza_ora(c: Centralina) -> None:
    """Riavvio senza Internet: temperatura di riserva al posto del programma."""
    prepara(c, vel=60, ora="2026-12-07 10:00", temp=18, modo="Automatico")
    E.verifica("con l'ora: programma", c.attendi(lambda: c.stato().get("f") == "prog" and c.stato().get("o") == 1, 4)[0])
    c.interruttore("Prova senza ora", True)
    ok, _ = c.attendi(lambda: c.stato().get("f") == "riserva" and c.stato().get("r") == 17.0 and c.stato().get("o") == 0, 4)
    E.verifica("senza ora: temperatura di riserva 17 °C", ok)
    c.imposta("Temporanea", 21)
    E.verifica("− / + funzionano anche senza ora", c.attendi(lambda: c.stato().get("f") == "temp", 4)[0])
    c.premi("Riprendi programma")
    c.interruttore("Prova senza ora", False)
    E.verifica("tornata l'ora: di nuovo il programma", c.attendi(lambda: c.stato().get("f") == "prog", 4)[0])


def wifi(c: Centralina) -> None:
    """Rete assente: la regolazione continua, poi la pagina si ricollega."""
    prepara(c, vel=60, temp=20.5)
    E.verifica("caldaia spenta a 20,5 °C", caldaia(c, False)[0])
    uptime = c.uptime or 0
    c.imposta("Prova rampa", -3)  # scende sotto 19,7 °C dopo ~16 s, a rete spenta
    c.premi("Prova Wi-Fi spento")
    ok, s = c.attendi(lambda: not c.collegato, 30)
    E.verifica("la rete cade", ok, f"dopo {s:.0f} s")
    ok, s = c.attendi(lambda: c.collegato, 240)
    E.verifica("la rete torna e la pagina si ricollega da sola", ok, f"fuori rete per {s:.0f} s")
    time.sleep(3)
    E.verifica("intanto la caldaia si è accesa (la regolazione non dipende dalla rete)", c.stato().get("c") == 1,
               f"temperatura {c.val('sensor/Temperatura')}")
    c.attendi(lambda: c.uptime is not None, 12)
    E.verifica("…senza riavviarsi", (c.uptime or 0) >= uptime, f"acceso da {c.uptime} s")
    c.imposta("Prova rampa", 0)


def telegram(c: Centralina) -> None:
    """Comandi dalla chat. Solo con la finta centralina (POST /finta/telegram): sul vero si provano a mano."""
    def inviati() -> dict:
        try:
            with c.opener.open(c.base + "/finta/telegram", timeout=5) as r:
                return json.loads(r.read().decode())
        except (OSError, ValueError):
            return {"n": -1, "ultimi": []}

    if inviati()["n"] < 0:
        print("   (saltato: serve la finta centralina; sulla centralina vera vedi le prove a mano del README)")
        return

    def scrivi(testo: str, **arg) -> str:
        """Scrive nella chat e aspetta la risposta (stringa vuota se non arriva)."""
        n = inviati()["n"]
        c._post("finta", "telegram", "", testo=testo, **arg)
        ok, _ = c.attendi(lambda: inviati()["n"] > n, 12)
        return inviati()["ultimi"][-1] if ok else ""

    prepara(c, vel=1, temp=18, modo="Automatico")
    r = scrivi("stato")
    E.verifica("«stato» → risposta con la temperatura", "In casa 18,0 °C" in r, r.split("\n")[1] if "\n" in r else r)
    r = scrivi("accendi 21")
    ok, _ = c.attendi(lambda: c.val("select/Modalità") == "Manuale" and c.numero("Manuale") == 21
                      and c.stato().get("c") == 1, 4)
    E.verifica("«accendi 21» → Manuale 21 °C, caldaia accesa, salvato come dalla pagina", ok)
    E.verifica("…e la risposta lo conferma", "Fatto: Manuale" in r and "Manuale 21,0 °C" in r, r.split("\n")[0])
    scrivi("22,5")
    E.verifica("«22,5» in Manuale → cambia la temperatura manuale", c.attendi(lambda: c.numero("Manuale") == 22.5, 4)[0])
    scrivi("🕒 Auto")
    E.verifica("pulsante «🕒 Auto» → Automatico", c.attendi(lambda: c.val("select/Modalità") == "Automatico", 4)[0])
    scrivi("21")
    E.verifica("«21» in Automatico → 21 °C per un'ora",
               c.attendi(lambda: c.stato().get("f") == "temp" and c.stato().get("r") == 21.0, 4)[0])
    scrivi("⛔ Spento")
    E.verifica("pulsante «⛔ Spento» → Spento, caldaia spenta",
               c.attendi(lambda: c.val("select/Modalità") == "Spento" and c.stato().get("c") == 0, 4)[0])
    r = scrivi("è acceso?")
    E.verifica("«è acceso?» è una domanda: risponde e non cambia nulla",
               c.val("select/Modalità") == "Spento" and "⛔ Spento" in r, r.split("\n")[0])
    tg = lambda: json.loads(c.val("text_sensor/Telegram") or "{}")
    z = tg().get("z", 0)
    n = inviati()["n"]
    c._post("finta", "telegram", "", testo="accendi", chat="999")
    ok, _ = c.attendi(lambda: tg().get("z", 0) > z, 6)
    time.sleep(6)
    dopo = inviati()
    nuovi = dopo["ultimi"][len(dopo["ultimi"]) - (dopo["n"] - n):] if dopo["n"] > n else []
    # possono partire avvisi rimasti in coda (limite di 6 all'ora), mai una risposta al comando
    E.verifica("«accendi» da un'altra chat → ignorato, senza risposta",
               ok and c.val("select/Modalità") == "Spento" and not any("Fatto" in m for m in nuovi),
               "; ".join(nuovi))
    r = scrivi("accendi", ritardo="400")
    E.verifica("comando arrivato dopo 5 minuti → non eseguito, lo dice",
               c.val("select/Modalità") == "Spento" and "dopo più di 5 minuti" in r)
    r = scrivi("accendi 40")
    E.verifica("«accendi 40» → fuori limiti, non cambia nulla",
               c.val("select/Modalità") == "Spento" and "da 5 a 30" in r)
    c.testo("Prova ora", "2026-12-07 10:00")
    c.attendi(lambda: c.orologio().startswith("2026-12-07 10:0"), 4)
    r = scrivi("tra 1 ora metti 23 gradi")
    E.verifica("«tra 1 ora metti 23 gradi» → accensione alle 11:00 a 23 °C",
               c.programmata().startswith("2026-12-07 11:0") and c.numero("Temperatura programmata") == 23
               and c.val("select/Modalità") == "Spento", c.programmata())
    E.verifica("…e la risposta dice ora e temperatura", "Alle 11:0" in r and "Manuale 23,0 °C" in r, r.split("\n")[0])
    r = scrivi("annulla")
    E.verifica("«annulla» → tolta", c.programmata() == "" and "nessuna accensione programmata" in r)
    r = scrivi("domani alle 6:30 21,5")
    E.verifica("«domani alle 6:30 21,5» → 8/12 alle 06:30",
               c.programmata() == "2026-12-08 06:30:00" and c.numero("Temperatura programmata") == 21.5, c.programmata())
    scrivi("annulla")
    c.imposta("Manuale", STANDARD["Manuale"])


def riavvio(c: Centralina) -> None:
    """Riavvio: impostazioni conservate, iniezioni azzerate, si riparte da relè aperto."""
    prepara(c, vel=1, temp=18)
    E.verifica("caldaia accesa prima del riavvio", caldaia(c, True)[0])
    c.imposta("Giorno", 21)  # cambiata un attimo prima: deve sopravvivere al riavvio
    time.sleep(1)
    uptime = c.uptime or 0
    c.premi("Prova riavvio")
    ok, _ = c.attendi(lambda: not c.collegato, 30)
    E.verifica("si riavvia", ok)
    ok, s = c.attendi(lambda: c.collegato and "number/Prova velocità" in c.stati, 120)
    E.verifica("torna raggiungibile", ok, f"dopo {s:.0f} s")
    c.attendi(lambda: c.uptime is not None and "select/Modalità" in c.stati and "number/Giorno" in c.stati, 12)
    E.verifica("ripartito da zero", c.uptime is not None and c.uptime < max(uptime, 120), f"acceso da {c.uptime} s")
    E.verifica("modalità conservata (Manuale)", c.val("select/Modalità") == "Manuale")
    if ultimo_avviso(c) is not None:
        c.attendi(lambda: "Centralina avviata" in (ultimo_avviso(c) or ""), 5)
        E.verifica("notifica: «centralina avviata (riavvio comandato …)»",
                   "Centralina avviata (riavvio comandato" in (ultimo_avviso(c) or ""), ultimo_avviso(c) or "")
    E.verifica("impostazione cambiata appena prima conservata (Giorno 21 °C)", abs(c.numero("Giorno") - 21) < 1e-3,
               f"Giorno {c.numero('Giorno')}")
    oggi = time.strftime("%Y-%m-%d")
    E.verifica("iniezioni di prova azzerate (velocità 1, ora vera)",
               c.numero("Prova velocità") == 1 and c.orologio().startswith(oggi), c.orologio())
    c.imposta("Giorno", STANDARD["Giorno"])


def giorni_blocco(txt: str) -> tuple[int, list]:
    """Decodifica il text_sensor Giorni (come la pagina e Diario::testo_blocco)."""
    a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
    idx, corpo = txt.split(";", 1)
    out = []
    for k in range(32):
        v = 0
        for ch in corpo[9 * k:9 * k + 9]:
            v = v * 64 + a.index(ch)
        v >>= 3
        t = (lambda x: None if x == 1023 else (x - 100) / 10)
        m = v >> 40
        out.append(None if m == 2047 else {"m": m, "n": (v >> 30) & 1023, "lo": t((v >> 20) & 1023),
                                            "hi": t((v >> 10) & 1023), "me": t(v & 1023)})
    return int(idx), out


def analisi(c: Centralina) -> None:
    """Diario: a mezzanotte il giorno si chiude e si legge dal blocco (catena vera fino alla decodifica)."""
    oggi = lambda: json.loads(c.val("text_sensor/Oggi") or "{}")
    giorno = (date(2027, 1, 18) - date(1970, 1, 1)).days  # lunedì
    prepara(c, vel=60, ora="2027-01-18 23:56", temp=18)
    ok, _ = c.attendi(lambda: oggi().get("d") == giorno, 6)
    E.verifica("«Oggi» passa subito al giorno dell'orologio", ok, str(oggi().get("d")))
    E.verifica("caldaia accesa a 18 °C", caldaia(c, True)[0])
    ok, _ = c.attendi(lambda: oggi().get("d") == giorno + 1, 15)
    E.verifica("a mezzanotte «Oggi» passa al giorno dopo", ok, c.orologio())
    idx = giorno // 32
    c.imposta("Blocco giorni", idx)
    ok, _ = c.attendi(lambda: (c.val("text_sensor/Giorni") or "").startswith(f"{idx};"), 6)
    E.verifica("«Blocco giorni» → risposta in «Giorni» con lo stesso indice", ok, (c.val("text_sensor/Giorni") or "")[:12])
    if not ok:
        return
    _, g = giorni_blocco(c.val("text_sensor/Giorni"))
    r = g[giorno % 32]
    E.verifica("il 18/1 salvato: caldaia accesa 2–5 min, almeno un'accensione, 18,0 °C",
               r is not None and 2 <= r["m"] <= 5 and r["n"] >= 1 and r["lo"] == 18.0 and r["me"] == 18.0, str(r))
    E.verifica("un giorno mai visto (23/1) risulta assente", g[(giorno + 5) % 32] is None)
    E.verifica("«Oggi» ha ieri = minuti del 18/1", r is not None and oggi().get("i") == r["m"], str(oggi()))


SCENARI = {"isteresi": isteresi, "telegram": telegram, "programma": programma, "temporanea": temporanea, "muto": muto,
           "fuori_scala": fuori_scala, "tempo_massimo": tempo_massimo, "vacanza": vacanza,
           "accensione": accensione, "senza_ora": senza_ora, "analisi": analisi, "wifi": wifi, "riavvio": riavvio}


# ------------------------------------------------------------------ main
def main() -> int:
    global OPZ
    a = argparse.ArgumentParser(description="Scenari sul banco di prova")
    a.add_argument("url", nargs="?", default="http://127.0.0.1:8080")
    a.add_argument("utente", nargs="?")
    a.add_argument("--solo", help="scenari separati da virgola")
    a.add_argument("--contatto", action="store_true", help="contatto del relè collegato a GPIO5")
    a.add_argument("--senza-wifi", action="store_true", help="salta lo scenario della rete (2 minuti)")
    a.add_argument("--elenco", action="store_true")
    OPZ = a.parse_args()
    if OPZ.elenco:
        for n, f in SCENARI.items():
            print(f"{n:14} {f.__doc__}")
        return 0
    nomi = OPZ.solo.split(",") if OPZ.solo else list(SCENARI)
    if OPZ.senza_wifi and "wifi" in nomi:
        nomi.remove("wifi")
    sconosciuti = [n for n in nomi if n not in SCENARI]
    if sconosciuti:
        print("Scenari sconosciuti:", ", ".join(sconosciuti), "— vedi --elenco")
        return 2

    base = OPZ.url.rstrip("/")
    opener = urllib.request.build_opener()
    if OPZ.utente:
        pm = urllib.request.HTTPPasswordMgrWithDefaultRealm()
        pm.add_password(None, base, OPZ.utente, getpass.getpass(f"Password di {OPZ.utente}: "))
        opener = urllib.request.build_opener(urllib.request.HTTPDigestAuthHandler(pm))
    if "127.0.0.1" not in base and "localhost" not in base:
        if input("Il relè è SCOLLEGATO dalla caldaia? (si/no) ").strip().lower() not in ("si", "sì", "s"):
            print("Scollegalo prima di fare le prove.")
            return 2

    c = Centralina(base, opener)
    if not c.attendi(lambda: "text_sensor/Stato" in c.stati, 20)[0]:
        print(f"Centralina non raggiungibile su {base}")
        return 2
    if not c.attendi(lambda: "number/Prova velocità" in c.stati, 3)[0]:
        print("Non è il firmware di banco (mancano le entità «Prova …»): caricare firmware/banco.yaml\n"
              "oppure avviare la finta centralina con --banco.")
        return 2

    # impostazioni da rimettere alla fine
    salvate = {n: c.numero(n) for n in STANDARD}
    modo0, prog0, vac0 = c.val("select/Modalità"), c.val("text/Programma"), c.val("datetime/Fine vacanza")
    t0 = time.time()
    try:
        for n in nomi:
            E.scenario = n
            print(f"\n== {n}: {SCENARI[n].__doc__}", flush=True)
            try:
                n_viol = len(c.violazioni)
                SCENARI[n](c)
                nuove = c.violazioni[n_viol:]
                E.verifica("in nessun istante caldaia accesa con avviso, in Spento o senza richiesta", not nuove,
                           "; ".join(sorted(set(nuove))))
            except Exception as e:  # uno scenario rotto non deve fermare gli altri
                E.verifica("scenario eseguito senza errori", False, f"{type(e).__name__}: {e}")
    finally:
        print("\nRimetto le impostazioni di partenza…", flush=True)
        c.premi("Prova fine")
        c.interruttore("Prova termometro muto", False)
        c.interruttore("Prova senza ora", False)
        for n, v in salvate.items():
            if v == v and abs(c.numero(n) - v) > 1e-3:
                c.imposta(n, v)
        if prog0 and c.val("text/Programma") != prog0:
            c.testo("Programma", prog0)
        if vac0:
            c.fine_vacanza(vac0)
        if c.programmata():
            c.premi("Annulla accensione programmata")
        if modo0:
            c.modalita(modo0)
        c.fine = True

    falliti = [r for r in E.righe if not r[2]]
    print(f"\n{len(E.righe)} verifiche in {len(nomi)} scenari, {time.time() - t0:.0f} s: "
          + ("TUTTE PASSATE" if not falliti else f"{len(falliti)} FALLITE"))
    for s, d, _, dett in falliti:
        print(f"  - [{s}] {d}{'  (' + dett + ')' if dett else ''}")
    return 1 if falliti else 0


if __name__ == "__main__":
    sys.exit(main())
