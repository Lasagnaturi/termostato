// Ponte tra la finta centralina (Python) e la logica VERA (firmware/termostato_logica.h):
// una riga di comando in ingresso, una riga di risposta in uscita.
//
//   modo <0..3>                    0 Automatico, 1 Manuale, 2 Spento, 3 Vacanza   → ok
//   fine <epoch>                   fine della vacanza                             → ok
//   tmp <t> <ms> | annulla         temporanea / Riprendi programma                → ok
//   imp <nome> <valore>            giorno ridotta notte manuale vacanza isteresi max muto riserva → ok
//   prog <testo>                   → ok | no (programma non valido, ignorato come nel firmware)
//   passo <ms> <orologio> <giorno> <minuto> <epoch> <lettura> <temp|nan> <lettura_ms> [pila|nan] [data]
//                                  → JSON di Stato (come il firmware) + " " + temporanea attiva 0|1
//                                    (dopo il passo girano diario e notifiche, come nel firmware;
//                                    data = giorni dal 1/1/1970 della data locale, -1 senza ora)
//   diario_avvio [file]            memoria del diario (salvata nel file, se c'è) e avvio → ok
//   diario_finto <oggi> <giorni>   giorni passati inventati (per vedere la scheda Analisi) → ok
//   oggi                           → JSON del text_sensor Oggi
//   giorni <indice>                → testo del text_sensor Giorni (blocco di 32 giorni)
//   storico <t|nan> <r|nan> <h> <epoch>  → testo dello Storico
//   tg_conf <0|1> | tg_attive <0|1> | tg_avvio <motivo> | tg_prova | tg_riepilogo   → ok
//   tg_invia <reale_ms>            → messaggio da mandare adesso (a capo = \n) | - (niente)
//   tg_esito <0|1> <reale_ms> <codice>  → ok
//   tg_stato <reale_ms>            → JSON per il text_sensor Telegram
//   tg_chat <id>                   chat da cui si accettano comandi                → ok
//   tg_comando <chat> <bot 0|1> <data> <adesso> <testo…>
//                                  → estraneo | scaduto | <azione> <t|nan>  (come la lambda del firmware;
//                                    il chiamante applica l'azione alle entità e poi chiede tg_risposta)
//   tg_risposta <azione> <t|nan>   risposta sullo stato dell'ultimo passo, messa in coda → ok
#include "../firmware/termostato_logica.h"
#include "memoria_finta.h"

#include <cstdlib>
#include <fstream>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

using namespace termo;

static float num(const std::string &s) { return s == "nan" ? NAN : std::strtof(s.c_str(), nullptr); }

// Memoria del diario salvata in un file: sopravvive a «Prova riavvio» della finta centralina.
struct MemoriaFile : MemoriaFinta {
  std::string file;
  void carica() {
    std::ifstream f(file, std::ios::binary);
    int n = 0;
    if (!f || !f.read(reinterpret_cast<char *>(&ha_parz), sizeof ha_parz)) return;
    f.read(reinterpret_cast<char *>(&parz), sizeof parz).read(reinterpret_cast<char *>(&n), sizeof n);
    for (int i = 0; i < n && f; i++) {
      int p;
      Blocco b;
      if (f.read(reinterpret_cast<char *>(&p), sizeof p).read(reinterpret_cast<char *>(&b), sizeof b)) blocchi[p] = b;
    }
  }
  void salva() {
    if (file.empty()) return;
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    int n = static_cast<int>(blocchi.size());
    f.write(reinterpret_cast<const char *>(&ha_parz), sizeof ha_parz).write(reinterpret_cast<const char *>(&parz), sizeof parz);
    f.write(reinterpret_cast<const char *>(&n), sizeof n);
    for (auto &kv : blocchi)
      f.write(reinterpret_cast<const char *>(&kv.first), sizeof kv.first).write(reinterpret_cast<const char *>(&kv.second), sizeof kv.second);
  }
  void scrivi_blocco(int p, const Blocco &b) override { MemoriaFinta::scrivi_blocco(p, b), salva(); }
  void scrivi_parziale(const Parziale &p) override { MemoriaFinta::scrivi_parziale(p), salva(); }
};

