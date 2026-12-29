#include "../shortcut_logic.h"
#include <cassert>
#include <iostream>
int main() {
  bool start = false, desktop = false;
  assert(!fblogic::ParseShortcutPrefs("", start, desktop));
  assert(start && desktop);  // default: entrambi
  assert(fblogic::ParseShortcutPrefs("startMenu=1\ndesktop=0\n", start, desktop));
  assert(start && !desktop);
  assert(fblogic::ParseShortcutPrefs("startmenu=false\r\ndesktop=yes\r\n", start, desktop));
  assert(!start && desktop);
  assert(fblogic::ShortcutPrefsText(false, true) == "startMenu=0\ndesktop=1\n");
  assert(fblogic::IsFraBrowserExePath("C:\\Apps\\FraBrowser\\FraBrowser.exe"));
  assert(!fblogic::IsFraBrowserExePath("C:\\Apps\\Altro.exe"));
  assert(fblogic::EndsWithFraBrowserFolder("C:\\Users\\x\\Programs\\FraBrowser\\"));
  assert(!fblogic::EndsWithFraBrowserFolder("C:\\Users\\x\\Documents"));
  std::cout << "shortcut_logic_test OK\n";
}
