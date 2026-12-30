#pragma once
// Logica pura refresh Estensioni (3.5.10): niente Windows, testabile.
namespace fbextrefresh {
// Il profilo temporaneo pronto va usato direttamente: richiamare
// WithExtProfile da RefreshExtensions con callback sincrono era
// ricorsione infinita -> stack overflow aprendo il pannello.
inline bool UseHostProfile(bool hasProfile, bool incognito,
                           bool hostReady, bool sameProfile) {
  return !hasProfile && !incognito && hostReady && sameProfile;
}
inline bool RefreshAllowed(int depth) { return depth >= 0 && depth < 4; }
}  // namespace fbextrefresh
