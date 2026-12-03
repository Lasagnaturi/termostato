# Cronotermostato senza fili (ESPHome)

Progetto personale, separato da tutto il resto. Obiettivo: termostato per la caldaia con
programmazione settimanale e controllo dallo smartphone, spesa sotto ~10–15 €, niente cloud né account.

## Architettura

- **Centralina** vicino alla caldaia: ESP32-C3 SuperMini (TENSTAR ROBOT), alimentata da caricatore USB-C 5 V.
- **Termometro** dove si vuole in casa: Xiaomi LYWSD03MMC (CR2032) con firmware **PVVX**
  (formato «Custom»), letto via Bluetooth con `pvvx_mithermometer` di ESPHome.
- **Relè** sui due fili del termostato ambiente (TA) della caldaia.
- **Firmware**: ESPHome, framework **ESP-IDF**, Bluetooth in ascolto passivo.
- **Interfaccia**: `web_server` di ESPHome (v3) sul Wi-Fi di casa (`http://termostato.local`);
  pagina personalizzata solo se quella integrata non basta.
- **Telegram** (opzionale): notifiche via `http_request` — eventi e riepilogo giornaliero, non a raffica.
  Token e chat id solo in `secrets.yaml` (mai nel repository). Fatto il 3/12/2026, vedi «Notifiche Telegram».

## Materiale ordinato (AliExpress, 30/11/2026, ~15 €)

| Pezzo | Note |
|---|---|
| ESP32-C3 SuperMini TENSTAR | piedini da saldare |
| Xiaomi Mijia Thermometer 2 (LYWSD03MMC), MI-Fans Store | con batteria |
| Modulo relè 1 canale STLXY **5V rosso** (trigger alto/basso, ponticello) | morsettiere a vite per comando e contatti |
| Scatola ABS 50×80×26 mm | fori per USB e fili |
| Connettore impermeabile 2 pin | verso i fili liberi della caldaia |

Mancano eventualmente: fili per collegare ESP e relè (saldati o Dupont femmina con un capo tagliato).
Piano B se ricezione/Wi-Fi non reggono: ESP32 DevKitC (WROOM-32) USB-C CH340C, ~2 €, stesso firmware.

## Collegamenti

| Relè | ESP32-C3 |
|---|---|
| DC+ | 5V |
| DC− | GND |
| IN | GPIO4 |

- Ponticello del relè su **H** (comando alto).
- Contatti: **COM** e **NO** ai due fili della caldaia; **NC** libero.
- Evitare GPIO2, 8, 9 (strapping del C3).
- Verificato il 3/12/2026: ingresso TA a contatto pulito (unendo i due fili a mano la caldaia parte,
  nessuna tensione); caldaia alimentata a parte. Il vecchio termostato si toglie (niente parallelo).
- Prima di collegare: verificare che i due fili liberi della caldaia siano i TA e che siano a bassa
  tensione (tester); 230 V → collegamento da tecnico.

## Requisiti del firmware

- Programma settimanale giorno per giorno (vedi «Interfaccia»),
  modalità automatico / manuale / spento, vacanza; impostazioni salvate (`restore_value`).
- **Sicurezze (prima regola)**:
  - termometro muto per N minuti (es. 5) o valore fuori scala (fuori da −5…45 °C) → relè aperto;
  - relè `restore_mode: ALWAYS_OFF` all'avvio; contatto NO (guasto = caldaia spenta);
  - tempo massimo acceso opzionale (es. 4 h); watchdog.
- **Funziona senza Wi-Fi**: `reboot_timeout: 0s` sotto `wifi` e `api` (o niente `api`);
  rete propria di riserva (`ap:`) con la stessa pagina su `192.168.4.1`.
- **Ora**: da SNTP; senza ora (riavvio senza Internet) → temperatura di riserva fissa.
  DS3231 non ordinato.
- SuperMini con Wi-Fi debole: provare `output_power: 8.5dB`.
- Pagina con memoria libera e segnale Wi-Fi/Bluetooth per la diagnosi.

## Interfaccia (decisioni del 3/12/2026)

- Pagina propria in `web/` (`termostato.css` + `termostato.js`), servita da `web_server` v3 con
  `css_include` / `js_include` (nessuna risorsa esterna: deve funzionare anche su `192.168.4.1`).
  `web/simulazione.js` + `web/anteprima.html` = prototipo con dati finti, mai nel firmware.
