#pragma once
// Logica pura retry environment WebView2 (3.5.8): niente Windows,
// testabile su Linux (tests/env_logic_test.cpp).
// Un processo browser precedente sullo stesso userDataFolder con
// options diverse (AreBrowserExtensionsEnabled diverso) fa fallire
// la creazione con ERROR_INVALID_STATE: il fallback senza options si
// aggancerebbe a quel processo senza estensioni, quindi con le
// estensioni attive si riprova CON options finche' non muore.
#include <cstdint>

namespace fbenv {

// HRESULT_FROM_WIN32(x) = 0x80070000 | x per x != 0.
inline bool IsLingeringProcessError(int32_t hr) {
  switch ((uint32_t)hr) {
    case 0x8007139Fu:  // ERROR_INVALID_STATE (5023)
    case 0x80070050u:  // ERROR_FILE_EXISTS (80)
    case 0x80070020u:  // ERROR_SHARING_VIOLATION (32)
    case 0x80070021u:  // ERROR_LOCK_VIOLATION (33)
    case 0x80004004u:  // E_ABORT
      return true;
    default:
      return false;
  }
}

// True = riprova con options (niente fallback) in questo tentativo.
inline bool ShouldRetryWithOptions(bool extensionsEnabled, int32_t hr,
                                   double failSeconds,
                                   bool fallbackAlreadyUsed) {
  if (fallbackAlreadyUsed) return false;
  if (!extensionsEnabled) return false;
  if (!IsLingeringProcessError(hr)) return false;
  return failSeconds < 45.0;
}

}  // namespace fbenv
