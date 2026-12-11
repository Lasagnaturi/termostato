// Prove della logica del termostato sul PC.  Esecuzione: vedi README («Prove della logica»).
#include "../firmware/termostato_logica.h"
#include "memoria_finta.h"

#include <cstdio>
#include <vector>

using namespace termo;

static int totali = 0, fallite = 0;
#define VERIFICA(c)                                                   \
  do {                                                                \
    totali++;                                                         \
    if (!(c)) {                                                       \
      fallite++;                                                      \
      std::printf("  FALLITA riga %d: %s\n", __LINE__, #c);           \
    }                                                                 \
  } while (0)
#define CASO(nome) std::printf("- %s\n", nome)

constexpr uint32_t MIN = 60000, ORA = 3600000;

// Lunedì alle hh:mm, orologio valido, lettura fresca
static Ingressi ingresso(float t, int giorno, int hh, int mm, uint32_t ora_ms) {
  Ingressi in;
  in.ora_ms = ora_ms;
  in.orologio = true;
  in.giorno = giorno;
  in.minuto = hh * 60 + mm;
  in.epoch = 1800000000LL + ora_ms / 1000;
  in.lettura = true;
  in.temperatura = t;
  in.lettura_ms = ora_ms;
  return in;
}

static void programma() {
  CASO("programma: lettura, scrittura, livelli");
  Programma p{};
  VERIFICA(leggi_programma(PROGRAMMA_PREDEFINITO, p));
  const std::string corto = scrivi_programma(p);  // la forma corta, come la scrive la pagina
  VERIFICA(corto == "000N062G082R172G222N|000N062G082R172G222N|000N062G082R172G222N|"
                    "000N062G082R172G222N|000N062G082R172G222N|000N080G230N|000N080G222N");
  {
    Programma c{};
    VERIFICA(leggi_programma(corto, c) && stesso_programma(c, p));
  }
  VERIFICA(livello_a(p, 0, 0) == 'N');
  VERIFICA(livello_a(p, 0, 6 * 60 + 29) == 'N');
  VERIFICA(livello_a(p, 0, 6 * 60 + 30) == 'G');
  VERIFICA(livello_a(p, 0, 12 * 60) == 'R');
  VERIFICA(livello_a(p, 0, 23 * 60 + 59) == 'N');
  VERIFICA(livello_a(p, 5, 9 * 60) == 'G');   // sabato
  VERIFICA(livello_a(p, 6, 22 * 60 + 45) == 'N');  // domenica dopo le 22:30

  CASO("programma: testi non validi rifiutati, programma precedente intatto");
  const char *cattivi[] = {
      "",                                                      // vuoto
      "0000N|0000N|0000N|0000N|0000N|0000N",                   // 6 giorni
      "0000N|0000N|0000N|0000N|0000N|0000N|0000N|0000N",       // 8 giorni
      "0100N|0000N|0000N|0000N|0000N|0000N|0000N",             // prima fascia non alle 00:00
      "0000N0800G0700R|0000N|0000N|0000N|0000N|0000N|0000N",   // orari non crescenti
      "0000N0800X|0000N|0000N|0000N|0000N|0000N|0000N",        // livello sconosciuto
      "0000N2460G|0000N|0000N|0000N|0000N|0000N|0000N",        // ora 24
      "0000N0100G0200N0300G0400N0500G0600N0700G0800N|0000N|0000N|0000N|0000N|0000N|0000N",  // 9 fasce
      "000N010G020N030G040N050G060N070G080N|000N|000N|000N|000N|000N|000N",  // 9 fasce, forma corta
      "000N064G|000N|000N|000N|000N|000N|000N",               // quarto d'ora 4 (non esiste)
      "000N06G|000N|000N|000N|000N|000N|000N",                 // orario di 2 cifre
      "000N00630G|000N|000N|000N|000N|000N|000N",              // orario di 5 cifre
      "000N062|000N|000N|000N|000N|000N|000N",                 // forma corta troncata
      "0000N08|0000N|0000N|0000N|0000N|0000N|0000N",           // fascia troncata
      "0000N||0000N|0000N|0000N|0000N|0000N",                  // giorno vuoto
  };
  for (const char *c : cattivi) {
    Programma q = p;
    VERIFICA(!leggi_programma(c, q));
    VERIFICA(stesso_programma(q, p));
  }
  Programma q{};
  VERIFICA(leggi_programma("0000N0100G0200N0300G0400N0500G|0000G|0000R|0000N|0000N|0000N|0000N", q));

  CASO("programma: 8 fasce, forma corta e vecchia insieme");
  VERIFICA(leggi_programma("0000N0100G0200N0300G0400N0500G0600N0700G|0000G|0000R|0000N|0000N|0000N|0000N", q));
  VERIFICA(q.g[0].n == 8 && q.g[0].f[7].minuto == 7 * 60 && q.g[0].f[7].livello == 'G');
  VERIFICA(leggi_programma("000N0630G082R1745G|000N|000N|000N|000N|000N|000N", q));  // mescolate
  VERIFICA(q.g[0].n == 4 && q.g[0].f[1].minuto == 6 * 60 + 30 && q.g[0].f[2].minuto == 8 * 60 + 30 &&
           q.g[0].f[3].minuto == 17 * 60 + 45);
  VERIFICA(scrivi_programma(q).substr(0, 17) == "000N062G082R173G|");
  {
    std::string pieno;  // 8 fasce ogni giorno: in forma corta ci sta nei 255 caratteri di ESPHome
    for (int d = 0; d < 7; d++) pieno += std::string(d ? "|" : "") + "000N061G072R110G133N171G202R223N";
    VERIFICA(pieno.size() == 230 && leggi_programma(pieno, q) && scrivi_programma(q) == pieno);
    VERIFICA(livello_a(q, 3, 23 * 60 + 50) == 'N' && livello_a(q, 3, 22 * 60 + 44) == 'R');
  }
}

static void automatico() {
  CASO("automatico: segue il programma con isteresi");
  Termostato t;
  // lunedì 07:00 → Giorno 20,5°, isteresi 0,3: si accende sotto 20,2
  Uscita u = t.passo(ingresso(20.3f, 0, 7, 0, 1000));
  VERIFICA(u.fonte == Fonte::PROGRAMMA && u.livello == 'G' && u.richiesta == 20.5f);
  VERIFICA(!u.rele);
  u = t.passo(ingresso(20.1f, 0, 7, 1, 2000));
  VERIFICA(u.rele);
  u = t.passo(ingresso(20.4f, 0, 7, 2, 3000));
  VERIFICA(u.rele);                          // resta acceso fino a 20,5
  u = t.passo(ingresso(20.5f, 0, 7, 3, 4000));
  VERIFICA(!u.rele);
  u = t.passo(ingresso(20.3f, 0, 7, 4, 5000));
  VERIFICA(!u.rele);                         // resta spento fino a sotto 20,2

  CASO("automatico: cambio di fascia");
  u = t.passo(ingresso(19.0f, 0, 8, 30, 6000));  // Ridotta 18°
  VERIFICA(u.livello == 'R' && !u.rele);

  CASO("automatico senza ora → temperatura di riserva");
  Ingressi in = ingresso(16.0f, 0, 12, 0, 7000);
  in.orologio = false;
  u = t.passo(in);
  VERIFICA(u.fonte == Fonte::RISERVA && u.richiesta == 17.0f && u.rele);
}

static void temporanea() {
  CASO("temporanea: vale 1 ora poi torna il programma");
  Termostato t;
  uint32_t t0 = 10 * MIN;
  t.temporanea(22.0f, t0);
  Uscita u = t.passo(ingresso(20.0f, 0, 12, 0, t0));
  VERIFICA(u.fonte == Fonte::TEMPORANEA && u.richiesta == 22.0f && u.rele);
  VERIFICA(u.temporanea_resta_s == 3600);
  u = t.passo(ingresso(20.0f, 0, 12, 59, t0 + 59 * MIN));
  VERIFICA(u.fonte == Fonte::TEMPORANEA && u.temporanea_resta_s == 60);
  u = t.passo(ingresso(20.0f, 0, 13, 0, t0 + ORA));
  VERIFICA(u.fonte == Fonte::PROGRAMMA && u.richiesta == 18.0f && !u.rele);

  CASO("temporanea: un nuovo tocco fa ripartire l'ora");
  t.temporanea(21.0f, t0);
  t.temporanea(21.5f, t0 + 50 * MIN);
  u = t.passo(ingresso(21.0f, 0, 13, 0, t0 + 70 * MIN));
  VERIFICA(u.fonte == Fonte::TEMPORANEA && u.richiesta == 21.5f);

  CASO("temporanea: funziona anche quando millis() ricomincia da zero (dopo ~49 giorni)");
  Termostato w;
  uint32_t quasi = 0xFFFFFFFFu - 10 * MIN;
  w.temporanea(22.0f, quasi);
  u = w.passo(ingresso(20.0f, 0, 12, 0, quasi + 30 * MIN));  // valore ricominciato da 0
  VERIFICA(u.fonte == Fonte::TEMPORANEA);
  u = w.passo(ingresso(20.0f, 0, 12, 0, quasi + ORA));
  VERIFICA(u.fonte == Fonte::PROGRAMMA);

  CASO("temporanea: ignorata fuori da Automatico, annullata cambiando modalità");
  Termostato m;
  m.imposta_modo(Modo::MANUALE);
  m.temporanea(25.0f, 0);
  VERIFICA(!m.temporanea_attiva());
  m.imposta_modo(Modo::AUTOMATICO);
  m.temporanea(25.0f, 0);
  m.imposta_modo(Modo::AUTOMATICO);
  VERIFICA(!m.temporanea_attiva());
}

static void modalita() {
  CASO("manuale e spento");
  Termostato t;
  t.imp.manuale = 19.0f;
  t.imposta_modo(Modo::MANUALE);
  Uscita u = t.passo(ingresso(18.0f, 0, 3, 0, 1000));
  VERIFICA(u.fonte == Fonte::MANUALE && u.rele);
  t.imposta_modo(Modo::SPENTO);
  u = t.passo(ingresso(5.0f, 0, 3, 0, 2000));
  VERIFICA(u.fonte == Fonte::NESSUNA && std::isnan(u.richiesta) && !u.rele);

  CASO("vacanza: temperatura di vacanza, poi torna in Automatico alla scadenza");
  Ingressi in = ingresso(10.0f, 2, 12, 0, 5000);
  t.imposta_fine_vacanza(in.epoch + 3600);
  t.imposta_modo(Modo::VACANZA);
  u = t.passo(in);
  VERIFICA(u.fonte == Fonte::VACANZA && u.richiesta == 12.0f && u.rele);
  in.epoch += 3600;
  u = t.passo(in);
  VERIFICA(t.modo() == Modo::AUTOMATICO && u.fonte == Fonte::PROGRAMMA);

  CASO("vacanza senza ora: resta in vacanza (non si sa se è scaduta)");
  t.imposta_modo(Modo::VACANZA);
  in.orologio = false;
  u = t.passo(in);
  VERIFICA(t.modo() == Modo::VACANZA && u.fonte == Fonte::VACANZA);
}

static void sicurezze() {
  CASO("sicurezza: nessun dato dall'avvio → spento");
  Termostato t;
  Ingressi in = ingresso(15.0f, 0, 7, 0, 1000);
  in.lettura = false;
  Uscita u = t.passo(in);
  VERIFICA(u.guasto == Guasto::MUTO && !u.rele);

  CASO("sicurezza: termometro muto oltre 5 minuti → spento, poi riprende");
  in = ingresso(15.0f, 0, 7, 0, 10 * MIN);
  u = t.passo(in);
  VERIFICA(u.rele);
  in.ora_ms = 10 * MIN + 5 * MIN;  // esattamente 5 minuti: ancora buono
  u = t.passo(in);
  VERIFICA(u.guasto == Guasto::NESSUNO && u.rele);
  in.ora_ms = 10 * MIN + 5 * MIN + 1;
  u = t.passo(in);
  VERIFICA(u.guasto == Guasto::MUTO && !u.rele);
  in.lettura_ms = in.ora_ms;  // torna un dato
  u = t.passo(in);
  VERIFICA(u.guasto == Guasto::NESSUNO && u.rele);

  CASO("sicurezza: valori fuori scala o mancanti → spento");
  float cattivi[] = {NAN, -20.0f, 60.0f, 45.1f, -5.1f};
  for (float v : cattivi) {
    Termostato s;
    u = s.passo(ingresso(v, 0, 7, 0, 1000));
    VERIFICA(u.guasto == Guasto::FUORI_SCALA && !u.rele);
  }

  CASO("sicurezza: tempo massimo acceso → spento e bloccato finché si cambia modalità");
  Termostato m;
  m.imp.max_acceso_h = 4;
  u = m.passo(ingresso(15.0f, 0, 7, 0, 0));
  VERIFICA(u.rele);
  u = m.passo(ingresso(15.0f, 0, 10, 59, 4 * ORA - 1));
  VERIFICA(u.rele);
  u = m.passo(ingresso(15.0f, 0, 11, 0, 4 * ORA));
  VERIFICA(!u.rele && u.guasto == Guasto::TEMPO_MASSIMO && m.bloccato());
  u = m.passo(ingresso(15.0f, 0, 12, 0, 5 * ORA));
  VERIFICA(!u.rele && u.guasto == Guasto::TEMPO_MASSIMO);
  m.imposta_modo(Modo::AUTOMATICO);
  u = m.passo(ingresso(15.0f, 0, 12, 1, 5 * ORA + MIN));
  VERIFICA(u.rele && u.guasto == Guasto::NESSUNO);

  CASO("sicurezza: il conteggio del tempo massimo riparte a ogni spegnimento");
  Termostato c;
  u = c.passo(ingresso(15.0f, 0, 7, 0, 0));
  u = c.passo(ingresso(20.5f, 0, 9, 0, 3 * ORA));  // raggiunta, si spegne
  VERIFICA(!u.rele);
  u = c.passo(ingresso(15.0f, 0, 9, 1, 3 * ORA + MIN));
  u = c.passo(ingresso(15.0f, 0, 12, 0, 6 * ORA));
  VERIFICA(u.rele && !c.bloccato());

  CASO("sicurezza: tempo massimo 0 = nessun limite");
  Termostato z;
  z.imp.max_acceso_h = 0;
  z.passo(ingresso(15.0f, 0, 7, 0, 0));
  u = z.passo(ingresso(15.0f, 0, 7, 0, 10 * ORA));
  VERIFICA(u.rele);
}

static bool ha(const std::string &s, const char *x);

static void testi() {
  CASO("stato per la pagina");
  Termostato t;
  Ingressi in = ingresso(20.0f, 0, 7, 0, 13000);
  in.lettura_ms = 1000;  // ultimo dato 12 s fa
  Uscita u = t.passo(in);
  VERIFICA(stato_json(t, u, in) ==
           "{\"m\":\"auto\",\"f\":\"prog\",\"l\":\"G\",\"r\":20.5,\"g\":\"\",\"c\":1,\"tr\":0,\"o\":1,\"a\":12,\"t\":20.00}");
  t.imposta_modo(Modo::SPENTO);
  in.orologio = false;
  in.lettura = false;
  u = t.passo(in);
  VERIFICA(stato_json(t, u, in) ==
           "{\"m\":\"spento\",\"f\":\"\",\"l\":\"\",\"r\":null,\"g\":\"muto\",\"c\":0,\"tr\":0,\"o\":0,\"a\":-1,\"t\":null}");
  t.imposta_modo(Modo::AUTOMATICO);
  t.temporanea(22.0f, 0);
  in = ingresso(20.0f, 0, 7, 0, 600000);
  u = t.passo(in);
  VERIFICA(stato_json(t, u, in) ==
           "{\"m\":\"auto\",\"f\":\"temp\",\"l\":\"\",\"r\":22.0,\"g\":\"\",\"c\":1,\"tr\":3000,\"o\":1,\"a\":0,\"t\":20.00}");

  CASO("storico: codifica e giro dopo 1008 punti (7 giorni a 10 minuti)");
  Storico s;
  VERIFICA(s.testo() == "600;0;");
  s.aggiungi(20.5f, 21.0f, true, 1800000000LL);
  // 20,5 → 305 = 4·64+49 → "Ex"; 21,0 → 310·2+1 = 621 = 9·64+45 → "Jt"
  VERIFICA(s.testo() == "600;1800000000;ExJt");
  s.aggiungi(NAN, NAN, false, 1800000600LL);
  VERIFICA(s.testo() == "600;1800000600;ExJt___-");  // 4095 → "__", 2047·2 = 4094 → "_-"
  for (int k = 0; k < 1100; k++) s.aggiungi(18.0f, 18.0f, false, 0);
  VERIFICA(s.punti() == Storico::N);
  VERIFICA(s.testo().size() == 6 + Storico::N * 4);

  CASO("riepilogo su richiesta: un carattere per ora, giorni dal calendario");
  {
    Termostato t;
    Storico st;
    VERIFICA(riepilogo_storico(st, t) == "📈 Nessun dato registrato dall'ultimo avvio della centralina.");
    Ingressi in0 = ingresso(20.0f, 4, 9, 0, 0);  // epoch 1800000000 = venerdì 15/1/2027 09:00 ora locale
    in0.data = giorni_civili(2027, 1, 15);
    t.passo(in0);
    for (int k = 0; k < 18; k++)            // 3 ore: 18,0 → 19,7 °C, caldaia accesa i primi 90 minuti
      st.aggiungi(18.0f + k * 0.1f, 20.0f, k < 9, 1800000000LL + k * 600);
    std::string r = riepilogo_storico(st, t);
    VERIFICA(ha(r, "🌡️ T, più scuro = più caldo: ░ 18,2 °C → █ 19,4 °C\n") && testo_html(r));  // medie orarie 18,25 · 18,85 · 19,45
    VERIFICA(ha(r, "\n<b>Ven 15/1</b> · 18,0–19,7 °C · caldaia 1 h 30 min\n<pre>T ░▓█\nC ██·\n  9</pre>"));
    VERIFICA(ha(r, "In tutto: caldaia accesa 1 h 30 min."));
    VERIFICA(!ha(r, "senza ora"));
    Termostato senza;  // nessun passo: ora sconosciuta → giorni contati dal primo dato
    r = riepilogo_storico(st, senza);
    VERIFICA(ha(r, "senza ora") && ha(r, "\n<b>Giorno 1</b> · "));
    for (int k = 18; k < 144; k++) st.aggiungi(19.0f, 20.0f, false, 1800000000LL + k * 600);  // giorno intero
    r = riepilogo_storico(st, senza);
    VERIFICA(ha(r, "\n  0     6     12    18</pre>"));
    VERIFICA(!testo_html("📈 Nessun dato registrato dall'ultimo avvio della centralina."));
  }
}

// ---------------------------------------------------------------- notifiche
// Termostato + notifiche a passi di 10 s, come nel firmware. Il tempo reale degli invii = ms.
struct Sim {
  Termostato t;
  Notifiche n;
  MemoriaFinta mem;
  Diario d;
  uint32_t ms = 0;
  int giorno = 0, min0 = 7 * 60;  // giorno e ora a ms = 0
  bool orologio = true, lettura = true, nuovi = true;  // nuovi = arriva un dato a ogni passo
  float temp = 20.0f, pila = 80.0f;
  uint32_t lettura_ms = 0;
  Uscita u;
  Sim() { n.configurate = true, d.avvio(mem); }
  void per(uint32_t durata) {
    uint32_t fine = ms + durata;
    while (ms < fine) ms += 10000, passo();
  }
  void passo() {
    Ingressi in;
    in.ora_ms = ms;
    in.orologio = orologio;
    int m = min0 + static_cast<int>(ms / 60000);
    in.giorno = (giorno + m / 1440) % 7;
    in.minuto = m % 1440;
    in.epoch = 1800000000LL + ms / 1000;
    in.data = 20000 + m / 1440;
    if (lettura && nuovi) lettura_ms = ms;
    in.lettura = lettura;
    in.temperatura = temp;
    in.lettura_ms = lettura_ms;
    Modo prima = t.modo();
    u = t.passo(in);
    d.passo(in, u);
    n.passo(t, u, in, prima, pila, d);
  }
  int invia() {  // Telegram risponde subito 200 a tutto quello che può partire
    std::string s;
    int k = 0;
    while (n.da_inviare(ms, s)) n.esito(true, ms, 200), k++, testi.push_back(s);
    return k;
  }
  std::vector<std::string> testi;
};
static bool ha(const std::string &s, const char *x) { return s.find(x) != std::string::npos; }

static void notifiche() {
  CASO("notifiche: appena acceso il termometro non è ancora «muto»");
  {
    Sim s;
    s.lettura = false;
    s.per(4 * MIN);
    VERIFICA(s.n.in_coda() == 0);
    s.per(2 * MIN);
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "Termometro muto da più di 5 min"));
    VERIFICA(ha(s.n.ultimo(), "07:05 · "));  // orario dell'evento davanti
    VERIFICA(s.invia() == 1);

    CASO("notifiche: ritorno alla normalità dopo 1 minuto, una volta sola");
    s.lettura = true;
    s.per(30000);
    VERIFICA(s.n.in_coda() == 0);
    s.per(40000);
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "di nuovo regolare (20,0 °C)"));
    s.invia();

    CASO("notifiche: stesso avviso non prima di 30 minuti (e il ritorno taciuto)");
    s.nuovi = false;  // il termometro smette di nuovo
    s.per(6 * MIN);
    VERIFICA(s.u.guasto == Guasto::MUTO && s.n.in_coda() == 0);
    s.nuovi = true;
    s.per(2 * MIN);
    VERIFICA(s.n.in_coda() == 0);
    s.per(30 * MIN);
    s.nuovi = false;
    s.per(6 * MIN);
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "Termometro muto"));
  }

  CASO("notifiche: guasto che torna entro 30 minuti e RESTA → avviso rimandato, non perso");
  {
    Sim s;
    s.lettura = false;
    s.per(6 * MIN);  // «muto» alle 07:05 (310 s)
    s.lettura = true;
    s.per(2 * MIN);  // «di nuovo regolare»
    VERIFICA(s.invia() == 2);
    s.nuovi = false;  // la pila muore davvero
    s.per(20 * MIN);
    VERIFICA(s.u.guasto == Guasto::MUTO && s.n.in_coda() == 0);
    s.per(10 * MIN);  // passati 30 minuti dal primo avviso
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "Termometro muto"));
    s.invia();
    s.per(2 * 60 * MIN);
    VERIFICA(s.n.in_coda() == 0);  // una volta sola
  }

  CASO("notifiche: valore assurdo che va e viene → niente; fisso per 1 minuto → un avviso");
  {
    Sim s;
    for (int k = 0; k < 60; k++) s.temp = (k % 2) ? 50.0f : 20.0f, s.per(10000);
    VERIFICA(s.n.in_coda() == 0);
    s.temp = 60.0f;
    s.per(2 * MIN);
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "valore impossibile (60,0 °C)"));
  }

  CASO("notifiche: tempo massimo, nessun messaggio quando si sblocca");
  {
    Sim s;
    s.t.imp.max_acceso_h = 1;
    s.temp = 15.0f;
    s.per(59 * MIN);
    VERIFICA(s.u.rele && s.n.in_coda() == 0);
    s.per(2 * MIN);
    VERIFICA(!s.u.rele && s.n.in_coda() == 1 && ha(s.n.ultimo(), "accesa per 1 ora di fila"));
    s.t.imposta_modo(Modo::AUTOMATICO);
    s.per(5 * MIN);
    VERIFICA(s.u.rele && s.n.in_coda() == 1);
  }

  CASO("notifiche: vacanza finita da sola, una volta");
  {
    Sim s;
    s.t.imposta_fine_vacanza(1800000000LL + 600);
    s.t.imposta_modo(Modo::VACANZA);
    s.per(9 * MIN);
    VERIFICA(s.n.in_coda() == 0);
    s.per(3 * MIN);
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "Vacanza finita"));
    s.per(10 * MIN);
    VERIFICA(s.n.in_coda() == 1);
  }

  CASO("notifiche: pila scarica una volta, di nuovo dopo il cambio");
  {
    Sim s;
    s.pila = 14;
    s.per(MIN);
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "Pila del termometro quasi scarica (14 %)"));
    s.per(60 * MIN);
    s.pila = 20;
    s.per(MIN);
    VERIFICA(s.n.in_coda() == 1);
    s.pila = 100;
    s.per(MIN);
    s.pila = 12;
    s.per(MIN);
    VERIFICA(s.n.in_coda() == 2);
  }

  CASO("notifiche: riepilogo alle 21, uno al giorno; niente se acceso dopo le 21");
  {
    Sim s;
    s.min0 = 20 * 60;  // lunedì 20:00: livello Giorno 20,5, casa a 20,0 → caldaia accesa
    s.per(59 * MIN);
    VERIFICA(s.n.in_coda() == 0);
    s.per(2 * MIN);
    VERIFICA(s.n.in_coda() == 1);
    const std::string &r = s.n.ultimo();
    VERIFICA(ha(r, "📊 Oggi (dalle 20:00): caldaia accesa 0 h 59 min"));
    VERIFICA(ha(r, "0 h 59 min · 1 accensione · minima 20,0 °C · massima 20,0 °C · media 20,0 °C · pila 80 %."));
    s.invia();
    s.per(24 * 60 * MIN);  // il giorno dopo alle 21:01
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "📊 Oggi: caldaia accesa"));

    Sim d;
    d.min0 = 21 * 60 + 30;
    d.per(60 * MIN);
    VERIFICA(d.n.in_coda() == 0);
    Sim o;  // senza ora: nessun riepilogo
    o.orologio = false;
    o.min0 = 20 * 60;
    o.per(2 * 60 * MIN);
    VERIFICA(o.n.in_coda() == 0);
  }

  CASO("notifiche: coda di 6, al massimo 6 invii all'ora, avvisi persi segnalati");
  {
    Sim s;
    for (int k = 0; k < 10; k++) s.n.prova();
    VERIFICA(s.n.in_coda() == Notifiche::MAX_CODA && s.n.persi() == 4);
    VERIFICA(s.invia() == 6);
    VERIFICA(ha(s.testi[0], "(4 avvisi persi"));
    VERIFICA(!ha(s.testi[1], "persi"));
    // persi MENTRE un messaggio viaggia: si dicono col messaggio dopo, non si dimenticano
    Notifiche n;
    n.configurate = true;
    for (int k = 0; k < 6; k++) n.prova();
    std::string a, b;
    VERIFICA(n.da_inviare(0, a));
    n.prova();  // coda piena: se ne perde uno
    n.esito(true, 1000, 200);
    VERIFICA(n.da_inviare(2000, b) && ha(b, "(1 avvisi persi"));
    s.n.prova();
    std::string m;
    VERIFICA(!s.n.da_inviare(s.ms + 30 * MIN, m));
    VERIFICA(s.n.da_inviare(s.ms + 61 * MIN, m));
  }

  CASO("notifiche: invio fallito → attese crescenti; nessuna risposta = fallito");
  {
    Notifiche n;
    n.configurate = true;
    n.prova();
    std::string m;
    VERIFICA(n.da_inviare(0, m));
    VERIFICA(!n.da_inviare(1000, m));  // in viaggio
    n.esito(false, 1000, 401);
    VERIFICA(ha(n.stato_json(1000), "\"e\":401,\"r\":60,"));
    VERIFICA(!n.da_inviare(30000, m));
    VERIFICA(n.da_inviare(61000, m));
    n.esito(false, 61000, -1);
    VERIFICA(!n.da_inviare(61000 + MIN + 30000, m));  // ora l'attesa è di 2 minuti
    VERIFICA(n.da_inviare(61000 + 2 * MIN, m));
    // nessuna risposta per 60 s: conta come fallito (codice -2), poi si attende
    VERIFICA(!n.da_inviare(61000 + 2 * MIN + 61000, m));
    VERIFICA(ha(n.stato_json(61000 + 2 * MIN + 61000), "\"e\":-2,"));
    VERIFICA(n.in_coda() == 1);
    for (uint32_t r = 0, k = 0; k < 20; k++) {  // sempre fallito: dopo 8 tentativi si scarta
      r += 31 * MIN;
      if (n.da_inviare(r, m)) n.esito(false, r, 400);
    }
    VERIFICA(n.in_coda() == 0 && n.persi() == 1);
  }

  CASO("notifiche: spente o non configurate → nessun messaggio in coda");
  {
    Notifiche n;
    n.prova();
    VERIFICA(n.in_coda() == 0);  // senza token
    n.configurate = true;
    n.prova();
    n.prova();
    n.imposta_attive(false);
    VERIFICA(n.in_coda() == 0);
    n.prova();
    std::string m;
    VERIFICA(n.in_coda() == 0 && !n.da_inviare(0, m));
    VERIFICA(ha(n.ultimo(), "Messaggio di prova"));  // l'ultimo evento resta visibile
    VERIFICA(n.stato_json(0).rfind("{\"a\":0,\"k\":1,\"q\":0,\"n\":0,\"e\":0,\"r\":0,\"u\":\"👋 ", 0) == 0);
  }
}

