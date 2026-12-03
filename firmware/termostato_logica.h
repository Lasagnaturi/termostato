// Logica del cronotermostato, senza dipendenze da ESPHome: il firmware la include e
// test/test_logica.cpp la prova sul PC.
//
// Regola prima di tutto: nel dubbio la caldaia resta SPENTA (termometro muto, valore fuori
// scala, tempo massimo superato, modalità Spento).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace termo {

constexpr int MAX_FASCE = 6;
constexpr uint32_t TEMPORANEA_MS = 3600000UL;  // − / + in Automatico valgono 1 ora
constexpr float T_MIN = -5.0f;                 // fuori da questo intervallo il dato non è credibile
constexpr float T_MAX = 45.0f;

enum class Modo : uint8_t { AUTOMATICO, MANUALE, SPENTO, VACANZA };
enum class Fonte : uint8_t { NESSUNA, PROGRAMMA, TEMPORANEA, MANUALE, VACANZA, RISERVA };
enum class Guasto : uint8_t { NESSUNO, MUTO, FUORI_SCALA, TEMPO_MASSIMO };

// ---------------------------------------------------------------- programma settimanale
// Testo: 7 giorni Lun→Dom separati da '|', ogni fascia "HHMM" + livello (G Giorno, R Ridotta,
// N Notte). Prima fascia sempre 0000, orari crescenti, al massimo 6 fasce al giorno.
struct Fascia {
  uint16_t minuto;
  char livello;
};
struct Giorno {
  Fascia f[MAX_FASCE];
  uint8_t n;
};
struct Programma {
  Giorno g[7];
};

inline bool livello_valido(char c) { return c == 'G' || c == 'R' || c == 'N'; }

// Legge il testo; se non è valido restituisce false e lascia `out` com'era.
inline bool leggi_programma(const std::string &s, Programma &out) {
  Programma p{};
  size_t i = 0;
  for (int d = 0; d < 7; d++) {
    Giorno &g = p.g[d];
    g.n = 0;
    while (i < s.size() && s[i] != '|') {
      if (i + 5 > s.size() || g.n >= MAX_FASCE) return false;
      for (int k = 0; k < 4; k++)
        if (s[i + k] < '0' || s[i + k] > '9') return false;
      int h = (s[i] - '0') * 10 + (s[i + 1] - '0');
      int m = (s[i + 2] - '0') * 10 + (s[i + 3] - '0');
      char l = s[i + 4];
      if (h > 23 || m > 59 || !livello_valido(l)) return false;
      uint16_t mm = static_cast<uint16_t>(h * 60 + m);
      if (g.n == 0 ? mm != 0 : mm <= g.f[g.n - 1].minuto) return false;
      g.f[g.n++] = {mm, l};
      i += 5;
    }
    if (g.n == 0) return false;
    if (d < 6) {
      if (i >= s.size() || s[i] != '|') return false;
      i++;
    }
  }
  if (i != s.size()) return false;
  out = p;
  return true;
}

inline std::string scrivi_programma(const Programma &p) {
  std::string s;
  char b[8];
  for (int d = 0; d < 7; d++) {
    if (d) s += '|';
    for (int k = 0; k < p.g[d].n; k++) {
      std::snprintf(b, sizeof b, "%02d%02d%c", p.g[d].f[k].minuto / 60, p.g[d].f[k].minuto % 60, p.g[d].f[k].livello);
      s += b;
    }
  }
  return s;
}

constexpr const char *PROGRAMMA_PREDEFINITO =
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|"
    "0000N0630G0830R1730G2230N|0000N0630G0830R1730G2230N|0000N0800G2300N|0000N0800G2230N";

inline Programma programma_predefinito() {
  Programma p{};
  leggi_programma(PROGRAMMA_PREDEFINITO, p);
  return p;
}

// giorno: 0 = lunedì … 6 = domenica; minuto: 0 … 1439
inline char livello_a(const Programma &p, int giorno, int minuto) {
  const Giorno &g = p.g[giorno];
  char l = g.f[0].livello;
  for (int k = 0; k < g.n; k++)
    if (g.f[k].minuto <= minuto) l = g.f[k].livello;
  return l;
}

