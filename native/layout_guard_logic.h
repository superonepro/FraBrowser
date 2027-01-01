#pragma once
// Guardia anti-ricorsione layout (4.2.1): logica pura testabile.
// Un rientro sincrono (messaggi Win32 durante SetWindowPos/
// EndDeferWindowPos/ShowWindow/DWM) non esegue il layout: segna
// pending e l'esterno ripete poche volte; oltre, il caller
// differisce in coda messaggi. La signature guard da sola non
// basta se la firma alterna a ogni rientro (crash 4.2.0).
namespace fblayout {
struct Guard {
  int depth = 0;
  bool pending = false;
  // true = puoi eseguire; false = rientro, differito.
  bool Enter() {
    if (depth > 0) { pending = true; return false; }
    ++depth;
    return true;
  }
  void Exit() { if (depth > 0) --depth; }
  // Da chiamare a ogni iterazione del loop esterno: consuma pending.
  bool ConsumePending() {
    bool p = pending;
    pending = false;
    return p;
  }
};
inline constexpr int kMaxLayoutIterations = 4;
}  // namespace fblayout
