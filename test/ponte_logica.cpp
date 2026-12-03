// Ponte tra la finta centralina (Python) e la logica VERA (firmware/termostato_logica.h):
// una riga di comando in ingresso, una riga di risposta in uscita.
//
//   modo <0..3>                    0 Automatico, 1 Manuale, 2 Spento, 3 Vacanza   → ok
//   fine <epoch>                   fine della vacanza                             → ok
//   tmp <t> <ms> | annulla         temporanea / Riprendi programma                → ok
//   imp <nome> <valore>            giorno ridotta notte manuale vacanza isteresi max muto riserva → ok
//   prog <testo>                   → ok | no (programma non valido, ignorato come nel firmware)
//   passo <ms> <orologio> <giorno> <minuto> <epoch> <lettura> <temp|nan> <lettura_ms> [pila|nan]
//                                  → JSON di Stato (come il firmware) + " " + temporanea attiva 0|1
//                                    (dopo il passo girano anche le notifiche, come nel firmware)
//   storico <t|nan> <r|nan> <h> <epoch>  → testo dello Storico
//   tg_conf <0|1> | tg_attive <0|1> | tg_avvio <motivo> | tg_prova   → ok
//   tg_invia <reale_ms>            → messaggio da mandare adesso (a capo = \n) | - (niente)
//   tg_esito <0|1> <reale_ms> <codice>  → ok
//   tg_stato <reale_ms>            → JSON per il text_sensor Telegram
//   tg_chat <id>                   chat da cui si accettano comandi                → ok
//   tg_comando <chat> <bot 0|1> <data> <adesso> <testo…>
//                                  → estraneo | scaduto | <azione> <t|nan>  (come la lambda del firmware;
//                                    il chiamante applica l'azione alle entità e poi chiede tg_risposta)
//   tg_risposta <azione> <t|nan>   risposta sullo stato dell'ultimo passo, messa in coda → ok
#include "../firmware/termostato_logica.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

using namespace termo;

static float num(const std::string &s) { return s == "nan" ? NAN : std::strtof(s.c_str(), nullptr); }

int main() {
  std::ios::sync_with_stdio(false);
  Termostato t;
  Storico st;
  Notifiche nt;
  int64_t chat_mia = 0;
  Ascolto asc;  // solo per «arrivato tardi» detto una volta
  Uscita ultima;
  float ultima_t = NAN;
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
      in >> i.ora_ms >> orologio >> i.giorno >> i.minuto >> epoch >> lettura >> temp >> i.lettura_ms >> pila;
      i.orologio = orologio; i.epoch = epoch; i.lettura = lettura; i.temperatura = num(temp);
      Modo prima = t.modo();
      Uscita u = t.passo(i);
      nt.passo(t, u, i, prima, num(pila));
      ultima = u;
      ultima_t = u.guasto == Guasto::MUTO ? NAN : i.temperatura;
      std::cout << stato_json(t, u, i) << ' ' << (t.temporanea_attiva() ? 1 : 0);
    } else if (c == "storico") {
      std::string tv, rv; int h; long long e; in >> tv >> rv >> h >> e;
      st.aggiungi(num(tv), num(rv), h, e);
      std::cout << st.testo();
    } else if (c == "tg_conf") {
      int v; in >> v; nt.configurate = v; std::cout << "ok";
    } else if (c == "tg_attive") {
      int v; in >> v; nt.imposta_attive(v); std::cout << "ok";
    } else if (c == "tg_avvio") {
      std::string m; std::getline(in, m); if (!m.empty() && m[0] == ' ') m.erase(0, 1);
      nt.avvio(m.c_str()); std::cout << "ok";
    } else if (c == "tg_prova") {
      nt.prova(); std::cout << "ok";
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
      }
    } else if (c == "tg_risposta") {
      int a; std::string tv; in >> a >> tv;
      Comando k; k.a = static_cast<Azione>(a); k.t = num(tv);
      nt.rispondi(risposta(k, t, ultima, ultima_t));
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