// ---------------------------------------------------------------- regolazione
struct Impostazioni {
  float giorno = 20.5f, ridotta = 18.0f, notte = 17.0f;  // temperature dei livelli
  float isteresi = 0.3f;     // si accende sotto (richiesta − isteresi), si spegne a richiesta
  float max_acceso_h = 4.0f; // 0 = nessun limite
  float muto_min = 5.0f;     // minuti senza dati → termometro muto
  float riserva = 17.0f;     // Automatico senza ora
  float manuale = 20.0f;
  float vacanza = 12.0f;

  float livello(char l) const { return l == 'G' ? giorno : l == 'R' ? ridotta : notte; }
};

struct Ingressi {
  uint32_t ora_ms = 0;  // millis(): basta anche senza orologio
  bool orologio = false;
  int giorno = 0;       // 0 = lunedì
  int minuto = 0;       // minuto del giorno
  int64_t epoch = 0;    // secondi, solo se orologio valido
  bool lettura = false; // almeno un dato dal termometro dall'avvio
  float temperatura = NAN;
  uint32_t lettura_ms = 0;  // millis() dell'ultimo dato
};

struct Uscita {
  bool rele = false;
  float richiesta = NAN;  // NAN = nessuna (Spento)
  Fonte fonte = Fonte::NESSUNA;
  char livello = 0;       // solo con Fonte::PROGRAMMA
  Guasto guasto = Guasto::NESSUNO;
  uint32_t temporanea_resta_s = 0;
};

class Termostato {
 public:
  Impostazioni imp;
  Programma prog = programma_predefinito();

  Modo modo() const { return modo_; }
  int64_t fine_vacanza() const { return vac_fine_; }
  bool bloccato() const { return blocco_; }
  bool temporanea_attiva() const { return tmp_; }

  // Ogni scelta di modalità annulla la temporanea e sblocca il tempo massimo.
  void imposta_modo(Modo m) {
    modo_ = m;
    tmp_ = false;
    blocco_ = false;
  }
  void imposta_fine_vacanza(int64_t epoch) { vac_fine_ = epoch; }

  // Solo in Automatico: vale 1 ora da adesso (ogni nuova chiamata fa ripartire l'ora).
  void temporanea(float t, uint32_t ora_ms) {
    if (modo_ != Modo::AUTOMATICO) return;
    tmp_ = true;
    tmp_t_ = t;
    tmp_da_ = ora_ms;
  }
  void annulla_temporanea() { tmp_ = false; }

  // Da chiamare a intervalli regolari (es. ogni 10 s) e a ogni nuovo dato.
  Uscita passo(const Ingressi &in) {
    Uscita u;

    // 1. il dato del termometro è affidabile?
    uint32_t muto_ms = static_cast<uint32_t>(imp.muto_min * 60000.0f);
    if (!in.lettura || static_cast<uint32_t>(in.ora_ms - in.lettura_ms) > muto_ms)
      u.guasto = Guasto::MUTO;
    else if (std::isnan(in.temperatura) || in.temperatura < T_MIN || in.temperatura > T_MAX)
      u.guasto = Guasto::FUORI_SCALA;

    // 2. scadenze
    if (tmp_ && static_cast<uint32_t>(in.ora_ms - tmp_da_) >= TEMPORANEA_MS) tmp_ = false;
    if (modo_ == Modo::VACANZA && in.orologio && in.epoch >= vac_fine_) modo_ = Modo::AUTOMATICO;

    // 3. temperatura richiesta
    switch (modo_) {
      case Modo::SPENTO:
        break;
      case Modo::VACANZA:
        u.richiesta = imp.vacanza, u.fonte = Fonte::VACANZA;
        break;
      case Modo::MANUALE:
        u.richiesta = imp.manuale, u.fonte = Fonte::MANUALE;
        break;
      case Modo::AUTOMATICO:
        if (tmp_)
          u.richiesta = tmp_t_, u.fonte = Fonte::TEMPORANEA;
        else if (!in.orologio)
          u.richiesta = imp.riserva, u.fonte = Fonte::RISERVA;
        else {
          u.livello = livello_a(prog, in.giorno, in.minuto);
          u.richiesta = imp.livello(u.livello);
          u.fonte = Fonte::PROGRAMMA;
        }
        break;
    }

    // 4. relè con isteresi; ogni dubbio → spento
    bool vuole = rele_;
    if (u.guasto != Guasto::NESSUNO || std::isnan(u.richiesta)) {
      vuole = false;
    } else if (blocco_) {
      vuole = false;
      u.guasto = Guasto::TEMPO_MASSIMO;
    } else if (rele_) {
      if (in.temperatura >= u.richiesta) vuole = false;
    } else if (in.temperatura < u.richiesta - imp.isteresi) {
      vuole = true;
    }

    // 5. tempo massimo di accensione continua
    if (vuole) {
      if (!rele_) {
        acceso_da_ = in.ora_ms;
      } else if (imp.max_acceso_h > 0 &&
                 static_cast<uint32_t>(in.ora_ms - acceso_da_) >= static_cast<uint32_t>(imp.max_acceso_h * 3600000.0f)) {
        vuole = false;
        blocco_ = true;
        u.guasto = Guasto::TEMPO_MASSIMO;
      }
    }

    rele_ = vuole;
    u.rele = vuole;
    if (tmp_) u.temporanea_resta_s = (TEMPORANEA_MS - static_cast<uint32_t>(in.ora_ms - tmp_da_)) / 1000;
    return u;
  }

