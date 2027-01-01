#include "layout_guard_logic.h"
#include <cassert>
#include <cstdio>
int main() {
  using namespace fblayout;
  Guard controls, overlay;
  int runs = 0;
  // Simula il ciclo sincrono LayoutControls -> WM_SIZE ->
  // NativeLayoutOverlay -> LayoutControls con firma alternata:
  // il rientro deve essere bloccato e differito, mai ricorsivo.
  assert(controls.Enter());
  ++runs;
  assert(overlay.Enter());
  assert(!controls.Enter());       // rientro bloccato
  assert(controls.pending);
  overlay.Exit();
  assert(controls.ConsumePending());  // esterno ripete una volta
  ++runs;
  assert(!controls.ConsumePending());
  controls.Exit();
  assert(runs == 2);
  assert(controls.depth == 0 && overlay.depth == 0);
  // Dopo l'uscita la guardia si riusa normalmente.
  assert(controls.Enter());
  controls.Exit();
  assert(kMaxLayoutIterations == 4);
  std::puts("layout_guard_logic_test OK");
  return 0;
}
