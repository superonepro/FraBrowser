#pragma once
// Estrazione ZIP minimale per updater ed estensioni Web Store (3.2.0):
// legge la central directory e decomprime le entry (stored o DEFLATE,
// RFC 1951) verificando dimensione e CRC32. In fondo, helper puri
// fbext (ID/URL Web Store, header CRX2/CRX3, SHA-256, percorsi sicuri)
// testabili anche fuori da Windows. Niente librerie esterne.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fbzip {

inline uint16_t Rd16(const unsigned char* p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}
inline uint32_t Rd32(const unsigned char* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}
inline uint32_t Crc32(const unsigned char* data, size_t size) {
  struct Table { uint32_t v[256]; constexpr Table() : v{} {
    for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      v[i] = c; } } };
  static constexpr Table table;
  uint32_t crc = 0xFFFFFFFFu;
  if (!data) return crc ^ 0xFFFFFFFFu;
  for (size_t i = 0; i < size; ++i)
    crc = table.v[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

struct BitReader {
  const unsigned char* p;
  size_t size;
  size_t pos = 0;
  uint32_t bits = 0;
  int count = 0;
  bool ok = true;
  BitReader(const unsigned char* data, size_t n) : p(data), size(n) {}
  uint32_t Bits(int need) {
    while (count < need) {
      if (pos >= size) { ok = false; return 0; }
      bits |= (uint32_t)p[pos++] << count;
      count += 8;
    }
    uint32_t v = need ? (bits & ((1u << need) - 1u)) : 0;
    bits >>= need;
    count -= need;
    return v;
  }
  void AlignByte() {
    int drop = count % 8;
    bits >>= drop;
    count -= drop;
  }
};

struct Huffman {
  // Decodifica canonica semplice: conteggi per lunghezza + simboli ordinati.
  uint16_t counts[16] = {};
  std::vector<uint16_t> symbols;
  bool Build(const uint8_t* lengths, size_t n) {
    memset(counts, 0, sizeof(counts));
    for (size_t i = 0; i < n; ++i) {
      if (lengths[i] > 15) return false;
      counts[lengths[i]]++;
    }
    if (counts[0] == n) return false;
    // Controllo over-subscription / incomplete (un solo codice di 1 bit ok).
    int left = 1;
    for (int len = 1; len <= 15; ++len) {
      left <<= 1;
      left -= counts[len];
      if (left < 0) return false;
    }
    // Codice incompleto: ammesso solo il singolo codice da 1 bit
    // (distanza DEFLATE). Altri incompleti potevano leggere symbols[]
    // fuori range in Decode con sequenze invalide.
    size_t nonzero = 0;
    for (size_t i = 0; i < n; ++i) if (lengths[i]) ++nonzero;
    if (left > 0 && !(nonzero == 1 && counts[1] == 1)) return false;
    uint16_t offsets[16] = {};
    for (int len = 1; len < 15; ++len)
      offsets[len + 1] = (uint16_t)(offsets[len] + counts[len]);
    symbols.assign(n, 0);
    size_t total = 0;
    for (size_t i = 0; i < n; ++i)
      if (lengths[i]) {
        symbols[offsets[lengths[i]]++] = (uint16_t)i;
        ++total;
      }
    symbols.resize(total);
    return true;
  }
  int Decode(BitReader& br) const {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
      code |= (int)br.Bits(1);
      if (!br.ok) return -1;
      int count = counts[len];
      if (code - first < count) {
        size_t at = (size_t)index + (size_t)(code - first);
        return at < symbols.size() ? symbols[at] : -1;
      }
      index += count;
      first = (first + count) << 1;
      code <<= 1;
    }
    return -1;
  }
};

