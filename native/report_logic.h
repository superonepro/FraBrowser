#pragma once
// Logica pura del report bug (3.5.5): nessuna dipendenza Win32, così
// mailto/troncamento/redazione si testano anche fuori da Windows.
#include <cstddef>
#include <string>

namespace fbreport {

inline std::string UrlEncode(const std::string& value) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  out.reserve(value.size());
  for (unsigned char c : value) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 0x0f];
    }
  }
  return out;
}

// Taglia a un confine UTF-8 (mai in mezzo a un carattere) e, se serve,
// aggiunge il marcatore. maxBytes include il marcatore.
inline std::string TruncateUtf8(const std::string& value, size_t maxBytes,
                                const std::string& marker = "...") {
  if (value.size() <= maxBytes) return value;
  if (maxBytes <= marker.size()) return marker.substr(0, maxBytes);
  size_t cut = maxBytes - marker.size();
  while (cut > 0 &&
         (static_cast<unsigned char>(value[cut]) & 0xc0) == 0x80)
    --cut;
  return value.substr(0, cut) + marker;
}

// Ultimi maxBytes del log, partendo da un confine di riga quando
// possibile: la coda è la parte utile per un bug appena successo.
inline std::string TailText(const std::string& value, size_t maxBytes,
                            bool* truncated = nullptr) {
  if (truncated) *truncated = value.size() > maxBytes;
  if (value.size() <= maxBytes) return value;
  size_t start = value.size() - maxBytes;
  size_t newline = value.find('\n', start);
  if (newline != std::string::npos && newline + 1 < value.size())
    start = newline + 1;
  while (start < value.size() &&
         (static_cast<unsigned char>(value[start]) & 0xc0) == 0x80)
    ++start;
  return value.substr(start);
}

inline void ReplaceAll(std::string& value, const std::string& from,
                       const std::string& to) {
  if (from.empty()) return;
  size_t pos = 0;
  while ((pos = value.find(from, pos)) != std::string::npos) {
    value.replace(pos, from.size(), to);
    pos += to.size();
  }
}

// Il log può contenere percorsi con il nome utente Windows: prima di
// copiarlo/inviarlo (solo con opt-in) riduciamo i prefissi noti e
// qualunque C:\Users\<nome>\ a %USERPROFILE%\.
inline std::string RedactUserPaths(std::string value,
                                   const std::string& baseDirUtf8) {
  ReplaceAll(value, baseDirUtf8, "%LOCALAPPDATA%\\FraBrowser");
  std::string forward = baseDirUtf8;
  for (char& c : forward)
    if (c == '\\') c = '/';
  ReplaceAll(value, forward, "%LOCALAPPDATA%/FraBrowser");
  for (char sep : {'\\', '/'}) {
    std::string marker = std::string(1, sep) + "Users" + sep;
    size_t pos = 0;
    while ((pos = value.find(marker, pos)) != std::string::npos) {
      size_t nameStart = pos + marker.size();
      size_t nameEnd = value.find(sep, nameStart);
      if (nameEnd == std::string::npos) break;
      // Solo se prima c'è una lettera di unità (C:\Users\...).
      if (pos >= 2 && value[pos - 1] == ':') {
        value.replace(pos - 2, nameEnd - (pos - 2), "%USERPROFILE%");
        pos = pos - 2 + 13;
      } else {
        pos = nameEnd;
      }
    }
  }
  return value;
}

// mailto con limite sulla lunghezza totale codificata: alcuni client
// email troncano URL lunghi in silenzio. Se il corpo non entra, viene
// tagliato a confini UTF-8 e marcato; copia/salvataggio locale usano
// sempre la versione completa.
inline std::string BuildMailtoUrl(const std::string& address,
                                  const std::string& subject,
                                  const std::string& body,
                                  size_t maxUrlBytes = 14000,
                                  bool* truncated = nullptr) {
  const std::string marker =
      "\n\n[Report troncato per email: usa Copia report o Salva locale "
      "per la versione completa.]";
  std::string prefix = "mailto:" + address +
                       "?subject=" + UrlEncode(subject) + "&body=";
  if (truncated) *truncated = false;
  if (prefix.size() + UrlEncode(body).size() <= maxUrlBytes)
    return prefix + UrlEncode(body);
  if (truncated) *truncated = true;
  size_t budget = maxUrlBytes > prefix.size() ? maxUrlBytes - prefix.size() : 0;
  // Ricerca binaria sul taglio grezzo: la codifica espande in modo
  // non uniforme (UTF-8 e caratteri speciali).
  size_t lo = 0, hi = body.size();
  while (lo < hi) {
    size_t mid = lo + (hi - lo + 1) / 2;
    std::string candidate = TruncateUtf8(body, mid, marker);
    if (UrlEncode(candidate).size() <= budget)
      lo = mid;
    else
      hi = mid - 1;
  }
  return prefix + UrlEncode(TruncateUtf8(body, lo, marker));
}

}  // namespace fbreport
