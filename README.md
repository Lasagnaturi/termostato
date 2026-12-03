# Cronotermostato senza fili

Termostato per la caldaia fatto in casa, con **ESPHome**: programmazione settimanale e comando dallo
smartphone sul Wi-Fi di casa. Niente cloud né account, spesa intorno ai 15 €.

## Come funziona

- **Centralina**: ESP32-C3 SuperMini vicino alla caldaia, con un relè sui due fili del termostato ambiente.
- **Termometro**: Xiaomi LYWSD03MMC con firmware [PVVX](https://github.com/pvvx/ATC_MiThermometer),
  messo dove si vuole e letto via Bluetooth.
- **Pagina web** servita dalla centralina (`http://termostato.local`), anche senza Internet: in mancanza
  del Wi-Fi di casa la centralina apre una propria rete con la stessa pagina su `192.168.4.1`.

**Sicurezze:** se il termometro non risponde o dà valori assurdi la caldaia resta spenta; all'avvio il relè
è aperto; tempo massimo di accensione; senza ora usa una temperatura di riserva.

## La pagina

Cinque schede: **Casa** (quadrante, − / + per un'ora, modalità), **Programma** (giorno per giorno, tre
livelli Giorno / Ridotta / Notte, «Copia su…»), **Grafico** (ultime 6–24 ore), **Vacanza**,
**Impostazioni** con diagnosi.

Per provarla senza hardware, con dati simulati, apri `web/anteprima.html` tramite un piccolo server:

```
cd web
python -m http.server 8123
```

poi `http://localhost:8123/anteprima.html` (dal telefono: l'indirizzo IP del PC al posto di `localhost`).

## Firmware e prove

Tutti gli strumenti (ESPHome, compilatore) si installano **dentro la cartella del progetto** con
`strumenti.ps1` (Windows, PowerShell; serve solo Python 3):

```
.\strumenti.ps1 installa    # una volta sola
.\strumenti.ps1 prove       # prove automatiche della logica e delle sicurezze
.\strumenti.ps1 stress      # 60 giorni simulati con eventi casuali, sicurezze controllate a ogni passo
.\strumenti.ps1 compila     # compila il firmware
.\strumenti.ps1 carica      # compila e carica sulla centralina
.\strumenti.ps1 finta       # finta centralina sul PC: la pagina vera su http://localhost:8080
```

La finta centralina (`test/finta_centralina.py`, solo Python) risponde come il firmware: serve a provare
la pagina e i comandi senza hardware. I guasti si simulano con `POST /finta/muto`, `/finta/ora`, `/finta/scala`.

`.\strumenti.ps1 carico` è una prova di carico via HTTP (più pagine aperte, raffiche di comandi, comandi
sbagliati); con `.\strumenti.ps1 carico http://termostato.local utente` si prova la centralina vera,
usando solo comandi che non cambiano nulla.

Se Windows non permette di eseguire lo script: `powershell -ExecutionPolicy Bypass -File .\strumenti.ps1 prove`.

Prima di compilare copia `firmware/secrets.yaml.example` in `firmware/secrets.yaml` e riempilo
(Wi-Fi, password della pagina, MAC del termometro). `secrets.yaml` non va mai nel repository.

## File

| Percorso | Cosa contiene |
|---|---|
| `firmware/termostato.yaml` | firmware ESPHome: sensori, relè, impostazioni, pagina |
| `firmware/termostato_logica.h` | logica e sicurezze, indipendenti da ESPHome |
| `test/test_logica.cpp` | prove della logica sul PC |
| `test/finta_centralina.py` | finta centralina per provare la pagina sul PC |
| `test/stress_logica.cpp`, `test/carico.py` | prove di resistenza della logica e di carico via HTTP |
| `web/termostato.css`, `web/termostato.js` | la pagina, inclusa nel firmware |
| `web/simulazione.js`, `web/anteprima.html` | solo per la prova con dati finti |
| `strumenti.ps1` | installazione, prove, compilazione, caricamento |
| `CLAUDE.md` | decisioni di progetto, collegamenti, requisiti |

**Attenzione:** collegare solo a un ingresso termostato a bassa tensione; se sui fili della caldaia ci
sono 230 V serve un tecnico.
