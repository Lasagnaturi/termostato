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

**Notifiche Telegram** (facoltative): avvisi quando qualcosa non va (termometro muto o con valori assurdi,
tempo massimo, pila scarica), quando torna a posto, a fine vacanza e al riavvio, più un riepilogo alle 21; dalla scheda Analisi, su richiesta, gli ultimi giorni come grafico a caratteri.
Mai a raffica: stesso avviso al massimo ogni 30 minuti, non più di 6 messaggi all'ora.

**Comandi da Telegram**: dalla stessa chat, anche fuori casa, con i pulsanti sotto la chat o scrivendo
«accendi», «accendi 21», «auto», «spento», «21,5» (in Automatico vale un'ora), «tra 1 ora 23» o
«alle 18:30 22» (più tardi passa a Manuale; «annulla» la toglie), «stato». Risponde con lo
stato vero (per esempio «caldaia spenta: termometro muto»). Le sicurezze restano tutte valide; una domanda
(«è acceso?») non comanda mai; accetta solo la tua chat; un comando arrivato dopo più di 5 minuti non
viene eseguito.

## La pagina

Cinque schede: **Casa** (quadrante, − / + per un'ora, modalità, «Accendi più tardi…»), **Programma** (giorno per giorno, tre
livelli Giorno / Ridotta / Notte, «Copia su…»), **Analisi** (oggi, ultime 6 ore – 7 giorni, storico giornaliero
per settimana / mese / anno, file CSV da scaricare), **Vacanza**, **Impostazioni** con diagnosi.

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

La finta centralina (`test/finta_centralina.py`) risponde come il firmware e usa la stessa logica
(compilata in `test/ponte_logica.exe`): serve a provare la pagina e i comandi senza hardware.
I guasti si simulano con `POST /finta/muto`, `/finta/ora`, `/finta/scala`.

`.\strumenti.ps1 carico` è una prova di carico via HTTP (più pagine aperte, raffiche di comandi, comandi
sbagliati); con `.\strumenti.ps1 carico http://termostato.local utente` si prova la centralina vera,
usando solo comandi che non cambiano nulla.

## Banco di prova (quando arriva il materiale)

Prima di collegare la caldaia, tutti gli scenari si provano sul tavolo in pochi minuti con il
**firmware di banco** (`firmware/banco.yaml`): è il firmware vero più dei comandi «Prova …» che
iniettano temperatura (anche a rampa e con rumore), termometro muto, ora spostata o mancante,
Wi-Fi spento, riavvio, e accelerano il tempo (un'ora in un minuto). La pagina mostra «FIRMWARE DI PROVA».

**Il relè non deve essere collegato alla caldaia.** Facoltativo ma consigliato: un filo dal COM del relè
a GND e uno dal NO a GPIO5, così le prove leggono se il contatto si chiude davvero (`--contatto`).

```
.\strumenti.ps1 carica-banco                                      # una volta, via USB
.\strumenti.ps1 banco http://termostato-banco.local utente        # 10 scenari, circa 6 minuti
.\strumenti.ps1 banco http://termostato-banco.local utente --contatto
.\strumenti.ps1 carico http://termostato-banco.local utente       # più telefoni insieme
.\strumenti.ps1 carica                                            # alla fine: firmware normale, via USB
```

Gli scenari (`.\strumenti.ps1 banco --elenco`): temperatura che scende e sale piano (accensione sotto il
differenziale, spegnimento alla temperatura, niente accendi-spegni con il rumore), passaggi del programma,
giorni della settimana, ora legale e solare, − / + per un'ora, termometro muto, valori assurdi, tempo
massimo, fine vacanza, senza ora, Wi-Fi assente, riavvio. Durante tutti gli scenari ogni stato viene
controllato: mai caldaia accesa con un avviso, in Spento o senza temperatura richiesta.
Le stesse prove girano anche senza hardware: `.\strumenti.ps1 finta --banco` e, in un'altra finestra,
`.\strumenti.ps1 banco`.

### Prove a mano (non si automatizzano)

Con il firmware normale, relè ancora scollegato dalla caldaia, guardando la pagina:

- [ ] togliere la pila al termometro → dopo il tempo impostato avviso «Termometro muto» e caldaia spenta;
      rimessa la pila riparte da sola
- [ ] allontanare il termometro (altre stanze, piani) → annotare fin dove arriva il segnale Bluetooth
- [ ] staccare la corrente alla centralina con la caldaia accesa → alla riaccensione relè aperto finché
      non arriva un dato, impostazioni conservate (cambiate da più di un minuto)
- [ ] spegnere il router → la regolazione continua; la rete «Termostato» (192.168.4.1) mostra la pagina;
      riacceso il router torna da sola
- [ ] riavvio senza Internet (router acceso ma senza linea) → temperatura di riserva, poi programma
- [ ] due telefoni con la pagina aperta insieme, comandi da entrambi
- [ ] Telegram: messaggio di prova dalla pagina; poi router acceso ma senza linea → la pagina resta
      reattiva (un tentativo fallito ferma la centralina al massimo qualche secondo, e di rado)
- [ ] memoria libera mentre parte un messaggio (l'HTTPS chiede ~40 KB): non deve scendere sotto ~30 KB
- [ ] comandi da Telegram: «accendi 21», «auto», «spento», un numero, «stato» → risposta in ~20 s e pagina
      aggiornata; scrivere al bot da un altro account → nessuna risposta, «Messaggi da sconosciuti» sale
- [ ] accensione programmata: «tra 10 minuti 22» da Telegram e «Accendi più tardi…» dalla pagina → l'ora
      in pagina e nella risposta è quella giusta (ora locale); all'ora passa a Manuale e arriva l'avviso;
      programmarne una e staccare la corrente per 40 minuti → alla riaccensione «saltata», resta com'era
- [ ] relè in «safe mode» (la modalità di recupero dopo 10 avvii falliti): col firmware di banco premere
      «Prova safe mode» con la caldaia accesa → col tester il relè deve aprirsi e restare aperto;
      dopo 5 minuti riparte da solo
- [ ] scheda Analisi sulla centralina vera: Settimana / Mese / Anno si riempiono (i blocchi di giorni
      arrivano uno alla volta), «Scarica dati (CSV)» si apre con Excel con accenti e virgole giuste
- [ ] diario dopo mezzanotte: il giorno appena chiuso compare nello Storico; staccare la corrente
      subito dopo mezzanotte e riaccendere → il giorno c'è ancora; staccarla a metà giornata → si
      perdono al massimo gli ultimi 15 minuti
- [ ] 24–48 ore vicino alla caldaia, ancora scollegata: grafico, memoria libera e «blocco più grande»
      stabili (non devono calare giorno dopo giorno), segnali stabili,
      riepilogo Telegram alle 21

Se Windows non permette di eseguire lo script: `powershell -ExecutionPolicy Bypass -File .\strumenti.ps1 prove`.

Prima di compilare copia `firmware/secrets.yaml.example` in `firmware/secrets.yaml` e riempilo
(Wi-Fi, password della pagina, MAC del termometro). `secrets.yaml` non va mai nel repository.

### Telegram

1. In Telegram scrivi a **@BotFather** → `/newbot` → scegli nome e username: ti dà il **token**.
2. Scrivi un messaggio qualsiasi al tuo bot, poi apri nel browser
   `https://api.telegram.org/bot<TOKEN>/getUpdates` e copia il numero dopo `"chat":{"id":`.
3. Metti token e numero in `secrets.yaml` (`telegram_token`, `telegram_chat_id`) e ricarica il firmware.
4. Nella pagina, Impostazioni → «Notifiche Telegram» → «Manda un messaggio di prova».

Poi scrivi «stato» al bot: risponde entro una ventina di secondi e da lì compaiono i pulsanti.
I comandi si possono spegnere dalla pagina («Comandi dalla chat: No»).

Con i due campi vuoti le notifiche restano disattivate. Sul banco di prova gli scenari generano avvisi veri:
se non li vuoi, metti «Spente» prima di lanciarli.

## File

| Percorso | Cosa contiene |
|---|---|
| `firmware/termostato.yaml` | firmware ESPHome: sensori, relè, impostazioni, pagina |
| `firmware/termostato_logica.h` | logica e sicurezze, indipendenti da ESPHome |
| `test/test_logica.cpp` | prove della logica sul PC |
| `firmware/banco.yaml` | firmware di banco: il firmware vero più i comandi di prova |
| `test/banco.py` | scenari automatici sul banco (o sulla finta centralina) |
| `test/finta_centralina.py`, `test/ponte_logica.cpp` | finta centralina con la logica vera |
| `test/stress_logica.cpp`, `test/carico.py` | prove di resistenza della logica e di carico via HTTP |
| `web/termostato.css`, `web/termostato.js` | la pagina, inclusa nel firmware |
| `web/simulazione.js`, `web/anteprima.html` | solo per la prova con dati finti |
| `strumenti.ps1` | installazione, prove, compilazione, caricamento |
| `CLAUDE.md` | decisioni di progetto, collegamenti, requisiti |

**Attenzione:** collegare solo a un ingresso termostato a bassa tensione; se sui fili della caldaia ci
sono 230 V serve un tecnico.
