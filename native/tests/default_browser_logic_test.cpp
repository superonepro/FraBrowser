#include "../default_browser_logic.h"
#include <cassert>
#include <iostream>
int main() {
  using namespace fblogic;
  assert(OpenCommandW(L"C:\\Program Files\\FraBrowser\\FraBrowser.exe") ==
         L"\"C:\\Program Files\\FraBrowser\\FraBrowser.exe\" \"%1\"");
  assert(IconValueW(L"C:\\FraBrowser\\FraBrowser.exe") ==
         L"\"C:\\FraBrowser\\FraBrowser.exe\",0");
  assert(DecideDefaultStatus(L"FraBrowserHTML", L"FraBrowserHTML", L"", L"") ==
         DefaultBrowserStatus::Default);
  assert(DecideDefaultStatus(L"frabrowserhtml", L"ChromeHTML",
                             L"FraBrowserHTML", L"") ==
         DefaultBrowserStatus::Partial);
  assert(DecideDefaultStatus(L"MSEdgeHTM", L"MSEdgeHTM", L"MSEdgeHTM",
                             L"MSEdgeHTM") ==
         DefaultBrowserStatus::NotDefault);
  assert(ExternalArgToUrl("https://example.com/a?b=c") ==
         "https://example.com/a?b=c");
  assert(ExternalArgToUrl("--fb-relaunch=123") == "");
  assert(ExternalArgToUrl("C:\\Users\\Valerio\\Pagina locale.html") ==
         "file:///C:/Users/Valerio/Pagina%20locale.html");
  assert(ExternalArgToUrl("\\\\server\\share\\a b.htm") ==
         "file://server/share/a%20b.htm");
  assert(ExternalArgToUrl("mailto:x@example.com") == "");
  assert(ExternalArgToUrl("") == "");
  std::cout << "default_browser_logic_test OK\n";
}
