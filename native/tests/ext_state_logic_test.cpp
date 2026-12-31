#include <cassert>
#include <iostream>
#include "../ext_state_logic.h"
int main() {
  using namespace fbextstate;
  assert(NormalizeManifestPath("popup.html") == "popup.html");
  assert(NormalizeManifestPath("/popup.html") == "popup.html");
  assert(NormalizeManifestPath("./popup/popup.html") == "popup/popup.html");
  assert(NormalizeManifestPath("popup\\popup.html") == "popup/popup.html");
  assert(ShouldReenable(true, false, true, false));
  assert(!ShouldReenable(true, false, false, false));  // scelta utente
  assert(!ShouldReenable(true, false, true, true));    // una volta/sessione
  assert(!ShouldReenable(true, true, true, false));
  assert(!ShouldReenable(false, false, true, false));
  std::cout << "ext_state_logic_test OK\n";
}
