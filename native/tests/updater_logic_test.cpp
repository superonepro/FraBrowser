#include <cassert>
#include <iostream>
#include "../updater_logic.h"
int main() {
  using namespace fbupdater;
  assert(CacheBustUrl("https://github.com/x/releases/latest", 123) ==
         "https://github.com/x/releases/latest?fra=123");
  assert(CacheBustUrl("https://github.com/x/releases?a=1", 9) ==
         "https://github.com/x/releases?a=1&fra=9");
  assert(TagFromReleaseUrl(
             "https://github.com/superonepro/FraBrowser/releases/tag/v3.5.10") ==
         "v3.5.10");
  assert(TagFromReleaseUrl("/releases/tag/v3.5.11?fra=1") == "v3.5.11");
  assert(TagFromReleaseUrl("/releases/tag/not-a-version").empty());
  assert(CompareVersions("3.5.10", "3.5.9") > 0);
  assert(CompareVersions("v3.5.11", "3.5.10") > 0);
  const std::string html =
      "<a href=\"/superonepro/FraBrowser/releases/tag/v3.5.9\">old</a>"
      "<a href=\"/superonepro/FraBrowser/releases/tag/v3.5.10\">new</a>"
      "<a href=\"/superonepro/FraBrowser/releases/tag/v3.5.2\">older</a>";
  assert(HighestReleaseTag(html) == "v3.5.10");
  std::cout << "updater_logic_test OK\n";
}