// ---------------------------------------------------------------- comandi da Telegram
static void comandi() {
  const Modo A = Modo::AUTOMATICO, M = Modo::MANUALE, S = Modo::SPENTO, V = Modo::VACANZA;
  auto az = [](const char *t, Modo m) { return capisci(t, m).a; };

  CASO("comandi: pulsanti con emoji e parole libere");
  VERIFICA(az("🔥 Accendi", S) == Azione::ACCENDI);
  VERIFICA(az("🕒 Auto", M) == Azione::AUTOMATICO);
  VERIFICA(az("⛔ Spento", A) == Azione::SPENTO);
  VERIFICA(az("🌡️ Stato", A) == Azione::STATO);
  VERIFICA(az("accendi riscaldamento", S) == Azione::ACCENDI);
  VERIFICA(az("Spegni il riscaldamento", A) == Azione::SPENTO);
  VERIFICA(az("torna al programma", M) == Azione::AUTOMATICO);
  VERIFICA(az("/start", A) == Azione::AIUTO);
  VERIFICA(az("/accendi@TermostatoBot", A) == Azione::ACCENDI);
  VERIFICA(az("", A) == Azione::AIUTO);
  VERIFICA(az("ciao", A) == Azione::NON_CAPITO);
  VERIFICA(az("autostrada", A) == Azione::NON_CAPITO);  // parole intere, non pezzi
  VERIFICA(az("riaccendilo dopo", A) == Azione::NON_CAPITO);

  CASO("comandi: una negazione non fa mai il contrario");
  VERIFICA(az("non accendere", S) == Azione::NON_CAPITO);
  VERIFICA(az("non accendere il riscaldamento", S) == Azione::NON_CAPITO);
  VERIFICA(az("non spegnere", A) == Azione::NON_CAPITO);
  VERIFICA(az("no, auto", M) == Azione::NON_CAPITO);
  VERIFICA(az("non 22", A) == Azione::NON_CAPITO);
  VERIFICA(az("non lo so", A) == Azione::NON_CAPITO);

  CASO("comandi: «temperatura» con un numero cambia la temperatura, da sola chiede lo stato");
  VERIFICA(capisci("metti la temperatura a 22", A).a == Azione::TEMPORANEA);
  VERIFICA(capisci("temperatura 22", M).a == Azione::MANUALE_T && capisci("temperatura 22", M).t == 22.0f);
  VERIFICA(az("temperatura", A) == Azione::STATO);
  VERIFICA(az("che temperatura c'è?", A) == Azione::STATO);
  VERIFICA(az("che temperatura c'è a 22?", A) == Azione::STATO);

  CASO("comandi: una domanda non comanda mai");
  VERIFICA(az("è acceso?", A) == Azione::STATO);
  VERIFICA(az("è spento?", M) == Azione::STATO);
  VERIFICA(az("accendo?", S) == Azione::STATO);

  CASO("comandi: temperature (virgola, passi di 0,5, limiti 5…30)");
  Comando c = capisci("accendi a 21", S);
  VERIFICA(c.a == Azione::ACCENDI && c.t == 21.0f);
  c = capisci("Accendi 21,5°C", A);
  VERIFICA(c.a == Azione::ACCENDI && c.t == 21.5f);
  c = capisci("accendi", A);
  VERIFICA(c.a == Azione::ACCENDI && std::isnan(c.t));
  c = capisci("21,3", A);
  VERIFICA(c.a == Azione::TEMPORANEA && c.t == 21.5f);
  c = capisci("metti 19.5 gradi", A);
  VERIFICA(c.a == Azione::TEMPORANEA && c.t == 19.5f);
  VERIFICA(capisci("22", M).a == Azione::MANUALE_T);
  VERIFICA(capisci("22", S).a == Azione::NON_ORA && capisci("22", V).a == Azione::NON_ORA);
  c = capisci("accendi 35", S);
  VERIFICA(c.a == Azione::FUORI_LIMITI && c.t == 35.0f);
  VERIFICA(capisci("2026", A).a == Azione::FUORI_LIMITI);
  VERIFICA(capisci("4", A).a == Azione::FUORI_LIMITI);
  VERIFICA(capisci("spegni a 21", A).a == Azione::SPENTO);  // il numero non conta

  CASO("comandi: solo dalla mia chat, non da bot, non scaduti (5 minuti)");
  const int64_t mia = 5551234567LL, adesso = 1800000000LL;  // id oltre i 32 bit
  VERIFICA(provenienza(mia, mia, false, adesso - 10, adesso) == Provenienza::BUONO);
  VERIFICA(provenienza(mia + 1, mia, false, adesso, adesso) == Provenienza::ESTRANEO);
  VERIFICA(provenienza(mia & 0xFFFFFFFFLL, mia, false, adesso, adesso) == Provenienza::ESTRANEO);
  VERIFICA(provenienza(mia, mia, true, adesso, adesso) == Provenienza::ESTRANEO);
  VERIFICA(provenienza(0, 0, false, adesso, adesso) == Provenienza::ESTRANEO);  // chat non configurata
  VERIFICA(provenienza(mia, mia, false, adesso - 301, adesso) == Provenienza::SCADUTO);
  VERIFICA(provenienza(mia, mia, false, adesso - 300, adesso) == Provenienza::BUONO);

  CASO("comandi: risposte con lo stato vero");
  {
    Termostato t;
    t.imposta_modo(Modo::MANUALE);
    t.imp.manuale = 21.0f;
    Ingressi in = ingresso(19.4f, 0, 7, 0, 1000);
    Uscita u = t.passo(in);
    std::string r = risposta(capisci("accendi", S), t, u, 19.4f);
    VERIFICA(ha(r, "Fatto: Manuale fino a quando scrivi «auto»."));
    VERIFICA(ha(r, "🔥 Manuale 21,0 °C\nIn casa 19,4 °C · caldaia accesa"));
    in = ingresso(21.0f, 0, 7, 0, 20000);
    u = t.passo(in);
    VERIFICA(ha(risposta(capisci("stato", M), t, u, 21.0f), "caldaia spenta (temperatura raggiunta)"));
    VERIFICA(capisci("riepilogo", M).a == Azione::RIEPILOGO);
    VERIFICA(capisci("Mi mandi il grafico della settimana?", M).a == Azione::RIEPILOGO);
    VERIFICA(capisci("/start", M).a == Azione::AIUTO);
    {
      Storico vuoto;
      VERIFICA(ha(risposta(capisci("grafico", M), t, u, 21.0f, &vuoto), "Nessun dato registrato"));
    }
    VERIFICA(ha(AIUTO_TELEGRAM, "«riepilogo»"));
    in.lettura = false;
    u = t.passo(in);
    VERIFICA(ha(risposta(capisci("stato", M), t, u, NAN), "In casa -- · caldaia spenta\n⚠️ Termometro muto"));
    t.imposta_modo(Modo::AUTOMATICO);
    t.temporanea(22.0f, 20000);
    in = ingresso(20.0f, 0, 7, 0, 20000);
    u = t.passo(in);
    VERIFICA(ha(risposta(capisci("22", A), t, u, 20.0f), "🕒 Automatico, 22,0 °C ancora per 60 min"));
    t.imposta_modo(Modo::SPENTO);
    u = t.passo(in);
    VERIFICA(risposta(capisci("22,5", S), t, u, 20.0f) == "Adesso è in Spento: scrivi «accendi 22,5» oppure «auto».");
    VERIFICA(ha(risposta(capisci("boh", S), t, u, 20.0f), "Non ho capito.\nPuoi scrivere"));
    VERIFICA(ha(risposta(capisci("accendi 40", S), t, u, 20.0f), "da 5 a 30 °C: non ho cambiato nulla"));
  }

  CASO("comandi: «arrivato tardi» detto una volta sola finché non arriva un comando valido");
  {
    Ascolto a;
    VERIFICA(a.dire_scaduto() && !a.dire_scaduto() && !a.dire_scaduto());
    a.comando_valido();
    VERIFICA(a.dire_scaduto());
  }

  CASO("comandi: update_id anche da una risposta troncata");
  int64_t id = 0;
  VERIFICA(cerca_update_id("{\"ok\":true,\"result\":[{\"update_id\":987654321012,\"message\":{\"mess", id) &&
           id == 987654321012LL);
  VERIFICA(!cerca_update_id("{\"ok\":true,\"result\":[]}", id));
  VERIFICA(!cerca_update_id("{\"ok\":true,\"result\":[{\"update_id\":", id));

  CASO("comandi: ritmo delle richieste (20 s, 2 s dopo un messaggio, attese dopo errori, una alla volta)");
  {
    Ascolto a;
    VERIFICA(a.offset == -1);
    VERIFICA(a.da_chiedere(0));
    VERIFICA(!a.da_chiedere(1000));  // una alla volta
    a.letto(41);
    a.risposta(true, 1000);
    VERIFICA(a.offset == 42);
    VERIFICA(!a.da_chiedere(2500) && a.da_chiedere(3000));
    a.risposta(false, 3000);
    VERIFICA(!a.da_chiedere(22000) && a.da_chiedere(23000));
    a.errore(23000);
    VERIFICA(a.attesa() == 40000);
    for (int k = 0; k < 10; k++) a.errore(23000);
    VERIFICA(a.attesa() == Ascolto::ATTESA_MAX_MS && Ascolto::ATTESA_MAX_MS < COMANDO_VALIDO_S * 1000);
    VERIFICA(a.da_chiedere(23000 + Ascolto::ATTESA_MAX_MS));
    VERIFICA(!a.da_chiedere(23000 + Ascolto::ATTESA_MAX_MS + 29000));
    VERIFICA(a.da_chiedere(23000 + Ascolto::ATTESA_MAX_MS + 30000 + Ascolto::ATTESA_MAX_MS));  // risposta mai arrivata
  }

  CASO("comandi: le risposte passano davanti, anche con avvisi spenti e oltre 6 all'ora");
  {
    Notifiche n;
    n.configurate = true;
    for (int k = 0; k < 3; k++) n.prova();
    std::string m;
    VERIFICA(n.da_inviare(0, m));  // un avviso in viaggio
    n.rispondi("risposta 1");
    VERIFICA(n.in_coda() == 4);
    n.esito(true, 0, 200);
    VERIFICA(n.da_inviare(0, m) && m == "risposta 1");
    n.esito(true, 0, 200);
    n.imposta_attive(false);
    for (int k = 0; k < 10; k++) {
      n.rispondi("r");
      VERIFICA(n.da_inviare(0, m) && m == "r");
      n.esito(true, 0, 200);
    }
    n.comando_ricevuto("accendi \"21\"");
    n.estraneo();
    VERIFICA(ha(n.stato_json(0), ",\"c\":\"accendi \\\"21\\\"\",\"d\":\"\",\"z\":1}"));
  }
}


