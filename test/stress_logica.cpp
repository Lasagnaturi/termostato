// Prova di resistenza della logica: mesi simulati a passi di 10 s con eventi casuali (termometro che
// tace, valori assurdi, ora che manca, cambi di modalità e impostazioni, temporanee, vacanze, millis()
// che riparte da zero) e, a OGNI passo, controllo delle regole di sicurezza. Poi programmi casuali
// dati in pasto al lettore. Seme fisso: i risultati sono ripetibili.
//
//   .\strumenti.ps1 stress
#include "../firmware/termostato_logica.h"
#include "memoria_finta.h"

#include <cstdio>
#include <cstring>
#include <random>
#include <string>

using namespace termo;

static long g_errori = 0;
static void errore(long passo, const char *cosa) {
  if (g_errori++ < 20) std::printf("  ERRORE al passo %ld: %s\n", passo, cosa);
}
#define REGOLA(cond, cosa) \
  do {                     \
    if (!(cond)) errore(passo, cosa); \
  } while (0)

static std::mt19937 rng(20261203);
static double caso() { return std::uniform_real_distribution<double>(0, 1)(rng); }
static int intero(int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng); }
static float passi(float a, float b, float p) { return a + p * intero(0, static_cast<int>((b - a) / p + 0.5f)); }

static bool ha(const std::string &s, const char *x) { return s.find(x) != std::string::npos; }

static std::string programma_casuale() {
  std::string s;
  for (int d = 0; d < 7; d++) {
    if (d) s += '|';
    int n = intero(1, MAX_FASCE), m = 0;
    for (int k = 0; k < n && m < 1440; k++) {
      char b[8];
      if (intero(0, 1))  // forma corta o vecchia, a caso
        std::snprintf(b, sizeof b, "%02d%d%c", m / 60, m % 60 / 15, "GRN"[intero(0, 2)]);
      else
        std::snprintf(b, sizeof b, "%02d%02d%c", m / 60, m % 60, "GRN"[intero(0, 2)]);
      s += b;
      m += 15 * intero(1, 30);
    }
  }
  return s;
}

