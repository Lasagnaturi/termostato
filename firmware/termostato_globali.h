// Oggetti della logica usati dal firmware. Stanno qui e non in `globals:` dello YAML perché
// ESPHome dichiara i globals prima di includere i nostri file (i tipi termo:: non sarebbero noti).
#pragma once

#include <esp_heap_caps.h>
#include <esp_system.h>

#include "termostato_logica.h"

inline termo::Termostato g_logica;   // regolazione e sicurezze
inline termo::Storico g_storico;     // 24 h per il grafico
inline termo::Uscita g_ultima;       // ultimo risultato della regolazione
inline termo::Notifiche g_notifiche; // Telegram: cosa e quando (l'invio è nello YAML)
inline std::string g_tg_testo;       // messaggio in viaggio
inline termo::Ascolto g_ascolto;     // Telegram: quando chiedere i comandi nuovi
inline int64_t g_chat_mia = 0;       // l'unica chat da cui si accettano comandi
inline bool g_sync_modo = false;     // la select «Modalità» segue un cambio fatto dalla logica: non è una scelta
                                     // (non deve azzerare temporanea né blocco del tempo massimo)

// Memoria permanente (NVS) del diario: chiave base = giornata in corso, base + 1 + posto = blocchi.
// Gli oggetti di ESPHome si creano una volta sola (ogni make_preference alloca memoria).
struct MemoriaNVS : termo::Memoria {
  uint32_t base = 0x44490000;
  esphome::ESPPreferenceObject posti[termo::Diario::POSTI];
  bool fatti[termo::Diario::POSTI] = {};
  esphome::ESPPreferenceObject parz;
  bool parz_fatta = false;

  esphome::ESPPreferenceObject &posto(int i) {
    if (!fatti[i]) posti[i] = esphome::global_preferences->make_preference<termo::Blocco>(base + 1 + i, true), fatti[i] = true;
    return posti[i];
  }
  esphome::ESPPreferenceObject &parziale() {
    if (!parz_fatta) parz = esphome::global_preferences->make_preference<termo::Parziale>(base, true), parz_fatta = true;
    return parz;
  }
  bool leggi_blocco(int i, termo::Blocco &b) override { return posto(i).load(&b); }
  void scrivi_blocco(int i, const termo::Blocco &b) override {
    posto(i).save(&b);
    esphome::global_preferences->sync();  // subito: un'interruzione di corrente non perde il giorno
  }
  bool leggi_parziale(termo::Parziale &p) override { return parziale().load(&p); }
  void scrivi_parziale(const termo::Parziale &p) override { parziale().save(&p); }  // salvata entro 1 minuto
};
inline MemoriaNVS g_memoria;
inline termo::Diario g_diario;       // un riassunto al giorno (scheda Analisi, riepilogo serale)

// Perché la centralina si è (ri)avviata, per la notifica di avvio.
inline const char *motivo_avvio() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "è tornata la corrente";
    case ESP_RST_SW: return "riavvio comandato o aggiornamento";
    case ESP_RST_PANIC: return "errore del programma";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "blocco, riavvio automatico";
    case ESP_RST_BROWNOUT: return "calo di tensione";
    case ESP_RST_EXT: return "pulsante di reset";
    default: return "motivo sconosciuto";
  }
}

inline termo::Modo modo_da_testo(const std::string &s) {
  if (s == "Manuale") return termo::Modo::MANUALE;
  if (s == "Spento") return termo::Modo::SPENTO;
  if (s == "Vacanza") return termo::Modo::VACANZA;
  return termo::Modo::AUTOMATICO;
}
inline const char *testo_modo(termo::Modo m) {
  switch (m) {
    case termo::Modo::MANUALE: return "Manuale";
    case termo::Modo::SPENTO: return "Spento";
    case termo::Modo::VACANZA: return "Vacanza";
    default: return "Automatico";
  }
}

// ---------------------------------------------------------------- banco di prova
// Solo firmware/banco.yaml ha le entità «Prova …» che cambiano g_prova. Nel firmware normale
// g_prova resta com'è qui sotto: ora_ms() = millis(), ora_logica() = ora vera, il termometro
// vero passa sempre. La logica usata è la stessa nei due firmware.
struct Prova {
  uint32_t vel = 1, reale0 = 0, virt0 = 0;  // tempo accelerato: virt0 + (millis() − reale0) · vel
  bool ora_finta = false;                   // orologio della logica spostato a epoch0 …
  int64_t epoch0 = 0;
  uint32_t epoch_ms = 0;                    // … nell'istante ora_ms() = epoch_ms
  bool senza_ora = false;                   // come un riavvio senza Internet
  bool temp_finta = false;                  // temperatura iniettata al posto del termometro
  float t = NAN, rampa_h = 0, rumore = 0;   // °C, °C all'ora (tempo della logica), ± °C
  uint32_t t_ms = 0;
  bool muto = false;                        // ignora il termometro (pila tolta)
  bool dentro = false;                      // pubblicazione della temperatura finta in corso
};
inline Prova g_prova;

// Orologio della logica in millisecondi (millis() nel firmware normale).
inline uint32_t ora_ms() { return g_prova.virt0 + (millis() - g_prova.reale0) * g_prova.vel; }

// Cambia velocità senza salti all'indietro (la logica misura intervalli con ora_ms()).
inline void prova_velocita(uint32_t v) {
  uint32_t adesso = ora_ms();
  g_prova.reale0 = millis();
  g_prova.virt0 = adesso;
  g_prova.vel = v ? v : 1;
}

// Ora del giorno per la logica (l'ora vera nel firmware normale).
inline ESPTime ora_logica(ESPTime vera) {
  if (g_prova.senza_ora) return ESPTime{};
  if (g_prova.ora_finta)
    return ESPTime::from_epoch_local(g_prova.epoch0 + static_cast<int64_t>(static_cast<uint32_t>(ora_ms() - g_prova.epoch_ms) / 1000));
  return vera;
}

// Il dato appena arrivato dal termometro va usato? (sempre sì nel firmware normale)
inline bool termometro_accetta() { return !g_prova.muto && (!g_prova.temp_finta || g_prova.dentro); }
