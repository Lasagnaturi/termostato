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