 private:
  Modo modo_ = Modo::AUTOMATICO;
  int64_t vac_fine_ = 0;
  bool tmp_ = false;
  float tmp_t_ = 20.0f;
  uint32_t tmp_da_ = 0;
  bool rele_ = false;
  uint32_t acceso_da_ = 0;
  bool blocco_ = false;
};

// ---------------------------------------------------------------- testi per la pagina
inline const char *nome_modo(Modo m) {
  switch (m) {
    case Modo::MANUALE: return "manuale";
    case Modo::SPENTO: return "spento";
    case Modo::VACANZA: return "vacanza";
    default: return "auto";
  }
}
inline const char *nome_fonte(Fonte f) {
  static const char *n[] = {"", "prog", "temp", "manuale", "vacanza", "riserva"};
  return n[static_cast<int>(f)];
}
inline const char *nome_guasto(Guasto g) {
  static const char *n[] = {"", "muto", "scala", "maxon"};
  return n[static_cast<int>(g)];
}

// Stato compatto per la pagina, es.
// {"m":"auto","f":"prog","l":"G","r":20.5,"g":"","c":1,"tr":0,"o":1,"a":12,"t":19.84}
//   m modalità, f fonte, l livello, r richiesta (null = nessuna), g guasto, c caldaia accesa,
//   tr secondi rimasti della temporanea, o orologio valido, a secondi dall'ultimo dato (-1 = mai),
//   t temperatura usata per decidere (null = nessuna; serve alle prove di banco)
inline std::string stato_json(const Termostato &t, const Uscita &u, const Ingressi &in) {
  char r[12] = "null";
  if (!std::isnan(u.richiesta)) std::snprintf(r, sizeof r, "%.1f", u.richiesta);
  long eta = in.lettura ? static_cast<long>(static_cast<uint32_t>(in.ora_ms - in.lettura_ms) / 1000) : -1;
  char l[2] = {u.livello, 0};
  char tt[12] = "null";
  if (in.lettura && !std::isnan(in.temperatura) && std::fabs(in.temperatura) < 1000.0f)
    std::snprintf(tt, sizeof tt, "%.2f", in.temperatura);
  char b[192];
  std::snprintf(b, sizeof b,
                "{\"m\":\"%s\",\"f\":\"%s\",\"l\":\"%s\",\"r\":%s,\"g\":\"%s\",\"c\":%d,\"tr\":%u,\"o\":%d,\"a\":%ld,\"t\":%s}",
                nome_modo(t.modo()), nome_fonte(u.fonte), l, r, nome_guasto(u.guasto), u.rele ? 1 : 0,
                static_cast<unsigned>(u.temporanea_resta_s), in.orologio ? 1 : 0, eta, tt);
  return b;
}

// ---------------------------------------------------------------- storico per il grafico
// 288 punti (24 h a 5 minuti) in RAM. Testo: "300;<epoch ultimo punto o 0>;" + 4 caratteri a punto:
// 2 per la temperatura, 2 per richiesta e caldaia, in base64url (A–Z a–z 0–9 - _).
// Temperatura: round(t·10)+100, 4095 = nessun dato. Richiesta: (round(r·10)+100)·2 + caldaia,
// con 2047 al posto della richiesta se Spento.
class Storico {
 public:
  static constexpr int N = 288;
  static constexpr uint32_t PASSO_S = 300;