// ------------------------------------------------------------------ regolazione
static void stress_regolazione(long giorni) {
  Termostato t;
  const uint32_t PASSO_MS = 10000;
  const long N = giorni * 8640;
  uint32_t ms = 0xFFFFFFFFu - 3u * 86400000u;  // millis() riparte da zero dopo 3 giorni simulati
  int64_t epoch = 1795996800;                  // lunedì 30/11/2026 00:00 UTC
  double casa = 18.0;                          // temperatura vera della casa
  bool lettura = false;
  float letta = NAN;
  uint32_t letta_ms = 0;
  long silenzio = 0, senza_ora = 0;            // passi rimanenti di termometro muto / ora mancante
  bool rele_prima = false;
  uint32_t acceso_da = 0;
  long accensioni = 0, blocchi = 0, muti = 0, scale = 0, passi_accesi = 0;
  Storico st;
  // notifiche: Telegram che a volte sbaglia o non risponde, Wi-Fi che a volte manca
  Notifiche nt;
  // diario: memoria permanente finta; ogni tanto la centralina si riavvia (nuovo Diario, stessa memoria)
  MemoriaFinta mem;
  Diario dia;
  dia.avvio(mem);
  long riavvii = 0, acc_fatte = 0, acc_saltate = 0;
  int32_t data_max = -1;
  nt.configurate = true;
  nt.avvio("prova");
  float pila = 100;
  long rete_giu = 0, messi = 0, inviati = 0, ignorati = 0;
  std::string ultimo_msg = nt.ultimo();
  uint32_t invii[64] = {};
  int n_invii = 0;
  uint32_t ultimo_avviso[4] = {};
  bool avviso_visto[4] = {};
  uint32_t muto_da = 0;          // da quando il termometro è muto (dopo almeno un dato)
  bool muto_on = false, muto_avvisato = false;

  for (long passo = 0; passo < N; passo++) {
    ms += PASSO_MS;
    epoch += PASSO_MS / 1000;

    // --- la casa: si scalda con la caldaia, si raffredda verso 5 °C
    casa += rele_prima ? 0.004 : -(casa - 5.0) * 0.00004;

    // --- eventi casuali
    if (silenzio > 0) silenzio--;
    else if (caso() < 0.0005) silenzio = intero(1, 300);       // fino a 50 minuti senza dati
    if (silenzio == 0 && passo % 3 == 0) {                     // un dato ogni ~30 s
      lettura = true;
      letta_ms = ms;
      double r = caso();
      letta = r < 0.0004 ? NAN : r < 0.0008 ? -40.0f : r < 0.0012 ? 99.9f : r < 0.0014 ? 45.1f
            : static_cast<float>(casa + (caso() - 0.5) * 0.1);
    }
    if (senza_ora > 0) senza_ora--;
    else if (caso() < 0.0002) senza_ora = intero(1, 2000);

    double e = caso();
    if (e < 0.0003) t.imposta_modo(static_cast<Modo>(intero(0, 3)));
    else if (e < 0.0006) t.temporanea(passi(5, 30, 0.5f), ms);
    else if (e < 0.0007) t.annulla_temporanea();
    else if (e < 0.0008) t.imposta_fine_vacanza(epoch + intero(-3600, 7 * 86400));
    else if (e < 0.0010) {
      switch (intero(0, 8)) {
        case 0: t.imp.giorno = passi(5, 30, 0.5f); break;
        case 1: t.imp.ridotta = passi(5, 30, 0.5f); break;
        case 2: t.imp.notte = passi(5, 30, 0.5f); break;
        case 3: t.imp.manuale = passi(5, 30, 0.5f); break;
        case 4: t.imp.vacanza = passi(5, 20, 0.5f); break;
        case 5: t.imp.isteresi = passi(0.1f, 1, 0.1f); break;
        case 6: t.imp.max_acceso_h = passi(0, 8, 1); break;
        case 7: t.imp.muto_min = passi(2, 30, 1); break;
        default: t.imp.riserva = passi(5, 25, 0.5f); break;
      }
    } else if (e < 0.0011) {
      Programma p;
      if (leggi_programma(programma_casuale(), p)) t.prog = p;
    } else if (e < 0.0012) {  // accensione programmata: anche già passata o con ore impossibili
      double q = caso();
      t.programma_accensione(q < 0.05 ? intero(0, 2000000000) : epoch + intero(-7200, 86400), passi(5, 30, 0.5f));
    } else if (e < 0.00125) {
      t.annulla_accensione();
    }

    // --- un passo della logica, come nel firmware
    Ingressi in;
    in.ora_ms = ms;
    in.orologio = senza_ora == 0;
    if (in.orologio) {
      in.epoch = epoch;
      in.giorno = static_cast<int>((epoch / 86400 + 3) % 7);  // 1/1/1970 era giovedì
      in.minuto = static_cast<int>(epoch % 86400 / 60);
      in.data = static_cast<int32_t>(epoch / 86400);
      if (in.data > data_max) data_max = in.data;
    }
    in.lettura = lettura;
    in.temperatura = letta;
    in.lettura_ms = letta_ms;
    Modo modo_prima = t.modo();
    bool bloccato_prima = t.bloccato();
    int64_t acc_prima = t.accensione_quando();
    float acc_t = t.accensione_t();
    Uscita u = t.passo(in);

    // --- regole di sicurezza
    uint32_t eta = ms - letta_ms;
    bool dato_vecchio = !lettura || eta > static_cast<uint32_t>(t.imp.muto_min * 60000.0f);
    bool dato_assurdo = std::isnan(letta) || letta < T_MIN || letta > T_MAX;
    REGOLA(!(u.rele && dato_vecchio), "caldaia accesa con termometro muto");
    REGOLA(!(u.rele && !dato_vecchio && dato_assurdo), "caldaia accesa con valore fuori scala");
    REGOLA(!dato_vecchio || u.guasto == Guasto::MUTO, "termometro muto non segnalato");
    REGOLA(!(u.rele && t.modo() == Modo::SPENTO), "caldaia accesa in Spento");
    REGOLA(!(u.rele && std::isnan(u.richiesta)), "caldaia accesa senza temperatura richiesta");
    REGOLA(!(u.rele && u.guasto != Guasto::NESSUNO), "caldaia accesa con guasto");
    REGOLA(!(u.rele && letta >= u.richiesta), "caldaia accesa a temperatura raggiunta");
    REGOLA(!(u.rele && !rele_prima && letta >= u.richiesta - t.imp.isteresi + 1e-4f), "accesa senza scendere sotto il differenziale");
    REGOLA(!(bloccato_prima && t.modo() == modo_prima && u.rele), "caldaia riaccesa durante il blocco");
    REGOLA(u.temporanea_resta_s <= 3600, "temporanea oltre un'ora");
    REGOLA(!(u.fonte == Fonte::TEMPORANEA && t.modo() != Modo::AUTOMATICO), "temporanea fuori da Automatico");
    REGOLA(!(u.fonte == Fonte::RISERVA && in.orologio), "riserva con l'ora valida");
    REGOLA(!(t.modo() == Modo::VACANZA && in.orologio && epoch >= t.fine_vacanza()), "vacanza oltre la fine");
    // accensione programmata: all'ora giusta, una volta, mai senza ora, mai a sbloccare il tempo massimo
    REGOLA(!(u.accensione && (!in.orologio || !acc_prima || epoch < acc_prima)), "accensione programmata fuori tempo");
    REGOLA(!(acc_prima && in.orologio && epoch >= acc_prima && (!u.accensione || t.accensione_quando())),
           "accensione programmata non decisa all'ora");
    REGOLA(!(u.accensione == 1 && (t.modo() != Modo::MANUALE || t.imp.manuale != acc_t || epoch - acc_prima > ACCENSIONE_RITARDO_S)),
           "accensione programmata sbagliata");
    REGOLA(!(u.accensione == 1 && bloccato_prima), "accensione programmata ha sbloccato il tempo massimo");
    REGOLA(!(u.accensione == -1 && epoch - acc_prima <= ACCENSIONE_RITARDO_S), "accensione programmata saltata a torto");
    REGOLA(!(t.accensione_quando() && (t.accensione_quando() < EPOCH_MIN || t.accensione_quando() >= EPOCH_MAX)),
           "accensione programmata con un'ora impossibile");
    acc_fatte += u.accensione == 1, acc_saltate += u.accensione < 0;
    if (u.rele && !rele_prima) acceso_da = ms;
    if (u.rele && t.imp.max_acceso_h > 0)
      REGOLA(ms - acceso_da < static_cast<uint32_t>(t.imp.max_acceso_h * 3600000.0f), "oltre il tempo massimo");

    std::string js = stato_json(t, u, in);
    REGOLA(js.size() < 190 && js.front() == '{' && js.back() == '}', "Stato JSON troncato");

    if (passo % 30 == 0) {  // un punto di storico ogni 5 minuti
      st.aggiungi(dato_vecchio || dato_assurdo ? NAN : letta, u.richiesta, u.rele, in.orologio ? epoch : 0);
      std::string s = st.testo();
      size_t pv = s.find(';', s.find(';') + 1);
      REGOLA(s.size() - pv - 1 == static_cast<size_t>(st.punti()) * 4 && st.punti() <= Storico::N, "Storico di lunghezza errata");
    }

    // --- diario: riavvio ogni tanto; regole sul giorno in corso e sui giorni salvati
    if (caso() < 0.00003) dia = Diario{}, dia.avvio(mem), riavvii++;
    {
      const Parziale &o = dia.oggi();
      REGOLA(o.acceso_ms <= o.contato_ms && o.contato_ms <= 86400000UL + 2000UL * PASSO_MS + 600000UL, "giornata più lunga di un giorno");  // + ora mancante
      REGOLA(o.data <= data_max && (o.t_min == T_NESSUNA || o.t_min <= o.t_max), "giornata in corso incoerente");
      if (passo % 8640 == 0) {
        for (auto &kv : mem.blocchi) {
          const Blocco &b = kv.second;
          REGOLA(b.firma == Diario::FIRMA_BLOCCO && static_cast<int>(b.indice % Diario::POSTI) == kv.first, "blocco nel posto sbagliato");
          for (int k = 0; k < GIORNI_BLOCCO; k++) {
            const Giornata &g = b.g[k];
            if (!g.data) continue;
            REGOLA(g.data == b.indice * GIORNI_BLOCCO + k, "giorno nel posto sbagliato");
            REGOLA(g.data <= data_max && g.acceso_min <= 1440, "giorno impossibile");
            REGOLA(g.t_min == T_NESSUNA || (g.t_min <= g.t_med && g.t_med <= g.t_max), "media fuori da minima e massima");
          }
        }
        if (o.data > 0) REGOLA(dia.testo_blocco(static_cast<uint32_t>(o.data) / 32).size() == std::to_string(o.data / 32).size() + 1 + 32 * 9, "testo del blocco errato");
      }
    }

    // --- notifiche (dopo la regolazione, come nel firmware)
    pila = caso() < 0.00002 ? 100.0f : pila - 0.0001f;
    if (caso() < 0.00005) nt.imposta_attive(!nt.attive());
    dia.passo(in, u);
    nt.passo(t, u, in, modo_prima, pila, dia);
    bool muto_ora = u.guasto == Guasto::MUTO && lettura;
    if (muto_ora && !muto_on) muto_da = ms, muto_avvisato = false;
    muto_on = muto_ora;
    if (nt.ultimo() != ultimo_msg) {  // nuovo avviso deciso a questo passo
      ultimo_msg = nt.ultimo();
      messi++;
      int k = ha(ultimo_msg, "Termometro muto") ? 1 : ha(ultimo_msg, "valore impossibile") ? 2
            : ha(ultimo_msg, "di fila") ? 3 : 0;
      if (k == 1) REGOLA(u.guasto == Guasto::MUTO && lettura, "avviso «muto» senza termometro muto");
      if (k == 2) REGOLA(u.guasto == Guasto::FUORI_SCALA, "avviso «valore impossibile» senza valore assurdo");
      if (k == 3) REGOLA(u.guasto == Guasto::TEMPO_MASSIMO, "avviso «tempo massimo» senza blocco");
      if (ha(ultimo_msg, "di nuovo regolare")) REGOLA(u.guasto == Guasto::NESSUNO, "«di nuovo regolare» con un guasto");
      if (k) {
        REGOLA(!avviso_visto[k] || ms - ultimo_avviso[k] >= Notifiche::RIPETI_MS, "stesso avviso prima di 30 minuti");
        avviso_visto[k] = true, ultimo_avviso[k] = ms;
      }
      if (k == 1) muto_avvisato = true;
    }
    // un termometro muto che dura oltre 30 minuti (+ margine) deve essere stato avvisato
    if (muto_ora) REGOLA(muto_avvisato || ms - muto_da < Notifiche::RIPETI_MS + 2 * 60000, "termometro muto a lungo mai avvisato");
    if (rete_giu > 0) rete_giu--;
    else if (caso() < 0.0002) rete_giu = intero(1, 5000);  // fino a ~14 ore senza Internet
    std::string m;
    if (rete_giu == 0 && nt.da_inviare(ms, m)) {
      REGOLA(!m.empty(), "messaggio vuoto");
      double r = caso();
      if (r < 0.9) {
        nt.esito(true, ms, 200);
        inviati++;
        invii[n_invii++ % 64] = ms;
        int recenti = 0;
        for (int i = 0; i < 64 && i < n_invii; i++) recenti += ms - invii[i] < Notifiche::ORA_MS;
        REGOLA(recenti <= Notifiche::MAX_ORA, "più di 6 messaggi in un'ora");
      } else if (r < 0.95) {
        nt.esito(false, ms, 429);
      } else {
        ignorati++;  // nessuna risposta: deve scadere da solo
      }
    }
    REGOLA(nt.in_coda() <= Notifiche::MAX_CODA, "coda delle notifiche oltre il limite");
    std::string tj = nt.stato_json(ms);
    REGOLA(tj.front() == '{' && tj.back() == '}', "stato Telegram troncato");

    accensioni += u.rele && !rele_prima;
    passi_accesi += u.rele;
    blocchi += u.guasto == Guasto::TEMPO_MASSIMO && !bloccato_prima;
    muti += u.guasto == Guasto::MUTO;
    scale += u.guasto == Guasto::FUORI_SCALA;
    rele_prima = u.rele;
  }
  std::printf("regolazione: %ld giorni, %ld passi, %ld accensioni, caldaia accesa %.0f%% del tempo,\n"
              "  %ld blocchi per tempo massimo, %ld passi con termometro muto, %ld con valore fuori scala\n",
              giorni, N, accensioni, 100.0 * passi_accesi / N, blocchi, muti, scale);
  // alla fine: rete e Telegram a posto → la coda si svuota (non resta mai bloccata)
  {
    long passo = N;
    nt.imposta_attive(true);
    for (int k = 0; k < 6; k++) nt.prova();
    std::string m;
    for (int i = 0; i < 3 * 360; i++) {  // 3 ore a passi di 10 s
      ms += 10000;
      if (nt.da_inviare(ms, m)) nt.esito(true, ms, 200), inviati++;
    }
    REGOLA(nt.in_coda() == 0, "coda delle notifiche bloccata");
  }
  int giorni_salvati = 0;
  for (auto &kv : mem.blocchi)
    for (auto &g : kv.second.g) giorni_salvati += g.data != 0;
  std::printf("accensioni programmate: %ld fatte, %ld saltate\n", acc_fatte, acc_saltate);
  std::printf("diario: %d giorni salvati, %ld riavvii, %d scritture di blocchi, %d della giornata in corso\n",
              giorni_salvati, riavvii, mem.scritture_blocco, mem.scritture_parz);
  std::printf("notifiche: %ld avvisi decisi (%.1f al giorno), %ld inviati, %ld senza risposta\n", messi,
              static_cast<double>(messi) / giorni, inviati, ignorati);
}

