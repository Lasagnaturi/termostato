// Prove della logica del termostato sul PC.  Esecuzione: vedi README («Prove della logica»).
#include "../firmware/termostato_logica.h"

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
  VERIFICA(scrivi_programma(p) == PROGRAMMA_PREDEFINITO);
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
      "0000N0100G0200N0300G0400N0500G0600N|0000N|0000N|0000N|0000N|0000N|0000N",  // 7 fasce
      "0000N08|0000N|0000N|0000N|0000N|0000N|0000N",           // fascia troncata
      "0000N||0000N|0000N|0000N|0000N|0000N",                  // giorno vuoto
  };
  for (const char *c : cattivi) {
    Programma q = p;
    VERIFICA(!leggi_programma(c, q));
    VERIFICA(scrivi_programma(q) == PROGRAMMA_PREDEFINITO);
  }
  Programma q{};
  VERIFICA(leggi_programma("0000N0100G0200N0300G0400N0500G|0000G|0000R|0000N|0000N|0000N|0000N", q));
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

  CASO("storico: codifica e giro dopo 288 punti");
  Storico s;
  VERIFICA(s.testo() == "300;0;");
  s.aggiungi(20.5f, 21.0f, true, 1800000000LL);
  // 20,5 → 305 = 4·64+49 → "Ex"; 21,0 → 310·2+1 = 621 = 9·64+45 → "Jt"
  VERIFICA(s.testo() == "300;1800000000;ExJt");
  s.aggiungi(NAN, NAN, false, 1800000300LL);
  VERIFICA(s.testo() == "300;1800000300;ExJt___-");  // 4095 → "__", 2047·2 = 4094 → "_-"
  for (int k = 0; k < 400; k++) s.aggiungi(18.0f, 18.0f, false, 0);
  VERIFICA(s.punti() == Storico::N);
  VERIFICA(s.testo().size() == 6 + Storico::N * 4);
}

// ---------------------------------------------------------------- notifiche
// Termostato + notifiche a passi di 10 s, come nel firmware. Il tempo reale degli invii = ms.
struct Sim {
  Termostato t;
  Notifiche n;
  uint32_t ms = 0;
  int giorno = 0, min0 = 7 * 60;  // giorno e ora a ms = 0
  bool orologio = true, lettura = true, nuovi = true;  // nuovi = arriva un dato a ogni passo
  float temp = 20.0f, pila = 80.0f;
  uint32_t lettura_ms = 0;
  Uscita u;
  Sim() { n.configurate = true; }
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
    if (lettura && nuovi) lettura_ms = ms;
    in.lettura = lettura;
    in.temperatura = temp;
    in.lettura_ms = lettura_ms;
    Modo prima = t.modo();
    u = t.passo(in);
    n.passo(t, u, in, prima, pila);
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
    VERIFICA(ha(r, "minima 20,0 °C · massima 20,0 °C · media 20,0 °C · pila 80 %."));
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

int main() {
  std::printf("Prove della logica del termostato\n");
  programma();
  automatico();
  temporanea();
  modalita();
  sicurezze();
  testi();
  notifiche();
  std::printf("\n%d verifiche, %d fallite\n", totali, fallite);
  return fallite ? 1 : 0;
}