inline bool Inflate(const unsigned char* in, size_t inSize,
                    std::vector<unsigned char>& out, size_t expectedSize) {
  static const uint16_t kLenBase[] = {
      3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
      35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t kLenExtra[] = {
      0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
      3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t kDistBase[] = {
      1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
      257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
      8193, 12289, 16385, 24577};
  static const uint8_t kDistExtra[] = {
      0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
      7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  BitReader br(in, inSize);
  out.clear();
  out.reserve(expectedSize);
  bool finalBlock = false;
  while (!finalBlock) {
    finalBlock = br.Bits(1) != 0;
    uint32_t type = br.Bits(2);
    if (!br.ok) return false;
    if (type == 0) {
      br.AlignByte();
      // LEN/NLEN occupano i prossimi 4 byte allineati: il bit buffer puo'
      // contenerne gia' una parte, quindi leggi attraverso Bits(8).
      uint32_t len = br.Bits(8) | (br.Bits(8) << 8);
      uint32_t nlen = br.Bits(8) | (br.Bits(8) << 8);
      if (!br.ok || len != (nlen ^ 0xFFFFu)) return false;
      for (uint32_t i = 0; i < len; ++i) {
        out.push_back((unsigned char)br.Bits(8));
        if (!br.ok || out.size() > expectedSize) return false;
      }
      continue;
    }
    if (type == 3) return false;
    Huffman lit, dist;
    if (type == 1) {
      uint8_t litLen[288];
      uint8_t distLen[32];
      for (int i = 0; i < 144; ++i) litLen[i] = 8;
      for (int i = 144; i < 256; ++i) litLen[i] = 9;
      for (int i = 256; i < 280; ++i) litLen[i] = 7;
      for (int i = 280; i < 288; ++i) litLen[i] = 8;
      for (int i = 0; i < 32; ++i) distLen[i] = 5;
      if (!lit.Build(litLen, 288) || !dist.Build(distLen, 32)) return false;
    } else {
      uint32_t hlit = br.Bits(5) + 257;
      uint32_t hdist = br.Bits(5) + 1;
      uint32_t hclen = br.Bits(4) + 4;
      if (!br.ok || hlit > 288 || hdist > 32) return false;
      static const uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6,
                                       10, 5, 11, 4, 12, 3, 13, 2,
                                       14, 1, 15};
      uint8_t codeLen[19] = {};
      for (uint32_t i = 0; i < hclen; ++i) codeLen[kOrder[i]] = (uint8_t)br.Bits(3);
      Huffman code;
      if (!br.ok || !code.Build(codeLen, 19)) return false;
      uint8_t lengths[288 + 32] = {};
      uint32_t total = hlit + hdist;
      uint32_t i = 0;
      while (i < total) {
        int sym = code.Decode(br);
        if (sym < 0) return false;
        if (sym < 16) {
          lengths[i++] = (uint8_t)sym;
        } else if (sym == 16) {
          if (i == 0) return false;
          uint8_t prev = lengths[i - 1];
          uint32_t rep = 3 + br.Bits(2);
          if (!br.ok || i + rep > total) return false;
          while (rep--) lengths[i++] = prev;
        } else if (sym == 17) {
          uint32_t rep = 3 + br.Bits(3);
          if (!br.ok || i + rep > total) return false;
          while (rep--) lengths[i++] = 0;
        } else if (sym == 18) {
          uint32_t rep = 11 + br.Bits(7);
          if (!br.ok || i + rep > total) return false;
          while (rep--) lengths[i++] = 0;
        } else {
          return false;
        }
      }
      if (lengths[256] == 0) return false;
      if (!lit.Build(lengths, hlit)) return false;
      // Un solo codice distanza da 1 bit e' ammesso; se tutti zero e
      // non servono distanze, Build fallirebbe: gestisci con dummy.
      bool anyDist = false;
      for (uint32_t k = 0; k < hdist; ++k) anyDist = anyDist || lengths[hlit + k];
      if (anyDist) {
        if (!dist.Build(lengths + hlit, hdist)) return false;
      } else {
        uint8_t dummy[1] = {1};
        if (!dist.Build(dummy, 1)) return false;
      }
    }
    while (true) {
      int sym = lit.Decode(br);
      if (sym < 0) return false;
      if (sym < 256) {
        out.push_back((unsigned char)sym);
        if (out.size() > expectedSize) return false;
      } else if (sym == 256) {
        break;
      } else {
        int idx = sym - 257;
        if (idx < 0 || idx >= 29) return false;
        uint32_t length = kLenBase[idx] + br.Bits(kLenExtra[idx]);
        int dsym = dist.Decode(br);
        if (!br.ok || dsym < 0 || dsym >= 30) return false;
        uint32_t distance = kDistBase[dsym] + br.Bits(kDistExtra[dsym]);
        if (!br.ok || distance == 0 || distance > out.size()) return false;
        if (out.size() + length > expectedSize) return false;
        size_t from = out.size() - distance;
        for (uint32_t k = 0; k < length; ++k) out.push_back(out[from + k]);
      }
    }
  }
  return out.size() == expectedSize;
}

// ---------------------------------------------------------- entry generiche
struct Entry {
  std::string name;
  uint16_t method = 0;
  uint16_t flags = 0;
  uint32_t crc = 0;
  uint32_t compSize = 0;
  uint32_t uncompSize = 0;
  uint32_t localOffset = 0;
  uint32_t externalAttrs = 0;
  bool isDir = false;
};

// Elenca le entry della central directory. Rifiuta multi-disco e zip64
// (i CRX del Web Store stanno sotto i limiti imposti dal chiamante).
inline bool ListEntries(const unsigned char* zip, size_t zipSize,
                        std::vector<Entry>& out, std::string& error) {
  out.clear();
  if (zipSize < 22) { error = "zip troppo piccolo"; return false; }
  size_t eocd = (size_t)-1;
  size_t search = zipSize > 65557 ? zipSize - 65557 : 0;
  for (size_t i = zipSize - 22;; --i) {
    if (Rd32(zip + i) == 0x06054b50u &&
        i + 22 + Rd16(zip + i + 20) == zipSize) {
      eocd = i;
      break;
    }
    if (i == search) break;
  }
  if (eocd == (size_t)-1) {
    error = "zip non valido (EOCD assente)";
    return false;
  }
  uint16_t disk = Rd16(zip + eocd + 4);
  uint16_t cdDisk = Rd16(zip + eocd + 6);
  uint16_t entriesHere = Rd16(zip + eocd + 8);
  uint16_t entriesTotal = Rd16(zip + eocd + 10);
  uint32_t cdSize = Rd32(zip + eocd + 12);
  uint32_t cdOffset = Rd32(zip + eocd + 16);
  if (disk || cdDisk || entriesHere != entriesTotal) {
    error = "zip multi-disco non supportato";
    return false;
  }
  if (entriesTotal == 0xFFFFu || cdSize == 0xFFFFFFFFu ||
      cdOffset == 0xFFFFFFFFu) {
    error = "zip64 non supportato";
    return false;
  }
  if ((size_t)cdOffset + cdSize > zipSize || cdOffset + cdSize > eocd) {
    error = "zip non valido (central directory fuori range)";
    return false;
  }
  size_t p = cdOffset;
  size_t cdEnd = (size_t)cdOffset + cdSize;
  while (p + 46 <= cdEnd) {
    if (Rd32(zip + p) != 0x02014b50u) {
      error = "zip non valido (central directory)";
      return false;
    }
    Entry e;
    e.flags = Rd16(zip + p + 8);
    e.method = Rd16(zip + p + 10);
    e.crc = Rd32(zip + p + 16);
    e.compSize = Rd32(zip + p + 20);
    e.uncompSize = Rd32(zip + p + 24);
    uint16_t nameLen = Rd16(zip + p + 28);
    uint16_t extraLen = Rd16(zip + p + 30);
    uint16_t commentLen = Rd16(zip + p + 32);
    e.externalAttrs = Rd32(zip + p + 38);
    e.localOffset = Rd32(zip + p + 42);
    if (p + 46 + nameLen + extraLen + commentLen > cdEnd) {
      error = "zip troncato (central directory)";
      return false;
    }
    e.name.assign((const char*)(zip + p + 46), nameLen);
    e.isDir = !e.name.empty() &&
              (e.name.back() == '/' || e.name.back() == '\\');
    if (e.compSize == 0xFFFFFFFFu || e.uncompSize == 0xFFFFFFFFu ||
        e.localOffset == 0xFFFFFFFFu) {
      error = "zip64 non supportato";
      return false;
    }
    out.push_back(std::move(e));
    p += 46 + nameLen + extraLen + commentLen;
  }
  if (out.size() != entriesTotal) {
    error = "zip non valido (conteggio entry)";
    return false;
  }
  return true;
}

// Decomprime una entry verificando dimensione attesa e CRC32.
inline bool ExtractEntryData(const unsigned char* zip, size_t zipSize,
                             const Entry& e, size_t maxUncompSize,
                             std::vector<unsigned char>& out,
                             std::string& error) {
  out.clear();
  if (e.flags & 0x0001u) {
    error = "zip cifrato non supportato";
    return false;
  }
  if (e.uncompSize > maxUncompSize) {
    error = "file troppo grande nello zip: " + e.name;
    return false;
  }
  size_t lp = e.localOffset;
  if (lp + 30 > zipSize || Rd32(zip + lp) != 0x04034b50u) {
    error = "zip non valido (local header di " + e.name + ")";
    return false;
  }
  uint16_t lName = Rd16(zip + lp + 26);
  uint16_t lExtra = Rd16(zip + lp + 28);
  size_t dataPos = lp + 30 + lName + lExtra;
  if (dataPos + e.compSize > zipSize) {
    error = "zip troncato (" + e.name + ")";
    return false;
  }
  if (e.method == 0) {
    if (e.compSize != e.uncompSize) {
      error = "zip non valido (stored incoerente: " + e.name + ")";
      return false;
    }
    out.assign(zip + dataPos, zip + dataPos + e.compSize);
  } else if (e.method == 8) {
    if (!Inflate(zip + dataPos, e.compSize, out, e.uncompSize)) {
      error = "decompressione fallita: " + e.name;
      return false;
    }
  } else {
    error = "metodo zip non supportato (" + std::to_string(e.method) +
            "): " + e.name;
    return false;
  }
  if (out.size() != e.uncompSize) {
    error = "dimensione estratta non corretta: " + e.name;
    return false;
  }
  if (Crc32(out.data(), out.size()) != e.crc) {
    error = "CRC non valido: " + e.name;
    return false;
  }
  return true;
}

// Estrae l'entry il cui basename combacia (case-insensitive): updater.
inline bool ExtractEntry(const std::vector<unsigned char>& zip,
                         const std::string& wantedBasename,
                         std::vector<unsigned char>& out,
                         std::string& error) {
  std::vector<Entry> entries;
  if (!ListEntries(zip.data(), zip.size(), entries, error)) return false;
  auto lower = [](std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
  };
  const std::string wanted = lower(wantedBasename);
  for (const Entry& e : entries) {
    std::string base = e.name;
    size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    if (lower(base) != wanted) continue;
    if (e.uncompSize == 0 || e.uncompSize > 200u * 1024 * 1024) {
      error = "dimensione exe nell'aggiornamento non valida";
      return false;
    }
    return ExtractEntryData(zip.data(), zip.size(), e,
                            200u * 1024 * 1024, out, error);
  }
  error = wantedBasename + " non trovato nello zip di aggiornamento";
  return false;
}

}  // namespace fbzip

// ------------------------------------------------- helper Web Store (3.2.0)
// Funzioni pure (niente Windows): parsing ID/URL, header CRX, SHA-256
// per ricavare l'ID dalla chiave pubblica, sicurezza dei percorsi zip.
namespace fbext {

inline std::string Trim(const std::string& s) {
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return std::string();
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}
inline std::string LowerAscii(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
  return s;
}
// ID estensione Chrome: 32 caratteri a-p.
inline bool IsValidExtensionId(const std::string& id) {
  if (id.size() != 32) return false;
  for (char c : id)
    if (c < 'a' || c > 'p') return false;
  return true;
}
// Accetta: ID nudo, URL chromewebstore.google.com/detail/.../<id> e
// vecchio chrome.google.com/webstore/detail/.../<id> (con o senza
// schema, query e frammento ignorati). Altri host: rifiutati.
inline std::string ExtractExtensionId(const std::string& rawInput) {
  std::string input = Trim(rawInput);
  std::string lower = LowerAscii(input);
  if (IsValidExtensionId(lower)) return lower;
  std::string rest = lower;
  size_t scheme = rest.find("://");
  if (scheme != std::string::npos) {
    if (rest.compare(0, scheme, "https") != 0 &&
        rest.compare(0, scheme, "http") != 0)
      return std::string();
    rest = rest.substr(scheme + 3);
  }
  size_t slash = rest.find('/');
  if (slash == std::string::npos) return std::string();
  std::string host = rest.substr(0, slash);
  size_t colon = host.find(':');
  if (colon != std::string::npos) host = host.substr(0, colon);
  if (host != "chromewebstore.google.com" && host != "chrome.google.com")
    return std::string();
  std::string path = rest.substr(slash);
  size_t cut = path.find_first_of("?#");
  if (cut != std::string::npos) path = path.substr(0, cut);
  // Ultimo segmento che e' un ID valido (slug prima dell'ID incluso).
  std::string found;
  size_t i = 0;
  while (i <= path.size()) {
    size_t j = path.find('/', i);
    std::string seg = path.substr(
        i, j == std::string::npos ? std::string::npos : j - i);
    if (IsValidExtensionId(seg)) found = seg;
    if (j == std::string::npos) break;
    i = j + 1;
  }
  // Deve essere una pagina dettaglio, non una ricerca con ID a caso.
  if (path.find("/detail/") == std::string::npos &&
      path.find("/detail") != path.size() - 7)
    return std::string();
  return found;
}
// Host Google ammessi per il download CRX (redirect inclusi).
inline bool IsGoogleHost(const std::string& rawHost) {
  std::string host = LowerAscii(rawHost);
  auto endsWith = [&host](const char* suffix) {
    size_t n = strlen(suffix);
    return host.size() > n && host.compare(host.size() - n, n, suffix) == 0;
  };
  return host == "google.com" || endsWith(".google.com") ||
         endsWith(".googleusercontent.com") || endsWith(".gvt1.com");
}

// SHA-256 minimale (FIPS 180-4): serve solo a ricavare l'ID estensione
// dalla chiave pubblica (primi 16 byte, hex mappato su a-p).
inline void Sha256(const unsigned char* data, size_t size,
                   unsigned char out[32]) {
  static const uint32_t k[64] = {
      0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
      0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
      0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
      0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
      0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
      0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
      0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
      0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
      0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
      0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
      0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
  uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
  std::vector<unsigned char> msg;
  if (data && size) msg.assign(data, data + size);
  uint64_t bitLen = (uint64_t)size * 8;
  msg.push_back(0x80);
  while (msg.size() % 64 != 56) msg.push_back(0);
  for (int i = 7; i >= 0; --i) msg.push_back((unsigned char)(bitLen >> (i * 8)));
  for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
      w[i] = ((uint32_t)msg[chunk + i * 4] << 24) |
             ((uint32_t)msg[chunk + i * 4 + 1] << 16) |
             ((uint32_t)msg[chunk + i * 4 + 2] << 8) |
             (uint32_t)msg[chunk + i * 4 + 3];
    for (int i = 16; i < 64; ++i) {
      uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
      uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      uint32_t ch = (e & f) ^ (~e & g);
      uint32_t t1 = hh + s1 + ch + k[i] + w[i];
      uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      uint32_t t2 = s0 + maj;
      hh = g; g = f; f = e; e = d + t1;
      d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 4; ++j)
      out[i * 4 + j] = (unsigned char)(h[i] >> (24 - j * 8));
}
inline std::string IdFromHashBytes(const unsigned char* bytes16) {
  std::string id;
  for (int i = 0; i < 16; ++i) {
    id += (char)('a' + (bytes16[i] >> 4));
    id += (char)('a' + (bytes16[i] & 0x0F));
  }
  return id;
}
inline std::string IdFromPublicKey(const unsigned char* der, size_t size) {
  if (!der || size == 0) return std::string();
  unsigned char digest[32];
  Sha256(der, size, digest);
  return IdFromHashBytes(digest);
}
inline bool DecodeBase64(const std::string& in,
                         std::vector<unsigned char>& out) {
  out.clear();
  uint32_t val = 0; int bits = -8;
  for (char ch : in) {
    int v;
    if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
    else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
    else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
    else if (ch == '+') v = 62;
    else if (ch == '/') v = 63;
    else if (ch == '=' || ch == ' ' || ch == '\n' || ch == '\r' ||
             ch == '\t')
      continue;
    else
      return false;
    val = (val << 6) | v;
    bits += 6;
    if (bits >= 0) {
      out.push_back((unsigned char)((val >> bits) & 0xFF));
      bits -= 8;
    }
  }
  return !out.empty();
}

struct CrxInfo {
  int version = 0;        // 0 = zip nudo, 2 = CRX2, 3 = CRX3
  size_t zipOffset = 0;   // dove inizia lo zip dentro il file
  std::string id;         // ID ricavato dall'header, se presente
};
// Legge un varint protobuf con controlli di bounds.
inline bool ProtoVarint(const unsigned char* p, size_t size, size_t& pos,
                        uint64_t& value) {
  value = 0;
  for (int i = 0; i < 10; ++i) {
    if (pos >= size) return false;
    unsigned char b = p[pos++];
    if (i == 9 && (b & 0x7E)) return false;
    value |= (uint64_t)(b & 0x7F) << (i * 7);
    if (!(b & 0x80)) return true;
  }
  return false;
}
// Cerca in un messaggio protobuf il campo bytes indicato (primo match).
inline bool ProtoBytesField(const unsigned char* p, size_t size,
                            uint32_t wantedField,
                            const unsigned char*& fieldData,
                            size_t& fieldSize) {
  size_t pos = 0;
  while (pos < size) {
    uint64_t tag = 0;
    if (!ProtoVarint(p, size, pos, tag)) return false;
    uint32_t field = (uint32_t)(tag >> 3);
    uint32_t wire = (uint32_t)(tag & 7);
    if (wire == 0) {
      uint64_t v = 0;
      if (!ProtoVarint(p, size, pos, v)) return false;
    } else if (wire == 2) {
      uint64_t len = 0;
      if (!ProtoVarint(p, size, pos, len)) return false;
      if (len > size - pos) return false;
      if (field == wantedField) {
        fieldData = p + pos;
        fieldSize = (size_t)len;
        return true;
      }
      pos += (size_t)len;
    } else if (wire == 1) {
      if (size - pos < 8) return false;
      pos += 8;
    } else if (wire == 5) {
      if (size - pos < 4) return false;
      pos += 4;
    } else {
      return false;
    }
  }
  return false;
}
// Header CRX2/CRX3 -> offset zip + ID dichiarato/firmato nell'header.
// NON verifica la firma RSA/ECDSA: l'integrita' viene da HTTPS Google,
// dal confronto ID e dalla conferma permessi dell'utente.
inline bool ParseCrx(const unsigned char* data, size_t size, CrxInfo& info,
                     std::string& error) {
  info = CrxInfo();
  if (size >= 4 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 &&
      data[3] == 4) {
    info.version = 0;
    info.zipOffset = 0;
    return true;
  }
  if (size < 16 || memcmp(data, "Cr24", 4) != 0) {
    error = "file scaricato non e' un CRX valido";
    return false;
  }
  uint32_t version = fbzip::Rd32(data + 4);
  if (version == 2) {
    uint32_t pubLen = fbzip::Rd32(data + 8);
    uint32_t sigLen = fbzip::Rd32(data + 12);
    if (pubLen == 0 || pubLen > 65536 || sigLen > 65536 ||
        16ull + pubLen + sigLen >= size) {
      error = "header CRX2 non valido";
      return false;
    }
    info.version = 2;
    info.zipOffset = 16 + pubLen + sigLen;
    info.id = IdFromPublicKey(data + 16, pubLen);
    return true;
  }
  if (version == 3) {
    uint32_t headerLen = fbzip::Rd32(data + 8);
    if (headerLen == 0 || headerLen > 1024 * 1024 ||
        12ull + headerLen >= size) {
      error = "header CRX3 non valido";
      return false;
    }
    const unsigned char* header = data + 12;
    info.version = 3;
    info.zipOffset = 12 + headerLen;
    // signed_header_data (campo 10000) -> crx_id (campo 1, 16 byte).
    const unsigned char* signedData = nullptr;
    size_t signedSize = 0;
    if (ProtoBytesField(header, headerLen, 10000, signedData, signedSize)) {
      const unsigned char* crxId = nullptr;
      size_t crxIdSize = 0;
      if (ProtoBytesField(signedData, signedSize, 1, crxId, crxIdSize) &&
          crxIdSize == 16)
        info.id = IdFromHashBytes(crxId);
    }
    if (info.id.empty()) {
      // Fallback: chiave pubblica nella proof RSA (2) o ECDSA (3).
      for (uint32_t proofField : {2u, 3u}) {
        const unsigned char* proof = nullptr;
        size_t proofSize = 0;
        if (!ProtoBytesField(header, headerLen, proofField, proof,
                             proofSize))
          continue;
        const unsigned char* pub = nullptr;
        size_t pubSize = 0;
        if (ProtoBytesField(proof, proofSize, 1, pub, pubSize) &&
            pubSize > 0) {
          info.id = IdFromPublicKey(pub, pubSize);
          break;
        }
      }
    }
    return true;
  }
  error = "versione CRX non supportata (" + std::to_string(version) + ")";
  return false;
}

// Percorso zip sicuro da estrarre sotto una cartella: relativo, niente
// "..", niente drive/assoluti, niente nomi riservati Windows o
// caratteri di controllo. Normalizza '\\' in '/'.
inline bool SafeRelativePath(const std::string& rawName, bool isDir,
                             std::string& normalized) {
  normalized.clear();
  std::string name = rawName;
  for (char& c : name)
    if (c == '\\') c = '/';
  if (isDir && !name.empty() && name.back() == '/') name.pop_back();
  if (name.empty() || name.size() > 512) return false;
  if (name.front() == '/' || name.back() == '/') return false;
  size_t i = 0;
  while (i <= name.size()) {
    size_t j = name.find('/', i);
    std::string seg = name.substr(
        i, j == std::string::npos ? std::string::npos : j - i);
    if (seg.empty() || seg == "." || seg == "..") return false;
    if (seg.back() == '.' || seg.back() == ' ') return false;
    for (unsigned char c : seg)
      if (c < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' ||
          c == '|' || c == '?' || c == '*')
        return false;
    std::string base = LowerAscii(seg.substr(0, seg.find('.')));
    if (base == "con" || base == "prn" || base == "aux" || base == "nul" ||
        (base.size() == 4 &&
         (base.compare(0, 3, "com") == 0 ||
          base.compare(0, 3, "lpt") == 0) &&
         base[3] >= '1' && base[3] <= '9'))
      return false;
    if (!normalized.empty()) normalized += '/';
    normalized += seg;
    if (j == std::string::npos) break;
    i = j + 1;
  }
  return !normalized.empty();
}
// Eseguibili nativi nel pacchetto: rifiutati (in WebView2 non
// servirebbero e un .exe/.dll dentro un'estensione e' un rischio).
inline bool IsNativeExecutableName(const std::string& path) {
  size_t dot = path.find_last_of('.');
  size_t slash = path.find_last_of('/');
  if (dot == std::string::npos ||
      (slash != std::string::npos && dot < slash))
    return false;
  std::string ext = LowerAscii(path.substr(dot + 1));
  static const char* const kExts[] = {"exe", "dll", "sys", "com", "scr",
                                      "bat", "cmd", "ps1", "vbs", "vbe",
                                      "jse", "wsf", "wsh", "msi", "cpl",
                                      "ocx", "drv", "jar", "sh"};
  for (const char* e : kExts)
    if (ext == e) return true;
  return false;
}

}  // namespace fbext
