// Prove della logica del termostato sul PC.  Esecuzione: vedi README («Prove della logica»).
#include "../firmware/termostato_logica.h"

#include <cstdio>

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

int main() {
  std::printf("Prove della logica del termostato\n");
  programma();
  automatico();
  temporanea();
  modalita();
  sicurezze();
  testi();
  std::printf("\n%d verifiche, %d fallite\n", totali, fallite);
  return fallite ? 1 : 0;
}