// ---------------------------------------------------------------- diario
// Diario a passi di 10 s: data, minuto, relè e temperatura decisi dalla prova.
struct DSim {
  MemoriaFinta *m;
  Diario d;
  uint32_t ms = 0;
  int32_t data = 20000;  // 20000 = 4/10/2024 (inizio di un blocco: 20000 % 32 = 0)
  int minuto = 20 * 60;
  bool orologio = true, rele = false, lettura = true;
  float t = 20.0f;
  explicit DSim(MemoriaFinta &mm) : m(&mm) { d.avvio(mm); }
  void per(uint32_t durata) {
    uint32_t fine = ms + durata;
    while (ms < fine) {
      ms += 10000;
      if (ms % 60000 == 0 && ++minuto == 1440) minuto = 0, data++;
      Ingressi in;
      in.ora_ms = ms;
      in.orologio = orologio;
      if (orologio) in.data = data, in.minuto = minuto, in.giorno = (data + 3) % 7;
      in.lettura = lettura;
      in.temperatura = t;
      Uscita u;
      u.rele = rele;
      d.passo(in, u);
    }
  }
};
// Decodifica di testo_blocco (come la pagina): minuti accesa, accensioni, minima, massima, media.
struct GiornoLetto { int acceso, accensioni; float lo, hi, me; };
static bool leggi_giorno(const std::string &s, int k, GiornoLetto &g) {
  static const std::string A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  size_t p = s.find(';') + 1 + 9 * k;
  uint64_t v = 0;
  for (int i = 0; i < 9; i++) v = (v << 6) | A.find(s[p + i]);
  v >>= 3;
  auto t = [](uint64_t x) { return x == 1023 ? NAN : (static_cast<float>(x) - 100) / 10; };
  g.me = t(v & 1023), g.hi = t((v >> 10) & 1023), g.lo = t((v >> 20) & 1023);
  g.accensioni = static_cast<int>((v >> 30) & 1023), g.acceso = static_cast<int>(v >> 40);
  return g.acceso != 2047;
}

