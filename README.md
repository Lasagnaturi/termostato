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

## File

| Percorso | Cosa contiene |
|---|---|
| `web/termostato.css`, `web/termostato.js` | la pagina che andrà nel firmware |
| `web/simulazione.js`, `web/anteprima.html` | solo per la prova con dati finti |
| `CLAUDE.md` | decisioni di progetto, collegamenti, requisiti |

Il firmware ESPHome arriverà quando sarà pronto l'hardware. Le password (Wi-Fi, Telegram, pagina)
stanno in `secrets.yaml`, che non è nel repository.

**Attenzione:** collegare solo a un ingresso termostato a bassa tensione; se sui fili della caldaia ci
sono 230 V serve un tecnico.