  void aggiungi(float t, float richiesta, bool caldaia, int64_t epoch) {
    t_[testa_] = cod_t(t);
    s_[testa_] = static_cast<uint16_t>(cod_r(richiesta) * 2 + (caldaia ? 1 : 0));
    testa_ = (testa_ + 1) % N;
    if (n_ < N) n_++;
    epoch_ = epoch;
  }
  int punti() const { return n_; }

  std::string testo() const {
    std::string s;
    s.reserve(24 + n_ * 4);
    char h[32];
    std::snprintf(h, sizeof h, "%u;%lld;", static_cast<unsigned>(PASSO_S), static_cast<long long>(epoch_));
    s += h;
    for (int k = 0; k < n_; k++) {
      int i = (testa_ - n_ + k + N) % N;
      metti(s, t_[i]);
      metti(s, s_[i]);
    }
    return s;
  }

  static uint16_t cod_t(float t) {
    if (std::isnan(t) || t < -10.0f || t > 50.0f) return 4095;
    return static_cast<uint16_t>(std::lround(t * 10.0f) + 100);
  }
  static uint16_t cod_r(float r) {
    if (std::isnan(r) || r < -10.0f || r > 50.0f) return 2047;
    return static_cast<uint16_t>(std::lround(r * 10.0f) + 100);
  }

 private:
  static void metti(std::string &s, uint16_t v) {
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    s += A[(v >> 6) & 63];
    s += A[v & 63];
  }
  uint16_t t_[N] = {};
  uint16_t s_[N] = {};
  int n_ = 0, testa_ = 0;
  int64_t epoch_ = 0;
};

// ---------------------------------------------------------------- notifiche (Telegram)
// Decide QUANDO e COSA scrivere; l'invio (HTTPS) lo fa il firmware. Non tocca mai la regolazione:
// si chiama dopo `Termostato::passo()` e ne legge solo il risultato.
// Due orologi: `passo()` usa in.ora_ms (quello della logica, accelerato sul banco di prova);
// coda e invii usano il tempo reale (`reale_ms`), così anche sul banco i limiti restano veri.
//
//   - avvisi: termometro muto, valore assurdo, tempo massimo (e il ritorno alla normalità),
//     vacanza finita, pila scarica, riavvio; riepilogo alle 21 (solo con l'ora);
//   - niente raffiche: valore assurdo e ritorno alla normalità devono durare 1 minuto, stesso
//     avviso al massimo ogni 30 minuti (rimandato, non perso: se il guasto dura, arriva),
//     al massimo 6 invii all'ora, coda di 6 messaggi;
//   - appena acceso il termometro non ha ancora trasmesso: «muto» solo dopo il tempo impostato;
//   - invio fallito: si riprova dopo 1, 2, 5, 15, 30 minuti (una linea morta ferma poco e di rado).
class Notifiche {
 public:
  static constexpr int MAX_CODA = 6;
  static constexpr int MAX_ORA = 6;
  static constexpr uint32_t ORA_MS = 3600000UL;
  static constexpr uint32_t RIPETI_MS = 30UL * 60000UL;
  static constexpr uint32_t CONFERMA_MS = 60000UL;
  static constexpr uint32_t RISPOSTA_MAX_MS = 60000UL;  // risposta mai arrivata → invio fallito
  static constexpr int ORA_RIEPILOGO = 21 * 60;
  static constexpr float PILA_BASSA = 15.0f, PILA_OK = 30.0f;
  static constexpr int TENTATIVI_MAX = 8;               // poi il messaggio si scarta

  bool configurate = false;  // token e chat presenti (altrimenti nessun invio)

  bool attive() const { return attive_; }
  void imposta_attive(bool a) {
    attive_ = a;
    if (!a) n_ = 0, in_volo_ = false, persi_ = persi_detti_ = 0, tentativi_ = 0;
  }

  void avvio(const char *motivo) { metti(std::string("🔄 Centralina avviata (") + motivo + ")."); }
  void prova() { metti("👋 Messaggio di prova dal termostato: le notifiche funzionano."); }