// Giorni passati inventati: inverno più acceso, estate spento; sempre uguali (niente caso vero).
static void diario_finto(MemoriaFile &m, int32_t oggi, int n) {
  uint32_t r = 12345;
  auto caso = [&r]() { r = r * 1103515245u + 12345u; return ((r >> 16) & 0x7fff) / 32767.0f; };
  const int32_t gennaio = giorni_civili(2026, 1, 15);
  for (int32_t d = oggi - n; d < oggi; d++) {
    float inverno = std::cos(2 * 3.14159265f * static_cast<float>(((d - gennaio) % 365 + 365) % 365) / 365.0f);
    float ore = 2.5f + 4.0f * inverno + (caso() - 0.5f) * 2.0f;
    uint32_t indice = static_cast<uint32_t>(d) / GIORNI_BLOCCO;
    int posto = static_cast<int>(indice % Diario::POSTI);
    Blocco &b = m.blocchi[posto];
    if (b.firma != Diario::FIRMA_BLOCCO || b.indice != indice) b = Blocco{}, b.firma = Diario::FIRMA_BLOCCO, b.indice = indice;
    Giornata &g = b.g[d % GIORNI_BLOCCO];
    g.data = static_cast<uint16_t>(d);
    g.acceso_min = static_cast<uint16_t>(ore < 0.3f ? 0 : std::lround(ore * 60));
    g.accensioni = static_cast<uint16_t>(g.acceso_min ? 3 + static_cast<int>(caso() * 7) : 0);
    float med = g.acceso_min ? 19.3f + caso() * 0.8f : 22.0f + (1 - inverno) * 2.0f + caso();
    g.t_med = Diario::decimi(med), g.t_min = Diario::decimi(med - 0.6f - caso()), g.t_max = Diario::decimi(med + 0.5f + caso());
  }
  m.parz = Parziale{};
  m.parz.firma = Diario::FIRMA_PARZIALE, m.parz.primo = oggi - n;
  m.ha_parz = true;
  m.salva();
}