// ------------------------------------------------------------------ lettore del programma
static void stress_programma(long prove) {
  const char ALFA[] = "0123456789GRNx|";
  long validi = 0, passo = 0;
  for (; passo < prove; passo++) {
    std::string s;
    if (passo % 3 == 0) {
      s = programma_casuale();  // valido: deve essere letto, e riscritto (forma corta) deve valere uguale
      Programma p, q;
      REGOLA(leggi_programma(s, p), "programma valido rifiutato");
      std::string r = scrivi_programma(p);
      REGOLA(r.size() <= 230, "programma riscritto troppo lungo per ESPHome");
      REGOLA(leggi_programma(r, q) && stesso_programma(p, q), "programma non riscritto uguale");
      continue;
    }
    if (passo % 3 == 1) {  // valido con un carattere cambiato, tolto o aggiunto
      s = programma_casuale();
      size_t i = static_cast<size_t>(intero(0, static_cast<int>(s.size()) - 1));
      int k = intero(0, 2);
      if (k == 0) s[i] = ALFA[intero(0, 14)];
      else if (k == 1) s.erase(i, 1);
      else s.insert(i, 1, ALFA[intero(0, 14)]);
    } else {
      int n = intero(0, 260);
      for (int i = 0; i < n; i++) s += ALFA[intero(0, 14)];
    }
    Programma p = programma_predefinito(), prima = p;
    if (leggi_programma(s, p)) {
      validi++;
      for (int d = 0; d < 7; d++) {
        REGOLA(p.g[d].n >= 1 && p.g[d].n <= MAX_FASCE && p.g[d].f[0].minuto == 0, "giorno non valido accettato");
        for (int k = 0; k < p.g[d].n; k++) {
          REGOLA(livello_valido(p.g[d].f[k].livello) && p.g[d].f[k].minuto < 1440, "fascia non valida accettata");
          if (k) REGOLA(p.g[d].f[k].minuto > p.g[d].f[k - 1].minuto, "orari non crescenti accettati");
        }
      }
      Programma q;
      REGOLA(leggi_programma(scrivi_programma(p), q) && stesso_programma(p, q), "programma accettato ma riscritto diverso");
    } else {
      REGOLA(std::memcmp(&p, &prima, sizeof p) == 0, "programma rifiutato ma modificato");
    }
  }
  std::printf("programma: %ld testi provati, %ld storpiati accettati perché ancora validi\n", prove, validi);
}