  // Dopo ogni passo della regolazione. `prima` = modalità prima del passo; pila in % (NAN = ignota).
  void passo(const Termostato &t, const Uscita &u, const Ingressi &in, Modo prima, float pila) {
    const uint32_t ora = in.ora_ms;
    if (!iniziato_) iniziato_ = true, t0_ = ora, ultimo_ms_ = ora;
    minuto_ = in.orologio ? in.minuto : -1;

    // 1. guasti: confermati, senza ripetizioni
    Guasto g = u.guasto;
    if (g == Guasto::MUTO && !in.lettura &&
        static_cast<uint32_t>(ora - t0_) < static_cast<uint32_t>(t.imp.muto_min * 60000.0f))
      g = Guasto::NESSUNO;  // appena acceso: non ha ancora trasmesso, non è (ancora) un guasto
    if (g != notato_) {
      if (g != cand_) cand_ = g, cand_da_ = ora;
      uint32_t serve = (g == Guasto::FUORI_SCALA || g == Guasto::NESSUNO) ? CONFERMA_MS : 0;
      if (static_cast<uint32_t>(ora - cand_da_) >= serve) cambia_guasto(g, in);
    } else {
      cand_ = g;
    }
    // stesso avviso entro 30 minuti: si RIMANDA (se il guasto dura, l'avviso parte comunque)
    if (notato_ != Guasto::NESSUNO && !avvisato_) {
      int k = static_cast<int>(notato_);
      if (!gia_[k] || static_cast<uint32_t>(ora - quando_[k]) >= RIPETI_MS) avvisa(notato_, t, in, ora);
    }

    // 2. vacanza finita da sola (se la chiude la pagina, `prima` è già Automatico)
    if (prima == Modo::VACANZA && t.modo() == Modo::AUTOMATICO)
      metti("🏠 Vacanza finita: torna il programma automatico.");

    // 3. pila del termometro (di nuovo dopo il cambio)
    if (!std::isnan(pila)) {
      if (!pila_avvisata_ && pila <= PILA_BASSA) {
        pila_avvisata_ = true;
        metti("🪫 Pila del termometro quasi scarica (" + intero(pila) + " %): da cambiare presto.");
      } else if (pila_avvisata_ && pila >= PILA_OK) {
        pila_avvisata_ = false;
      }
    }

    // 4. conti del giorno e riepilogo serale
    uint32_t dt = ora - ultimo_ms_;
    ultimo_ms_ = ora;
    if (dt > 15UL * 60000UL) dt = 0;  // buco (non dovrebbe succedere): non si conta
    if (in.orologio && in.giorno != giorno_) {  // primo orario valido o mezzanotte
      giorno_ = in.giorno;
      dalle_ = in.minuto;
      riep_fatto_ = false;
      t_min_ = NAN, t_max_ = NAN, somma_ = 0, peso_ = 0, acceso_ms_ = 0;
      dt = 0;
    }
    bool dato = in.lettura && u.guasto != Guasto::MUTO && u.guasto != Guasto::FUORI_SCALA;
    if (dato) {
      if (std::isnan(t_min_) || in.temperatura < t_min_) t_min_ = in.temperatura;
      if (std::isnan(t_max_) || in.temperatura > t_max_) t_max_ = in.temperatura;
      somma_ += static_cast<double>(in.temperatura) * dt;
      peso_ += dt;
    }
    if (u.rele) acceso_ms_ += dt;
    if (in.orologio && giorno_ >= 0 && !riep_fatto_ && in.minuto >= ORA_RIEPILOGO) {
      riep_fatto_ = true;
      if (dalle_ < ORA_RIEPILOGO) metti(riepilogo(pila));  // acceso dopo le 21: niente riepilogo
    }
  }