int main() {
  std::ios::sync_with_stdio(false);
  Termostato t;
  Storico st;
  Notifiche nt;
  int64_t chat_mia = 0;
  Ascolto asc;  // solo per «arrivato tardi» detto una volta
  Uscita ultima;
  float ultima_t = NAN;
  MemoriaFile mem;
  Diario dia;
  dia.avvio(mem);
  std::string riga;
  while (std::getline(std::cin, riga)) {
    if (!riga.empty() && riga.back() == '\r') riga.pop_back();
    if (riga.rfind("\xEF\xBB\xBF", 0) == 0) riga.erase(0, 3);  // BOM (PowerShell)
    std::istringstream in(riga);
    std::string c;
    in >> c;
    if (c == "modo") {
      int m; in >> m; t.imposta_modo(static_cast<Modo>(m)); std::cout << "ok";
    } else if (c == "fine") {
      long long e; in >> e; t.imposta_fine_vacanza(e); std::cout << "ok";
    } else if (c == "tmp") {
      std::string v; uint32_t ms; in >> v >> ms; t.temporanea(num(v), ms); std::cout << "ok";
    } else if (c == "annulla") {
      t.annulla_temporanea(); std::cout << "ok";
    } else if (c == "acc") {  // accensione programmata: epoch e temperatura
      long long e; std::string v; in >> e >> v; t.programma_accensione(e, num(v)); std::cout << "ok";
    } else if (c == "minuti") {  // minuti fino all'accensione chiesta: tra alle domani minuto_ora
      Comando k; int tra, alle, dom, m; in >> tra >> alle >> dom >> m;
      k.tra = static_cast<int16_t>(tra), k.alle = static_cast<int16_t>(alle), k.domani = dom;
      std::cout << minuti_a(k, m);
    } else if (c == "imp") {
      std::string n, v; in >> n >> v; float x = num(v);
      if (n == "giorno") t.imp.giorno = x; else if (n == "ridotta") t.imp.ridotta = x;
      else if (n == "notte") t.imp.notte = x; else if (n == "manuale") t.imp.manuale = x;
      else if (n == "vacanza") t.imp.vacanza = x; else if (n == "isteresi") t.imp.isteresi = x;
      else if (n == "max") t.imp.max_acceso_h = x; else if (n == "muto") t.imp.muto_min = x;
      else if (n == "riserva") t.imp.riserva = x;
      std::cout << "ok";
    } else if (c == "prog") {
      std::string s; in >> s; Programma p;
      bool ok = leggi_programma(s, p);
      if (ok) t.prog = p;
      std::cout << (ok ? "ok" : "no");
    } else if (c == "passo") {
      Ingressi i; int orologio, lettura; long long epoch; std::string temp;
      std::string pila = "nan";
      long data = -1;
      in >> i.ora_ms >> orologio >> i.giorno >> i.minuto >> epoch >> lettura >> temp >> i.lettura_ms >> pila >> data;
      i.orologio = orologio; i.epoch = epoch; i.lettura = lettura; i.temperatura = num(temp);
      i.data = orologio ? static_cast<int32_t>(data) : -1;
      Modo prima = t.modo();
      Uscita u = t.passo(i);
      dia.passo(i, u);
      nt.passo(t, u, i, prima, num(pila), dia);
      ultima = u;
      ultima_t = u.guasto == Guasto::MUTO ? NAN : i.temperatura;
      std::cout << stato_json(t, u, i) << ' ' << (t.temporanea_attiva() ? 1 : 0) << ' '
                << static_cast<int>(u.accensione) << ' ' << t.imp.manuale;
    } else if (c == "storico") {
      std::string tv, rv; int h; long long e; in >> tv >> rv >> h >> e;
      st.aggiungi(num(tv), num(rv), h, e);
      std::cout << st.testo();
    } else if (c == "diario_avvio") {
      std::string f; in >> f;
      mem = MemoriaFile{}, mem.file = f, mem.carica();
      dia = Diario{}, dia.avvio(mem);
      std::cout << "ok";
    } else if (c == "diario_finto") {
      long oggi; int n; in >> oggi >> n;
      diario_finto(mem, static_cast<int32_t>(oggi), n);
      dia = Diario{}, dia.avvio(mem);
      std::cout << "ok";
    } else if (c == "oggi") {
      std::cout << dia.oggi_json();
    } else if (c == "giorni") {
      long k; in >> k; std::cout << dia.testo_blocco(static_cast<uint32_t>(k));
    } else if (c == "tg_conf") {
      int v; in >> v; nt.configurate = v; std::cout << "ok";
    } else if (c == "tg_attive") {
      int v; in >> v; nt.imposta_attive(v); std::cout << "ok";
    } else if (c == "tg_avvio") {
      std::string m; std::getline(in, m); if (!m.empty() && m[0] == ' ') m.erase(0, 1);
      nt.avvio(m.c_str()); std::cout << "ok";
    } else if (c == "tg_prova") {
      nt.prova(); std::cout << "ok";
    } else if (c == "tg_riepilogo") {
      nt.rispondi(riepilogo_storico(st, t)); std::cout << "ok";
    } else if (c == "tg_invia") {
      uint32_t ms; in >> ms; std::string m;
      if (!nt.da_inviare(ms, m)) m = "-";
      for (char ch : m) { if (ch == '\n') std::cout << "\\n"; else std::cout << ch; }
    } else if (c == "tg_esito") {
      int ok, cod; uint32_t ms; in >> ok >> ms >> cod; nt.esito(ok, ms, cod); std::cout << "ok";
    } else if (c == "tg_chat") {
      long long v; in >> v; chat_mia = v; std::cout << "ok";
    } else if (c == "tg_comando") {
      long long chat, data, adesso; int bot; std::string testo;
      in >> chat >> bot >> data >> adesso;
      std::getline(in, testo);
      if (!testo.empty() && testo[0] == ' ') testo.erase(0, 1);
      Provenienza p = provenienza(chat, chat_mia, bot, data, adesso);
      if (p == Provenienza::ESTRANEO) {
        nt.estraneo();
        std::cout << "estraneo";
      } else if (p == Provenienza::SCADUTO) {
        nt.comando_ricevuto(testo + " (arrivato tardi, ignorato)");
        if (asc.dire_scaduto()) nt.rispondi(COMANDO_TARDI);
        std::cout << "scaduto";
      } else {
        asc.comando_valido();
        nt.comando_ricevuto(testo);
        Comando k = capisci(testo, t.modo());
        std::cout << static_cast<int>(k.a) << ' ';
        if (std::isnan(k.t)) std::cout << "nan"; else std::cout << k.t;
        std::cout << ' ' << k.tra << ' ' << k.alle << ' ' << (k.domani ? 1 : 0);
      }
    } else if (c == "tg_risposta") {
      int a; std::string tv; in >> a >> tv;
      Comando k; k.a = static_cast<Azione>(a); k.t = num(tv);
      nt.rispondi(risposta(k, t, ultima, ultima_t, &st));
      std::cout << "ok";
    } else if (c == "tg_stato") {
      uint32_t ms; in >> ms; std::cout << nt.stato_json(ms);
    } else {
      std::cout << "errore";
    }
    std::cout << '\n' << std::flush;
  }
  return 0;
}
