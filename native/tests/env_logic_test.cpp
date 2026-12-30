// Test logica pura retry environment (3.5.8).
// Compila con: c++ -std=c++17 env_logic_test.cpp -o env_logic_test
#include <cassert>
#include <iostream>
#include "../env_logic.h"

int main() {
  const int32_t kInvalidState = (int32_t)0x8007139Fu;
  const int32_t kInvalidArg = (int32_t)0x80070057u;
  assert(fbenv::IsLingeringProcessError(kInvalidState));
  assert(fbenv::IsLingeringProcessError((int32_t)0x80070050u));
  assert(!fbenv::IsLingeringProcessError(kInvalidArg));
  assert(!fbenv::IsLingeringProcessError(0));
  // Estensioni attive + processo precedente: retry con options.
  assert(fbenv::ShouldRetryWithOptions(true, kInvalidState, 3.0, false));
  assert(fbenv::ShouldRetryWithOptions(true, kInvalidState, 44.9, false));
  // Budget esaurito: fallback consentito.
  assert(!fbenv::ShouldRetryWithOptions(true, kInvalidState, 45.0, false));
  // Estensioni spente dall'utente: niente attesa lunga.
  assert(!fbenv::ShouldRetryWithOptions(false, kInvalidState, 3.0, false));
  // Options davvero rifiutate: fallback rapido, pagine sbloccate.
  assert(!fbenv::ShouldRetryWithOptions(true, kInvalidArg, 3.0, false));
  // Gia' in fallback: non tornare indietro.
  assert(!fbenv::ShouldRetryWithOptions(true, kInvalidState, 3.0, true));
  std::cout << "env_logic_test OK\n";
  return 0;
}