- Schede: Casa · Programma · Grafico · Vacanza · Impostazioni (con diagnosi).
- Modalità: Automatico / Manuale / Spento, più Vacanza (fino a data e ora, poi torna in Automatico).
- Programma **giorno per giorno** con «Copia su…»; **tre livelli** Giorno / Notte / Ridotta con
  temperatura unica per livello; max 6 fasce al giorno, la prima sempre alle 00:00, passi di 15 min.
- Programma salvato come testo unico (≤ 216 caratteri), giorni Lun→Dom separati da `|`,
  fasce `HHMM` + lettera livello: es. `0000N0630G0830R1730G2230N|…`.
- In Automatico, − / + valgono **1 ora** (ogni tocco riparte da un'ora), poi si torna al programma;
  pulsante «Riprendi programma» per annullare prima.
- Invio delle modifiche dopo ~1,5 s dall'ultimo tocco (meno scritture in memoria).
- Scheda **Grafico** (3/12/2026): ultime 6 / 12 / 24 h di temperatura, temperatura impostata
  (tratteggio a gradini) e fasce con caldaia accesa; minima, massima, media, tempo acceso.
  Storico in RAM della centralina, un punto ogni 5 min (288 punti), perso al riavvio;
  da esporre con un `text_sensor` a codifica compatta (da definire nella fase 2).

## Firmware (3/12/2026, compilato senza hardware)

- `firmware/termostato.yaml` (ESPHome 2026.11, ESP-IDF, `esp32-c3-devkitm-1`) + `firmware/termostato_logica.h`:
  tutta la logica (programma, temporanea, vacanza, isteresi, sicurezze, stato, storico) è nel `.h`,
  senza dipendenze da ESPHome, provata da `test/test_logica.cpp` (216 verifiche). Lo YAML collega solo
  sensori, relè ed entità. Ogni modifica alla logica passa prima dalle prove.
- Oggetti della logica (`g_logica`, `g_storico`, `g_ultima`, `g_notifiche`, `modo_da_testo`) in `firmware/termostato_globali.h`,
  non in `globals:`: ESPHome dichiara i globals prima di includere i nostri file.
- Compilato il 3/12/2026: RAM 44,2 %, flash 80,4 % della partizione (1,8 MB; HTTPS per Telegram ≈ +115 KB),
  nessun avviso sul nostro codice.
- `safe_mode` c'è già: ESPHome lo aggiunge con `ota:` (10 avvii falliti di fila → solo Wi-Fi + OTA per 5 min).
  Da verificare sul banco (pulsante «Prova safe mode») che in safe mode GPIO4 libero lasci il relè aperto.
- Regolazione ogni 10 s e a ogni dato del termometro; storico ogni 300 s.
- Relè `internal: true` (mai comandabile dalla pagina), `restore_mode: ALWAYS_OFF`.
- Tempo massimo: spegne e **blocca** finché si sceglie di nuovo una modalità (qualsiasi, anche la stessa).
- Vacanza senza ora valida: resta in vacanza. Temporanea misurata con `millis()` (vale anche senza ora).
- Pagina: `web_server` v3, `css_url`/`js_url` vuoti + `css_include`/`js_include` → solo la nostra pagina,
  nessuno script esterno; ESPHome aggiunge un `<esp-app>` vuoto che `termostato.js` rimuove.
  Accesso con autenticazione `digest`. Niente `api` (Home Assistant), niente captive portal.
- Entità per la pagina (nomi = quelli dello YAML): select **Modalità** (Automatico/Manuale/Spento/Vacanza);
  text **Programma**; datetime **Fine vacanza**; number **Temporanea** (non salvato), **Giorno**,
  **Ridotta**, **Notte**, **Manuale**, **Temperatura vacanza**, **Differenziale**, **Tempo massimo acceso**,
  **Termometro muto dopo**, **Temperatura senza ora**; button **Riprendi programma**;
  switch **Notifiche Telegram** e **Comandi da Telegram**; button **Messaggio di prova Telegram** (non «Prova …»: la pagina tratta
  ogni entità «Prova …» come firmware di banco); text_sensor **Stato**, **Storico** e **Telegram**; sensori Temperatura, Umidità, Batteria termometro,
  Segnale termometro, Segnale Wi-Fi, In funzione da, Memoria libera, Blocco libero più grande,
  Caldaia accesa oggi (s);
  binary_sensor Caldaia accesa; Indirizzo IP, Rete Wi-Fi, Versione.
- **Stato** (JSON): `{"m":"auto|manuale|spento|vacanza","f":"prog|temp|manuale|vacanza|riserva|","l":"G|R|N|",
  "r":20.5|null,"g":"|muto|scala|maxon","c":0|1,"tr":<secondi rimasti della temporanea>,
  "o":<ora valida 0|1>,"a":<secondi dall'ultimo dato del termometro, -1 = mai>,"t":<temperatura usata per decidere|null>}`.
  Attenzione: in ESPHome `on_value` (quindi regolazione e Stato) parte PRIMA che la pagina riceva il nuovo
  valore del sensore; per sapere su quale temperatura ha deciso la logica usare `t`.
  I testi degli avvisi (codice `g`) li scrive la pagina (`faultText` in `termostato.js`).

## Notifiche Telegram (3/12/2026)

- Logica in `termo::Notifiche` (`termostato_logica.h`, provata in `test_logica.cpp` e `stress_logica.cpp`):
  decide cosa e quando; lo YAML fa solo l'invio. Chiamata DOPO la decisione sul relè, legge soltanto.
- Avvisi: termometro muto (non nei primi «Termometro muto dopo» minuti dall'avvio), valore impossibile
  (se dura 1 min), tempo massimo, ritorno alla normalità (1 min; solo se il guasto era stato avvisato),
  vacanza finita da sola, pila ≤ 15 % (di nuovo dopo ≥ 30 %), avvio con il motivo (`esp_reset_reason`),
  riepilogo alle 21:00 (solo con l'ora; ore di caldaia, minima/massima/media, pila). Ora dell'evento davanti.
- Contro le raffiche: stesso avviso al massimo ogni 30 min (rimandato, non perso: se il guasto torna entro
  30 min e resta, l'avviso parte allo scadere; regola controllata anche dalla prova di resistenza), max 6 invii/ora, coda di 6 (si perde il più
  vecchio e il messaggio dopo dice quanti), invio fallito → nuovi tentativi dopo 1, 2, 5, 15, 30 min,
  scartato dopo 8; nessuna risposta in 60 s = fallito.
- Due orologi: avvisi sul tempo della logica (`ora_ms()`, accelerato sul banco), invii sul `millis()` vero.
- Invio: `interval` 5 s, solo con Wi-Fi collegato e ora SNTP valida (cioè con Internet), un messaggio alla
  volta, `http_request.post` JSON a `api.telegram.org` (HTTPS non bloccante su ESP-IDF, `verify_ssl: true`,
  timeout 4 s). Log di `http_request` a `NONE`: in caso di errore stamperebbe l'URL con il token.
- `telegram_token` / `telegram_chat_id` in `secrets.yaml` via `substitutions`; vuoti = non configurate.
- **Telegram** (JSON): `{"a":attive,"k":configurate,"q":in coda,"n":inviati,"e":ultimo errore (0, HTTP,
  -1 rete, -2 nessuna risposta),"r":secondi al prossimo tentativo,"u":"ultimo avviso deciso",
  "c":"ultimo comando ricevuto","z":messaggi da chat sconosciute ignorati}`.
  La pagina lo mostra in Impostazioni; `banco.py` lo usa per verificare gli avvisi (anche senza token).
- Finta centralina: notifiche «configurate» finte, i messaggi si stampano nel terminale.
- Da verificare sul vero: quanto si ferma il loop durante un invio fallito (linea morta), memoria libera
  durante l'handshake TLS, primo messaggio vero.

## Comandi da Telegram (3/12/2026)

- La centralina chiede `getUpdates` (limit 1, timeout 0, solo `message`) ogni 20 s, 2 s dopo un messaggio
  arrivato, dopo errori 40 s → 120 s al massimo (< 5 min di validità). Nessuna porta aperta, nessun webhook.
  Una sola connessione HTTPS alla volta: niente ascolto mentre un invio è in viaggio e viceversa
  (interval di 2 s per entrambi). `offset` −1 all'avvio: dei messaggi arretrati solo l'ultimo.
- Risposta illeggibile o troncata (buffer 3 kB): `cerca_update_id` trova almeno l'id e si passa oltre.
- Comandi accettati SOLO dalla chat di `telegram_chat_id` (id a 64 bit), non da bot; agli altri nessuna
  risposta, contati in `z`. Comando più vecchio di 5 min (centralina senza Internet) → non eseguito, lo dice.
- `capisci()` (parole intere, minuscole; emoji e accenti ignorati; virgola decimale; 5…30 °C a passi di 0,5):
  spegni/spento/off/stop → Spento; auto/automatico/programma → Automatico; accendi/manuale/on [+ numero]
  → Manuale (con la temperatura); stato/temperatura/caldaia/acceso → stato; start/aiuto/comandi → aiuto;
  numero da solo → in Automatico temporanea di 1 ora, in Manuale cambia la temperatura manuale, in Spento o
  Vacanza spiega cosa scrivere. **Un messaggio con «?» è sempre una domanda: non comanda mai.**
  Con una negazione (non/no/niente/mai) nessun comando: «non accendere» → «non ho capito»; «temperatura»
  da sola = stato, con un numero = cambia la temperatura. «Arrivato tardi» detto una volta sola finché non
  arriva un comando valido; riattivando «Comandi da Telegram» conta, come
  all'avvio, solo l'ultimo messaggio scritto nel frattempo (se ha meno di 5 minuti).
- Esecuzione nello YAML attraverso le entità (`make_call` su Manuale/Temporanea, poi Modalità): salvato,
  visibile in pagina, stesse sicurezze. Risposta dopo `regola` (stato vero, perché la caldaia è spenta).
- Risposte: davanti alla coda, anche con gli avvisi spenti, fuori dal limite di 6 all'ora. Ogni messaggio
  porta la tastiera fissa 🔥 Accendi · 🕒 Auto · ⛔ Spento · 🌡️ Stato (solo con i comandi attivi).
- Finta centralina: `POST /finta/telegram` (testo, chat, ritardo) = messaggio scritto nella chat;
  `GET /finta/telegram` = messaggi «mandati». Scenario di banco `telegram` (12 verifiche, saltato sul vero).
- Da verificare sul vero: primo comando, tempi di risposta, «Blocco libero più grande» stabile in 24–48 h
  (migliaia di handshake TLS al giorno possono frammentare la memoria).
- **Storico**: `300;<epoch ultimo punto o 0>;` + 4 caratteri base64url per punto (vedi `Storico` nel `.h`).

## Collegamento pagina ↔ ESPHome (3/12/2026)

- `esphome()` in `termostato.js`, usato quando non c'è `window.TermostatoBackend` (cioè fuori dall'anteprima).
- Stati: `EventSource('/events')`, eventi `state` con `id` = `"dominio/Nome entità"` (nomi dello YAML: se si
  rinomina un'entità va cambiata anche la pagina). Ping ogni 10 s: senza notizie per 25 s riapre la connessione.
- Comandi: `POST /dominio/Nome/azione`, corpo form (`value=` per number/text/datetime, `option=` per select,
  `press` per il button). Vacanza = Temperatura vacanza → Fine vacanza (`YYYY-MM-DD HH:MM:SS`, ora locale) → Modalità.
- `test/finta_centralina.py` (`.\strumenti.ps1 finta [--banco]`, http://127.0.0.1:8080): stesso protocollo;
  la regolazione è quella VERA (`termostato_logica.h` compilata in `test/ponte_logica.exe`, comandi a righe
  su stdin/stdout). Stato e Caldaia accesa escono a ogni passo, come sul firmware. `POST /finta/muto|ora|scala`
  per provare la pagina a mano; `FINTA_PONTE=<exe>` per provare una logica modificata.
  Provato il 3/12/2026: temporanea, Riprendi, modalità, grafico, termometro muto, ora mancante,
  impostazioni, programma, vacanza; anteprima con `simulazione.js` ancora funzionante.
- Da verificare sulla centralina vera: autenticazione digest con EventSource/fetch, ora locale di «Fine vacanza».

## Prove di resistenza (3/12/2026)

- `.\strumenti.ps1 stress` → `test/stress_logica.cpp`: 60 giorni a passi di 10 s con eventi casuali
  (termometro muto, valori assurdi, ora mancante, modalità/impostazioni/programmi/temporanee/vacanze a caso,
  `millis()` che riparte da zero) e regole di sicurezza controllate a ogni passo; più 300 000 programmi
  casuali o storpiati dati al lettore. Seme fisso, ~4 s. Esito: nessuna violazione. Verificato che trova
  gli errori: togliendo il controllo del termometro muto, il tempo massimo o il differenziale fallisce.
- `.\strumenti.ps1 carico [url utente]` → `test/carico.py`: 6 pagine collegate per 30 s, 60 comandi in
  sequenza + 12 in parallelo, comandi sbagliati (programma rotto, valore non numerico, modalità inesistente,
  relè interno), confronto della memoria libera. Sulla centralina vera usa solo comandi innocui.
  Con la finta centralina: nessun problema (misura la pagina e il protocollo, non la centralina).
- Pagina con centralina che cade: avviso immediato «Centralina non raggiungibile», ricollegamento da sola
  ~13 s dopo il ritorno, senza ricaricare.
- Da fare con l'hardware: `carico` sulla centralina vera (quante pagine regge il web_server, memoria),
  e una notte con la pagina aperta.

## Banco di prova per quando arriva l'hardware (3/12/2026)

- `firmware/banco.yaml` = `termostato.yaml` (package, stessa logica) + entità «Prova …»: temperatura finta
  con rampa e rumore, termometro muto, ora spostata / mancante, tempo della logica accelerato (Prova velocità),
  Wi-Fi spento 2 min, riavvio, safe mode, «Prova fine», contatto del relè letto su GPIO5 (COM a GND, NO a GPIO5).
  Regolazione ogni 1 s. Nome `termostato-banco`. La pagina mostra «FIRMWARE DI PROVA». MAI alla caldaia.
- Punti di iniezione in `termostato_globali.h` (`g_prova`, `ora_ms()`, `ora_logica()`, `termometro_accetta()`):
  presenti anche nel firmware normale ma inerti (nessuna entità li cambia): `ora_ms()` = `millis()`.
- `test/banco.py` (`.\strumenti.ps1 banco [url utente] [--solo …] [--contatto] [--senza-wifi]`): 10 scenari
  (isteresi con rampa e rumore, programma/giorni/ora legale e solare, temporanea, muto, fuori scala, tempo
  massimo, vacanza, senza ora, Wi-Fi, riavvio) + controllo continuo su ogni Stato: mai caldaia accesa con
  avviso, in Spento o senza richiesta. Rimette le impostazioni iniziali. Sul vero chiede conferma che il relè
  sia scollegato. Durata ~4 min con la finta (Wi-Fi 20 s), ~6 min sul banco (Wi-Fi 2 min).
- Provato il 3/12/2026 sulla finta centralina: 71 verifiche passate; inserendo uno alla volta tre errori
  nella logica (muto, tempo massimo, differenziale) gli scenari falliscono. Con le notifiche: 77 verifiche
  (avvisi muto, ritorno, valore impossibile, tempo massimo, vacanza, avvio); con i comandi da Telegram
  89 verifiche in 11 scenari. Firmware di banco compilato (RAM 44,7 %, flash 82,6 %). Sul banco vero con Telegram configurato gli scenari mandano messaggi veri
  (max 6 all'ora, gli altri aspettano): spegnere «Notifiche Telegram» se non si vogliono.
- Da vedere sul vero: l'impostazione cambiata un attimo prima del riavvio resta? (ESPHome salva in flash
  ogni minuto; il riavvio da pulsante dovrebbe salvare prima). Togliendo la corrente invece può perdersi.

## Strumenti (tutto dentro la cartella del progetto)

- `.\strumenti.ps1 installa | prove | stress | config | compila | carica | log | finta | carico`
  `| compila-banco | carica-banco | log-banco | banco` — vedi il file.
  `.venv\` (ESPHome + compilatore Zig, ~0,5 GB) e `.tools\` (ESP-IDF, cache, ~3 GB) sono ignorati da git.
- Senza `strumenti.ps1` ESPHome mette ESP-IDF in `AppData\Local\esphome`: usare sempre lo script
  (imposta `ESPHOME_ESP_IDF_PREFIX` ecc.). ESP-IDF non compila da Git Bash (MSYS): usare PowerShell.
- `firmware/secrets.yaml` (ignorato da git) va creato da `secrets.yaml.example`.

## Passi

1. Arrivo materiale: PVVX sul termometro (Chrome / Bluefy su iPhone, `pvvx.github.io/ATC_MiThermometer/TelinkMiFlasher.html`).
2. Firmware di prova (BLE + Wi-Fi + pagina + un messaggio Telegram), 24–48 h vicino alla caldaia.
3. Firmware di banco + `.\strumenti.ps1 banco` (relè scollegato dalla caldaia), poi la lista di prove a mano
   del README; infine firmware normale.
4. Collegamento alla caldaia.

## Regole

- `secrets.yaml` (Wi-Fi, token Telegram, password) mai nel repository.
- Il repository è **pubblico** sul GitHub personale del proprietario: niente dati personali, percorsi
  del PC o riferimenti ad altri ambiti nei file; identità git e chiave SSH solo in `.git/config`.
- Commit e push solo quando il proprietario lo chiede.
- Testi dell'interfaccia in italiano.