static void diario() {
  CASO("diario: date in giorni dal 1/1/1970");
  VERIFICA(giorni_civili(1970, 1, 1) == 0 && giorni_civili(2000, 3, 1) == 11017);
  VERIFICA(giorni_civili(2024, 2, 29) == 19782 && giorni_civili(2026, 12, 7) == 20794);

  CASO("diario: a mezzanotte il giorno si chiude (minuti accesa, accensioni, minima, massima, media)");
  {
    MemoriaFinta m;
    DSim s(m);
    s.t = 18.0f, s.rele = true;
    s.per(60 * MIN);          // 20:00–21:00 accesa a 18 °C
    s.rele = false, s.t = 22.0f;
    s.per(60 * MIN);          // 21:00–22:00 spenta a 22 °C
    s.rele = true;
    s.per(30 * MIN);          // 22:00–22:30 di nuovo accesa: seconda accensione
    s.rele = false;
    s.per(90 * MIN - 10000);  // fino alle 23:59:50 a 22 °C
    VERIFICA(s.d.oggi().data == 20000 && s.d.oggi().dalle == 20 * 60);
    VERIFICA(s.d.oggi().accensioni == 2 && s.d.oggi().acceso_ms == 90 * MIN - 10000);  // il primo passo non conta
    s.per(MIN);               // 00:00:50 del giorno dopo
    Giornata g;
    VERIFICA(s.d.cerca(20000, g) && g.acceso_min == 90 && g.accensioni == 2);
    VERIFICA(g.t_min == 180 && g.t_max == 220 && g.t_med == 210);  // 1 h a 18, 3 h a 22 → 21,0
    VERIFICA(s.d.oggi().data == 20001 && s.d.oggi().dalle == 0 && s.d.oggi().acceso_ms == 0);
    VERIFICA(s.d.ieri_min() == 90);
    VERIFICA(!s.d.cerca(20001, g) && !s.d.cerca(19999, g));
    VERIFICA(m.scritture_blocco == 1);  // una scrittura al giorno
  }

  CASO("diario: accensioni contate solo quando il relè passa da spento ad acceso");
  {
    MemoriaFinta m;
    DSim s(m);
    s.rele = true;
    s.per(3 * 60 * MIN);
    VERIFICA(s.d.oggi().accensioni == 1);
    s.rele = false, s.per(MIN), s.rele = true, s.per(MIN);
    VERIFICA(s.d.oggi().accensioni == 2);
  }

  CASO("diario: la giornata in corso si salva ogni 15 minuti e riparte dopo un riavvio");
  {
    MemoriaFinta m;
    DSim s(m);
    s.rele = true;
    s.per(61 * MIN);
    VERIFICA(m.scritture_parz == 5);  // alla prima ora valida + ogni 15 minuti
    DSim r(m);                        // riavvio alle 21:01: si riprende dalle 21:00
    r.ms = 5000, r.minuto = 21 * 60 + 1;
    VERIFICA(r.d.oggi().acceso_ms / 60000 == 60 && r.d.oggi().dalle == 20 * 60 && r.d.oggi().accensioni == 1);
    r.rele = true, r.per(9 * MIN);
    VERIFICA(r.d.oggi().acceso_ms / 60000 == 68 && r.d.oggi().accensioni == 2);  // dopo il riavvio è un'altra accensione
  }

  CASO("diario: riavvio dopo mezzanotte → il giorno salvato si chiude, il nuovo conta dall'avvio");
  {
    MemoriaFinta m;
    DSim s(m);
    s.rele = true, s.per(31 * MIN);   // 20:00–20:31 accesa, salvato alle 20:30
    DSim r(m);                        // spenta fino al giorno dopo alle 7:00
    r.data = 20001, r.minuto = 7 * 60;
    r.per(MIN);
    Giornata g;
    VERIFICA(r.d.cerca(20000, g) && g.acceso_min == 30);
    VERIFICA(r.d.oggi().data == 20001 && r.d.oggi().dalle == 7 * 60 && r.d.oggi().primo == 20000);
  }

  CASO("diario: avvio senza ora, poi l'ora arriva → quello contato è di oggi, «dalle» all'avvio");
  {
    MemoriaFinta m;
    DSim s(m);
    s.orologio = false, s.rele = true;
    s.minuto = 6 * 60;
    s.per(2 * 60 * MIN);
    VERIFICA(s.d.oggi().data == -1 && m.scritture_parz >= 1);
    s.orologio = true;
    s.per(MIN);
    VERIFICA(s.d.oggi().data == 20000 && s.d.oggi().dalle == 6 * 60 && s.d.oggi().acceso_ms / 60000 == 120);
  }

  CASO("diario: blocchi di 32 giorni (dal 31° al 32° si cambia blocco)");
  {
    MemoriaFinta m;
    DSim s(m);
    s.data = 20000 + 31, s.minuto = 23 * 60;
    s.rele = true, s.per(2 * 60 * MIN);  // 31 → 32 → (33 non ancora)
    Giornata g;
    VERIFICA(s.d.cerca(20031, g) && g.acceso_min == 60);
    VERIFICA(m.blocchi.count(625 % Diario::POSTI) == 1 && m.blocchi[625 % Diario::POSTI].indice == 625);
    s.per(24 * 60 * MIN);
    VERIFICA(s.d.cerca(20032, g) && g.acceso_min == 1440 && s.d.cerca(20031, g));
    VERIFICA(m.blocchi[626 % Diario::POSTI].indice == 626);
  }

  CASO("diario: posto con giorni di 10 anni fa → riusato; posto con giorni più recenti → non toccato");
  {
    MemoriaFinta m;
    Blocco vecchio;
    vecchio.firma = Diario::FIRMA_BLOCCO, vecchio.indice = 625 - Diario::POSTI;
    vecchio.g[0].data = static_cast<uint16_t>(vecchio.indice * 32), vecchio.g[0].acceso_min = 77;
    m.blocchi[625 % Diario::POSTI] = vecchio;
    DSim s(m);
    s.per(5 * 60 * MIN);
    Giornata g;
    VERIFICA(s.d.cerca(20000, g) && !s.d.cerca(vecchio.indice * 32, g));
    VERIFICA(m.blocchi[625 % Diario::POSTI].indice == 625 && m.blocchi[625 % Diario::POSTI].g[1].data == 0);

    MemoriaFinta m2;
    Blocco nuovo = vecchio;
    nuovo.indice = 625 + Diario::POSTI, nuovo.g[0].data = static_cast<uint16_t>(nuovo.indice * 32);
    m2.blocchi[625 % Diario::POSTI] = nuovo;
    DSim s2(m2);
    s2.per(5 * 60 * MIN);
    VERIFICA(!s2.d.cerca(20000, g) && m2.blocchi[625 % Diario::POSTI].indice == nuovo.indice);
    VERIFICA(m2.scritture_blocco == 0);

    MemoriaFinta m3;  // formato sconosciuto: ignorato e riscritto
    Blocco strano = vecchio;
    strano.firma = 0x12345678, strano.indice = 625;
    m3.blocchi[625 % Diario::POSTI] = strano;
    DSim s3(m3);
    s3.per(5 * 60 * MIN);
    VERIFICA(s3.d.cerca(20000, g) && m3.blocchi[625 % Diario::POSTI].firma == Diario::FIRMA_BLOCCO);
  }

  CASO("diario: ora che salta avanti e indietro → ogni giorno resta al suo posto");
  {
    MemoriaFinta m;
    DSim s(m);
    s.rele = true, s.per(10 * MIN);
    s.data = 20005, s.per(20 * MIN);   // avanti di 5 giorni
    s.data = 20001, s.per(30 * MIN);   // indietro
    s.data = 20002, s.per(MIN);
    Giornata g;
    VERIFICA(s.d.cerca(20000, g) && g.acceso_min == 10);
    VERIFICA(s.d.cerca(20005, g) && g.acceso_min == 20);
    VERIFICA(s.d.cerca(20001, g) && g.acceso_min == 30);
    VERIFICA(!s.d.cerca(20003, g) && s.d.oggi().data == 20002 && s.d.oggi().primo == 20000);
  }

  CASO("diario: niente temperatura con termometro muto o valore assurdo");
  {
    MemoriaFinta m;
    DSim s(m);
    s.lettura = false;
    s.per(60 * MIN);
    VERIFICA(s.d.oggi().t_min == T_NESSUNA && std::isnan(s.d.media_oggi()));
    s.minuto = 1439, s.per(MIN);
    Giornata g;
    VERIFICA(s.d.cerca(20000, g) && g.t_min == T_NESSUNA && g.t_med == T_NESSUNA);
  }

  CASO("diario: testo del blocco per la pagina e JSON di oggi");
  {
    MemoriaFinta m;
    DSim s(m);
    s.t = 19.5f, s.rele = true;
    s.per(4 * 60 * MIN + MIN);  // 20:00 → 00:01
    std::string b = s.d.testo_blocco(625);
    VERIFICA(b.size() == 4 + 32 * 9 && b.rfind("625;", 0) == 0);
    GiornoLetto g;
    VERIFICA(leggi_giorno(b, 0, g) && g.acceso == 240 && g.accensioni == 1);
    VERIFICA(std::fabs(g.lo - 19.5f) < 0.01f && std::fabs(g.hi - 19.5f) < 0.01f && std::fabs(g.me - 19.5f) < 0.01f);
    VERIFICA(!leggi_giorno(b, 1, g) && !leggi_giorno(b, 31, g));
    std::string vuoto = s.d.testo_blocco(3);  // mai registrato
    VERIFICA(vuoto.rfind("3;", 0) == 0 && !leggi_giorno(vuoto, 0, g));
    std::string j = s.d.oggi_json();
    VERIFICA(ha(j, "{\"d\":20001,\"dl\":0,\"s\":60,\"n\":0,\"lo\":19.5,\"hi\":19.5,\"me\":19.5,\"p\":20000,\"i\":240}"));
    s.t = -3.25f, s.lettura = true;  // (n = 0: l'accensione era di ieri)
    s.per(MIN);
    VERIFICA(ha(s.d.oggi_json(), "\"lo\":-3.2") || ha(s.d.oggi_json(), "\"lo\":-3.3"));
  }

  CASO("diario: riepilogo serale con il confronto con ieri e le accensioni");
  {
    Sim s;
    s.min0 = 20 * 60;
    s.per(25 * 60 * MIN);  // fino alle 21:00 del giorno dopo
    const std::string &u = s.n.ultimo();
    VERIFICA(ha(u, "📊 Oggi: caldaia accesa") && ha(u, " (ieri ") && ha(u, " min) · "));
  }
}

