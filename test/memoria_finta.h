// Memoria permanente finta per il Diario (prove, prova di resistenza, ponte della finta centralina).
#pragma once

#include <map>

#include "../firmware/termostato_logica.h"

struct MemoriaFinta : termo::Memoria {
  std::map<int, termo::Blocco> blocchi;
  termo::Parziale parz;
  bool ha_parz = false;
  int scritture_blocco = 0, scritture_parz = 0;

  bool leggi_blocco(int p, termo::Blocco &b) override {
    auto i = blocchi.find(p);
    if (i == blocchi.end()) return false;
    b = i->second;
    return true;
  }
  void scrivi_blocco(int p, const termo::Blocco &b) override { blocchi[p] = b, scritture_blocco++; }
  bool leggi_parziale(termo::Parziale &p) override {
    if (!ha_parz) return false;
    p = parz;
    return true;
  }
  void scrivi_parziale(const termo::Parziale &p) override { parz = p, ha_parz = true, scritture_parz++; }
};