  // Il firmware chiede il prossimo messaggio da mandare ADESSO (false = niente, o non ancora).
  bool da_inviare(uint32_t reale_ms, std::string &out) {
    if (!attive_ || !configurate || n_ == 0) return false;
    if (in_volo_) {
      if (static_cast<uint32_t>(reale_ms - volo_da_) < RISPOSTA_MAX_MS) return false;
      esito(false, reale_ms, -2);
      if (n_ == 0) return false;
    }
    if (tentativi_ > 0 && static_cast<uint32_t>(reale_ms - riprova_da_) < attesa_ms()) return false;
    if (invii_ultima_ora(reale_ms) >= MAX_ORA) return false;
    out = coda_[0];
    persi_detti_ = persi_;
    if (persi_) out += "\n(" + std::to_string(persi_) + " avvisi persi: troppi messaggi o rete assente)";
    in_volo_ = true;
    volo_da_ = reale_ms;
    return true;
  }

  // Risposta di Telegram al messaggio dato da `da_inviare` (codice HTTP; < 0 = nessuna risposta).
  void esito(bool ok, uint32_t reale_ms, int codice) {
    if (!in_volo_) return;
    in_volo_ = false;
    codice_ = ok ? 0 : codice;
    if (ok) {
      togli_primo();
      persi_ -= persi_detti_;  // quelli persi durante l'invio si diranno col prossimo
      tentativi_ = 0;
      inv_[inv_i_] = reale_ms, inv_ok_[inv_i_] = true;
      inv_i_ = (inv_i_ + 1) % MAX_ORA;
      inviati_++;
      return;
    }
    tentativi_++;
    riprova_da_ = reale_ms;
    if (tentativi_ >= TENTATIVI_MAX) {  // es. chat sbagliata: si scarta, l'attesa resta lunga
      togli_primo();
      persi_++;
      tentativi_ = 5;
    }
  }

  int in_coda() const { return n_; }
  int inviati() const { return inviati_; }
  int persi() const { return persi_; }
  const std::string &ultimo() const { return ultimo_; }
  int invii_ultima_ora(uint32_t reale_ms) const {
    int k = 0;
    for (int i = 0; i < MAX_ORA; i++)
      if (inv_ok_[i] && static_cast<uint32_t>(reale_ms - inv_[i]) < ORA_MS) k++;
    return k;
  }

  // Per la pagina: {"a":attive,"k":configurate,"q":in coda,"n":inviati,"e":ultimo errore HTTP
  // (0 = nessuno, -1 rete, -2 nessuna risposta),"r":secondi al prossimo tentativo,"u":"ultimo avviso"}
  std::string stato_json(uint32_t reale_ms) const {
    uint32_t r = 0;
    if (tentativi_ > 0 && n_ > 0) {
      uint32_t passato = reale_ms - riprova_da_;
      if (passato < attesa_ms()) r = (attesa_ms() - passato) / 1000;
    }
    char b[96];
    std::snprintf(b, sizeof b, "{\"a\":%d,\"k\":%d,\"q\":%d,\"n\":%d,\"e\":%d,\"r\":%u,\"u\":\"", attive_ ? 1 : 0,
                  configurate ? 1 : 0, n_, inviati_, codice_, static_cast<unsigned>(r));
    std::string s = b;
    size_t lim = ultimo_.size();
    if (lim > 120) {  // tronca senza spezzare un carattere UTF-8
      lim = 120;
      while (lim > 0 && (static_cast<unsigned char>(ultimo_[lim]) & 0xC0) == 0x80) lim--;
    }
    for (size_t i = 0; i < lim; i++) {
      char c = ultimo_[i];
      if (c == '"' || c == '\\') s += '\\', s += c;
      else if (c == '\n') s += "\\n";
      else if (static_cast<unsigned char>(c) < 0x20) s += ' ';
      else s += c;
    }
    return s + "\"}";
  }

  // Testi con la virgola decimale, come in pagina.
  static std::string gradi(float t) {
    if (std::isnan(t)) return "nessun valore";
    char b[24];
    std::snprintf(b, sizeof b, "%.1f °C", t);
    for (char *p = b; *p; p++)
      if (*p == '.') *p = ',';
    return b;
  }

 private:
  void cambia_guasto(Guasto g, const Ingressi &in) {
    Guasto vecchio = notato_;
    notato_ = g;
    if (g == Guasto::NESSUNO && avvisato_ && (vecchio == Guasto::MUTO || vecchio == Guasto::FUORI_SCALA))
      metti("✅ Termometro di nuovo regolare (" + gradi(in.temperatura) + "): regolazione ripresa.");
    avvisato_ = false;  // il nuovo guasto si avvisa in passo(), appena consentito
  }

