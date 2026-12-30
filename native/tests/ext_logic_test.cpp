// Test logica pura estensioni/input (3.5.9): niente Windows, niente rete.
// Compila con: c++ -std=c++17 ext_logic_test.cpp -o ext_logic_test
#include <cassert>
#include <cmath>
#include <iostream>
#include "../update_zip.h"

static void Put16(std::vector<unsigned char>& v, uint16_t x) {
  v.push_back((unsigned char)x);
  v.push_back((unsigned char)(x >> 8));
}
static void Put32(std::vector<unsigned char>& v, uint32_t x) {
  for (int i = 0; i < 4; ++i) v.push_back((unsigned char)(x >> (i * 8)));
}
static std::vector<unsigned char> StoredZip(
    const std::vector<std::pair<std::string, std::string>>& files) {
  std::vector<unsigned char> zip, central;
  for (const auto& file : files) {
    uint32_t crc = fbzip::Crc32((const unsigned char*)file.second.data(),
                                file.second.size());
    uint32_t offset = (uint32_t)zip.size();
    Put32(zip, 0x04034b50); Put16(zip, 20); Put16(zip, 0); Put16(zip, 0);
    Put16(zip, 0); Put16(zip, 0); Put32(zip, crc);
    Put32(zip, (uint32_t)file.second.size());
    Put32(zip, (uint32_t)file.second.size());
    Put16(zip, (uint16_t)file.first.size()); Put16(zip, 0);
    zip.insert(zip.end(), file.first.begin(), file.first.end());
    zip.insert(zip.end(), file.second.begin(), file.second.end());
    Put32(central, 0x02014b50); Put16(central, 20); Put16(central, 20);
    Put16(central, 0); Put16(central, 0); Put16(central, 0); Put16(central, 0);
    Put32(central, crc); Put32(central, (uint32_t)file.second.size());
    Put32(central, (uint32_t)file.second.size());
    Put16(central, (uint16_t)file.first.size());
    Put16(central, 0); Put16(central, 0); Put16(central, 0); Put16(central, 0);
    Put32(central, 0); Put32(central, offset);
    central.insert(central.end(), file.first.begin(), file.first.end());
  }
  uint32_t centralOffset = (uint32_t)zip.size();
  zip.insert(zip.end(), central.begin(), central.end());
  Put32(zip, 0x06054b50); Put16(zip, 0); Put16(zip, 0);
  Put16(zip, (uint16_t)files.size()); Put16(zip, (uint16_t)files.size());
  Put32(zip, (uint32_t)central.size()); Put32(zip, centralOffset); Put16(zip, 0);
  return zip;
}
int main() {
  const std::string id = "cjpalhdlnbpafiamejdnhcphjbkeiagm";  // uBlock Origin
  assert(fbext::IsValidExtensionId(id));
  assert(fbext::ExtractExtensionId(id) == id);
  assert(fbext::ExtractExtensionId(
             "https://chromewebstore.google.com/detail/ublock-origin/" + id +
             "?hl=it") == id);
  assert(fbext::ExtractExtensionId(
             "chrome.google.com/webstore/detail/x/" + id) == id);
  assert(fbext::ExtractExtensionId(
             "https://example.com/detail/x/" + id).empty());
  assert(fbext::ExtractExtensionId(
             "https://chromewebstore.google.com/search/" + id).empty());
  assert(fbext::IsGoogleHost("clients2.google.com"));
  assert(fbext::IsGoogleHost("r1---sn.googleusercontent.com"));
  assert(!fbext::IsGoogleHost("google.com.evil.example"));
  std::string norm;
  assert(fbext::SafeRelativePath("manifest.json", false, norm));
  assert(!fbext::SafeRelativePath("../evil.js", false, norm));
  assert(!fbext::SafeRelativePath("C:/evil.js", false, norm));
  assert(fbext::IsNativeExecutableName("bin/helper.exe"));
  assert(!fbext::IsNativeExecutableName("js/helper.js"));

  auto zip = StoredZip(
      {{"manifest.json",
        "{\"manifest_version\":3,\"name\":\"Free Game Claimer\","
        "\"version\":\"1.0.0\",\"permissions\":[\"storage\"]}"},
       {"js/app.js", "console.log(1)"}});
  std::vector<fbzip::Entry> entries;
  std::string error;
  assert(fbzip::ListEntries(zip.data(), zip.size(), entries, error));
  assert(entries.size() == 2 && entries[0].name == "manifest.json");
  std::vector<unsigned char> out;
  assert(fbzip::ExtractEntryData(zip.data(), zip.size(), entries[1], 1024,
                                 out, error));
  assert(std::string(out.begin(), out.end()) == "console.log(1)");

  // CRX3 sintetico: header protobuf con signed_header_data/crx_id.
  std::vector<unsigned char> signedData;
  signedData.push_back(0x0A); signedData.push_back(16);
  for (int i = 0; i < 16; ++i) signedData.push_back((unsigned char)(i * 17));
  std::vector<unsigned char> header;
  // campo 10000, wire 2: tag varint 80002
  header.insert(header.end(), {0x82, 0xF1, 0x04});
  header.push_back((unsigned char)signedData.size());
  header.insert(header.end(), signedData.begin(), signedData.end());
  std::vector<unsigned char> crx = {'C', 'r', '2', '4'};
  Put32(crx, 3); Put32(crx, (uint32_t)header.size());
  crx.insert(crx.end(), header.begin(), header.end());
  crx.insert(crx.end(), zip.begin(), zip.end());
  fbext::CrxInfo info;
  assert(fbext::ParseCrx(crx.data(), crx.size(), info, error));
  assert(info.version == 3);
  assert(info.zipOffset == 12 + header.size());
  assert(info.id.size() == 32 && fbext::IsValidExtensionId(info.id));
  // Manifest estratto dal CRX: nome/versione leggibili (unpack ok).
  std::vector<unsigned char> manifest;
  assert(fbzip::ExtractEntryData(crx.data() + info.zipOffset,
                                 crx.size() - info.zipOffset, entries[0],
                                 1024 * 1024, manifest, error));
  std::string manifestText(manifest.begin(), manifest.end());
  assert(manifestText.find("Free Game Claimer") != std::string::npos);
  assert(manifestText.find("\"version\":\"1.0.0\"") !=
         std::string::npos);
  assert(fbext::IsValidExtensionId(
      "mndghaafpgiinfecbbbcppppiblmjepk"));  // Free Game Claimer

  // Geometria barre 3.4.5: font 15px logici, striscia EDIT minimo
  // 24px logici centrata nella pillola omnibox (34) e Nuova scheda
  // (48): testo normale, mai microscopico, mai fuori pillola.
  for (double dpi : {1.0, 1.25, 1.5, 2.0}) {
    int fontPx = std::max(15, (int)std::lround(15 * dpi));
    assert(fontPx >= 15);
    for (int pill : {34, 48}) {
      int h = (int)std::lround(pill * dpi);
      int strip = std::min(h, std::max((int)std::lround(24 * dpi),
                                       fontPx + (int)std::lround(6 * dpi)));
      int top = (h - strip) / 2;
      assert(strip >= fontPx + 4);
      assert(top >= 0 && top + strip <= h);
      assert(std::abs((top + strip / 2) - h / 2) <= 1);
    }
  }
  // Link reale Free Game Claimer dal menu.
  assert(fbext::ExtractExtensionId(
      "https://chromewebstore.google.com/detail/free-game-claimer-epic-st/"
      "mndghaafpgiinfecbbbcppppiblmjepk") ==
      "mndghaafpgiinfecbbbcppppiblmjepk");
  // Huffman incompleto invalido: rifiutato, niente symbols OOB.
  {
    uint8_t lengths[4] = {2,0,0,0};
    fbzip::Huffman h;
    assert(!h.Build(lengths, 4));
    uint8_t oneBit[2] = {1,0};
    assert(h.Build(oneBit, 2));
  }
  // Varint protobuf overflow rifiutato.
  {
    unsigned char bad[10] = {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x7f};
    size_t pos=0; uint64_t v=0;
    assert(!fbext::ProtoVarint(bad, sizeof(bad), pos, v));
  }
  std::cout << "ext_logic_test OK\n";
  return 0;
}
