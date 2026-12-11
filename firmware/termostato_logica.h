// Logica del cronotermostato, senza dipendenze da ESPHome: il firmware la include e
// test/test_logica.cpp la prova sul PC.
//
// Regola prima di tutto: nel dubbio la caldaia resta SPENTA (termometro muto, valore fuori
// scala, tempo massimo superato, modalità Spento).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>

namespace termo {

constexpr int MAX_FASCE = 8;
constexpr uint32_t TEMPORANEA_MS = 3600000UL;  // − / + in Automatico valgono 1 ora
constexpr float T_MIN = -5.0f;                 // fuori da questo intervallo il dato non è credibile
constexpr float T_MAX = 45.0f;
// Accensione programmata: un'ora fuori da questo intervallo = nessuna (es. datetime mai impostato)
constexpr int64_t EPOCH_MIN = 1704067200;   // 1/1/2024
constexpr int64_t EPOCH_MAX = 4102444800LL; // 1/1/2100
constexpr int64_t ACCENSIONE_RITARDO_S = 30 * 60;  // arrivata dopo più di 30 min (spenta, senza ora) → saltata

enum class Modo : uint8_t { AUTOMATICO, MANUALE, SPENTO, VACANZA };
enum class Fonte : uint8_t { NESSUNA, PROGRAMMA, TEMPORANEA, MANUALE, VACANZA, RISERVA };
enum class Guasto : uint8_t { NESSUNO, MUTO, FUORI_SCALA, TEMPO_MASSIMO };

// ---------------------------------------------------------------- programma settimanale
// Testo: 7 giorni Lun→Dom separati da '|', ogni fascia = orario + livello (G Giorno, R Ridotta,
// N Notte). Orario "HHq" (q = quarto d'ora 0…3: "062G" = 06:30 Giorno, forma scritta dalla pagina)
// oppure "HHMM" (forma vecchia, sempre accettata: "0630G"). Prima fascia sempre alle 00:00, orari
// crescenti, al massimo 8 fasce al giorno: in forma corta 7 × 8 × 4 + 6 = 230 caratteri, sotto i 255
// che un testo di ESPHome può contenere (in forma vecchia 8 fasce ogni giorno non ci starebbero).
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
      if (g.n >= MAX_FASCE) return false;
      size_t j = i;  // cifre dell'orario: 3 (forma corta) o 4 (forma vecchia), poi la lettera
      while (j < s.size() && j - i < 5 && s[j] >= '0' && s[j] <= '9') j++;
      if (j >= s.size()) return false;
      int h, m;
      if (j - i == 4) {
        h = (s[i] - '0') * 10 + (s[i + 1] - '0');
        m = (s[i + 2] - '0') * 10 + (s[i + 3] - '0');
      } else if (j - i == 3) {
        h = (s[i] - '0') * 10 + (s[i + 1] - '0');
        m = (s[i + 2] - '0') * 15;
        if (s[i + 2] > '3') return false;
      } else {
        return false;
      }
      char l = s[j];
      if (h > 23 || m > 59 || !livello_valido(l)) return false;
      uint16_t mm = static_cast<uint16_t>(h * 60 + m);
      if (g.n == 0 ? mm != 0 : mm <= g.f[g.n - 1].minuto) return false;
      g.f[g.n++] = {mm, l};
      i = j + 1;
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

// Forma corta (come la pagina); un orario fuori dai quarti d'ora resta in forma vecchia.
inline std::string scrivi_programma(const Programma &p) {
  std::string s;
  char b[8];
  for (int d = 0; d < 7; d++) {
    if (d) s += '|';
    for (int k = 0; k < p.g[d].n; k++) {
      int h = p.g[d].f[k].minuto / 60, m = p.g[d].f[k].minuto % 60;
      if (m % 15 == 0)
        std::snprintf(b, sizeof b, "%02d%d%c", h, m / 15, p.g[d].f[k].livello);
      else
        std::snprintf(b, sizeof b, "%02d%02d%c", h, m, p.g[d].f[k].livello);
      s += b;
    }
  }
  return s;
}

inline bool stesso_programma(const Programma &a, const Programma &b) {
  for (int d = 0; d < 7; d++) {
    if (a.g[d].n != b.g[d].n) return false;
    for (int k = 0; k < a.g[d].n; k++)
      if (a.g[d].f[k].minuto != b.g[d].f[k].minuto || a.g[d].f[k].livello != b.g[d].f[k].livello) return false;
  }
  return true;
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
  int32_t data = -1;    // data locale in giorni dal 1/1/1970 (giorni_civili), solo se orologio valido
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
  int8_t accensione = 0;  // accensione programmata in questo passo: 1 fatta, -1 saltata (troppo tardi),
                          // -2 saltata (bloccata dal tempo massimo)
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

  // Accensione programmata: all'ora `quando` (epoch, stesso orologio di Ingressi::epoch) passa a
  // Manuale a `t`, come se la si scegliesse dalla pagina. Una sola alla volta (la nuova sostituisce).
  // quando fuori da 2024…2100 = nessuna. Senza ora valida non scatta; con più di 30 minuti di
  // ritardo si salta; con il blocco del tempo massimo si salta (non sblocca da sola).
  void programma_accensione(int64_t quando, float t) {
    acc_quando_ = quando >= EPOCH_MIN && quando < EPOCH_MAX ? quando : 0;
    if (!std::isnan(t)) acc_t_ = t < 5.0f ? 5.0f : t > 30.0f ? 30.0f : t;
  }
  void annulla_accensione() { acc_quando_ = 0; }
  int64_t accensione_quando() const { return acc_quando_; }  // 0 = nessuna
  float accensione_t() const { return acc_t_; }
  // Ultimo orologio visto da passo(): adesso (0 = senza ora), data e ora locale di un epoch.
  int64_t adesso() const { return adesso_; }
  int32_t oggi() const { return oggi_; }
  bool ora_locale(int64_t epoch, int32_t &data, int &minuto) const {
    if (!adesso_ || oggi_ < 0) return false;
    int64_t l = epoch + fuso_s_;
    data = static_cast<int32_t>(l >= 0 ? l / 86400 : (l - 86399) / 86400);
    minuto = static_cast<int>((l - static_cast<int64_t>(data) * 86400) / 60);
    return true;
  }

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
    adesso_ = in.orologio ? in.epoch : 0;
    if (in.orologio && in.data >= 0) {  // scarto ora locale − epoch, a quarti d'ora (i secondi non ci sono)
      int64_t d = static_cast<int64_t>(in.data) * 86400 + in.minuto * 60 - in.epoch;
      fuso_s_ = (d >= 0 ? (d + 450) / 900 : -((-d + 450) / 900)) * 900;
      oggi_ = in.data;
    }
    if (acc_quando_ && in.orologio && in.epoch >= acc_quando_) {
      if (blocco_) {
        u.accensione = -2;
      } else if (in.epoch - acc_quando_ > ACCENSIONE_RITARDO_S) {
        u.accensione = -1;
      } else {
        imp.manuale = acc_t_;
        imposta_modo(Modo::MANUALE);
        u.accensione = 1;
      }
      acc_quando_ = 0;
    }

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
  int64_t acc_quando_ = 0;
  float acc_t_ = 20.0f;
  int64_t adesso_ = 0, fuso_s_ = 0;
  int32_t oggi_ = -1;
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
// 1008 punti (7 giorni a 10 minuti, ~4 KB) in RAM, persi al riavvio. Testo: "600;<epoch ultimo punto o 0>;"
// + 4 caratteri a punto:
// 2 per la temperatura, 2 per richiesta e caldaia, in base64url (A–Z a–z 0–9 - _).
// Temperatura: round(t·10)+100, 4095 = nessun dato. Richiesta: (round(r·10)+100)·2 + caldaia,
// con 2047 al posto della richiesta se Spento.
class Storico {
 public:
  static constexpr int N = 1008;
  static constexpr uint32_t PASSO_S = 600;  // = interval dello storico nello YAML

  void aggiungi(float t, float richiesta, bool caldaia, int64_t epoch) {
    t_[testa_] = cod_t(t);
    s_[testa_] = static_cast<uint16_t>(cod_r(richiesta) * 2 + (caldaia ? 1 : 0));
    testa_ = (testa_ + 1) % N;
    if (n_ < N) n_++;
    epoch_ = epoch;
  }
  int punti() const { return n_; }
  // k-esimo punto dal più vecchio (0 … punti() − 1); epoch 0 = ora sconosciuta.
  void punto(int k, float &t, float &r, bool &h, int64_t &epoch) const {
    int i = (testa_ - n_ + k + N) % N;
    t = t_[i] == 4095 ? NAN : (static_cast<int>(t_[i]) - 100) / 10.0f;
    int c = s_[i] >> 1;
    r = c == 2047 ? NAN : (c - 100) / 10.0f;
    h = (s_[i] & 1) != 0;
    epoch = epoch_ ? epoch_ - static_cast<int64_t>(n_ - 1 - k) * PASSO_S : 0;
  }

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

// ---------------------------------------------------------------- diario (un riassunto al giorno)
// Per la scheda Analisi e il riepilogo serale: ore di caldaia accesa, accensioni, minima, massima e
// media (pesata sul tempo) di ogni giorno. Salvato nella memoria permanente della centralina:
//   - giorni chiusi a blocchi di 32 (uno scritto a mezzanotte), POSTI blocchi a giro ≈ 10 anni;
//     il blocco di un giorno sta nel posto (data / 32) % POSTI, la data è dentro ogni giorno;
//   - la giornata in corso (Parziale) ogni 15 minuti: un riavvio perde al massimo 15 minuti.
// Il firmware fornisce la memoria (interfaccia Memoria); le prove usano una memoria finta.

// Giorni dal 1/1/1970 della data (locale) anno-mese-giorno (H. Hinnant, days_from_civil).
inline int32_t giorni_civili(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

constexpr int16_t T_NESSUNA = INT16_MIN;  // nessuna temperatura valida quel giorno

struct Giornata {  // 12 byte
  uint16_t data = 0;        // giorni dal 1/1/1970; 0 = vuoto
  uint16_t acceso_min = 0;  // minuti di caldaia accesa
  uint16_t accensioni = 0;
  int16_t t_min = T_NESSUNA, t_max = T_NESSUNA, t_med = T_NESSUNA;  // decimi di °C
};
static_assert(sizeof(Giornata) == 12, "formato salvato: non cambiare senza cambiare FIRMA_BLOCCO");

constexpr int GIORNI_BLOCCO = 32;
struct Blocco {
  uint32_t firma = 0;   // FIRMA_BLOCCO = formato riconosciuto (altrimenti blocco vuoto)
  uint32_t indice = 0;  // data / 32 del primo giorno
  Giornata g[GIORNI_BLOCCO];
};
static_assert(sizeof(Blocco) == 8 + 12 * GIORNI_BLOCCO, "formato salvato");

struct Parziale {     // giornata in corso
  uint32_t firma = 0;
  int32_t data = -1;      // -1 = ancora senza ora (la data si saprà)
  int32_t primo = -1;     // primo giorno mai registrato (per scaricare tutto)
  uint32_t acceso_ms = 0;
  uint32_t contato_ms = 0;  // tempo contato oggi
  uint32_t peso_ms = 0;     // tempo con temperatura valida
  float somma = 0;          // °C · minuti (float basta: < 1440 · 50)
  uint16_t accensioni = 0;
  int16_t dalle = 0;        // minuto da cui si conta (0 = da mezzanotte)
  int16_t t_min = T_NESSUNA, t_max = T_NESSUNA;
};
static_assert(sizeof(Parziale) == 36, "formato salvato: non cambiare senza cambiare FIRMA_PARZIALE");

class Memoria {
 public:
  virtual bool leggi_blocco(int posto, Blocco &b) = 0;
  virtual void scrivi_blocco(int posto, const Blocco &b) = 0;
  virtual bool leggi_parziale(Parziale &p) = 0;
  virtual void scrivi_parziale(const Parziale &p) = 0;
  virtual ~Memoria() = default;
};

class Diario {
 public:
  static constexpr int POSTI = 115;                      // 115 · 32 = 3680 giorni ≈ 10 anni
  static constexpr uint32_t FIRMA_BLOCCO = 0x44474931;   // "DGI1"
  static constexpr uint32_t FIRMA_PARZIALE = 0x44475031; // "DGP1"
  static constexpr uint32_t SALVA_MS = 15UL * 60000UL;
  static constexpr uint32_t BUCO_MS = 15UL * 60000UL;    // intervallo più lungo: non si conta

  // All'avvio: riprende la giornata salvata (se c'è).
  void avvio(Memoria &m) {
    mem_ = &m;
    Parziale p;
    if (m.leggi_parziale(p) && p.firma == FIRMA_PARZIALE && p.contato_ms <= 86400000UL &&
        p.acceso_ms <= p.contato_ms)
      oggi_ = p;
    else
      oggi_ = Parziale{}, oggi_.firma = FIRMA_PARZIALE;
  }

  // A ogni passo della regolazione, DOPO la decisione sul relè.
  void passo(const Ingressi &in, const Uscita &u) {
    const uint32_t ora = in.ora_ms;
    if (!iniziato_) iniziato_ = true, ultimo_ms_ = ora, salvato_ms_ = ora;
    uint32_t dt = ora - ultimo_ms_;
    ultimo_ms_ = ora;
    if (dt > BUCO_MS) dt = 0;

    if (in.orologio && in.data > 0 && in.data != oggi_.data) {
      if (oggi_.data < 0) {  // prima ora valida: quello contato finora è di oggi
        oggi_.data = in.data;
        int d = in.minuto - static_cast<int>((oggi_.contato_ms + 30000UL) / 60000UL);
        oggi_.dalle = static_cast<int16_t>(d < 0 ? 0 : d);
      } else {                // mezzanotte (o ora spostata): si chiude il giorno, se ne apre uno nuovo
        bool di_fila = in.data == oggi_.data + 1 && visto_ora_;
        chiudi();
        int32_t primo = oggi_.primo;
        oggi_ = Parziale{};
        oggi_.firma = FIRMA_PARZIALE;
        oggi_.primo = primo;
        oggi_.data = in.data;
        oggi_.dalle = static_cast<int16_t>(di_fila ? 0 : in.minuto);
        dt = 0;
      }
      if (oggi_.primo < 0 || oggi_.data < oggi_.primo) oggi_.primo = oggi_.data;
      salva_parziale(ora);
    }
    if (in.orologio && in.data > 0) visto_ora_ = true;

    oggi_.contato_ms += dt;
    if (u.rele) oggi_.acceso_ms += dt;
    if (u.rele && !rele_prima_) oggi_.accensioni++;
    rele_prima_ = u.rele;
    bool dato = in.lettura && u.guasto != Guasto::MUTO && u.guasto != Guasto::FUORI_SCALA &&
                !std::isnan(in.temperatura);
    if (dato) {
      int16_t t = decimi(in.temperatura);
      if (oggi_.t_min == T_NESSUNA || t < oggi_.t_min) oggi_.t_min = t;
      if (oggi_.t_max == T_NESSUNA || t > oggi_.t_max) oggi_.t_max = t;
      oggi_.somma += in.temperatura * (dt / 60000.0f);
      oggi_.peso_ms += dt;
    }
    if (static_cast<uint32_t>(ora - salvato_ms_) >= SALVA_MS) salva_parziale(ora);
  }

  const Parziale &oggi() const { return oggi_; }
  float media_oggi() const { return oggi_.peso_ms ? oggi_.somma / (oggi_.peso_ms / 60000.0f) : NAN; }

  // Un giorno già chiuso (false = non registrato).
  bool cerca(int32_t data, Giornata &g) {
    if (data <= 0 || data > 65535) return false;
    Blocco b;
    if (!blocco(static_cast<uint32_t>(data) / GIORNI_BLOCCO, b)) return false;
    g = b.g[data % GIORNI_BLOCCO];
    return g.data == data;
  }
  // Minuti di caldaia accesa ieri (-1 = non registrato); letto una volta al giorno.
  int ieri_min() {
    if (oggi_.data < 0) return -1;
    if (ieri_per_ != oggi_.data) {
      Giornata g;
      ieri_ = cerca(oggi_.data - 1, g) ? g.acceso_min : -1;
      ieri_per_ = oggi_.data;
    }
    return ieri_;
  }

  // Blocco di 32 giorni (quello in uso dalla RAM, gli altri dalla memoria).
  bool blocco(uint32_t indice, Blocco &b) {
    if (cor_.firma == FIRMA_BLOCCO && cor_.indice == indice) return b = cor_, true;
    if (!mem_ || !mem_->leggi_blocco(static_cast<int>(indice % POSTI), b)) return false;
    return b.firma == FIRMA_BLOCCO && b.indice == indice;
  }

  // Per la pagina: "<indice>;" + 9 caratteri per giorno (base64url, 54 bit):
  // acceso_min (11 bit, 2047 = giorno assente) · accensioni (10) · minima, massima, media (10 bit
  // ciascuna: decimi + 100, 1023 = nessuna).
  std::string testo_blocco(uint32_t indice) {
    Blocco b;
    bool ok = blocco(indice, b);
    std::string s = std::to_string(indice) + ";";
    for (int k = 0; k < GIORNI_BLOCCO; k++) {
      const Giornata &g = b.g[k];
      bool c = ok && g.data == indice * GIORNI_BLOCCO + k;
      uint64_t v = c ? (g.acceso_min > 1440 ? 1440 : g.acceso_min) : 2047;
      v = (v << 10) | (c ? (g.accensioni > 1023 ? 1023 : g.accensioni) : 0);
      for (int16_t t : {g.t_min, g.t_max, g.t_med}) v = (v << 10) | (c ? cod10(t) : 1023);
      v <<= 3;  // 51 → 54 bit
      static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
      for (int i = 8; i >= 0; i--) s += A[(v >> (6 * i)) & 63];
    }
    return s;
  }

  // Per la pagina (text_sensor Oggi).
  std::string oggi_json() {
    char b[200];
    auto t = [](int16_t x, char *o, size_t n) {
      if (x == T_NESSUNA) std::snprintf(o, n, "null"); else std::snprintf(o, n, "%.1f", x / 10.0);
    };
    char lo[12], hi[12], me[12];
    t(oggi_.t_min, lo, sizeof lo), t(oggi_.t_max, hi, sizeof hi);
    float m = media_oggi();
    if (std::isnan(m)) std::snprintf(me, sizeof me, "null"); else std::snprintf(me, sizeof me, "%.1f", m);
    std::snprintf(b, sizeof b,
                  "{\"d\":%ld,\"dl\":%d,\"s\":%lu,\"n\":%u,\"lo\":%s,\"hi\":%s,\"me\":%s,\"p\":%ld,\"i\":%d}",
                  static_cast<long>(oggi_.data), oggi_.dalle, static_cast<unsigned long>(oggi_.acceso_ms / 1000),
                  static_cast<unsigned>(oggi_.accensioni), lo, hi, me, static_cast<long>(oggi_.primo), ieri_min());
    return b;
  }

  static int16_t decimi(float t) {
    if (t < -300.0f) t = -300.0f;
    if (t > 300.0f) t = 300.0f;
    return static_cast<int16_t>(std::lround(t * 10.0f));
  }

 private:
  static uint64_t cod10(int16_t t) {
    if (t == T_NESSUNA) return 1023;
    int v = t + 100;
    return static_cast<uint64_t>(v < 0 ? 0 : v > 1000 ? 1000 : v);
  }

  void chiudi() {
    const Parziale &p = oggi_;
    if (p.data <= 0 || p.data > 65535 || !mem_) return;
    Giornata g;
    g.data = static_cast<uint16_t>(p.data);
    uint32_t m = (p.acceso_ms + 30000UL) / 60000UL;
    g.acceso_min = static_cast<uint16_t>(m > 1440 ? 1440 : m);
    g.accensioni = p.accensioni;
    g.t_min = p.t_min, g.t_max = p.t_max;
    float med = media_oggi();
    g.t_med = std::isnan(med) ? T_NESSUNA : decimi(med);

    uint32_t indice = static_cast<uint32_t>(p.data) / GIORNI_BLOCCO;
    int posto = static_cast<int>(indice % POSTI);
    if (cor_.firma != FIRMA_BLOCCO || cor_.indice != indice) {
      Blocco b;
      bool letto = mem_->leggi_blocco(posto, b) && b.firma == FIRMA_BLOCCO;
      if (letto && b.indice > indice) return;  // nel posto ci sono giorni PIÙ RECENTI: non si tocca
      if (!letto || b.indice != indice) b = Blocco{}, b.firma = FIRMA_BLOCCO, b.indice = indice;
      cor_ = b;
    }
    cor_.g[p.data % GIORNI_BLOCCO] = g;
    mem_->scrivi_blocco(posto, cor_);
    ieri_per_ = -1;
  }
  void salva_parziale(uint32_t ora) {
    salvato_ms_ = ora;
    oggi_.firma = FIRMA_PARZIALE;
    if (mem_) mem_->scrivi_parziale(oggi_);
  }

  Memoria *mem_ = nullptr;
  Parziale oggi_;
  Blocco cor_;  // blocco dell'ultimo giorno chiuso
  bool iniziato_ = false, rele_prima_ = false, visto_ora_ = false;
  uint32_t ultimo_ms_ = 0, salvato_ms_ = 0;
  int32_t ieri_per_ = -1;
  int ieri_ = -1;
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

  // Risposta a un comando: davanti alla coda, anche con gli avvisi spenti, fuori dal limite orario.
  void rispondi(const std::string &testo) {
    if (!configurate) return;
    if (n_ == MAX_CODA) togli(n_ - 1), persi_++;
    int pos = in_volo_ ? 1 : 0;
    for (int i = n_; i > pos; i--) coda_[i] = coda_[i - 1], risp_[i] = risp_[i - 1];
    coda_[pos] = testo, risp_[pos] = true;
    n_++;
  }
  // Per la pagina: ultimo comando ricevuto e messaggi da chat sconosciute (ignorati).
  void comando_ricevuto(const std::string &testo) {
    comando_ = (minuto_ >= 0 ? orario(minuto_) + " · " : std::string()) + testo;
  }
  void estraneo() { estranei_++; }
  bool in_volo() const { return in_volo_; }

  // Dopo ogni passo della regolazione e del diario. `prima` = modalità prima del passo; pila in %
  // (NAN = ignota); i conti del giorno per il riepilogo vengono dal diario.
  void passo(const Termostato &t, const Uscita &u, const Ingressi &in, Modo prima, float pila, Diario &d) {
    const uint32_t ora = in.ora_ms;
    if (!iniziato_) iniziato_ = true, t0_ = ora;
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
    if (u.accensione == 1)
      metti("⏰ Accensione programmata: Manuale " + gradi(t.imp.manuale) + ".");
    else if (u.accensione == -1)
      metti("⏰ Accensione programmata saltata: l'ora è passata da più di 30 minuti "
            "(centralina spenta o senza ora).");
    else if (u.accensione == -2)
      metti("⏰ Accensione programmata saltata: caldaia bloccata per il tempo massimo. "
            "Scegli una modalità per sbloccarla.");

    // 3. pila del termometro (di nuovo dopo il cambio)
    if (!std::isnan(pila)) {
      if (!pila_avvisata_ && pila <= PILA_BASSA) {
        pila_avvisata_ = true;
        metti("🪫 Pila del termometro quasi scarica (" + intero(pila) + " %): da cambiare presto.");
      } else if (pila_avvisata_ && pila >= PILA_OK) {
        pila_avvisata_ = false;
      }
    }

    // 4. riepilogo serale (una volta al giorno; acceso dopo le 21: niente, anche dopo un riavvio)
    int giorno = in.data > 0 ? in.data : in.giorno;  // la data (se c'è): anche un salto di settimane è un giorno nuovo
    if (in.orologio && giorno != giorno_) giorno_ = giorno, dalle_ = in.minuto, riep_fatto_ = false;
    if (in.orologio && giorno_ >= 0 && !riep_fatto_ && in.minuto >= ORA_RIEPILOGO) {
      riep_fatto_ = true;
      if (dalle_ < ORA_RIEPILOGO) metti(riepilogo(d, pila));
    }
  }

  // Il firmware chiede il prossimo messaggio da mandare ADESSO (false = niente, o non ancora).
  bool da_inviare(uint32_t reale_ms, std::string &out) {
    if (!configurate || n_ == 0) return false;
    if (in_volo_) {
      if (static_cast<uint32_t>(reale_ms - volo_da_) < RISPOSTA_MAX_MS) return false;
      esito(false, reale_ms, -2);
      if (n_ == 0) return false;
    }
    if (!attive_ && !risp_[0]) return false;
    if (tentativi_ > 0 && static_cast<uint32_t>(reale_ms - riprova_da_) < attesa_ms()) return false;
    if (!risp_[0] && invii_ultima_ora(reale_ms) >= MAX_ORA) return false;  // le risposte non aspettano
    out = coda_[0];
    volo_risp_ = risp_[0];
    persi_detti_ = persi_;
    if (persi_) out += "\n(" + std::to_string(persi_) + " avvisi persi: troppi messaggi o rete assente)";
    in_volo_ = true;
    volo_da_ = reale_ms;
    return true;
  }

  // Risposta di Telegram al messaggio dato da `da_inviare` (codice HTTP; < 0 = nessuna risposta).
  // `spiegazione` = campo "description" della risposta di Telegram (mai l'URL: conterrebbe il token).
  void esito(bool ok, uint32_t reale_ms, int codice, const std::string &spiegazione = std::string()) {
    if (!in_volo_) return;
    in_volo_ = false;
    codice_ = ok ? 0 : codice;
    if (!ok) spiegazione_ = spiegazione;
    if (ok) {
      togli(0);
      persi_ -= persi_detti_;  // quelli persi durante l'invio si diranno col prossimo
      tentativi_ = 0;
      if (!volo_risp_) {  // solo gli avvisi contano per il limite orario
        inv_[inv_i_] = reale_ms, inv_ok_[inv_i_] = true;
        inv_i_ = (inv_i_ + 1) % MAX_ORA;
      }
      inviati_++;
      return;
    }
    tentativi_++;
    riprova_da_ = reale_ms;
    if (tentativi_ >= TENTATIVI_MAX) {  // es. chat sbagliata: si scarta, l'attesa resta lunga
      togli(0);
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
  // (0 = nessuno, -1 rete, -2 nessuna risposta),"r":secondi al prossimo tentativo,"u":"ultimo avviso",
  //  "c":"ultimo comando ricevuto","z":messaggi da chat sconosciute ignorati}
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
    testo_json(s, ultimo_, 120);
    s += "\",\"c\":\"";
    testo_json(s, comando_, 80);
    s += "\",\"d\":\"";
    testo_json(s, codice_ ? spiegazione_ : std::string(), 100);
    return s + "\",\"z\":" + std::to_string(estranei_) + "}";
  }

  // Aggiunge `t` a una stringa JSON (virgolette già aperte): escape e taglio senza spezzare l'UTF-8.
  static void testo_json(std::string &s, const std::string &t, size_t lim) {
    if (t.size() > lim) {
      while (lim > 0 && (static_cast<unsigned char>(t[lim]) & 0xC0) == 0x80) lim--;
    } else {
      lim = t.size();
    }
    for (size_t i = 0; i < lim; i++) {
      char c = t[i];
      if (c == '"' || c == '\\') s += '\\', s += c;
      else if (c == '\n') s += "\\n";
      else if (static_cast<unsigned char>(c) < 0x20) s += ' ';
      else s += c;
    }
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
  static std::string durata(unsigned m) {
    char b[24];
    std::snprintf(b, sizeof b, "%u h %02u min", m / 60, m % 60);
    return b;
  }
  static std::string orario(int minuto) {
    char b[8];
    std::snprintf(b, sizeof b, "%02d:%02d", (minuto / 60) % 24, minuto % 60);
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

  std::string riepilogo(Diario &d, float pila) const {
    const Parziale &o = d.oggi();
    std::string s = "📊 Oggi";
    if (o.dalle > 0) s += " (dalle " + orario(o.dalle) + ")";
    unsigned m = static_cast<unsigned>(o.acceso_ms / 60000UL);
    s += m == 0 ? std::string(": caldaia mai accesa") : ": caldaia accesa " + durata(m);
    int ieri = d.ieri_min();
    if (ieri == 0) s += " (ieri mai accesa)";
    else if (ieri > 0) s += " (ieri " + durata(static_cast<unsigned>(ieri)) + ")";
    if (o.accensioni) s += " · " + std::to_string(o.accensioni) + (o.accensioni == 1 ? " accensione" : " accensioni");
    if (o.t_min == T_NESSUNA) {
      s += " · temperatura non disponibile";
    } else {
      s += " · minima " + gradi(o.t_min / 10.0f) + " · massima " + gradi(o.t_max / 10.0f);
      if (!std::isnan(d.media_oggi())) s += " · media " + gradi(d.media_oggi());
    }
    if (!std::isnan(pila)) s += " · pila " + intero(pila) + " %";
    return s + ".";
  }

  void metti(const std::string &testo) {
    ultimo_ = minuto_ >= 0 ? orario(minuto_) + " · " + testo : testo;
    if (!attive_ || !configurate) return;
    if (n_ == MAX_CODA) togli(in_volo_ ? 1 : 0), persi_++;  // piena: via il più vecchio non in viaggio
    coda_[n_] = ultimo_, risp_[n_] = false;
    n_++;
  }
  void togli(int i) {
    if (i < 0 || i >= n_) return;
    for (; i + 1 < n_; i++) coda_[i] = coda_[i + 1], risp_[i] = risp_[i + 1];
    n_--;
  }
  uint32_t attesa_ms() const {
    static const uint32_t s[] = {60, 120, 300, 900, 1800};
    int i = tentativi_ < 1 ? 0 : tentativi_ > 5 ? 4 : tentativi_ - 1;
    return s[i] * 1000UL;
  }
  static std::string intero(float x) { return std::to_string(static_cast<int>(std::lround(x))); }

  bool attive_ = true;
  std::string spiegazione_;  // dell'ultimo invio fallito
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
  // coda e invii (tempo reale)
  std::string coda_[MAX_CODA];
  bool risp_[MAX_CODA] = {};  // risposta a un comando (non un avviso)
  bool volo_risp_ = false;
  std::string comando_;
  int estranei_ = 0;
  int n_ = 0, persi_ = 0, persi_detti_ = 0, tentativi_ = 0, inviati_ = 0, codice_ = 0;
  bool in_volo_ = false;
  uint32_t volo_da_ = 0, riprova_da_ = 0;
  uint32_t inv_[MAX_ORA] = {};
  bool inv_ok_[MAX_ORA] = {};
  int inv_i_ = 0;
  std::string ultimo_;
};

// ---------------------------------------------------------------- comandi da Telegram
// La centralina chiede a Telegram i messaggi nuovi (getUpdates) ogni 20 s: nessuna porta aperta.
// Qui: chi può comandare, comandi scaduti, lettura del testo, risposte, ritmo delle richieste.
// I comandi passano poi dalle STESSE entità della pagina (salvate, con le stesse sicurezze).
enum class Azione : uint8_t {
  NIENTE, STATO, AIUTO, ACCENDI, AUTOMATICO, SPENTO,
  TEMPORANEA,    // numero in Automatico: vale un'ora
  MANUALE_T,     // numero in Manuale: cambia la temperatura manuale
  NON_ORA,       // numero in Spento o Vacanza
  FUORI_LIMITI,  // temperatura fuori da 5…30 °C
  NON_CAPITO,
  PROGRAMMATA,   // «tra 1 ora 23», «alle 18:30 22»: più tardi passa a Manuale (t = NAN: quella attuale)
  ANNULLA_PROGRAMMATA,
  RIEPILOGO      // «riepilogo», «grafico»: lo Storico in RAM a caratteri (non cambia nulla)
};
struct Comando {
  Azione a = Azione::NIENTE;
  float t = NAN;
  int16_t tra = -1;     // PROGRAMMATA: minuti da adesso, oppure …
  int16_t alle = -1;    // … minuto del giorno (la prossima volta che arriva)
  bool domani = false;  // con «alle»: non oggi
};
constexpr int ACCENSIONE_MAX_MIN = 24 * 60;  // «tra …» al massimo un giorno

constexpr int64_t COMANDO_VALIDO_S = 300;  // un comando più vecchio di 5 minuti non si esegue
constexpr float T_COMANDO_MIN = 5.0f, T_COMANDO_MAX = 30.0f;

enum class Provenienza : uint8_t { BUONO, ESTRANEO, SCADUTO };

// chat = chi scrive, mia = chat in secrets.yaml; date in secondi UTC (come id(ora).now().timestamp)
inline Provenienza provenienza(int64_t chat, int64_t mia, bool da_bot, int64_t data, int64_t adesso) {
  if (chat != mia || da_bot || mia == 0) return Provenienza::ESTRANEO;
  if (adesso - data > COMANDO_VALIDO_S) return Provenienza::SCADUTO;
  return Provenienza::BUONO;
}

// Parte di capisci(): cerca «tra/fra 1 ora | 2 ore | 30 minuti | un'ora | mezz'ora | 1 ora e mezza»,
// «alle 18 | 18:30 | 18.30 | 18 e mezza», «domani alle 7». Restituisce false se non c'è nessuna di
// queste parole; altrimenti ok = ora capita, r.tra/alle/domani e r.t = primo numero che non è l'ora.
inline bool cerca_ora(const std::string &testo, Comando &r, bool &ok) {
  std::string tk[16];
  int n = 0;
  std::string w;
  auto cifra = [](char c) { return c >= '0' && c <= '9'; };
  auto lettera = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  size_t lim = testo.size() < 200 ? testo.size() : 200;
  for (size_t i = 0; i <= lim; i++) {
    char c = i < lim ? testo[i] : ' ';
    bool unisci = (c == ',' || c == '.' || c == ':') && !w.empty() && cifra(w.back()) && i + 1 < lim &&
                  cifra(testo[i + 1]);
    if (lettera(c) || cifra(c) || unisci) {
      if (!w.empty() && lettera(c) != lettera(w.back())) {  // «1h», «30min», «2ore»: due parole
        if (n < 16) tk[n++] = w;
        w.clear();
      }
      w += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c == ',' ? '.' : c;
      continue;
    }
    if (!w.empty() && n < 16) tk[n++] = w;
    w.clear();
  }
  int k = -1;
  for (int i = 0; i < n && k < 0; i++)
    if (tk[i] == "tra" || tk[i] == "fra" || tk[i] == "alle" || tk[i] == "domani") k = i;
  if (k < 0) return false;
  ok = false;

  auto numero = [&](int i, float &v) {
    if (i >= n || tk[i].empty() || tk[i].size() > 6) return false;
    for (char d : tk[i])
      if (!cifra(d) && d != '.') return false;
    v = std::strtof(tk[i].c_str(), nullptr);
    return true;
  };
  auto e_ = [&](int i, std::initializer_list<const char *> l) {
    if (i >= n) return false;
    for (const char *x : l)
      if (tk[i] == x) return true;
    return false;
  };
  bool usato[16] = {};
  int tra = -1, alle = -1;
  bool domani = false;
  for (int i = 0; i < n; i++) {
    if (tk[i] == "domani") {
      domani = usato[i] = true;
    } else if (tk[i] == "tra" || tk[i] == "fra") {
      if (tra >= 0 || alle >= 0) return true;  // due ore nello stesso messaggio
      usato[i] = true;
      int j = i + 1, m = -1;
      float v;
      bool ore = true;
      if (e_(j, {"un", "una"}) && e_(j + 1, {"ora"})) m = 60, j += 2;
      else if (e_(j, {"mezz", "mezza"}) && e_(j + 1, {"ora"})) m = 30, j += 2, ore = false;
      else if (e_(j, {"mezzora"})) m = 30, j += 1, ore = false;
      else if (numero(j, v) && e_(j + 1, {"ora", "ore", "h"})) m = static_cast<int>(std::lround(v * 60)), j += 2;
      else if (numero(j, v) && e_(j + 1, {"minuti", "minuto", "min", "m"}))
        m = static_cast<int>(std::lround(v)), j += 2, ore = false;
      else return true;
      if (ore && e_(j, {"e"})) {  // «1 ora e mezza», «2 ore e 15 minuti»
        if (e_(j + 1, {"mezza", "mezzo"})) m += 30, j += 2;
        else if (numero(j + 1, v) && e_(j + 2, {"minuti", "minuto", "min", "m"}))
          m += static_cast<int>(std::lround(v)), j += 3;
      }
      for (int x = i + 1; x < j; x++) usato[x] = true;
      tra = m;
    } else if (tk[i] == "alle") {
      if (tra >= 0 || alle >= 0) return true;
      usato[i] = true;
      int j = i + 1;
      if (e_(j, {"ore"})) j++;
      if (j >= n) return true;
      const std::string &x = tk[j];
      int h = -1, m = 0;
      size_t sep = x.find_first_of(".:");
      bool solo_cifre = true;
      for (char d : x)
        if (!cifra(d) && d != '.' && d != ':') solo_cifre = false;
      if (!solo_cifre || x.size() > 5) return true;
      if (sep == std::string::npos) {
        h = std::atoi(x.c_str());
      } else {
        if (x.size() - sep - 1 != 2 || sep == 0 || sep > 2) return true;  // «18.5» non è un'ora
        h = std::atoi(x.substr(0, sep).c_str());
        m = std::atoi(x.substr(sep + 1).c_str());
      }
      j++;
      if (sep == std::string::npos && e_(j, {"e"})) {  // «alle 18 e mezza», «alle 7 e 15»
        float v;
        if (e_(j + 1, {"mezza", "mezzo"})) m = 30, j += 2;
        else if (e_(j + 1, {"un"}) && e_(j + 2, {"quarto"})) m = 15, j += 3;
        else if (numero(j + 1, v) && v == std::floor(v) && v < 60) m = static_cast<int>(v), j += 2;
      }
      if (h < 0 || h > 23 || m < 0 || m > 59) return true;
      for (int y = i + 1; y < j; y++) usato[y] = true;
      alle = h * 60 + m;
    }
  }
  if ((tra < 0) == (alle < 0)) return true;               // nessuna ora (o due)
  if (tra >= 0 && (domani || tra < 1 || tra > ACCENSIONE_MAX_MIN)) return true;
  for (int i = 0; i < n; i++) {
    float v;
    if (!usato[i] && numero(i, v)) {
      r.t = v;
      break;
    }
  }
  r.tra = static_cast<int16_t>(tra);
  r.alle = static_cast<int16_t>(alle);
  r.domani = domani;
  ok = true;
  return true;
}

// Minuti da adesso (minuto del giorno) all'accensione chiesta; -1 = il comando non ha un'ora.
inline int minuti_a(const Comando &c, int minuto_ora) {
  if (c.tra >= 0) return c.tra;
  if (c.alle < 0) return -1;
  int d = ((c.alle - minuto_ora) % 1440 + 1440) % 1440;
  if (d == 0) d = 1440;                               // «alle 18:30» alle 18:30 = domani
  if (c.domani && minuto_ora + d < 1440) d += 1440;   // «domani alle 22» alle 10 = tra 36 ore
  return d;
}

// Testo libero o pulsante → azione. Parole intere (minuscole, senza accenti né emoji), virgola decimale.
inline Comando capisci(const std::string &testo, Modo modo) {
  std::string parole[12];
  int n = 0;
  float numero = NAN;
  std::string w;
  size_t lim = testo.size() < 200 ? testo.size() : 200;
  for (size_t i = 0; i <= lim; i++) {
    char c = i < lim ? testo[i] : ' ';
    bool lettera = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    bool decimale = (c == ',' || c == '.') && !w.empty() && w.back() >= '0' && w.back() <= '9' && i + 1 < lim &&
                    testo[i + 1] >= '0' && testo[i + 1] <= '9';
    if (lettera || decimale) {
      w += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : decimale ? '.' : c;
      continue;
    }
    if (w.empty()) continue;
    bool cifre = true;
    for (char d : w)
      if (!((d >= '0' && d <= '9') || d == '.')) cifre = false;
    if (cifre) {
      if (std::isnan(numero) && w.size() <= 6) numero = std::strtof(w.c_str(), nullptr);
    } else if (n < 12) {
      parole[n++] = w;
    }
    w.clear();
  }
  auto c_e = [&](std::initializer_list<const char *> l) {
    for (int i = 0; i < n; i++)
      for (const char *x : l)
        if (parole[i] == x) return true;
    return false;
  };
  Comando r;
  bool domanda = testo.find('?') != std::string::npos;
  bool negato = c_e({"non", "no", "niente", "mai"});
  bool ora_ok = false;
  if (!domanda && cerca_ora(testo, r, ora_ok)) {  // accensione più tardi
    if (!ora_ok || negato || c_e({"spegni", "spegnere", "spegnilo", "spento", "off", "stop", "auto", "automatico",
                                   "programma", "annulla", "cancella"}))
      return Comando{Azione::NON_CAPITO, NAN};
    r.a = Azione::PROGRAMMATA;
    if (!std::isnan(r.t)) {
      if (r.t < T_COMANDO_MIN || r.t > T_COMANDO_MAX) return Comando{Azione::FUORI_LIMITI, r.t};
      r.t = std::round(r.t * 2.0f) / 2.0f;
    }
    return r;
  }
  r = Comando{};
  // il riepilogo non cambia nulla: vale anche come domanda («mi mandi il grafico?») o con altre parole
  if (c_e({"riepilogo", "riassunto", "grafico", "grafici", "settimana", "storico"})) r.a = Azione::RIEPILOGO;
  else if (domanda) r.a = Azione::STATO;  // una domanda non comanda mai
  else if (c_e({"annulla", "annullala", "annullare", "cancella"})) r.a = Azione::ANNULLA_PROGRAMMATA;
  else if (c_e({"spegni", "spegnere", "spegnilo", "spento", "off", "stop"})) r.a = Azione::SPENTO;
  else if (c_e({"auto", "automatico", "programma"})) r.a = Azione::AUTOMATICO;
  else if (c_e({"accendi", "accendere", "accendilo", "manuale", "on"})) r.a = Azione::ACCENDI;
  else if (!std::isnan(numero) && (n == 0 || c_e({"gradi", "grado", "c", "metti", "imposta", "temperatura"})))
    r.a = modo == Modo::AUTOMATICO ? Azione::TEMPORANEA : modo == Modo::MANUALE ? Azione::MANUALE_T : Azione::NON_ORA;
  else if (c_e({"stato", "status", "info", "temperatura", "caldaia", "acceso", "accesa"})) r.a = Azione::STATO;
  else if (c_e({"start", "aiuto", "help", "comandi"})) r.a = Azione::AIUTO;
  else if (n == 0 && std::isnan(numero)) r.a = Azione::AIUTO;
  else r.a = Azione::NON_CAPITO;
  // «non accendere», «non spegnere»: una negazione non deve MAI fare il contrario di quel che si chiede
  bool cambia = r.a == Azione::ACCENDI || r.a == Azione::SPENTO || r.a == Azione::AUTOMATICO ||
                r.a == Azione::TEMPORANEA || r.a == Azione::MANUALE_T || r.a == Azione::ANNULLA_PROGRAMMATA;
  if (cambia && negato) return Comando{Azione::NON_CAPITO, NAN};

  bool vuole_t = r.a == Azione::ACCENDI || r.a == Azione::TEMPORANEA || r.a == Azione::MANUALE_T ||
                 r.a == Azione::NON_ORA;
  if (vuole_t && !std::isnan(numero)) {
    if (numero < T_COMANDO_MIN || numero > T_COMANDO_MAX) {
      r.a = Azione::FUORI_LIMITI;
      r.t = numero;
    } else {
      r.t = std::round(numero * 2.0f) / 2.0f;  // passi di 0,5 come in pagina
    }
  }
  return r;
}

inline std::string intero_testo(float x) {
  if (std::isnan(x)) return "21";
  char b[16];
  if (std::fabs(x - std::round(x)) < 0.01f) std::snprintf(b, sizeof b, "%d", static_cast<int>(std::lround(x)));
  else std::snprintf(b, sizeof b, "%.1f", x);
  for (char *p = b; *p; p++)
    if (*p == '.') *p = ',';
  return b;
}

// «⏰ Alle 18:30 (tra 1 h 05 min) passa a Manuale 23,0 °C»; "" se non ce n'è.
inline std::string testo_accensione(const Termostato &t) {
  int64_t q = t.accensione_quando();
  if (!q) return "";
  std::string s = "⏰ ";
  int32_t data;
  int minuto;
  if (t.ora_locale(q, data, minuto)) {
    s += data == t.oggi() ? "Alle " : data == t.oggi() + 1 ? "Domani alle " : "Fra qualche giorno alle ";
    s += Notifiche::orario(minuto);
    if (q > t.adesso()) s += " (tra " + Notifiche::durata(static_cast<unsigned>((q - t.adesso() + 59) / 60)) + ")";
  } else {
    s += "Appena torna l'ora";
  }
  return s + " passa a Manuale " + Notifiche::gradi(t.accensione_t());
}

// Due righe sullo stato, per le risposte. temp = ultima temperatura (NAN = nessuna).
inline std::string riassunto(const Termostato &t, const Uscita &u, float temp, bool con_accensione = true) {
  std::string s;
  switch (t.modo()) {
    case Modo::SPENTO: s = "⛔ Spento"; break;
    case Modo::MANUALE: s = "🔥 Manuale " + Notifiche::gradi(u.richiesta); break;
    case Modo::VACANZA: s = "🧳 Vacanza " + Notifiche::gradi(u.richiesta); break;
    default:
      if (u.fonte == Fonte::TEMPORANEA) {
        s = "🕒 Automatico, " + Notifiche::gradi(u.richiesta) + " ancora per " +
            std::to_string((u.temporanea_resta_s + 59) / 60) + " min";
      } else if (u.fonte == Fonte::RISERVA) {
        s = "🕒 Automatico senza ora: " + Notifiche::gradi(u.richiesta);
      } else {
        const char *l = u.livello == 'G' ? "Giorno" : u.livello == 'R' ? "Ridotta" : "Notte";
        s = std::string("🕒 Automatico, ") + l + " " + Notifiche::gradi(u.richiesta);
      }
  }
  s += "\nIn casa " + (std::isnan(temp) ? std::string("--") : Notifiche::gradi(temp)) + " · caldaia ";
  if (u.rele) {
    s += "accesa";
  } else {
    s += "spenta";
    if (u.guasto == Guasto::NESSUNO && !std::isnan(u.richiesta) && !std::isnan(temp) &&
        temp >= u.richiesta - t.imp.isteresi)
      s += " (temperatura raggiunta)";
  }
  if (u.guasto == Guasto::MUTO) s += "\n⚠️ Termometro muto: caldaia spenta per sicurezza.";
  else if (u.guasto == Guasto::FUORI_SCALA) s += "\n⚠️ Valore del termometro impossibile: caldaia spenta.";
  else if (u.guasto == Guasto::TEMPO_MASSIMO)
    s += "\n⚠️ Tempo massimo superato: caldaia ferma finché non si sceglie di nuovo una modalità.";
  if (con_accensione && t.accensione_quando()) s += "\n" + testo_accensione(t) + ".";
  return s;
}

// Riepilogo su richiesta (pulsante «Invia riepilogo Telegram»): quello che c'è nello Storico in RAM
// (fino a 7 giorni), un carattere per ora. Riga 🌡️ = temperatura media dell'ora su una scala unica per
// tutto il messaggio (▁ … █, '·' = nessun dato); riga 🔥 = caldaia: ▁ spenta, ▄ meno di metà ora, █ di più.
// Senza ora valida le ore non si possono mettere nei giorni: lo dice e manda un riepilogo senza date.
constexpr const char *RIEPILOGO_HTML = "📈 Riepilogo";
inline std::string riepilogo_storico(const Storico &st, const Termostato &t) {
  struct Ora { float somma = 0; int n = 0, acc = 0, tot = 0; };
  struct Giorno { int32_t data = 0; Ora o[24]; int da = 24, a = -1; float lo = NAN, hi = NAN; int acc = 0; };
  // Solo blocchi presenti in quasi tutti i caratteri a larghezza fissa (Consolas non ha ▁▂▃…: presi da
  // un altro carattere, più larghi, e le colonne si spostano). Più scuro = più caldo.
  static const char *const LIVELLO[] = {"░", "▒", "▓", "█"};
  static const char *const NOMI[] = {"Lun", "Mar", "Mer", "Gio", "Ven", "Sab", "Dom"};
  constexpr int MAX_G = 9;  // 7 giorni toccano al massimo 8 date
  if (st.punti() == 0) return "📈 Nessun dato registrato dall'ultimo avvio della centralina.";

  Giorno g[MAX_G];
  int ng = 0;
  bool con_ora = true;
  float lo = NAN, hi = NAN;
  int acc_tot = 0;
  for (int k = 0; k < st.punti(); k++) {
    float temp, r;
    bool h;
    int64_t e;
    st.punto(k, temp, r, h, e);
    int32_t data;
    int minuto;
    if (!e || !t.ora_locale(e, data, minuto)) {  // senza ora: giorni di 24 ore contati dal primo punto
      con_ora = false;
      data = k / (24 * 3600 / static_cast<int>(Storico::PASSO_S));
      minuto = (k % (24 * 3600 / static_cast<int>(Storico::PASSO_S))) * static_cast<int>(Storico::PASSO_S) / 60;
    }
    if (!ng || g[ng - 1].data != data) {
      if (ng == MAX_G) break;
      g[ng] = Giorno{};
      g[ng++].data = data;
    }
    Giorno &G = g[ng - 1];
    Ora &o = G.o[minuto / 60];
    if (minuto / 60 < G.da) G.da = minuto / 60;
    if (minuto / 60 > G.a) G.a = minuto / 60;
    o.tot++;
    if (h) o.acc++, G.acc++, acc_tot++;
    if (!std::isnan(temp)) {
      o.somma += temp, o.n++;
      if (std::isnan(G.lo) || temp < G.lo) G.lo = temp;
      if (std::isnan(G.hi) || temp > G.hi) G.hi = temp;
    }
  }
  for (int d = 0; d < ng; d++)
    for (int o = 0; o < 24; o++)
      if (g[d].o[o].n) {
        float m = g[d].o[o].somma / g[d].o[o].n;
        if (std::isnan(lo) || m < lo) lo = m;
        if (std::isnan(hi) || m > hi) hi = m;
      }

  const unsigned passo_min = Storico::PASSO_S / 60;
  // HTML di Telegram (parse_mode HTML, vedi testo_html): le barre in <pre>, a larghezza fissa, così le
  // righe T e C e il righello delle ore restano in colonna. Nel testo non ci sono < > & da proteggere.
  std::string s = RIEPILOGO_HTML;
  s += " dalla memoria della centralina, un carattere per ora";
  if (!con_ora) s += " (senza ora: giorni contati dal primo dato, non dal calendario)";
  s += ".\n";
  if (!std::isnan(lo))
    s += "🌡️ T, più scuro = più caldo: ░ " + Notifiche::gradi(lo) + " → █ " + Notifiche::gradi(hi) + "\n";
  s += "🔥 C, caldaia: █ accesa, ▄ meno di mezz'ora, · spenta\n";
  for (int d = 0; d < ng; d++) {
    const Giorno &G = g[d];
    s += "\n<b>";
    if (con_ora) {
      // giorni dal 1/1/1970 (giovedì) → giorno della settimana e data (Hinnant, civil_from_days)
      int32_t z = G.data + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
      unsigned doe = static_cast<unsigned>(z - era * 146097);
      unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
      unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
      unsigned dd = doy - (153 * mp + 2) / 5 + 1, mm = mp < 10 ? mp + 3 : mp - 9;
      char b[24];
      std::snprintf(b, sizeof b, "%s %u/%u", NOMI[((G.data % 7) + 10) % 7], dd, mm);
      s += b;
    } else {
      s += "Giorno " + std::to_string(d + 1);
    }
    s += "</b>";
    if (!std::isnan(G.lo)) {
      std::string a = Notifiche::gradi(G.lo), b = Notifiche::gradi(G.hi);
      s += " · " + a.substr(0, a.size() - 4) + "–" + b;  // "17,2–20,8 °C"
    }
    s += G.acc ? " · caldaia " + Notifiche::durata(G.acc * passo_min) : std::string(" · caldaia mai accesa");
    s += "\n<pre>T ";
    for (int o = G.da; o <= G.a; o++) {
      const Ora &x = G.o[o];
      if (!x.n) { s += " "; continue; }
      int i = hi - lo < 0.05f ? 2 : static_cast<int>(std::lround((x.somma / x.n - lo) / (hi - lo) * 3.0f));
      s += LIVELLO[i < 0 ? 0 : i > 3 ? 3 : i];
    }
    s += "\nC ";
    for (int o = G.da; o <= G.a; o++) {
      const Ora &x = G.o[o];
      s += !x.acc ? "·" : x.acc * 2 < x.tot ? "▄" : "█";
    }
    // righello: le ore 0, 6, 12, 18 sotto la loro colonna (se c'è posto)
    std::string r(static_cast<size_t>(G.a - G.da + 1), ' ');
    size_t libero = 0;
    for (int o = G.da; o <= G.a; o++) {
      size_t pos = static_cast<size_t>(o - G.da);
      std::string n = std::to_string(o);
      if ((o % 6 && o != G.da) || pos < libero || pos + n.size() > r.size()) continue;
      r.replace(pos, n.size(), n);
      libero = pos + n.size() + 1;
    }
    while (!r.empty() && r.back() == ' ') r.pop_back();
    s += "\n  " + r + "</pre>";
  }
  s += "\n🔥 In tutto: caldaia accesa " + Notifiche::durata(acc_tot * passo_min) + ".";
  return s;
}
// Il riepilogo è l'unico messaggio in HTML (gli altri sono testo semplice, senza nulla da proteggere).
inline bool testo_html(const std::string &testo) { return testo.rfind(RIEPILOGO_HTML, 0) == 0; }

inline const char *AIUTO_TELEGRAM =
    "Puoi scrivere (o usare i pulsanti):\n"
    "• «accendi» o «accendi 21»: Manuale, resta così finché non scrivi «auto»\n"
    "• «auto»: torna il programma\n"
    "• «spento»: caldaia sempre spenta\n"
    "• «21,5»: in Automatico vale un'ora, in Manuale cambia la temperatura\n"
    "• «tra 1 ora 23» o «alle 18:30 22»: più tardi passa a Manuale (una alla volta; «annulla» la toglie)\n"
    "• «stato»: come va in casa\n"
    "• «riepilogo»: gli ultimi giorni (fino a 7) in grafico, un carattere per ora";

inline const char *COMANDO_TARDI =
    "Un comando è arrivato dopo più di 5 minuti (centralina senza Internet?): non l'ho eseguito. "
    "Ripetilo se serve.";

// Risposta a un comando già eseguito (t, u, temp letti DOPO la regolazione).
inline std::string risposta(const Comando &c, const Termostato &t, const Uscita &u, float temp,
                            const Storico *st = nullptr) {
  switch (c.a) {
    case Azione::RIEPILOGO:
      if (st) return riepilogo_storico(*st, t);
      return riassunto(t, u, temp);
    case Azione::AIUTO: return AIUTO_TELEGRAM;
    case Azione::NON_CAPITO: return std::string("Non ho capito.\n") + AIUTO_TELEGRAM;
    case Azione::FUORI_LIMITI: return "La temperatura va da 5 a 30 °C: non ho cambiato nulla.";
    case Azione::NON_ORA:
      return "Adesso è in " + std::string(t.modo() == Modo::VACANZA ? "Vacanza" : "Spento") +
             ": scrivi «accendi " + intero_testo(c.t) + "» oppure «auto».";
    case Azione::ACCENDI: return "Fatto: Manuale fino a quando scrivi «auto».\n" + riassunto(t, u, temp);
    case Azione::AUTOMATICO: return "Fatto: torna il programma.\n" + riassunto(t, u, temp);
    case Azione::SPENTO: return "Fatto: spento, la caldaia non si accende.\n" + riassunto(t, u, temp);
    case Azione::TEMPORANEA: return "Fatto: per un'ora, poi torna il programma.\n" + riassunto(t, u, temp);
    case Azione::MANUALE_T: return "Fatto.\n" + riassunto(t, u, temp);
    case Azione::PROGRAMMATA:
      if (!t.accensione_quando()) return "Non sono riuscito a programmarla.\n" + riassunto(t, u, temp);
      return "Fatto: " + testo_accensione(t) + ".\nScrivi «annulla» per toglierla.\n" + riassunto(t, u, temp, false);
    case Azione::ANNULLA_PROGRAMMATA:
      return "Fatto: nessuna accensione programmata.\n" + riassunto(t, u, temp);
    default: return riassunto(t, u, temp);
  }
}

// Se la risposta di Telegram è troncata o illeggibile: almeno l'update_id, per passare oltre.
inline bool cerca_update_id(const std::string &corpo, int64_t &id) {
  size_t p = corpo.find("\"update_id\":");
  if (p == std::string::npos) return false;
  p += 12;
  while (p < corpo.size() && corpo[p] == ' ') p++;
  int64_t v = 0;
  size_t inizio = p;
  while (p < corpo.size() && corpo[p] >= '0' && corpo[p] <= '9' && p - inizio < 18) v = v * 10 + (corpo[p++] - '0');
  if (p == inizio) return false;
  id = v;
  return true;
}

// Quando chiedere a Telegram i messaggi nuovi (tempo reale). Una richiesta alla volta.
class Ascolto {
 public:
  static constexpr uint32_t OGNI_MS = 20000;         // di solito
  static constexpr uint32_t SUBITO_MS = 2000;        // appena arrivato un messaggio: forse ce n'è un altro
  static constexpr uint32_t RISPOSTA_MAX_MS = 30000; // poi conta come errore
  static constexpr uint32_t ATTESA_MAX_MS = 120000;  // dopo errori; < COMANDO_VALIDO_S, o i comandi scadrebbero

  int64_t offset = -1;  // -1: al primo giro solo l'ultimo messaggio in attesa (gli altri si scartano)

  bool da_chiedere(uint32_t ms) {
    if (in_volo_) {
      if (static_cast<uint32_t>(ms - da_) < RISPOSTA_MAX_MS) return false;
      errore(da_ + RISPOSTA_MAX_MS);  // l'attesa parte dalla scadenza, non da quando ce ne accorgiamo
    }
    if (static_cast<uint32_t>(ms - da_) < attesa_) return false;
    in_volo_ = true;
    da_ = ms;
    return true;
  }
  void letto(int64_t update_id) { offset = update_id + 1; }
  void risposta(bool messaggio, uint32_t ms) {
    if (!in_volo_) return;
    in_volo_ = false, errori_ = 0, da_ = ms;
    attesa_ = messaggio ? SUBITO_MS : OGNI_MS;
  }
  void errore(uint32_t ms) {
    in_volo_ = false, da_ = ms;
    errori_++;
    uint32_t a = OGNI_MS << (errori_ < 4 ? errori_ : 3);
    attesa_ = a < ATTESA_MAX_MS ? a : ATTESA_MAX_MS;
  }
  bool in_volo() const { return in_volo_; }
  uint32_t attesa() const { return attesa_; }
  // Dopo un buco di rete i messaggi vecchi arrivano uno per uno: «arrivato tardi» si dice una volta sola,
  // finché non arriva un comando valido.
  bool dire_scaduto() {
    bool r = !scaduto_detto_;
    scaduto_detto_ = true;
    return r;
  }
  void comando_valido() { scaduto_detto_ = false; }

 private:
  bool scaduto_detto_ = false;
  bool in_volo_ = false;
  uint32_t da_ = 0, attesa_ = 0;
  int errori_ = 0;
};

}  // namespace termo