// ------------------------------------------------------------------ comandi da Telegram
static void stress_comandi(long prove) {
  static const char *pezzi[] = {"accendi", "spegni", "auto", "stato", "21", "21,5", "35", "?", " ", "🔥", "è",
                                "°C", "manuale", "a", ",", ".", "/start", "@bot", "gradi", "\n", "\xff", "\xc3", "non", "temperatura", "no",
                                "tra", "fra", "alle", "1", "18:30", "7.15", "ora", "ore", "minuti", "mezz'ora", "un'ora",
                                "e", "mezza", "domani", "annulla", "h", "25", "0"};
  long per_azione[16] = {};
  long passo = 0;
  for (; passo < prove; passo++) {
    std::string s;
    int n = intero(0, 12);
    for (int i = 0; i < n; i++) {
      if (caso() < 0.5) s += pezzi[intero(0, sizeof pezzi / sizeof *pezzi - 1)];
      else s += static_cast<char>(intero(0, 255));
    }
    Modo m = static_cast<Modo>(intero(0, 3));
    Comando c = capisci(s, m);
    int a = static_cast<int>(c.a);
    REGOLA(a >= 1 && a <= static_cast<int>(Azione::ANNULLA_PROGRAMMATA), "azione non valida");
    per_azione[a]++;
    bool con_t = c.a == Azione::ACCENDI || c.a == Azione::TEMPORANEA || c.a == Azione::MANUALE_T ||
                 c.a == Azione::PROGRAMMATA;
    if (c.a == Azione::PROGRAMMATA) {
      REGOLA((c.tra >= 0) != (c.alle >= 0), "accensione programmata senza ora o con due");
      REGOLA(c.tra < 0 || (c.tra >= 1 && c.tra <= ACCENSIONE_MAX_MIN && !c.domani), "«tra» fuori limiti");
      REGOLA(c.alle < 1440, "«alle» impossibile");
      int mm = minuti_a(c, intero(0, 1439));
      REGOLA(mm >= 1 && mm <= 2 * 1440, "accensione oltre due giorni");
    } else {
      REGOLA(c.tra < 0 && c.alle < 0, "ora in un comando che non programma");
    }
    if (con_t && !std::isnan(c.t))
      REGOLA(c.t >= T_COMANDO_MIN && c.t <= T_COMANDO_MAX && c.t * 2 == std::round(c.t * 2), "temperatura fuori limiti");
    if (c.a == Azione::TEMPORANEA) REGOLA(m == Modo::AUTOMATICO, "temporanea fuori da Automatico");
    if (s.find('?') != std::string::npos) REGOLA(c.a == Azione::STATO, "una domanda ha comandato");
    bool cambia = c.a == Azione::ACCENDI || c.a == Azione::SPENTO || c.a == Azione::AUTOMATICO ||
                  c.a == Azione::TEMPORANEA || c.a == Azione::MANUALE_T || c.a == Azione::PROGRAMMATA ||
                  c.a == Azione::ANNULLA_PROGRAMMATA;
    if (cambia) {  // nessuna parola di negazione (parola intera) in un messaggio che comanda
      std::string m;
      for (char ch : s) m += (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
      for (const char *neg : {"non", "no", "niente", "mai"}) {
        size_t p = 0, l = std::strlen(neg);
        auto lett = [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'); };
        while ((p = m.find(neg, p)) != std::string::npos) {
          bool intera = (p == 0 || !lett(m[p - 1])) && (p + l >= m.size() || !lett(m[p + l]));
          REGOLA(!intera, "una negazione ha comandato");
          p += l;
        }
      }
    }
    Termostato t;
    t.imposta_modo(m);
    Uscita u;
    std::string r = risposta(c, t, u, NAN);
    REGOLA(!r.empty() && r.size() < 600, "risposta vuota o troppo lunga");
  }
  std::printf("comandi: %ld messaggi casuali, %ld accendi, %ld spento, %ld programmate, %ld non capiti\n", prove,
              per_azione[static_cast<int>(Azione::ACCENDI)], per_azione[static_cast<int>(Azione::SPENTO)],
              per_azione[static_cast<int>(Azione::PROGRAMMATA)], per_azione[static_cast<int>(Azione::NON_CAPITO)]);
}

int main() {
  stress_regolazione(60);
  stress_programma(300000);
  stress_comandi(200000);
  if (g_errori) std::printf("%ld violazioni\n", g_errori);
  else std::printf("nessuna violazione\n");
  return g_errori ? 1 : 0;
}
