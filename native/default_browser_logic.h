#pragma once
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

// Logica pura browser predefinito (testabile senza Windows).
namespace fblogic {
inline std::wstring LowerWideAscii(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
    return (wchar_t)std::tolower((int)c);
  });
  return s;
}
inline std::wstring QuotePathW(const std::wstring& path) {
  return L"\"" + path + L"\"";
}
// Comando shell\open del ProgId: "%1" e' URL http/https o percorso
// file .html/.htm passato da Windows.
inline std::wstring OpenCommandW(const std::wstring& exe) {
  return QuotePathW(exe) + L" \"%1\"";
}
inline std::wstring IconValueW(const std::wstring& exe) {
  return QuotePathW(exe) + L",0";
}
enum class DefaultBrowserStatus { NotDefault, Partial, Default };
// Predefinito vero = http E https puntano a FraBrowserHTML (UserChoice
// Windows). Parziale = almeno una delle quattro associazioni e' nostra.
inline DefaultBrowserStatus DecideDefaultStatus(const std::wstring& https,
                                                const std::wstring& http,
                                                const std::wstring& html,
                                                const std::wstring& htm) {
  auto ours = [](const std::wstring& progId) {
    return LowerWideAscii(progId) == L"frabrowserhtml";
  };
  if (ours(https) && ours(http)) return DefaultBrowserStatus::Default;
  if (ours(https) || ours(http) || ours(html) || ours(htm))
    return DefaultBrowserStatus::Partial;
  return DefaultBrowserStatus::NotDefault;
}
inline std::string LowerAsciiCopy(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return (char)std::tolower(c);
  });
  return s;
}
// Argomento esterno (link cliccato in un'altra app / file .html aperto
// da Esplora file) -> URL da aprire in una scheda. "" = niente da aprire
// (flag interni). Percorsi Windows assoluti/UNC diventano file:///.
inline std::string ExternalArgToUrl(const std::string& argIn) {
  std::string arg = argIn;
  size_t b = arg.find_first_not_of(" \t\r\n\"");
  size_t e = arg.find_last_not_of(" \t\r\n\"");
  if (b == std::string::npos) return "";
  arg = arg.substr(b, e - b + 1);
  if (arg.empty() || arg[0] == '-') return "";  // flag interni
  std::string low = LowerAsciiCopy(arg);
  if (low.rfind("http://", 0) == 0 || low.rfind("https://", 0) == 0 ||
      low.rfind("file://", 0) == 0 || low.rfind("about:", 0) == 0 ||
      low.rfind("frabrowser://", 0) == 0)
    return arg;
  auto encode = [](const std::string& path) {
    std::string out;
    for (unsigned char c : path) {
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
          (c >= '0' && c <= '9') || c == '/' || c == ':' || c == '.' ||
          c == '-' || c == '_' || c == '~')
        out += (char)c;
      else {
        char buf[4];
        snprintf(buf, sizeof(buf), "%%%02X", c);
        out += buf;
      }
    }
    return out;
  };
  // UNC \\server\share\file.html -> file://server/share/file.html
  if (arg.size() > 2 && arg[0] == '\\' && arg[1] == '\\') {
    std::string p = arg.substr(2);
    std::replace(p.begin(), p.end(), '\\', '/');
    return "file://" + encode(p);
  }
  // Percorso assoluto C:\... o C:/...
  if (arg.size() > 2 && std::isalpha((unsigned char)arg[0]) && arg[1] == ':' &&
      (arg[2] == '\\' || arg[2] == '/')) {
    std::string p = arg;
    std::replace(p.begin(), p.end(), '\\', '/');
    return "file:///" + encode(p);
  }
  // Altro schema (mailto:, ecc.): non lo gestiamo, niente scheda.
  size_t colon = arg.find(':');
  size_t slash = arg.find_first_of("/\\");
  if (colon != std::string::npos &&
      (slash == std::string::npos || colon < slash))
    return "";
  return "";
}
}  // namespace fblogic
