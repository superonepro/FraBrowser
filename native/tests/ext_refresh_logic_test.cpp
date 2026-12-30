#include <cassert>
#include <iostream>
#include "../ext_refresh_logic.h"
int main() {
  using namespace fbextrefresh;
  assert(UseHostProfile(false,false,true,true));
  assert(!UseHostProfile(true,false,true,true));
  assert(!UseHostProfile(false,true,true,true));
  assert(!UseHostProfile(false,false,false,true));
  assert(!UseHostProfile(false,false,true,false));
  assert(RefreshAllowed(0) && RefreshAllowed(3));
  assert(!RefreshAllowed(4) && !RefreshAllowed(-1));
  std::cout << "ext_refresh_logic_test OK\n";
}