  void avvisa(Guasto g, const Termostato &t, const Ingressi &in, uint32_t ora) {
    int k = static_cast<int>(g);
    gia_[k] = true, quando_[k] = ora, avvisato_ = true;
    if (g == Guasto::MUTO)
      metti("⚠️ Termometro muto da più di " + intero(t.imp.muto_min) +
            " min: caldaia spenta. Controllare la pila o la distanza dalla centralina.");
    else if (g == Guasto::FUORI_SCALA)
      metti("⚠️ Il termometro dà un valore impossibile (" + gradi(in.temperatura) + "): caldaia spenta.");
    else
      metti("⚠️ Caldaia accesa per " + intero(t.imp.max_acceso_h) +
            (std::lround(t.imp.max_acceso_h) == 1 ? " ora" : " ore") +
            " di fila: spenta per sicurezza. Riparte scegliendo di nuovo una modalità.");
  }

  std::string riepilogo(float pila) const {
    std::string s = "📊 Oggi";
    if (dalle_ > 0) s += " (dalle " + orario(dalle_) + ")";
    unsigned m = static_cast<unsigned>(acceso_ms_ / 60000UL);
    char b[48];
    if (m == 0) s += ": caldaia mai accesa";
    else std::snprintf(b, sizeof b, ": caldaia accesa %u h %02u min", m / 60, m % 60), s += b;
    if (std::isnan(t_min_)) {
      s += " · temperatura non disponibile";
    } else {
      s += " · minima " + gradi(t_min_) + " · massima " + gradi(t_max_);
      if (peso_ > 0) s += " · media " + gradi(static_cast<float>(somma_ / peso_));
    }
    if (!std::isnan(pila)) s += " · pila " + intero(pila) + " %";
    return s + ".";
  }

  void metti(const std::string &testo) {
    ultimo_ = minuto_ >= 0 ? orario(minuto_) + " · " + testo : testo;
    if (!attive_ || !configurate) return;
    if (n_ == MAX_CODA) {  // piena: si perde il più vecchio, ma non quello in viaggio
      int via = in_volo_ ? 1 : 0;
      for (int i = via; i + 1 < n_; i++) coda_[i] = coda_[i + 1];
      n_--;
      persi_++;
    }
    coda_[n_++] = ultimo_;
  }
  void togli_primo() {
    for (int i = 0; i + 1 < n_; i++) coda_[i] = coda_[i + 1];
    if (n_ > 0) n_--;
  }
  uint32_t attesa_ms() const {
    static const uint32_t s[] = {60, 120, 300, 900, 1800};
    int i = tentativi_ < 1 ? 0 : tentativi_ > 5 ? 4 : tentativi_ - 1;
    return s[i] * 1000UL;
  }
  static std::string orario(int minuto) {
    char b[8];
    std::snprintf(b, sizeof b, "%02d:%02d", (minuto / 60) % 24, minuto % 60);
    return b;
  }
  static std::string intero(float x) { return std::to_string(static_cast<int>(std::lround(x))); }

  bool attive_ = true;
  // guasti
  bool iniziato_ = false;
  uint32_t t0_ = 0;
  Guasto notato_ = Guasto::NESSUNO, cand_ = Guasto::NESSUNO;
  uint32_t cand_da_ = 0;
  bool avvisato_ = false;
  bool gia_[4] = {};
  uint32_t quando_[4] = {};
  bool pila_avvisata_ = false;
  // giorno
  int minuto_ = -1, giorno_ = -1, dalle_ = 0;
  bool riep_fatto_ = false;
  uint32_t ultimo_ms_ = 0, acceso_ms_ = 0;
  float t_min_ = NAN, t_max_ = NAN;
  double somma_ = 0, peso_ = 0;
  // coda e invii (tempo reale)
  std::string coda_[MAX_CODA];
  int n_ = 0, persi_ = 0, persi_detti_ = 0, tentativi_ = 0, inviati_ = 0, codice_ = 0;
  bool in_volo_ = false;
  uint32_t volo_da_ = 0, riprova_da_ = 0;
  uint32_t inv_[MAX_ORA] = {};
  bool inv_ok_[MAX_ORA] = {};
  int inv_i_ = 0;
  std::string ultimo_;
};

}  // namespace termo