// ---------------------------------------------------------------- accensione programmata
static void accensione() {
  const int64_t E = 1800000000LL;  // Sim: epoch a ms = 0 (lunedì 07:00)

  CASO("accensione programmata: all'ora passa a Manuale con la sua temperatura, una volta");
  {
    Sim s;
    s.t.programma_accensione(E + 3600, 23.0f);
    s.per(10000);
    VERIFICA(testo_accensione(s.t) == "⏰ Alle 08:00 (tra 1 h 00 min) passa a Manuale 23,0 °C");
    s.per(59 * MIN - 20000);
    VERIFICA(s.t.modo() == Modo::AUTOMATICO && s.t.accensione_quando() == E + 3600 && s.n.in_coda() == 0);
    s.per(70000);  // 08:00
    VERIFICA(s.t.modo() == Modo::MANUALE && s.t.imp.manuale == 23.0f && s.u.rele);
    VERIFICA(s.t.accensione_quando() == 0 && testo_accensione(s.t).empty());
    VERIFICA(s.n.in_coda() == 1 && ha(s.n.ultimo(), "08:00 · ⏰ Accensione programmata: Manuale 23,0 °C."));
    s.per(30 * MIN);
    VERIFICA(s.n.in_coda() == 1 && s.t.modo() == Modo::MANUALE);
  }

  CASO("accensione programmata: un passo solo con accensione = 1, anche da Spento e Vacanza");
  {
    Sim s;
    s.t.imposta_modo(Modo::SPENTO);
    s.t.programma_accensione(E + 600, 21.5f);
    int fatte = 0;
    for (int i = 0; i < 120; i++) s.per(10000), fatte += s.u.accensione == 1;
    VERIFICA(fatte == 1 && s.t.modo() == Modo::MANUALE && s.u.richiesta == 21.5f);
    Sim v;
    v.t.imposta_fine_vacanza(E + 86400);
    v.t.imposta_modo(Modo::VACANZA);
    v.t.programma_accensione(E + 600, 22.0f);
    v.per(11 * MIN);
    VERIFICA(v.t.modo() == Modo::MANUALE && v.u.fonte == Fonte::MANUALE);
  }

  CASO("accensione programmata: scegliere una modalità non la toglie (si toglie con «annulla»)");
  {
    Sim s;
    s.t.programma_accensione(E + 600, 22.0f);
    s.t.imposta_modo(Modo::SPENTO);
    s.t.temporanea(19.0f, 0);
    VERIFICA(s.t.accensione_quando() == E + 600);
    s.t.annulla_accensione();
    s.per(20 * MIN);
    VERIFICA(s.t.modo() == Modo::SPENTO && s.n.in_coda() == 0);
  }

  CASO("accensione programmata: senza ora aspetta; entro 30 min fa, oltre si salta e lo dice");
  {
    Sim s;
    s.t.programma_accensione(E + 600, 22.0f);
    s.orologio = false;
    s.per(30 * MIN);
    VERIFICA(s.t.modo() == Modo::AUTOMATICO && s.t.accensione_quando() == E + 600);
    s.orologio = true;
    s.per(10000);  // 20 minuti di ritardo: si fa
    VERIFICA(s.u.accensione == 1 && s.t.modo() == Modo::MANUALE);

    Sim l;
    l.t.programma_accensione(E + 600, 22.0f);
    l.orologio = false;
    l.per(41 * MIN);
    l.orologio = true;
    l.per(10000);  // 31 minuti di ritardo: troppo tardi
    VERIFICA(l.u.accensione == -1 && l.t.modo() == Modo::AUTOMATICO && l.t.accensione_quando() == 0);
    VERIFICA(ha(l.n.ultimo(), "⏰ Accensione programmata saltata: l'ora è passata da più di 30 minuti"));
  }

  CASO("accensione programmata: non sblocca il tempo massimo (salta e lo dice)");
  {
    Sim s;
    s.t.imp.max_acceso_h = 1;
    s.t.imp.manuale = 25.0f;
    s.t.imposta_modo(Modo::MANUALE);
    s.per(61 * MIN);
    VERIFICA(s.t.bloccato() && !s.u.rele);
    s.t.programma_accensione(E + 62 * 60, 26.0f);
    s.per(2 * MIN);
    VERIFICA(s.t.bloccato() && !s.u.rele && s.t.imp.manuale == 25.0f && s.t.accensione_quando() == 0);
    VERIFICA(ha(s.n.ultimo(), "saltata: caldaia bloccata per il tempo massimo"));
  }

  CASO("accensione programmata: ore impossibili = nessuna; temperatura entro 5…30");
  {
    Termostato t;
    t.programma_accensione(0, 22.0f);
    VERIFICA(t.accensione_quando() == 0);
    t.programma_accensione(946684800LL, 22.0f);  // 1/1/2000: datetime «vuoto»
    VERIFICA(t.accensione_quando() == 0);
    t.programma_accensione(5000000000LL, 22.0f);
    VERIFICA(t.accensione_quando() == 0);
    t.programma_accensione(E, 40.0f);
    VERIFICA(t.accensione_quando() == E && t.accensione_t() == 30.0f);
    t.programma_accensione(E, NAN);  // NAN = temperatura invariata
    VERIFICA(t.accensione_t() == 30.0f);
    VERIFICA(testo_accensione(t) == "⏰ Appena torna l'ora passa a Manuale 30,0 °C");  // mai visto l'orologio
  }

  CASO("accensione programmata: «domani alle …» nel testo");
  {
    Sim s;
    s.per(10000);
    s.t.programma_accensione(E + 86400 - 1800, 21.0f);  // domani 06:30
    VERIFICA(ha(testo_accensione(s.t), "⏰ Domani alle 06:30 (tra 23 h 30 min)"));
  }

  CASO("comandi: «tra 1 ora metti 23 gradi», «alle 18:30 22» e varianti");
  {
    const Modo A = Modo::AUTOMATICO, M = Modo::MANUALE, S = Modo::SPENTO, V = Modo::VACANZA;
    auto tra = [](const char *x, int m, float t) {
      Comando c = capisci(x, Modo::AUTOMATICO);
      return c.a == Azione::PROGRAMMATA && c.tra == m && c.alle < 0 && !c.domani &&
             (std::isnan(t) ? std::isnan(c.t) : c.t == t);
    };
    auto alle = [](const char *x, int m, float t, bool domani) {
      Comando c = capisci(x, Modo::SPENTO);
      return c.a == Azione::PROGRAMMATA && c.alle == m && c.tra < 0 && c.domani == domani &&
             (std::isnan(t) ? std::isnan(c.t) : c.t == t);
    };
    VERIFICA(tra("tra 1 ora metti 23 gradi", 60, 23.0f));
    VERIFICA(tra("Tra un'ora 23", 60, 23.0f));
    VERIFICA(tra("tra un’ora 23", 60, 23.0f));  // apostrofo tipografico
    VERIFICA(tra("fra mezz'ora 22,5", 30, 22.5f));
    VERIFICA(tra("accendi tra 1h a 21", 60, 21.0f));
    VERIFICA(tra("tra 2 ore e mezza", 150, NAN));
    VERIFICA(tra("tra 1 ora e 15 minuti 20", 75, 20.0f));
    VERIFICA(tra("tra 45 minuti a 20 gradi", 45, 20.0f));
    VERIFICA(tra("tra 30min 19,3", 30, 19.5f));
    VERIFICA(tra("tra 1,5 ore 22", 90, 22.0f));
    VERIFICA(tra("23 gradi tra 2 ore", 120, 23.0f));
    VERIFICA(alle("alle 18:30 22", 1110, 22.0f, false));
    VERIFICA(alle("alle 18.30 22", 1110, 22.0f, false));
    VERIFICA(alle("alle 18,30 a 22", 1110, 22.0f, false));
    VERIFICA(alle("accendi alle 18 a 22", 1080, 22.0f, false));
    VERIFICA(alle("alle ore 7 e mezza 21", 450, 21.0f, false));
    VERIFICA(alle("alle 7 e un quarto 21", 435, 21.0f, false));
    VERIFICA(alle("alle 7 e 45 21", 465, 21.0f, false));
    VERIFICA(alle("alle 22", 1320, NAN, false));  // l'ora, non 22 °C
    VERIFICA(alle("domani alle 6 20", 360, 20.0f, true));
    VERIFICA(alle("alle 0:15", 15, NAN, false));
    VERIFICA(capisci("tra 1 ora 23", M).a == Azione::PROGRAMMATA && capisci("tra 1 ora 23", V).a == Azione::PROGRAMMATA);

    CASO("comandi: ora non capita, spegni/auto con l'ora, negazioni, domande → nessun comando");
    VERIFICA(capisci("accendi alle 18 a 40", S).a == Azione::FUORI_LIMITI);
    VERIFICA(capisci("tra 1 ora 4", A).a == Azione::FUORI_LIMITI);
    const char *no[] = {"alle 25", "alle 18.5", "alle 18:75", "tra 2 23", "tra 25 ore", "tra 0 minuti",
                        "tra un po'", "domani", "domani tra 2 ore", "spegni tra 1 ora", "auto alle 18",
                        "non accendere tra 1 ora", "tra 1 ora e alle 18", "alle", "tra"};
    for (const char *x : no) {
      VERIFICA(capisci(x, A).a == Azione::NON_CAPITO);
      if (capisci(x, A).a != Azione::NON_CAPITO) std::printf("    (%s)\n", x);
    }
    VERIFICA(capisci("tra 1 ora accendi?", A).a == Azione::STATO);
    VERIFICA(capisci("annulla", M).a == Azione::ANNULLA_PROGRAMMATA);
    VERIFICA(capisci("Annulla accensione", A).a == Azione::ANNULLA_PROGRAMMATA);
    VERIFICA(capisci("non annullare", A).a == Azione::NON_CAPITO);
    VERIFICA(capisci("accendi 21 per 2 ore", S).a == Azione::ACCENDI);  // senza tra/alle: come prima
    VERIFICA(capisci("accendi 21 per 2 ore", S).t == 21.0f);

    CASO("comandi: minuti fino all'accensione");
    Comando c;
    c.alle = 1110;
    VERIFICA(minuti_a(c, 1000) == 110 && minuti_a(c, 1110) == 1440 && minuti_a(c, 1200) == 1350);
    c.domani = true;
    VERIFICA(minuti_a(c, 600) == 1950 && minuti_a(c, 1200) == 1350);
    c = Comando{};
    c.tra = 90;
    VERIFICA(minuti_a(c, 1439) == 90);
    VERIFICA(minuti_a(Comando{}, 600) == -1);
  }

  CASO("comandi: risposta con ora e temperatura capite, e nello stato");
  {
    Sim s;
    s.per(10000);
    Comando c = capisci("tra 1 ora 23", Modo::AUTOMATICO);
    s.t.programma_accensione(E + 10 + 60 * minuti_a(c, 7 * 60), c.t);
    s.per(10000);
    std::string r = risposta(c, s.t, s.u, 20.0f);
    VERIFICA(ha(r, "Fatto: ⏰ Alle 08:00 (tra 0 h 60 min)") || ha(r, "Fatto: ⏰ Alle 08:00 (tra 1 h 00 min)"));
    VERIFICA(ha(r, "passa a Manuale 23,0 °C.\nScrivi «annulla» per toglierla.\n🕒 Automatico"));
    VERIFICA(r.find("⏰", r.find("annulla")) == std::string::npos);  // non ripetuta nel riassunto
    VERIFICA(ha(risposta(capisci("stato", Modo::AUTOMATICO), s.t, s.u, 20.0f), "\n⏰ Alle 08:00"));
    s.t.annulla_accensione();
    VERIFICA(ha(risposta(capisci("annulla", Modo::AUTOMATICO), s.t, s.u, 20.0f), "Fatto: nessuna accensione programmata.\n"));
    VERIFICA(ha(AIUTO_TELEGRAM, "«tra 1 ora 23»"));
  }
}

int main() {
  std::printf("Prove della logica del termostato\n");
  programma();
  automatico();
  temporanea();
  modalita();
  sicurezze();
  testi();
  notifiche();
  comandi();
  diario();
  accensione();
  std::printf("\n%d verifiche, %d fallite\n", totali, fallite);
  return fallite ? 1 : 0;
}
