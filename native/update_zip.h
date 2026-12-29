#pragma once
// Estrazione ZIP minimale per l'updater FraBrowser: legge la central
// directory, trova FraBrowser.exe e lo decomprime (stored o DEFLATE,
// RFC 1951) verificando dimensione e CRC32. Niente librerie esterne.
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
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      table[i] = c;
    }
    ready = true;
  }
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < size; ++i)
    crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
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
      if (code - first < count) return symbols[index + (code - first)];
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

// Estrae l'entry il cui basename combacia (case-insensitive).
inline bool ExtractEntry(const std::vector<unsigned char>& zip,
                         const std::string& wantedBasename,
                         std::vector<unsigned char>& out,
                         std::string& error) {
  if (zip.size() < 22) { error = "zip troppo piccolo"; return false; }
  // End of central directory: cerca la firma dagli ultimi 64KiB.
  size_t eocd = (size_t)-1;
  size_t search = zip.size() > 65557 ? zip.size() - 65557 : 0;
  for (size_t i = zip.size() - 22 + 1; i-- > search;) {
    if (Rd32(&zip[i]) == 0x06054b50u) { eocd = i; break; }
    if (i == 0) break;
  }
  if (eocd == (size_t)-1) { error = "zip non valido (EOCD assente)"; return false; }
  uint32_t cdSize = Rd32(&zip[eocd + 12]);
  uint32_t cdOffset = Rd32(&zip[eocd + 16]);
  if ((size_t)cdOffset + cdSize > zip.size()) {
    error = "zip non valido (central directory fuori range)";
    return false;
  }
  auto lower = [](std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
  };
  const std::string wanted = lower(wantedBasename);
  size_t p = cdOffset;
  while (p + 46 <= (size_t)cdOffset + cdSize) {
    if (Rd32(&zip[p]) != 0x02014b50u) break;
    uint16_t method = Rd16(&zip[p + 10]);
    uint32_t crc = Rd32(&zip[p + 16]);
    uint32_t compSize = Rd32(&zip[p + 20]);
    uint32_t uncompSize = Rd32(&zip[p + 24]);
    uint16_t nameLen = Rd16(&zip[p + 28]);
    uint16_t extraLen = Rd16(&zip[p + 30]);
    uint16_t commentLen = Rd16(&zip[p + 32]);
    uint32_t localOffset = Rd32(&zip[p + 42]);
    if (p + 46 + nameLen > zip.size()) break;
    std::string name((const char*)&zip[p + 46], nameLen);
    std::string base = name;
    size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
    if (lower(base) == wanted) {
      if (compSize == 0xFFFFFFFFu || uncompSize == 0xFFFFFFFFu) {
        error = "zip64 non supportato";
        return false;
      }
      if (uncompSize == 0 || uncompSize > 200u * 1024 * 1024) {
        error = "dimensione exe nell'aggiornamento non valida";
        return false;
      }
      size_t lp = localOffset;
      if (lp + 30 > zip.size() || Rd32(&zip[lp]) != 0x04034b50u) {
        error = "zip non valido (local header)";
        return false;
      }
      uint16_t lName = Rd16(&zip[lp + 26]);
      uint16_t lExtra = Rd16(&zip[lp + 28]);
      size_t dataPos = lp + 30 + lName + lExtra;
      if (dataPos + compSize > zip.size()) {
        error = "zip troncato";
        return false;
      }
      if (method == 0) {
        out.assign(zip.begin() + dataPos, zip.begin() + dataPos + compSize);
      } else if (method == 8) {
        if (!Inflate(&zip[dataPos], compSize, out, uncompSize)) {
          error = "decompressione aggiornamento fallita";
          return false;
        }
      } else {
        error = "metodo zip non supportato (" + std::to_string(method) + ")";
        return false;
      }
      if (out.size() != uncompSize) {
        error = "dimensione exe estratto non corretta";
        return false;
      }
      if (Crc32(out.data(), out.size()) != crc) {
        error = "CRC aggiornamento non valido";
        return false;
      }
      return true;
    }
    p += 46 + nameLen + extraLen + commentLen;
  }
  error = wantedBasename + " non trovato nello zip di aggiornamento";
  return false;
}

}  // namespace fbzip
