#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fbupdater {

// Cache-bust deterministico per redirect/pagina/asset GitHub: una
// release appena pubblicata non deve restare nascosta da cache CDN,
// proxy o WinHTTP (3.5.11: latest diceva ancora 3.5.9 dopo 3.5.10).
inline std::string CacheBustUrl(const std::string& url, uint64_t nonce) {
  if (url.empty()) return url;
  char sep = url.find('?') == std::string::npos ? '?' : '&';
  return url + sep + "fra=" + std::to_string(nonce);
}

inline std::vector<int> VersionParts(const std::string& raw) {
  std::string v = raw;
  if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v = v.substr(1);
  std::vector<int> parts;
  size_t i = 0;
  while (i < v.size()) {
    size_t j = v.find('.', i);
    std::string part =
        v.substr(i, j == std::string::npos ? std::string::npos : j - i);
    size_t dash = part.find('-');
    if (dash != std::string::npos) part = part.substr(0, dash);
    if (part.empty()) return {};
    for (char c : part)
      if (c < '0' || c > '9') return {};
    try {
      parts.push_back(std::stoi(part));
    } catch (...) {
      return {};
    }
    if (j == std::string::npos) break;
    i = j + 1;
  }
  while (parts.size() < 3) parts.push_back(0);
  return parts;
}

inline int CompareVersions(const std::string& a, const std::string& b) {
  std::vector<int> va = VersionParts(a), vb = VersionParts(b);
  if (va.empty() || vb.empty()) return 0;
  size_t n = va.size() > vb.size() ? va.size() : vb.size();
  for (size_t i = 0; i < n; ++i) {
    int x = i < va.size() ? va[i] : 0;
    int y = i < vb.size() ? vb[i] : 0;
    if (x != y) return x > y ? 1 : -1;
  }
  return 0;
}

// Tag da URL .../releases/tag/vX.Y.Z (assoluto, relativo o HTML).
inline std::string TagFromReleaseUrl(const std::string& url) {
  const std::string marker = "/releases/tag/";
  size_t pos = url.find(marker);
  if (pos == std::string::npos) return "";
  std::string tag = url.substr(pos + marker.size());
  size_t cut = tag.find_first_of("/?#\"'<> ");
  if (cut != std::string::npos) tag = tag.substr(0, cut);
  return VersionParts(tag).empty() ? "" : tag;
}

// Tag piu' alto presente in una pagina release HTML. Serve come
// controllo incrociato se il redirect latest arriva da cache stale:
// non ci fidiamo del primo tag, prendiamo il massimo numerico.
inline std::string HighestReleaseTag(const std::string& html) {
  const std::string marker = "/releases/tag/";
  std::string best;
  size_t pos = 0;
  while ((pos = html.find(marker, pos)) != std::string::npos) {
    std::string tag = TagFromReleaseUrl(html.substr(pos));
    if (!tag.empty() &&
        (best.empty() || CompareVersions(tag, best) > 0))
      best = tag;
    pos += marker.size();
  }
  return best;
}

}  // namespace fbupdater
