// Oggetti della logica usati dal firmware. Stanno qui e non in `globals:` dello YAML perché
// ESPHome dichiara i globals prima di includere i nostri file (i tipi termo:: non sarebbero noti).
#pragma once

#include "termostato_logica.h"

inline termo::Termostato g_logica;   // regolazione e sicurezze
inline termo::Storico g_storico;     // 24 h per il grafico
inline termo::Uscita g_ultima;       // ultimo risultato della regolazione

inline termo::Modo modo_da_testo(const std::string &s) {
  if (s == "Manuale") return termo::Modo::MANUALE;
  if (s == "Spento") return termo::Modo::SPENTO;
  if (s == "Vacanza") return termo::Modo::VACANZA;
  return termo::Modo::AUTOMATICO;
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
