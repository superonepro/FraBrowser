#pragma once
#include <algorithm>
#include <cctype>
#include <string>

// Logica pura condivisa da FraBrowser e Setup (testabile senza Windows).
namespace fblogic {
inline std::string LowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return (char)std::tolower(c);
  });
  return s;
}
inline bool ParseShortcutPrefs(const std::string& text, bool& startMenu,
                               bool& desktop) {
  startMenu = true;
  desktop = true;
  bool found = false;
  size_t pos = 0;
  while (pos <= text.size()) {
    size_t end = text.find('\n', pos);
    std::string line = LowerAscii(text.substr(
        pos, end == std::string::npos ? std::string::npos : end - pos));
    auto value = [&](const char* key, bool& out) {
      std::string prefix = std::string(key) + "=";
      if (line.rfind(prefix, 0) != 0) return;
      std::string v = line.substr(prefix.size());
      if (!v.empty() && v.back() == '\r') v.pop_back();
      out = !(v == "0" || v == "false" || v == "no" || v == "off");
      found = true;
    };
    value("startmenu", startMenu);
    value("desktop", desktop);
    if (end == std::string::npos) break;
    pos = end + 1;
  }
  return found;
}
inline std::string ShortcutPrefsText(bool startMenu, bool desktop) {
  return std::string("startMenu=") + (startMenu ? "1" : "0") +
         "\ndesktop=" + (desktop ? "1" : "0") + "\n";
}
inline std::string BaseNameUtf8(const std::string& path) {
  size_t pos = path.find_last_of("\\/");
  return pos == std::string::npos ? path : path.substr(pos + 1);
}
inline bool IsFraBrowserExePath(const std::string& path) {
  return LowerAscii(BaseNameUtf8(path)) == "frabrowser.exe";
}
inline bool EndsWithFraBrowserFolder(const std::string& path) {
  std::string p = path;
  while (!p.empty() && (p.back() == '\\' || p.back() == '/')) p.pop_back();
  return LowerAscii(BaseNameUtf8(p)) == "frabrowser";
}
}  // namespace fblogic
