r"""Prova di carico della pagina/centralina via HTTP: molti telefoni collegati insieme, raffiche di
comandi, comandi sbagliati. Funziona con la finta centralina e con quella vera.

    .\strumenti.ps1 carico                                    finta centralina (avviarla prima)
    .\strumenti.ps1 carico http://termostato.local utente     centralina vera (chiede la password)

Sulla centralina vera usa solo comandi innocui: legge i valori, rimette il Differenziale al valore
che ha già e preme «Riprendi programma» (non fa niente se non c'è una temporanea). La modalità non
viene toccata. Alla fine confronta la memoria libera con quella iniziale.
"""

from __future__ import annotations

import getpass
import json
import statistics
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

BASE = (sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:8080").rstrip("/")
UTENTE = sys.argv[2] if len(sys.argv) > 2 else None
CLIENTI = 6          # pagine aperte insieme (telefoni, schede)
DURATA_S = 30        # quanto restano collegate
COMANDI = 60         # comandi in raffica


def apri():
    if not UTENTE:
        return urllib.request.build_opener()
    pm = urllib.request.HTTPPasswordMgrWithDefaultRealm()
    pm.add_password(None, BASE, UTENTE, getpass.getpass(f"Password di {UTENTE}: "))
    return urllib.request.build_opener(urllib.request.HTTPDigestAuthHandler(pm))


OPENER = apri()


def url(dominio: str, nome: str, azione: str = "") -> str:
    return f"{BASE}/{dominio}/{urllib.parse.quote(nome)}" + (f"/{azione}" if azione else "")


def leggi(dominio: str, nome: str) -> dict:
    with OPENER.open(url(dominio, nome), timeout=10) as r:
        return json.loads(r.read())


def comanda(dominio: str, nome: str, azione: str, **arg) -> tuple[int, float]:
    t0 = time.perf_counter()
    req = urllib.request.Request(url(dominio, nome, azione), data=urllib.parse.urlencode(arg).encode(), method="POST")
    try:
        with OPENER.open(req, timeout=10) as r:
            r.read()
            codice = r.status
    except urllib.error.HTTPError as e:
        codice = e.code
    except OSError:
        codice = 0
    return codice, (time.perf_counter() - t0) * 1000


def memoria() -> float | None:
    try:
        return leggi("sensor", "Memoria libera").get("value")
    except OSError:
        return None


# ------------------------------------------------------------------ pagine collegate insieme
def cliente(n: int, esito: list, fine: float) -> None:
    ping = stati = 0
    errore = ""
    try:
        with OPENER.open(f"{BASE}/events", timeout=20) as r:
            evento = ""
            while time.time() < fine:
                riga = r.readline().decode("utf-8", "replace").strip()
                if riga.startswith("event:"):
                    evento = riga[6:].strip()
                elif riga.startswith("data:"):
                    ping += evento == "ping"
                    stati += evento == "state"
                    if evento == "state":
                        json.loads(riga[5:])  # deve essere JSON valido
    except (OSError, ValueError) as e:
        errore = type(e).__name__
    esito[n] = (ping, stati, errore)


def main() -> int:
    problemi = []
    try:
        mem0 = memoria()
        diff = leggi("number", "Differenziale")["value"]
    except OSError as e:
        print(f"Centralina non raggiungibile su {BASE}: {e}")
        return 2
    print(f"Centralina {BASE}: memoria libera {mem0}, Differenziale {diff}")

    # 1. tante pagine aperte mentre arrivano comandi
    esito: list = [None] * CLIENTI
    fine = time.time() + DURATA_S
    fili = [threading.Thread(target=cliente, args=(i, esito, fine)) for i in range(CLIENTI)]
    for f in fili:
        f.start()
    time.sleep(2)

    # 2. raffica di comandi (in sequenza, come un dito veloce) e in parallelo (più telefoni)
    tempi, errori = [], 0
    for i in range(COMANDI):
        c, ms = comanda("number", "Differenziale", "set", value=diff) if i % 2 else comanda("button", "Riprendi programma", "press")
        tempi.append(ms)
        errori += c != 200
    paralleli: list = []
    def uno():
        paralleli.append(comanda("number", "Differenziale", "set", value=diff))
    pf = [threading.Thread(target=uno) for _ in range(12)]
    for f in pf:
        f.start()
    for f in pf:
        f.join()
    errori_par = sum(c != 200 for c, _ in paralleli)
    tempi.sort()
    print(f"Comandi in sequenza: {COMANDI}, errori {errori}, tempo mediano {statistics.median(tempi):.0f} ms, "
          f"peggiore {tempi[-1]:.0f} ms")
    print(f"Comandi in parallelo: 12, errori {errori_par}, peggiore {max(ms for _, ms in paralleli):.0f} ms")
    if errori or errori_par:
        problemi.append("comandi non accettati")

    # 3. comandi sbagliati: devono essere rifiutati o ignorati, senza conseguenze
    sbagliati = [
        ("text", "Programma", "set", {"value": "0630G|rotto"}),
        ("text", "Programma", "set", {"value": "0000N" * 60}),
        ("number", "Differenziale", "set", {"value": "abc"}),
        ("select", "Modalità", "set", {"option": "Turbo"}),
        ("number", "Inesistente", "set", {"value": "1"}),
        ("switch", "rele", "turn_on", {}),  # il relè è interno: non deve esistere per la pagina
    ]
    prog0 = leggi("text", "Programma")["value"]
    modo0 = leggi("select", "Modalità")["value"]
    for d, n, a, arg in sbagliati:
        c, _ = comanda(d, n, a, **arg)
        print(f"  {d}/{n}/{a} {str(arg)[:50] if arg else ''} → {c}")
    if leggi("text", "Programma")["value"] != prog0:
        problemi.append("un programma non valido è stato accettato")
    if leggi("select", "Modalità")["value"] != modo0:
        problemi.append("la modalità è cambiata con un comando sbagliato")
    if leggi("number", "Differenziale")["value"] != diff:
        problemi.append("il Differenziale è cambiato")

    # 4. tutte le pagine hanno ricevuto dati per tutto il tempo?
    for f in fili:
        f.join()
    for i, (ping, stati, err) in enumerate(esito):
        print(f"Pagina {i + 1}: {ping} ping, {stati} aggiornamenti{', ERRORE ' + err if err else ''}")
        if err or ping < DURATA_S // 10 - 1:
            problemi.append(f"la pagina {i + 1} ha perso il collegamento")

    time.sleep(2)
    mem1 = memoria()
    print(f"Memoria libera: prima {mem0}, dopo {mem1}")
    if mem0 and mem1 and mem1 < mem0 * 0.8:
        problemi.append("la memoria libera è scesa più del 20%")

    print("\n" + ("Nessun problema." if not problemi else "PROBLEMI:\n- " + "\n- ".join(problemi)))
    return 1 if problemi else 0


if __name__ == "__main__":
    sys.exit(main())
