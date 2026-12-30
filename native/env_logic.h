#pragma once
// Logica pura environment WebView2 (3.5.9): niente Windows, testabile.
// Modi: 0=options complete (argomenti RAM), 1=options minime
// (solo estensioni/lingua/tracking/target valida), 2=options=nullptr.
// Log reale 30/12/2026: options sempre E_INVALIDARG immediato,
// nullptr ok: non era un processo precedente. E_INVALIDARG degrada
// subito al modo successivo, senza 5 retry identici e 8 s di attesa.
#include <cstdint>
namespace fbenv {
inline bool IsLingeringProcessError(int32_t hr) {
  switch ((uint32_t)hr) {
    case 0x8007139Fu: case 0x80070050u: case 0x80070020u:
    case 0x80070021u: case 0x80004004u: return true;
    default: return false;
  }
}
inline bool IsInvalidArg(int32_t hr) { return (uint32_t)hr == 0x80070057u; }
inline bool ShouldRetryWithOptions(bool extensionsEnabled, int32_t hr,
                                   double failSeconds,
                                   bool fallbackAlreadyUsed) {
  if (fallbackAlreadyUsed || !extensionsEnabled) return false;
  if (!IsLingeringProcessError(hr)) return false;
  return failSeconds < 45.0;
}
struct EnvDecision { int mode; int delayMs; bool giveUp; };
// mode corrente fallito -> prossimo tentativo.
inline EnvDecision NextEnvAttempt(int mode, int32_t hr, bool extensions,
                                  double failSeconds, int attempt) {
  if (mode < 0) mode = 0;
  if (mode > 2) mode = 2;
  if (IsInvalidArg(hr)) {
    if (mode == 0) return {1, 100, false};  // minime: prova COM/estensioni
    if (mode == 1) return {2, 100, false};  // nullptr ultima spiaggia
    return {2, 2000, attempt > 30};
  }
  if (mode < 2 && extensions && IsLingeringProcessError(hr)) {
    if (failSeconds < 45.0) return {mode, attempt <= 2 ? 500 : 2000, false};
    return {2, 500, false};
  }
  if (mode < 2 && failSeconds < 8.0)
    return {mode, attempt <= 1 ? 500 : attempt == 2 ? 1000 : 2000, false};
  if (mode < 2) return {mode + 1, 500, false};
  return {2, 2000, attempt > 30};
}
inline const char* EnvModeName(int mode) {
  return mode == 0 ? "options complete (RAM)"
         : mode == 1 ? "options minime (estensioni)"
                     : "options=nullptr";
}
}  // namespace fbenv
