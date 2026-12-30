#include "../report_logic.h"
#include <cassert>
#include <iostream>

int main() {
  using namespace fbreport;
  assert(UrlEncode("a b\nç&=?") == "a%20b%0A%C3%A7%26%3D%3F");
  assert(TruncateUtf8("abcçdef", 6) == "abc...");
  assert(TruncateUtf8("corto", 20) == "corto");

  bool truncated = false;
  std::string tail = TailText("uno\ndue\ntre\nquattro\n", 16, &truncated);
  assert(truncated && tail == "tre\nquattro\n");
  assert(TailText("abc", 10, &truncated) == "abc" && !truncated);

  std::string log =
      "Exe: C:\\Users\\Valerio\\AppData\\Local\\FraBrowser\\FraBrowser.exe\n"
      "Altro: D:\\Users\\Mario\\file.txt e C:/Users/Valerio/x";
  std::string redacted =
      RedactUserPaths(log, "C:\\Users\\Valerio\\AppData\\Local\\FraBrowser");
  assert(redacted.find("Valerio") == std::string::npos);
  assert(redacted.find("Mario") == std::string::npos);
  assert(redacted.find("%LOCALAPPDATA%\\FraBrowser") != std::string::npos);
  assert(redacted.find("%USERPROFILE%\\file.txt") != std::string::npos);

  std::string url = BuildMailtoUrl("musefra@muse.ai", "[FraBrowser] Bug: x",
                                   "riga 1\nriga 2 & altro", 14000,
                                   &truncated);
  assert(!truncated);
  assert(url.rfind("mailto:musefra@muse.ai?subject=", 0) == 0);
  assert(url.find("riga%201%0Ariga%202%20%26%20altro") != std::string::npos);

  std::string big(5000, 'x');
  big += "ççç";
  url = BuildMailtoUrl("musefra@muse.ai", "s", big, 1200, &truncated);
  assert(truncated && url.size() <= 1200);
  assert(url.find("troncato%20per%20email") != std::string::npos);

  std::cout << "report_logic_test OK\n";
  return 0;
}
