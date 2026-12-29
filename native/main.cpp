// FraBrowser 2.1.0 - backend nativo Win32 + WebView2 (un solo file).
// UI principale: controller WebView2 a tutto schermo su
// https://frabrowser.local/index.html ; le schede sono controller figli
// posizionati sotto la toolbar secondo il layout inviato dalla UI.
// WebView2Loader.dll non e' linkata: viene estratta da embedded.h in
// %LOCALAPPDATA%\FraBrowser e caricata dinamicamente.
// zig ignora -mwindows: subsystem GUI (niente finestra console) via .drectve.
__attribute__((section(".drectve"), used)) static const char kSubsystemDir[] =
    "/subsystem:windows";
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <shellapi.h>
#include <winhttp.h>
#include <commctrl.h>
#include "WebView2.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Array incorporati generati in embedded.h (loader, UI, template Shields):
// kLoaderDll/kIndexHtml/kNewtabHtml/kShieldsJs + relative Size.
#include "embedded.h"
#include "update_zip.h"

const char* const kAppVersion = "2.1.0";

namespace {

// ---------------------------------------------------------------- utilita'
std::wstring Utf8ToWide(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  if (n <= 0) return std::wstring();
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}
std::string WideToUtf8(const std::wstring& w) {
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0,
                              nullptr, nullptr);
  if (n <= 0) return std::string();
  std::string s((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr,
                      nullptr);
  return s;
}
// Stringa COM (CoTaskMem) -> UTF-8, liberandola.
std::string TakeCoString(LPWSTR p) {
  if (!p) return std::string();
  std::string s = WideToUtf8(p);
  CoTaskMemFree(p);
  return s;
}
std::string ToLower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
  return s;
}
bool StartsWith(const std::string& s, const char* prefix) {
  size_t n = strlen(prefix);
  return s.size() >= n && s.compare(0, n, prefix) == 0;
}
bool EndsWith(const std::string& s, const char* suffix) {
  size_t n = strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}
int64_t NowMs() {
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  uint64_t v = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
  return (int64_t)(v / 10000 - 11644473600000ULL);  // epoch Unix in ms
}

// Smart pointer COM minimale.
template <class T>
struct ComPtr {
  T* p = nullptr;
  ComPtr() = default;
  explicit ComPtr(T* q) : p(q) {}
  ComPtr(const ComPtr& o) : p(o.p) { if (p) p->AddRef(); }
  ComPtr(ComPtr&& o) noexcept : p(o.p) { o.p = nullptr; }
  ComPtr& operator=(const ComPtr& o) {
    if (o.p) o.p->AddRef();
    Reset();
    p = o.p;
    return *this;
  }
  ComPtr& operator=(ComPtr&& o) noexcept {
    if (this != &o) { Reset(); p = o.p; o.p = nullptr; }
    return *this;
  }
  ~ComPtr() { Reset(); }
  void Reset() { if (p) { p->Release(); p = nullptr; } }
  T* Get() const { return p; }
  T* operator->() const { return p; }
  explicit operator bool() const { return p != nullptr; }
  // Per i parametri [out]: azzera e restituisce l'indirizzo.
  T** Out() { Reset(); return &p; }
};

// Base per gli handler COM: refcount atomico, QI per IUnknown + interfaccia.
// (__uuidof non e' definito per le interfacce WebView2 con mingw: IID esplicito.)
template <class I, const IID* PIID>
struct HandlerBase : I {
  std::atomic<long> ref{1};
  // NIENTE distruttore virtuale: le interfacce COM WebView2 non lo
  // dichiarano e una voce extra in vtable puo' spostare gli slot
  // (QueryInterface/AddRef/Release/Invoke) con ABI MSVC/mingw.
  // La pulizia della classe derivata passa da questo deleter.
  void (*deleter)(void*) = nullptr;
  ~HandlerBase() {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == *PIID) {
      *ppv = static_cast<I*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)++ref; }
  ULONG STDMETHODCALLTYPE Release() override {
    long r = --ref;
    if (r == 0) {
      // deleter sempre impostato da MakeHandler; senza, meglio un
      // piccolo leak che delete su base astratta senza dtor virtuale.
      if (deleter) deleter(this);
    }
    return (ULONG)r;
  }
};

// Handler concreti: un std::function per Invoke.
#define FB_HANDLER(Name, Iface, Sender, Args)                                  \
  struct Name : HandlerBase<Iface, &IID_##Iface> {                             \
    std::function<HRESULT(Sender, Args)> fn;                                   \
    HRESULT STDMETHODCALLTYPE Invoke(Sender s, Args a) override {              \
      return fn ? fn(s, a) : S_OK;                                             \
    }                                                                          \
  }
FB_HANDLER(EnvCompletedHandler, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
           HRESULT, ICoreWebView2Environment*);
FB_HANDLER(CtrlCompletedHandler, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
           HRESULT, ICoreWebView2Controller*);
FB_HANDLER(WebMessageHandler, ICoreWebView2WebMessageReceivedEventHandler,
           ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*);
FB_HANDLER(NavStartingHandler, ICoreWebView2NavigationStartingEventHandler,
           ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*);
FB_HANDLER(NavCompletedHandler, ICoreWebView2NavigationCompletedEventHandler,
           ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*);
FB_HANDLER(SourceChangedHandler, ICoreWebView2SourceChangedEventHandler,
           ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*);
FB_HANDLER(HistoryChangedHandler, ICoreWebView2HistoryChangedEventHandler,
           ICoreWebView2*, IUnknown*);
FB_HANDLER(TitleChangedHandler, ICoreWebView2DocumentTitleChangedEventHandler,
           ICoreWebView2*, IUnknown*);
FB_HANDLER(FullScreenHandler, ICoreWebView2ContainsFullScreenElementChangedEventHandler,
           ICoreWebView2*, IUnknown*);
FB_HANDLER(NewWindowHandler, ICoreWebView2NewWindowRequestedEventHandler,
           ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*);
FB_HANDLER(WebResourceHandler, ICoreWebView2WebResourceRequestedEventHandler,
           ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*);
FB_HANDLER(DownloadHandler, ICoreWebView2DownloadStartingEventHandler,
           ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs*);
FB_HANDLER(FaviconHandler, ICoreWebView2FaviconChangedEventHandler,
           ICoreWebView2*, IUnknown*);
FB_HANDLER(AcceleratorHandler, ICoreWebView2AcceleratorKeyPressedEventHandler,
           ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs*);
FB_HANDLER(AddScriptHandler, ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,
           HRESULT, LPCWSTR);
#undef FB_HANDLER

struct ClearDataHandler
    : HandlerBase<ICoreWebView2ClearBrowsingDataCompletedHandler,
                  &IID_ICoreWebView2ClearBrowsingDataCompletedHandler> {
  std::function<HRESULT(HRESULT)> fn;
  HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override {
    return fn ? fn(hr) : S_OK;
  }
};

// Crea un handler, ne passa la proprieta' a WebView2 (che fa AddRef) e
// rilascia il riferimento iniziale.
template <class H, class F>
H* MakeHandler(F&& f) {
  H* h = new H();
  h->deleter = [](void* p) { delete static_cast<H*>(p); };
  h->fn = std::forward<F>(f);
  return h;
}
template <class H>
void ReleaseHandler(H* h) { h->Release(); }

// --------------------------------------------------------------------- JSON
// Parser/serializer JSON minimale (oggetti, array, stringhe con escape
// \uXXXX e coppie surrogate, numeri, bool, null). Niente librerie esterne.
struct Json {
  enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;

  static Json MakeBool(bool v) { Json j; j.type = Bool; j.b = v; return j; }
  static Json MakeNum(double v) { Json j; j.type = Num; j.num = v; return j; }
  static Json MakeStr(std::string v) {
    Json j; j.type = Str; j.str = std::move(v); return j;
  }
  static Json MakeArr() { Json j; j.type = Arr; return j; }
  static Json MakeObj() { Json j; j.type = Obj; return j; }

  const Json* Find(const char* key) const {
    if (type != Obj) return nullptr;
    for (const auto& kv : obj)
      if (kv.first == key) return &kv.second;
    return nullptr;
  }
  void Set(const std::string& key, Json value) {
    if (type != Obj) { type = Obj; obj.clear(); }
    for (auto& kv : obj)
      if (kv.first == key) { kv.second = std::move(value); return; }
    obj.emplace_back(key, std::move(value));
  }
  std::string GetStr(const char* key, const std::string& def = "") const {
    const Json* v = Find(key);
    return (v && v->type == Str) ? v->str : def;
  }
  bool GetBool(const char* key, bool def) const {
    const Json* v = Find(key);
    return (v && v->type == Bool) ? v->b : def;
  }
  double GetNum(const char* key, double def) const {
    const Json* v = Find(key);
    return (v && v->type == Num) ? v->num : def;
  }
  bool HasNum(const char* key) const {
    const Json* v = Find(key);
    return v && v->type == Num;
  }
};

struct JsonParser {
  const char* p;
  const char* end;
  int depth = 0;
  explicit JsonParser(const std::string& s) : p(s.data()), end(s.data() + s.size()) {}
  void SkipWs() {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
  }
  bool Consume(char c) {
    SkipWs();
    if (p < end && *p == c) { ++p; return true; }
    return false;
  }
  bool ParseLiteral(const char* lit) {
    size_t n = strlen(lit);
    if ((size_t)(end - p) >= n && memcmp(p, lit, n) == 0) { p += n; return true; }
    return false;
  }
  static void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
      out += (char)cp;
    } else if (cp < 0x800) {
      out += (char)(0xC0 | (cp >> 6));
      out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += (char)(0xE0 | (cp >> 12));
      out += (char)(0x80 | ((cp >> 6) & 0x3F));
      out += (char)(0x80 | (cp & 0x3F));
    } else {
      out += (char)(0xF0 | (cp >> 18));
      out += (char)(0x80 | ((cp >> 12) & 0x3F));
      out += (char)(0x80 | ((cp >> 6) & 0x3F));
      out += (char)(0x80 | (cp & 0x3F));
    }
  }
  bool ParseHex4(uint32_t& v) {
    if (end - p < 4) return false;
    v = 0;
    for (int i = 0; i < 4; ++i) {
      char c = *p++;
      v <<= 4;
      if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
      else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
      else return false;
    }
    return true;
  }
  bool ParseString(std::string& out) {
    if (p >= end || *p != '"') return false;
    ++p;
    out.clear();
    while (p < end) {
      unsigned char c = (unsigned char)*p++;
      if (c == '"') return true;
      if (c == '\\') {
        if (p >= end) return false;
        char e = *p++;
        switch (e) {
          case '"': out += '"'; break;
          case '\\': out += '\\'; break;
          case '/': out += '/'; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'n': out += '\n'; break;
          case 'r': out += '\r'; break;
          case 't': out += '\t'; break;
          case 'u': {
            uint32_t cp;
            if (!ParseHex4(cp)) return false;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
              const char* save = p;
              if (end - p >= 2 && p[0] == '\\' && p[1] == 'u') {
                p += 2;
                uint32_t lo;
                if (ParseHex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                  cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else {
                  p = save;
                  cp = 0xFFFD;
                }
              } else {
                cp = 0xFFFD;
              }
            } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
              cp = 0xFFFD;
            }
            AppendUtf8(out, cp);
            break;
          }
          default: return false;
        }
      } else {
        out += (char)c;  // byte UTF-8 passano cosi' come sono
      }
    }
    return false;
  }
  bool ParseValue(Json& out) {
    if (++depth > 200) return false;
    SkipWs();
    bool ok = false;
    if (p >= end) {
      ok = false;
    } else if (*p == '{') {
      ++p;
      out = Json::MakeObj();
      ok = true;
      if (!Consume('}')) {
        while (true) {
          SkipWs();
          std::string key;
          if (!ParseString(key) || !Consume(':')) { ok = false; break; }
          Json v;
          if (!ParseValue(v)) { ok = false; break; }
          out.obj.emplace_back(std::move(key), std::move(v));
          if (Consume(',')) continue;
          if (Consume('}')) break;
          ok = false;
          break;
        }
      }
    } else if (*p == '[') {
      ++p;
      out = Json::MakeArr();
      ok = true;
      if (!Consume(']')) {
        while (true) {
          Json v;
          if (!ParseValue(v)) { ok = false; break; }
          out.arr.push_back(std::move(v));
          if (Consume(',')) continue;
          if (Consume(']')) break;
          ok = false;
          break;
        }
      }
    } else if (*p == '"') {
      std::string s;
      ok = ParseString(s);
      if (ok) out = Json::MakeStr(std::move(s));
    } else if (ParseLiteral("true")) {
      out = Json::MakeBool(true); ok = true;
    } else if (ParseLiteral("false")) {
      out = Json::MakeBool(false); ok = true;
    } else if (ParseLiteral("null")) {
      out = Json(); ok = true;
    } else {
      char* e = nullptr;
      double v = strtod(p, &e);
      if (e && e != p) { p = e; out = Json::MakeNum(v); ok = true; }
    }
    --depth;
    return ok;
  }
};
bool ParseJson(const std::string& s, Json& out) {
  JsonParser ps(s);
  if (!ps.ParseValue(out)) return false;
  ps.SkipWs();
  return ps.p == ps.end;
}

void AppendJsonString(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += (char)c;
        }
    }
  }
  out += '"';
}
void SerializeJson(const Json& j, std::string& out) {
  switch (j.type) {
    case Json::Null: out += "null"; break;
    case Json::Bool: out += j.b ? "true" : "false"; break;
    case Json::Num: {
      if (std::isfinite(j.num) && j.num == std::floor(j.num) &&
          std::fabs(j.num) < 9.0e15) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%lld", (long long)j.num);
        out += buf;
      } else {
        char buf[40];
        snprintf(buf, sizeof(buf), "%.17g", j.num);
        out += buf;
      }
      break;
    }
    case Json::Str: AppendJsonString(out, j.str); break;
    case Json::Arr: {
      out += '[';
      bool first = true;
      for (const Json& v : j.arr) {
        if (!first) out += ',';
        first = false;
        SerializeJson(v, out);
      }
      out += ']';
      break;
    }
    case Json::Obj: {
      out += '{';
      bool first = true;
      for (const auto& kv : j.obj) {
        if (!first) out += ',';
        first = false;
        AppendJsonString(out, kv.first);
        out += ':';
        SerializeJson(kv.second, out);
      }
      out += '}';
      break;
    }
  }
}
std::string ToJson(const Json& j) {
  std::string s;
  SerializeJson(j, s);
  return s;
}

// ------------------------------------------------------------------ percorsi
std::wstring KnownFolder(const KNOWNFOLDERID& id) {
  PWSTR p = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
    std::wstring w = p;
    CoTaskMemFree(p);
    return w;
  }
  return std::wstring();
}
bool EnsureDir(const std::wstring& path) {
  if (path.empty()) return false;
  if (CreateDirectoryW(path.c_str(), nullptr)) return true;
  if (GetLastError() == ERROR_ALREADY_EXISTS) return true;
  size_t pos = path.find_last_of(L"\\/");
  if (pos == std::wstring::npos || pos <= 2) return false;
  if (!EnsureDir(path.substr(0, pos))) return false;
  return CreateDirectoryW(path.c_str(), nullptr) ||
         GetLastError() == ERROR_ALREADY_EXISTS;
}
bool FileExists(const std::wstring& path) {
  DWORD a = GetFileAttributesW(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
int64_t FileSizeOf(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return -1;
  return (int64_t)(((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow);
}
bool ReadFileBytes(const std::wstring& path, std::string& out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  out.clear();
  char buf[65536];
  DWORD got = 0;
  bool ok = true;
  while (ReadFile(h, buf, sizeof(buf), &got, nullptr)) {
    if (got == 0) break;
    out.append(buf, got);
    if (out.size() > 64u * 1024 * 1024) { ok = false; break; }
  }
  CloseHandle(h);
  return ok;
}
bool WriteFileBytes(const std::wstring& path, const void* data, size_t size) {
  size_t pos = path.find_last_of(L"\\/");
  if (pos != std::wstring::npos) EnsureDir(path.substr(0, pos));
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  const unsigned char* p = (const unsigned char*)data;
  size_t left = size;
  bool ok = true;
  while (left > 0) {
    DWORD chunk = (DWORD)std::min<size_t>(left, 1u << 20);
    DWORD wrote = 0;
    if (!WriteFile(h, p, chunk, &wrote, nullptr) || wrote == 0) {
      ok = false;
      break;
    }
    p += wrote;
    left -= wrote;
  }
  CloseHandle(h);
  return ok;
}
bool WriteFileAtomic(const std::wstring& path, const std::string& content) {
  std::wstring tmp = path + L".tmp";
  if (!WriteFileBytes(tmp, content.data(), content.size())) return false;
  if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
    return true;
  DeleteFileW(tmp.c_str());
  return WriteFileBytes(path, content.data(), content.size());
}

// -------------------------------------------------------------------- stato
struct Settings {
  bool adblock = true;
  bool cosmetic = true;
  bool aggressive = false;  // shieldsMode == "aggressive"
  bool fingerprint = true;
  bool httpsUpgrade = true;
  bool blockThirdPartyCookies = true;
  bool hardwareAcceleration = true;
  bool autoUpdateCheck = true;
  std::vector<std::string> whitelist;
};

HWND g_hwnd = nullptr;
HWND g_uiContainer = nullptr;  // contenitore HWND della UI principale
ComPtr<ICoreWebView2Environment> g_env;
ComPtr<ICoreWebView2Controller> g_uiCtrl;
ComPtr<ICoreWebView2> g_ui;
bool g_uiReady = false;  // la UI ha inviato {type:'ready'}
std::vector<std::wstring> g_uiQueue;  // messaggi in attesa del ready

std::wstring g_baseDir;    // %LOCALAPPDATA%\FraBrowser
std::wstring g_uiDir;      // ...\ui
std::wstring g_dataFile;   // ...\frabrowser-data.json
std::wstring g_listCache;  // ...\frabrowser-adblock-lists.json
std::wstring g_downloadDir;
std::string g_webview2Version;

Settings g_settings;
int64_t g_adblockTotal = 0;
std::unordered_set<std::string> g_blockedDomains;
struct ListInfo {
  int64_t count = 0;
  int64_t updated = 0;  // ms epoch, 0 = mai
  std::string source = "incorporata";
} g_listInfo;
std::atomic<bool> g_updatingLists{false};
std::unordered_map<std::string, ULONGLONG> g_upgradedRecently;  // anti-loop

double g_layoutTop = 0;    // px CSS della toolbar
double g_layoutPanel = 0;  // px CSS del pannello laterale
int64_t g_activeTabId = 0;

typedef HRESULT(STDAPICALLTYPE* CreateEnvFn)(
    PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
typedef HRESULT(STDAPICALLTYPE* GetVersionFn)(PCWSTR, LPWSTR*);
CreateEnvFn g_createEnv = nullptr;
GetVersionFn g_getVersion = nullptr;

// ------------------------------------------------------------- log diagnostico
// %LOCALAPPDATA%\FraBrowser\log.txt : codici HRESULT, exit code del
// bootstrapper, esito rilevamento runtime. Serve per diagnosticare i
// fallimenti di avvio su PC veri (niente console in build GUI).
std::wstring g_logFile;
std::wstring g_lastErrorDetail;
std::mutex g_logMutex;
HINSTANCE g_instance = nullptr;
bool g_bootstrapTried = false;
int g_envAttempt = 0;

std::wstring HrHex(HRESULT hr) {
  wchar_t buf[32];
  swprintf(buf, 32, L"0x%08lX", (unsigned long)(uint32_t)hr);
  return buf;
}
void LogLine(const std::string& msg) {
  if (g_logFile.empty()) return;
  std::lock_guard<std::mutex> lock(g_logMutex);
  SYSTEMTIME st;
  GetLocalTime(&st);
  char head[64];
  snprintf(head, sizeof(head), "[%04d-%02d-%02d %02d:%02d:%02d] ",
           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  std::string line = std::string(head) + msg + "\r\n";
  HANDLE h = CreateFileW(g_logFile.c_str(), FILE_APPEND_DATA,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return;
  DWORD wrote = 0;
  WriteFile(h, line.data(), (DWORD)line.size(), &wrote, nullptr);
  CloseHandle(h);
}
void LogLineW(const std::wstring& msg) { LogLine(WideToUtf8(msg)); }
void SetErrorDetail(const std::wstring& detail) {
  g_lastErrorDetail = detail;
  LogLineW(L"ERRORE: " + detail);
}

const UINT WM_APP_LISTS_DONE = WM_APP + 1;
const UINT WM_APP_UPDATE = WM_APP + 2;
const UINT_PTR TIMER_LISTS = 1;
const UINT_PTR TIMER_UPDATE_FIRST = 3;

// ------------------------------------------------------------- domini builtin
// Copiati da app/main.js (BUILTIN_DOMAINS, fallback senza liste scaricate).
const char* const kBuiltinDomains[] = {
    "doubleclick.net","googlesyndication.com","googleadservices.com","google-analytics.com",
    "googletagmanager.com","googletagservices.com","adservice.google.com","pagead2.googlesyndication.com",
    "facebook.net","connect.facebook.net","analytics.facebook.com","ads.facebook.com",
    "amazon-adsystem.com","adnxs.com","adsrvr.org","advertising.com",
    "adform.net","adition.com","adsafeprotected.com","adcolony.com",
    "admob.com","adroll.com","adskeeper.com","adsterra.com",
    "adx.io","appnexus.com","bidswitch.net","bluekai.com",
    "casalemedia.com","chartbeat.com","clickadu.com","criteo.com",
    "criteo.net","demdex.net","disqusads.com","exoclick.com",
    "eyeota.net","flashtalking.com","gemius.pl","hotjar.com",
    "imrworldwide.com","indexww.com","infolinks.com","innovid.com",
    "intellitxt.com","juicyads.com","krxd.net","lijit.com",
    "liveintent.com","lotame.com","mathtag.com","media.net",
    "mgid.com","mixpanel.com","moatads.com","mopub.com",
    "newrelic.com","nr-data.net","onesignal.com","openx.net",
    "optimizely.com","outbrain.com","popads.net","popcash.net",
    "propellerads.com","pubmatic.com","quantserve.com","revcontent.com",
    "rubiconproject.com","scorecardresearch.com","segment.io","segment.com",
    "sharethis.com","smartadserver.com","spotxchange.com","taboola.com",
    "tapad.com","teads.tv","trafficjunky.net","tribalfusion.com",
    "turn.com","undertone.com","viglink.com","yieldmo.com",
    "zedo.com","zemanta.com","adpushup.com","adskeeper.co.uk",
    "adgebra.com","adcash.com","ad-maven.com","hilltopads.com",
    "onclickads.net","popmyads.com","yllix.com","2mdn.net",
    "adbrite.com","adclick.g.doubleclick.net","ads.yahoo.com","analytics.yahoo.com",
    "advertising.yahoo.com","gemini.yahoo.com","bingads.microsoft.com","bat.bing.com",
    "clarity.ms","c.bing.com","ads.microsoft.com","linkedin.com",
    "ads.linkedin.com","snap.licdn.com","px.ads.linkedin.com","ads-twitter.com",
    "analytics.twitter.com","static.ads-twitter.com","t.co","ads.tiktok.com",
    "analytics.tiktok.com","business-api.tiktok.com","ads.pinterest.com","ct.pinterest.com",
    "ads.reddit.com","events.redditmedia.com","ads.snapchat.com","tr.snapchat.com",
    "ads.spotify.com","pixel.spotify.com","mc.yandex.ru","yandexadexchange.net",
    "an.yandex.ru","counter.yadro.ru","adfox.ru","begun.ru",
    "trafmag.com","smi2.ru","relap.io","mediametrics.ru",
    "adriver.ru","adland.ru","hybrid.ai","buzzoola.com",
    "sape.ru","fullstory.com","mouseflow.com","crazyegg.com",
    "luckyorange.com","inspectlet.com","logrocket.com","smartlook.com",
    "amplitude.com","api.amplitude.com","heapanalytics.com","kissmetrics.com",
    "intercom.io","drift.com","crisp.chat","tawk.to",
    "adobe.com","omtrdc.net","2o7.net","everesttech.net",
    "adobedtm.com","salesforce.com","pardot.com","marketo.com",
    "mktoresp.com","hubspot.com","hs-scripts.com","hsforms.com",
    "hs-analytics.net","hs-banner.com","googleoptimize.com","visualwebsiteoptimizer.com",
    "abtasty.com","dynamicyield.com","monetate.net","qubit.com",
    "contentsquare.net","bounceexchange.com","funnel.io","adverity.com",
    "supermetrics.com","coinhive.com","coinimp.com","cryptoloot.pro",
    "minero.cc","webminepool.com",
};
std::unordered_set<std::string> BuiltinSet() {
  std::unordered_set<std::string> s;
  for (const char* d : kBuiltinDomains) s.insert(d);
  return s;
}

// ---------------------------------------------------------------------- URL
std::string HostOf(const std::string& url) {
  size_t scheme = url.find("://");
  if (scheme == std::string::npos) return std::string();
  size_t begin = scheme + 3;
  size_t end = url.find_first_of("/?#", begin);
  std::string auth = url.substr(begin, end == std::string::npos
                                           ? std::string::npos
                                           : end - begin);
  size_t at = auth.rfind('@');
  if (at != std::string::npos) auth = auth.substr(at + 1);
  std::string host;
  if (!auth.empty() && auth[0] == '[') {  // IPv6
    size_t close = auth.find(']');
    host = close == std::string::npos ? auth : auth.substr(1, close - 1);
  } else {
    size_t colon = auth.find(':');
    host = colon == std::string::npos ? auth : auth.substr(0, colon);
  }
  host = ToLower(host);
  while (!host.empty() && host.back() == '.') host.pop_back();
  return host;
}
bool IsIpv4(const std::string& host) {
  int parts = 0;
  size_t i = 0;
  while (i < host.size()) {
    size_t j = host.find('.', i);
    std::string part = host.substr(i, j == std::string::npos
                                          ? std::string::npos
                                          : j - i);
    if (part.empty() || part.size() > 3) return false;
    for (char c : part)
      if (c < '0' || c > '9') return false;
    ++parts;
    if (j == std::string::npos) break;
    i = j + 1;
  }
  return parts == 4;
}
bool IsLocalHost(const std::string& host) {
  return host.empty() || host == "localhost" || EndsWith(host, ".local") ||
         IsIpv4(host) || host.find(':') != std::string::npos;  // IPv6
}
bool SuffixMatch(const std::string& host,
                 const std::unordered_set<std::string>& set) {
  std::string h = host;
  while (true) {
    if (set.count(h)) return true;
    size_t dot = h.find('.');
    if (dot == std::string::npos) return false;
    h = h.substr(dot + 1);
  }
}
bool IsWhitelisted(const std::string& host) {
  if (host.empty()) return false;
  for (const std::string& w : g_settings.whitelist)
    if (host == w || EndsWith(host, ("." + w).c_str())) return true;
  return false;
}
std::string Registrable(const std::string& host) {
  size_t last = host.rfind('.');
  if (last == std::string::npos) return host;
  size_t prev = host.rfind('.', last - 1);
  if (prev == std::string::npos) return host;
  return host.substr(prev + 1);
}
// Equivalente di AGGRESSIVE_RE di main.js, con ricerche di sottostringa
// sull'URL in minuscolo.
bool AggressiveMatch(const std::string& urlLower) {
  static const char* const kPatterns[] = {
      "/ad/", "/ads/", "/adserver", "/banner", "/track/", "/tracking/",
      "/tracker/", "/analytics/", "/pixel.", "/pixel/", "/beacon",
      "/telemetry", "/collect?", "doubleclick", "adsbygoogle", "pagead",
      "adservice", "syndication",
  };
  for (const char* p : kPatterns)
    if (urlLower.find(p) != std::string::npos) return true;
  return false;
}

// ------------------------------------------------------- impostazioni/dati
void ApplySettingsJson(const Json& settings) {
  if (settings.type != Json::Obj) return;
  g_settings.adblock = settings.GetBool("adblock", g_settings.adblock);
  g_settings.cosmetic = settings.GetBool("cosmetic", g_settings.cosmetic);
  g_settings.fingerprint =
      settings.GetBool("fingerprint", g_settings.fingerprint);
  g_settings.httpsUpgrade =
      settings.GetBool("httpsUpgrade", g_settings.httpsUpgrade);
  g_settings.blockThirdPartyCookies = settings.GetBool(
      "blockThirdPartyCookies", g_settings.blockThirdPartyCookies);
  g_settings.hardwareAcceleration = settings.GetBool(
      "hardwareAcceleration", g_settings.hardwareAcceleration);
  g_settings.autoUpdateCheck =
      settings.GetBool("autoUpdateCheck", g_settings.autoUpdateCheck);
  const Json* mode = settings.Find("shieldsMode");
  if (mode && mode->type == Json::Str)
    g_settings.aggressive = (mode->str == "aggressive");
}
void ApplyWhitelistJson(const Json& arr) {
  if (arr.type != Json::Arr) return;
  g_settings.whitelist.clear();
  for (const Json& v : arr.arr)
    if (v.type == Json::Str && !v.str.empty())
      g_settings.whitelist.push_back(ToLower(v.str));
}
// Estrae settings/whitelist/adblockTotal dal contenuto del file dati.
void ApplyDataJson(const Json& data) {
  if (data.type != Json::Obj) return;
  if (const Json* s = data.Find("settings")) ApplySettingsJson(*s);
  if (const Json* w = data.Find("adblockWhitelist")) ApplyWhitelistJson(*w);
  if (data.HasNum("adblockTotal"))
    g_adblockTotal = (int64_t)data.GetNum("adblockTotal", 0);
}

// Script Shields con la config corrente al posto di __FB_CONFIG__.
std::wstring ShieldsScript() {
  Json cfg = Json::MakeObj();
  cfg.Set("enabled", Json::MakeBool(g_settings.adblock));
  cfg.Set("cosmetic", Json::MakeBool(g_settings.cosmetic));
  cfg.Set("aggressive", Json::MakeBool(g_settings.aggressive));
  cfg.Set("fingerprint", Json::MakeBool(g_settings.fingerprint));
  Json wl = Json::MakeArr();
  for (const std::string& w : g_settings.whitelist)
    wl.arr.push_back(Json::MakeStr(w));
  cfg.Set("whitelist", std::move(wl));
  std::string script((const char*)kShieldsJs, kShieldsJsSize);
  const std::string placeholder = "__FB_CONFIG__";
  const std::string config = ToJson(cfg);
  size_t pos = 0;
  while ((pos = script.find(placeholder, pos)) != std::string::npos) {
    script.replace(pos, placeholder.size(), config);
    pos += config.size();
  }
  return Utf8ToWide(script);
}

// ------------------------------------------- opzioni environment (manuale)
// WebView2EnvironmentOptions.h richiede WRL: implementazione COM a mano.
struct EnvOptions : HandlerBase<ICoreWebView2EnvironmentOptions,
                                &IID_ICoreWebView2EnvironmentOptions> {
  std::wstring additionalArgs, language, targetVersion;
  bool hasArgs = false, hasLanguage = false, hasTarget = false;
  BOOL allowSso = FALSE;
  static const std::wstring& EmptyString() {
    static const std::wstring empty;
    return empty;
  }
  static HRESULT CopyOut(const std::wstring& v, bool has, LPWSTR* out) {
    if (!out) return E_POINTER;
    // Mai *out=nullptr con S_OK: il loader valida le opzioni chiamando
    // i getter e una stringa nulla puo' dare E_INVALIDARG sincrono.
    // Valore non impostato = stringa vuota allocata, come le opzioni
    // ufficiali di WebView2EnvironmentOptions.h.
    const std::wstring& value = has ? v : EmptyString();
    size_t bytes = (value.size() + 1) * sizeof(wchar_t);
    *out = (LPWSTR)CoTaskMemAlloc(bytes);
    if (!*out) return E_OUTOFMEMORY;
    memcpy(*out, value.c_str(), bytes);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* v) override {
    return CopyOut(additionalArgs, hasArgs, v);
  }
  HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR v) override {
    hasArgs = v != nullptr;
    additionalArgs = v ? v : L"";
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* v) override {
    return CopyOut(language, hasLanguage, v);
  }
  HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR v) override {
    hasLanguage = v != nullptr;
    language = v ? v : L"";
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* v) override {
    return CopyOut(targetVersion, hasTarget, v);
  }
  HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR v) override {
    hasTarget = v != nullptr;
    targetVersion = v ? v : L"";
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(
      BOOL* v) override {
    if (!v) return E_POINTER;
    *v = allowSso;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(
      BOOL v) override {
    allowSso = v;
    return S_OK;
  }
};

// ------------------------------------------------------------------- schede
struct Tab {
  int64_t id = 0;
  HWND container = nullptr;  // contenitore HWND proprio della scheda
  ComPtr<ICoreWebView2Controller> ctrl;
  ComPtr<ICoreWebView2> web;
  std::string url;
  std::string pendingUrl;
  double zoom = 1.0;
  bool closed = false;
  bool fullscreen = false;
  int64_t blocked = 0;
  std::wstring scriptId;
  int scriptGen = 0;
};
std::map<int64_t, std::shared_ptr<Tab>> g_tabs;

template <class T>
ComPtr<T> QueryTo(IUnknown* unk, const IID& iid) {
  T* p = nullptr;
  if (unk && SUCCEEDED(unk->QueryInterface(iid, (void**)&p)) && p)
    return ComPtr<T>(p);
  return ComPtr<T>();
}
std::shared_ptr<Tab> FindTab(int64_t id) {
  auto it = g_tabs.find(id);
  return it == g_tabs.end() ? nullptr : it->second;
}

// ---------------------------------------------------------------- bridge UI
Json ListInfoJson() {
  Json j = Json::MakeObj();
  j.Set("count", Json::MakeNum((double)g_listInfo.count));
  j.Set("updated", Json::MakeNum((double)g_listInfo.updated));
  j.Set("source", Json::MakeStr(g_listInfo.source));
  return j;
}
void PostToUiRaw(const std::wstring& json) {
  if (g_ui) g_ui->PostWebMessageAsJson(json.c_str());
}
void SendToUi(const Json& msg) {
  std::wstring w = Utf8ToWide(ToJson(msg));
  if (!g_ui || !g_uiReady) {
    g_uiQueue.push_back(std::move(w));
    return;
  }
  PostToUiRaw(w);
}
void SendShortcut(const char* action) {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("shortcut"));
  m.Set("action", Json::MakeStr(action));
  SendToUi(m);
}
std::string SourceOf(ICoreWebView2* web) {
  if (!web) return std::string();
  LPWSTR p = nullptr;
  if (SUCCEEDED(web->get_Source(&p))) return TakeCoString(p);
  return std::string();
}
std::string TitleOf(ICoreWebView2* web) {
  if (!web) return std::string();
  LPWSTR p = nullptr;
  if (SUCCEEDED(web->get_DocumentTitle(&p))) return TakeCoString(p);
  return std::string();
}
void AddNavState(Json& m, ICoreWebView2* web) {
  BOOL back = FALSE, fwd = FALSE;
  if (web) {
    web->get_CanGoBack(&back);
    web->get_CanGoForward(&fwd);
  }
  m.Set("canBack", Json::MakeBool(back != FALSE));
  m.Set("canForward", Json::MakeBool(fwd != FALSE));
}
Json TabEventBase(int64_t id, const char* event) {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("tab-event"));
  m.Set("id", Json::MakeNum((double)id));
  m.Set("event", Json::MakeStr(event));
  return m;
}

// -------------------------------------------------------------------- layout
double DpiScale() {
  typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
  static GetDpiForWindowFn fn = (GetDpiForWindowFn)GetProcAddress(
      GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
  UINT dpi = (fn && g_hwnd) ? fn(g_hwnd) : 96;
  return dpi ? dpi / 96.0 : 1.0;
}
// Contenitori HWND separati per UI e per ogni scheda: i controller
// WebView2 sono finestre figlie del contenitore, cosi' z-order,
// visibilita' e bounds del contenuto sono sotto il nostro controllo
// esplicito (prima UI e schede condividevano lo stesso HWND padre e
// la UI a tutto schermo restava sopra il contenuto delle schede:
// navigazione ok, pagina invisibile).
LRESULT CALLBACK ContainerProc(HWND hwnd, UINT msg, WPARAM wParam,
                               LPARAM lParam) {
  if (msg == WM_ERASEBKGND) {
    RECT r;
    GetClientRect(hwnd, &r);
    HBRUSH brush = CreateSolidBrush(RGB(0x20, 0x21, 0x24));
    FillRect((HDC)wParam, &r, brush);
    DeleteObject(brush);
    return 1;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
HWND CreateContainer() {
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = ContainerProc;
    wc.hInstance = g_instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = CreateSolidBrush(RGB(0x20, 0x21, 0x24));
    wc.lpszClassName = L"FraBrowserContainer";
    RegisterClassW(&wc);
    registered = true;
  }
  RECT client{};
  if (g_hwnd) GetClientRect(g_hwnd, &client);
  HWND h = CreateWindowExW(
      0, L"FraBrowserContainer", nullptr,
      WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0,
      std::max(1L, client.right), std::max(1L, client.bottom), g_hwnd,
      nullptr, g_instance, nullptr);
  if (!h)
    LogLine("CreateContainer FALLITA, GetLastError=" +
            std::to_string(GetLastError()));
  return h;
}
// Rettangolo contenuto sotto la toolbar, con fallback se il layout
// inviato dalla UI non e' ancora arrivato o e' implausibile.
RECT ContentRect(int cw, int ch, bool fullscreen) {
  if (fullscreen) return RECT{0, 0, cw, ch};
  const double dpr = DpiScale();
  double topCss = g_layoutTop;
  if (topCss < 40 || topCss > 300) topCss = 90;  // tabs+toolbar
  int top = (int)std::lround(topCss * dpr);
  top = std::max(0, std::min(top, std::max(0, ch - 50)));
  int panel = (int)std::lround(g_layoutPanel * dpr);
  panel = std::max(0, std::min(panel, std::max(0, cw - 200)));
  return RECT{0, top, std::max(0, cw - panel), ch};
}
void LayoutTabs() {
  if (!g_hwnd) return;
  RECT client{};
  GetClientRect(g_hwnd, &client);
  const int cw = client.right - client.left;
  const int ch = client.bottom - client.top;
  if (cw <= 0 || ch <= 0) return;
  if (g_uiContainer)
    SetWindowPos(g_uiContainer, nullptr, 0, 0, cw, ch,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  if (g_uiCtrl) {
    RECT r{0, 0, cw, ch};
    g_uiCtrl->put_Bounds(r);
    g_uiCtrl->NotifyParentWindowPositionChanged();
  }
  bool hasActiveWeb = false;
  RECT activeRect{};
  for (auto& kv : g_tabs) {
    Tab& t = *kv.second;
    const bool active = (t.id == g_activeTabId);
    if (active) {
      hasActiveWeb = true;
      activeRect = ContentRect(cw, ch, t.fullscreen);
      const int w = std::max(0L, activeRect.right - activeRect.left);
      const int h = std::max(0L, activeRect.bottom - activeRect.top);
      if (t.container)
        SetWindowPos(t.container, HWND_TOP, activeRect.left, activeRect.top,
                     w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
      if (t.ctrl) {
        RECT r{0, 0, w, h};
        t.ctrl->put_Bounds(r);
        t.ctrl->put_IsVisible(TRUE);
        t.ctrl->NotifyParentWindowPositionChanged();
      }
    } else {
      if (t.ctrl) {
        t.ctrl->put_IsVisible(FALSE);
        t.ctrl->NotifyParentWindowPositionChanged();
      }
      if (t.container) ShowWindow(t.container, SW_HIDE);
    }
  }
  if (!hasActiveWeb && g_uiContainer)
    SetWindowPos(g_uiContainer, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  static std::string lastLog;
  std::string line =
      "Layout: client=" + std::to_string(cw) + "x" + std::to_string(ch) +
      " topCss=" + std::to_string((int)g_layoutTop) +
      " panelCss=" + std::to_string((int)g_layoutPanel) +
      " activeTab=" + std::to_string((long long)g_activeTabId) +
      " rect=" + std::to_string(activeRect.left) + "," +
      std::to_string(activeRect.top) + "-" +
      std::to_string(activeRect.right) + "," +
      std::to_string(activeRect.bottom) +
      " tabs=" + std::to_string(g_tabs.size());
  if (line != lastLog) {
    lastLog = line;
    LogLine(line);
  }
}
void ActivateTab(int64_t id) {
  g_activeTabId = id;
  LayoutTabs();
  std::shared_ptr<Tab> t = FindTab(id);
  if (t && t->ctrl)
    t->ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
  else if (id == 0 && g_uiCtrl)
    g_uiCtrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

// ------------------------------------------------------------- script Shields
void InjectShields(const std::shared_ptr<Tab>& tab) {
  if (!tab || !tab->web) return;
  if (!tab->scriptId.empty()) {
    tab->web->RemoveScriptToExecuteOnDocumentCreated(tab->scriptId.c_str());
    tab->scriptId.clear();
  }
  const int gen = ++tab->scriptGen;
  const int64_t id = tab->id;
  std::wstring script = ShieldsScript();
  auto* h = MakeHandler<AddScriptHandler>(
      [id, gen](HRESULT hr, LPCWSTR scriptId) -> HRESULT {
        std::shared_ptr<Tab> t = FindTab(id);
        if (t && t->scriptGen == gen && SUCCEEDED(hr) && scriptId)
          t->scriptId = scriptId;
        return S_OK;
      });
  tab->web->AddScriptToExecuteOnDocumentCreated(script.c_str(), h);
  ReleaseHandler(h);
}
void ReinjectShieldsAll() {
  for (auto& kv : g_tabs) InjectShields(kv.second);
}

// --------------------------------------------------------- handler condivisi
HRESULT OnAccelerator(ICoreWebView2AcceleratorKeyPressedEventArgs* args) {
  COREWEBVIEW2_KEY_EVENT_KIND kind;
  UINT vk = 0;
  if (!args || FAILED(args->get_KeyEventKind(&kind)) ||
      kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN)
    return S_OK;
  if (FAILED(args->get_VirtualKey(&vk))) return S_OK;
  const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
  if (!ctrl || alt) return S_OK;
  const char* action = nullptr;
  switch (vk) {
    case 'T': action = "new-tab"; break;
    case 'W': action = "close-tab"; break;
    case 'L': action = "focus-address"; break;
    case 'R': action = "reload"; break;
    case 'D': action = "bookmark"; break;
    default: return S_OK;
  }
  args->put_Handled(TRUE);
  SendShortcut(action);
  return S_OK;
}
void AttachAccelerator(ICoreWebView2Controller* ctrl) {
  if (!ctrl) return;
  auto* h = MakeHandler<AcceleratorHandler>(
      [](ICoreWebView2Controller*,
         ICoreWebView2AcceleratorKeyPressedEventArgs* a) -> HRESULT {
        return OnAccelerator(a);
      });
  EventRegistrationToken tok{};
  ctrl->add_AcceleratorKeyPressed(h, &tok);
  ReleaseHandler(h);
}
void ConfigureWebView(ICoreWebView2* web, bool isUi) {
  ComPtr<ICoreWebView2Settings> settings;
  if (SUCCEEDED(web->get_Settings(settings.Out())) && settings) {
    settings->put_IsStatusBarEnabled(FALSE);
    settings->put_IsWebMessageEnabled(isUi ? TRUE : FALSE);
    settings->put_AreHostObjectsAllowed(FALSE);
  }
  ComPtr<ICoreWebView2_3> web3 = QueryTo<ICoreWebView2_3>(web, IID_ICoreWebView2_3);
  if (web3)
    web3->SetVirtualHostNameToFolderMapping(
        L"frabrowser.local", g_uiDir.c_str(),
        COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
}

// Risposta sintetica (403 vuoto / redirect 307) tramite environment.
void SetSyntheticResponse(ICoreWebView2WebResourceRequestedEventArgs* args,
                          int status, const wchar_t* reason,
                          const std::wstring& headers) {
  if (!g_env) return;
  ComPtr<ICoreWebView2WebResourceResponse> resp;
  if (SUCCEEDED(g_env->CreateWebResourceResponse(nullptr, status, reason,
                                                 headers.c_str(), resp.Out())) &&
      resp)
    args->put_Response(resp.Get());
}

// Handler Shields su ogni richiesta della scheda. Nota: l'header Set-Cookie
// delle risposte non e' rimovibile in WebView2 (headers read-only): qui si
// blocca solo l'invio del Cookie cross-site, come dichiarato in LEGGIMI.
HRESULT OnWebResource(int64_t tabId, ICoreWebView2* sender,
                      ICoreWebView2WebResourceRequestedEventArgs* args) {
  std::shared_ptr<Tab> tab = FindTab(tabId);
  if (!tab || !args) return S_OK;
  ComPtr<ICoreWebView2WebResourceRequest> req;
  if (FAILED(args->get_Request(req.Out())) || !req) return S_OK;
  LPWSTR uriP = nullptr;
  if (FAILED(req->get_Uri(&uriP))) return S_OK;
  const std::string url = TakeCoString(uriP);
  COREWEBVIEW2_WEB_RESOURCE_CONTEXT ctx = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
  args->get_ResourceContext(&ctx);
  const bool isDocument = (ctx == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
  if (isDocument) tab->blocked = 0;
  const bool isHttp = StartsWith(url, "http://");
  const bool isHttps = StartsWith(url, "https://");
  if (!isHttp && !isHttps) return S_OK;
  const std::string host = HostOf(url);

  // Upgrade HTTPS con anti-loop (documento e subresource).
  if (isHttp && g_settings.httpsUpgrade && !IsLocalHost(host)) {
    const ULONGLONG now = GetTickCount64();
    auto it = g_upgradedRecently.find(url);
    if (it == g_upgradedRecently.end() || now - it->second > 10000) {
      if (g_upgradedRecently.size() > 500) g_upgradedRecently.clear();
      g_upgradedRecently[url] = now;
      std::wstring headers =
          L"Location: " + Utf8ToWide("https://" + url.substr(7)) + L"\r\n";
      SetSyntheticResponse(args, 307, L"Temporary Redirect", headers);
      return S_OK;
    }
  }
  if (isDocument || !g_settings.adblock) return S_OK;

  const std::string pageHost = HostOf(SourceOf(sender));
  if (pageHost == "frabrowser.local" || IsWhitelisted(pageHost)) return S_OK;

  bool block = SuffixMatch(host, g_blockedDomains);
  if (!block && g_settings.aggressive && host != pageHost)
    block = AggressiveMatch(ToLower(url));
  if (block) {
    SetSyntheticResponse(args, 403, L"Forbidden", L"");
    ++tab->blocked;
    ++g_adblockTotal;
    Json m = TabEventBase(tabId, "blocked");
    m.Set("count", Json::MakeNum((double)tab->blocked));
    m.Set("total", Json::MakeNum((double)g_adblockTotal));
    SendToUi(m);
    return S_OK;
  }

  // Cookie di terze parti: rimuovi l'header Cookie in uscita cross-site.
  if (g_settings.blockThirdPartyCookies && !host.empty() && !pageHost.empty() &&
      Registrable(host) != Registrable(pageHost)) {
    ComPtr<ICoreWebView2HttpRequestHeaders> headers;
    if (SUCCEEDED(req->get_Headers(headers.Out())) && headers)
      headers->RemoveHeader(L"Cookie");
  }
  return S_OK;
}

std::wstring UniqueDownloadPath(const std::wstring& suggested) {
  std::wstring name = suggested;
  size_t slash = name.find_last_of(L"\\/");
  if (slash != std::wstring::npos) name = name.substr(slash + 1);
  for (wchar_t& c : name)
    if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
  if (name.empty() || name == L"." || name == L"..") name = L"download";
  EnsureDir(g_downloadDir);
  std::wstring stem = name, ext;
  size_t dot = name.find_last_of(L'.');
  if (dot != std::wstring::npos && dot > 0) {
    stem = name.substr(0, dot);
    ext = name.substr(dot);
  }
  std::wstring candidate = g_downloadDir + L"\\" + name;
  for (int i = 1; FileExists(candidate) && i < 10000; ++i) {
    candidate = g_downloadDir + L"\\" + stem + L" (" + std::to_wstring(i) +
                L")" + ext;
  }
  return candidate;
}
HRESULT OnDownloadStarting(ICoreWebView2DownloadStartingEventArgs* args) {
  if (!args) return S_OK;
  LPWSTR pathP = nullptr;
  std::wstring suggested;
  if (SUCCEEDED(args->get_ResultFilePath(&pathP)) && pathP) {
    suggested = pathP;
    CoTaskMemFree(pathP);
  }
  if (suggested.empty()) {
    ComPtr<ICoreWebView2DownloadOperation> op;
    if (SUCCEEDED(args->get_DownloadOperation(op.Out())) && op) {
      LPWSTR uriP = nullptr;
      if (SUCCEEDED(op->get_Uri(&uriP))) {
        std::string uri = TakeCoString(uriP);
        size_t q = uri.find_first_of("?#");
        if (q != std::string::npos) uri = uri.substr(0, q);
        size_t s = uri.find_last_of('/');
        if (s != std::string::npos && s + 1 < uri.size())
          suggested = Utf8ToWide(uri.substr(s + 1));
      }
    }
  }
  args->put_ResultFilePath(UniqueDownloadPath(suggested).c_str());
  args->put_Handled(TRUE);
  return S_OK;
}

void ApplyTabZoom(const std::shared_ptr<Tab>& tab);
// Eventi di una scheda verso la UI.
void AttachTabEvents(const std::shared_ptr<Tab>& tab) {
  const int64_t id = tab->id;
  ICoreWebView2* web = tab->web.Get();
  EventRegistrationToken tok{};

  {
    auto* h = MakeHandler<NavStartingHandler>(
        [id](ICoreWebView2* sender,
             ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
          LPWSTR uriP = nullptr;
          std::string url;
          if (a && SUCCEEDED(a->get_Uri(&uriP))) url = TakeCoString(uriP);
          std::shared_ptr<Tab> t = FindTab(id);
          if (t && !url.empty()) t->url = url;
          Json m = TabEventBase(id, "loading");
          m.Set("url", Json::MakeStr(url));
          AddNavState(m, sender);
          SendToUi(m);
          return S_OK;
        });
    web->add_NavigationStarting(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<SourceChangedHandler>(
        [id](ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
          std::string url = SourceOf(sender);
          std::shared_ptr<Tab> t = FindTab(id);
          if (t && !url.empty()) t->url = url;
          ApplyTabZoom(t);
          Json m = TabEventBase(id, "url");
          m.Set("url", Json::MakeStr(url));
          AddNavState(m, sender);
          SendToUi(m);
          return S_OK;
        });
    web->add_SourceChanged(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<HistoryChangedHandler>(
        [id](ICoreWebView2* sender, IUnknown*) -> HRESULT {
          Json m = TabEventBase(id, "history");
          m.Set("url", Json::MakeStr(SourceOf(sender)));
          AddNavState(m, sender);
          SendToUi(m);
          return S_OK;
        });
    web->add_HistoryChanged(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<TitleChangedHandler>(
        [id](ICoreWebView2* sender, IUnknown*) -> HRESULT {
          Json m = TabEventBase(id, "title");
          m.Set("title", Json::MakeStr(TitleOf(sender)));
          m.Set("url", Json::MakeStr(SourceOf(sender)));
          SendToUi(m);
          return S_OK;
        });
    web->add_DocumentTitleChanged(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<NavCompletedHandler>(
        [id](ICoreWebView2* sender,
             ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT {
          BOOL navOk = FALSE;
          COREWEBVIEW2_WEB_ERROR_STATUS navErr =
              COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
          if (a) {
            a->get_IsSuccess(&navOk);
            a->get_WebErrorStatus(&navErr);
          }
          LogLine("tab NavigationCompleted id=" +
                  std::to_string((long long)id) +
                  " success=" + (navOk ? "si" : "NO") +
                  " webError=" + std::to_string((int)navErr) +
                  " url=" + SourceOf(sender));
          std::string url = SourceOf(sender);
          std::string title = TitleOf(sender);
          std::shared_ptr<Tab> t = FindTab(id);
          if (t && !url.empty()) t->url = url;
          Json m = TabEventBase(id, "loaded");
          m.Set("url", Json::MakeStr(url));
          m.Set("title", Json::MakeStr(title));
          AddNavState(m, sender);
          SendToUi(m);
          // Secondo evento url col titolo definitivo: la UI registra la
          // cronologia sull'evento url, cosi' il titolo non resta quello
          // della pagina precedente.
          Json u = TabEventBase(id, "url");
          u.Set("url", Json::MakeStr(url));
          u.Set("title", Json::MakeStr(title));
          AddNavState(u, sender);
          SendToUi(u);
          return S_OK;
        });
    web->add_NavigationCompleted(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<NewWindowHandler>(
        [id](ICoreWebView2*,
             ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
          LPWSTR uriP = nullptr;
          std::string url;
          if (a && SUCCEEDED(a->get_Uri(&uriP))) url = TakeCoString(uriP);
          if (a) a->put_Handled(TRUE);
          Json m = TabEventBase(id, "new-window");
          m.Set("url", Json::MakeStr(url));
          SendToUi(m);
          return S_OK;
        });
    web->add_NewWindowRequested(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<FullScreenHandler>(
        [id](ICoreWebView2* sender, IUnknown*) -> HRESULT {
          BOOL fs = FALSE;
          if (sender) sender->get_ContainsFullScreenElement(&fs);
          std::shared_ptr<Tab> t = FindTab(id);
          if (t) t->fullscreen = (fs != FALSE);
          if (id == g_activeTabId) LayoutTabs();
          Json m = TabEventBase(id, "fullscreen");
          m.Set("fullscreen", Json::MakeBool(fs != FALSE));
          SendToUi(m);
          return S_OK;
        });
    web->add_ContainsFullScreenElementChanged(h, &tok);
    ReleaseHandler(h);
  }
  {
    auto* h = MakeHandler<WebResourceHandler>(
        [id](ICoreWebView2* sender,
             ICoreWebView2WebResourceRequestedEventArgs* a) -> HRESULT {
          return OnWebResource(id, sender, a);
        });
    web->add_WebResourceRequested(h, &tok);
    ReleaseHandler(h);
    web->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
  }
  // Download (ICoreWebView2_4) e favicon (ICoreWebView2_15): se il runtime
  // e' troppo vecchio per l'interfaccia, la funzione degrada senza crash.
  if (ComPtr<ICoreWebView2_4> web4 =
          QueryTo<ICoreWebView2_4>(web, IID_ICoreWebView2_4)) {
    auto* h = MakeHandler<DownloadHandler>(
        [](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* a) -> HRESULT {
          return OnDownloadStarting(a);
        });
    web4->add_DownloadStarting(h, &tok);
    ReleaseHandler(h);
  }
  if (ComPtr<ICoreWebView2_15> web15 =
          QueryTo<ICoreWebView2_15>(web, IID_ICoreWebView2_15)) {
    auto* h = MakeHandler<FaviconHandler>(
        [id](ICoreWebView2* sender, IUnknown*) -> HRESULT {
          std::string favicon;
          if (ComPtr<ICoreWebView2_15> w15 =
                  QueryTo<ICoreWebView2_15>(sender, IID_ICoreWebView2_15)) {
            LPWSTR p = nullptr;
            if (SUCCEEDED(w15->get_FaviconUri(&p))) favicon = TakeCoString(p);
          }
          Json m = TabEventBase(id, "favicon");
          m.Set("favicon", Json::MakeStr(favicon));
          m.Set("url", Json::MakeStr(SourceOf(sender)));
          SendToUi(m);
          return S_OK;
        });
    web15->add_FaviconChanged(h, &tok);
    ReleaseHandler(h);
  }
}

void CreateTab(int64_t id, const std::string& url, double zoom) {
  if (id == 0 || !g_env) return;
  std::shared_ptr<Tab> existing = FindTab(id);
  if (existing) {
    existing->zoom = zoom;
    if (existing->ctrl && zoom > 0) existing->ctrl->put_ZoomFactor(zoom);
    if (existing->web && !url.empty())
      existing->web->Navigate(Utf8ToWide(url).c_str());
    else
      existing->pendingUrl = url;
    return;
  }
  std::shared_ptr<Tab> tab = std::make_shared<Tab>();
  tab->id = id;
  tab->url = url;
  tab->pendingUrl = url;
  tab->zoom = zoom > 0 ? zoom : 1.0;
  tab->container = CreateContainer();
  g_tabs[id] = tab;
  LogLine("tab-create id=" + std::to_string((long long)id) + " url=" + url +
          " container=" +
          std::to_string((unsigned long long)(uintptr_t)tab->container));
  auto* h = MakeHandler<CtrlCompletedHandler>(
      [tab](HRESULT hr, ICoreWebView2Controller* ctrl) -> HRESULT {
        LogLine("tab controller completato id=" +
                std::to_string((long long)tab->id) + " hr=" +
                WideToUtf8(HrHex(hr)) + " ctrl=" + (ctrl ? "si" : "no"));
        if (FAILED(hr) || !ctrl || tab->closed) {
          if (ctrl && tab->closed) ctrl->Close();
          if (FindTab(tab->id) == tab) g_tabs.erase(tab->id);
          return S_OK;
        }
        tab->ctrl = ComPtr<ICoreWebView2Controller>(ctrl);
        ctrl->AddRef();  // ComPtr non fa AddRef nel costruttore da puntatore
        ComPtr<ICoreWebView2> web;
        if (FAILED(ctrl->get_CoreWebView2(web.Out())) || !web) {
          g_tabs.erase(tab->id);
          return S_OK;
        }
        tab->web = web;
        ConfigureWebView(web.Get(), false);
        AttachTabEvents(tab);
        AttachAccelerator(ctrl);
        if (tab->zoom > 0) ctrl->put_ZoomFactor(tab->zoom);
        InjectShields(tab);
        LayoutTabs();
        std::string target = tab->pendingUrl.empty()
                                 ? "https://frabrowser.local/newtab.html"
                                 : tab->pendingUrl;
        tab->pendingUrl.clear();
        HRESULT navHr = web->Navigate(Utf8ToWide(target).c_str());
        LogLine("tab Navigate id=" + std::to_string((long long)tab->id) +
                " target=" + target + " hr=" + WideToUtf8(HrHex(navHr)));
        if (tab->id == g_activeTabId)
          ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return S_OK;
      });
  g_env->CreateCoreWebView2Controller(
      tab->container ? tab->container : g_hwnd, h);
  ReleaseHandler(h);
}
void CloseTab(int64_t id) {
  std::shared_ptr<Tab> tab = FindTab(id);
  if (!tab) return;
  tab->closed = true;
  g_tabs.erase(id);
  if (g_activeTabId == id) g_activeTabId = 0;
  if (tab->ctrl) tab->ctrl->Close();
  tab->web.Reset();
  tab->ctrl.Reset();
  if (tab->container) {
    DestroyWindow(tab->container);
    tab->container = nullptr;
  }
  LogLine("tab-close id=" + std::to_string((long long)id));
  LayoutTabs();
}
void ApplyTabZoom(const std::shared_ptr<Tab>& tab) {
  if (!tab || !tab->ctrl || tab->zoom <= 0) return;
  double current = 0;
  if (SUCCEEDED(tab->ctrl->get_ZoomFactor(&current)) &&
      std::fabs(current - tab->zoom) > 0.001)
    tab->ctrl->put_ZoomFactor(tab->zoom);
}
void NavigateTab(int64_t id, const std::string& url) {
  std::shared_ptr<Tab> tab = FindTab(id);
  if (!tab || url.empty()) return;
  tab->url = url;
  LogLine("tab-navigate id=" + std::to_string((long long)id) + " url=" + url +
          " web=" + (tab->web ? "si" : "in attesa controller"));
  if (tab->web)
    tab->web->Navigate(Utf8ToWide(url).c_str());
  else
    tab->pendingUrl = url;
}

// --------------------------------------------------------------------- liste
void LoadListCache() {
  g_blockedDomains = BuiltinSet();
  g_listInfo.count = (int64_t)g_blockedDomains.size();
  g_listInfo.updated = 0;
  g_listInfo.source = "incorporata";
  std::string content;
  if (!ReadFileBytes(g_listCache, content)) return;
  Json cache;
  if (!ParseJson(content, cache)) return;
  const Json* domains = cache.Find("domains");
  if (!domains || domains->type != Json::Arr || domains->arr.empty()) return;
  for (const Json& d : domains->arr)
    if (d.type == Json::Str && !d.str.empty())
      g_blockedDomains.insert(ToLower(d.str));
  g_listInfo.count = (int64_t)g_blockedDomains.size();
  g_listInfo.updated = (int64_t)cache.GetNum("updated", 0);
  g_listInfo.source = "EasyList + EasyPrivacy (cache)";
}
// Riga EasyList "||dominio^..." -> dominio, come parseLine di main.js.
void ParseListLine(const std::string& raw, std::unordered_set<std::string>& set) {
  size_t b = raw.find_first_not_of(" \t\r");
  if (b == std::string::npos) return;
  size_t e = raw.find_last_not_of(" \t\r");
  std::string line = ToLower(raw.substr(b, e - b + 1));
  if (!StartsWith(line, "||")) return;
  size_t i = 2;
  while (i < line.size() &&
         ((line[i] >= 'a' && line[i] <= 'z') ||
          (line[i] >= '0' && line[i] <= '9') || line[i] == '.' ||
          line[i] == '-'))
    ++i;
  if (i >= line.size() || line[i] != '^' || i <= 2) return;
  std::string domain = line.substr(2, i - 2);
  size_t lastDot = domain.rfind('.');
  if (lastDot == std::string::npos || lastDot == 0) return;
  std::string tld = domain.substr(lastDot + 1);
  if (tld.size() < 2) return;
  for (char c : tld)
    if (c < 'a' || c > 'z') return;
  if (domain.front() == '.' || domain.front() == '-' ||
      domain.find("..") != std::string::npos)
    return;
  set.insert(domain);
}
bool FetchList(const wchar_t* host, const wchar_t* path,
               std::unordered_set<std::string>& set, std::string& error) {
  HINTERNET session = WinHttpOpen(L"FraBrowser/2.1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) { error = "WinHTTP non disponibile"; return false; }
  WinHttpSetTimeouts(session, 20000, 20000, 20000, 20000);
  HINTERNET conn = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(conn, L"GET", path, nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE)
                       : nullptr;
  bool ok = false;
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, statusSize = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
      error = "HTTP " + std::to_string(status);
    } else {
      ok = true;
      std::string rest;
      size_t total = 0;
      char buf[65536];
      DWORD got = 0;
      while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
        total += got;
        if (total > 30u * 1024 * 1024) {
          error = "lista troppo grande";
          ok = false;
          break;
        }
        rest.append(buf, got);
        size_t nl;
        while ((nl = rest.find('\n')) != std::string::npos) {
          ParseListLine(rest.substr(0, nl), set);
          rest.erase(0, nl + 1);
        }
      }
      if (ok && !rest.empty()) ParseListLine(rest, set);
    }
  } else {
    error = "rete non raggiungibile";
  }
  if (req) WinHttpCloseHandle(req);
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(session);
  return ok;
}
struct ListsResult {
  bool ok = false;
  std::string error;
  std::unordered_set<std::string> domains;
  int64_t updated = 0;
};
std::mutex g_listsMutex;
std::vector<int64_t> g_pendingListReqIds;
void StartListUpdate(bool force, bool hasReq, int64_t reqId) {
  if (g_updatingLists.load()) {
    if (hasReq) {
      std::lock_guard<std::mutex> lock(g_listsMutex);
      g_pendingListReqIds.push_back(reqId);
    }
    return;
  }
  if (!force && g_listInfo.updated &&
      NowMs() - g_listInfo.updated < 24LL * 3600 * 1000)
    return;
  g_updatingLists.store(true);
  if (hasReq) {
    std::lock_guard<std::mutex> lock(g_listsMutex);
    g_pendingListReqIds.push_back(reqId);
  }
  std::thread([]() {
    ListsResult* result = new ListsResult();
    std::unordered_set<std::string> set = BuiltinSet();
    std::string error;
    bool ok = FetchList(L"easylist.to", L"/easylist/easylist.txt", set, error) &&
              FetchList(L"easylist.to", L"/easylist/easyprivacy.txt", set, error);
    if (ok && set.size() < 1000) {
      ok = false;
      error = "liste troppo piccole";
    }
    result->ok = ok;
    result->error = error;
    if (ok) {
      result->updated = NowMs();
      result->domains = set;
      // Cache su disco: solo domini non builtin, come la versione Electron.
      std::unordered_set<std::string> builtin = BuiltinSet();
      Json cache = Json::MakeObj();
      cache.Set("updated", Json::MakeNum((double)result->updated));
      Json domains = Json::MakeArr();
      domains.arr.reserve(set.size());
      for (const std::string& d : set)
        if (!builtin.count(d)) domains.arr.push_back(Json::MakeStr(d));
      cache.Set("domains", std::move(domains));
      WriteFileAtomic(g_listCache, ToJson(cache));
    }
    if (!g_hwnd || !PostMessageW(g_hwnd, WM_APP_LISTS_DONE, 0,
                                 (LPARAM)result)) {
      delete result;
      g_updatingLists.store(false);
    }
  }).detach();
}
void OnListsDone(ListsResult* result) {
  g_updatingLists.store(false);
  std::vector<int64_t> reqIds;
  {
    std::lock_guard<std::mutex> lock(g_listsMutex);
    reqIds.swap(g_pendingListReqIds);
  }
  if (result->ok) {
    g_blockedDomains = std::move(result->domains);
    g_listInfo.count = (int64_t)g_blockedDomains.size();
    g_listInfo.updated = result->updated;
    g_listInfo.source = "EasyList + EasyPrivacy";
  }
  if (reqIds.empty()) {
    if (result->ok) {
      Json m = Json::MakeObj();
      m.Set("type", Json::MakeStr("shields-info"));
      m.Set("total", Json::MakeNum((double)g_adblockTotal));
      m.Set("listInfo", ListInfoJson());
      SendToUi(m);
    }
  } else {
    for (int64_t reqId : reqIds) {
      Json m = Json::MakeObj();
      m.Set("type", Json::MakeStr("lists-updated"));
      m.Set("reqId", Json::MakeNum((double)reqId));
      m.Set("ok", Json::MakeBool(result->ok));
      if (!result->ok) m.Set("error", Json::MakeStr(result->error));
      m.Set("listInfo", ListInfoJson());
      SendToUi(m);
    }
  }
  delete result;
}

// --------------------------------------------------------------- clear-data
void SendClearDone(int64_t reqId, bool ok, const std::vector<std::string>& done,
                   const std::string& error) {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("clear-done"));
  m.Set("reqId", Json::MakeNum((double)reqId));
  m.Set("ok", Json::MakeBool(ok));
  Json arr = Json::MakeArr();
  for (const std::string& d : done) arr.arr.push_back(Json::MakeStr(d));
  m.Set("done", std::move(arr));
  if (!ok && !error.empty()) m.Set("error", Json::MakeStr(error));
  SendToUi(m);
}
void ClearData(bool history, bool bookmarks, bool cookies, int64_t reqId) {
  std::vector<std::string> done;
  if (history) done.push_back("cronologia");
  if (bookmarks) done.push_back("preferiti");
  if (!cookies) {
    SendClearDone(reqId, true, done, "");
    return;
  }
  done.push_back("cookie e cache");
  ComPtr<ICoreWebView2_13> web13 =
      g_ui ? QueryTo<ICoreWebView2_13>(g_ui.Get(), IID_ICoreWebView2_13)
           : ComPtr<ICoreWebView2_13>();
  ComPtr<ICoreWebView2Profile> profile;
  if (web13) web13->get_Profile(profile.Out());
  ComPtr<ICoreWebView2Profile2> profile2 =
      profile ? QueryTo<ICoreWebView2Profile2>(profile.Get(),
                                               IID_ICoreWebView2Profile2)
              : ComPtr<ICoreWebView2Profile2>();
  if (!profile2) {
    SendClearDone(reqId, false, done,
                  "profilo WebView2 non disponibile per cookie e cache");
    return;
  }
  const COREWEBVIEW2_BROWSING_DATA_KINDS kinds =
      (COREWEBVIEW2_BROWSING_DATA_KINDS)(
          COREWEBVIEW2_BROWSING_DATA_KINDS_COOKIES |
          COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE |
          COREWEBVIEW2_BROWSING_DATA_KINDS_LOCAL_STORAGE |
          COREWEBVIEW2_BROWSING_DATA_KINDS_INDEXED_DB |
          COREWEBVIEW2_BROWSING_DATA_KINDS_WEB_SQL |
          COREWEBVIEW2_BROWSING_DATA_KINDS_CACHE_STORAGE |
          COREWEBVIEW2_BROWSING_DATA_KINDS_SERVICE_WORKERS);
  auto* h = MakeHandler<ClearDataHandler>(
      [reqId, done](HRESULT hr) -> HRESULT {
        SendClearDone(reqId, SUCCEEDED(hr), done,
                      SUCCEEDED(hr) ? "" : "cancellazione cookie e cache fallita");
        return S_OK;
      });
  HRESULT hr = profile2->ClearBrowsingData(kinds, h);
  ReleaseHandler(h);
  if (FAILED(hr))
    SendClearDone(reqId, false, done, "cancellazione cookie e cache fallita");
}

// ------------------------------------------------------------ bridge in arrivo
void SendInit() {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("init"));
  std::string content;
  Json data;
  if (ReadFileBytes(g_dataFile, content) && ParseJson(content, data) &&
      data.type == Json::Obj)
    m.Set("data", std::move(data));
  else
    m.Set("data", Json());
  m.Set("downloadPath", Json::MakeStr(WideToUtf8(g_downloadDir)));
  m.Set("version", Json::MakeStr(kAppVersion));
  m.Set("webview2Version", Json::MakeStr(g_webview2Version));
  m.Set("listInfo", ListInfoJson());
  PostToUiRaw(Utf8ToWide(ToJson(m)));
}
void Relaunch() {
  wchar_t exePath[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return;
  std::wstring cmd = L"\"" + std::wstring(exePath) + L"\" --fb-relaunch";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(exePath, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr,
                     nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
  }
}

// ------------------------------------------------------------- updater GitHub
// Controllo su GitHub Releases (superonepro/FraBrowser), download asset
// FraBrowser-Windows.zip, estrazione FraBrowser.exe, sostituzione sicura
// dell'exe corrente (.old di backup) e riavvio. Mai installare senza
// conferma esplicita dalla UI: il controllo automatico si limita a
// segnalare la disponibilita'.
struct UpdateState {
  std::string state = "idle";  // idle/checking/uptodate/available/
                               // downloading/installing/error
  std::string latest;
  std::string assetUrl;
  int64_t assetSize = 0;
  int progress = 0;
  std::string message;
  bool manual = false;
};
UpdateState g_update;
std::mutex g_updateMutex;
std::atomic<bool> g_updateBusy{false};

struct UpdateEvent {
  Json msg;
  bool relaunch = false;
};
void PostUpdateEvent(Json msg, bool relaunch = false) {
  UpdateEvent* ev = new UpdateEvent();
  ev->msg = std::move(msg);
  ev->relaunch = relaunch;
  if (!g_hwnd || !PostMessageW(g_hwnd, WM_APP_UPDATE, 0, (LPARAM)ev)) {
    // Finestra non ancora pronta: accoda come messaggio UI normale.
    SendToUi(ev->msg);
    delete ev;
  }
}
Json UpdateStatusJson(const UpdateState& st) {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("update-status"));
  m.Set("state", Json::MakeStr(st.state));
  m.Set("current", Json::MakeStr(kAppVersion));
  m.Set("latest", Json::MakeStr(st.latest));
  m.Set("progress", Json::MakeNum(st.progress));
  m.Set("message", Json::MakeStr(st.message));
  m.Set("manual", Json::MakeBool(st.manual));
  return m;
}
void SetUpdateState(const std::string& state, const std::string& message,
                    int progress = -1, bool relaunch = false) {
  UpdateState copy;
  {
    std::lock_guard<std::mutex> lock(g_updateMutex);
    g_update.state = state;
    g_update.message = message;
    if (progress >= 0) g_update.progress = progress;
    copy = g_update;
  }
  LogLine("Updater: " + state +
          (copy.latest.empty() ? "" : " latest=" + copy.latest) +
          (progress >= 0 ? " progress=" + std::to_string(progress) + "%" : "") +
          (message.empty() ? "" : " - " + message));
  PostUpdateEvent(UpdateStatusJson(copy), relaunch);
}
void OnUpdateMessage(UpdateEvent* ev) {
  if (!ev) return;
  SendToUi(ev->msg);
  bool relaunch = ev->relaunch;
  delete ev;
  if (relaunch) Relaunch();
}

std::vector<int> ParseVersion(const std::string& raw) {
  std::string v = raw;
  if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v = v.substr(1);
  std::vector<int> parts;
  size_t i = 0;
  while (i < v.size()) {
    size_t j = v.find('.', i);
    std::string part = v.substr(i, j == std::string::npos ? std::string::npos
                                                           : j - i);
    // Tronca suffissi tipo -beta.
    size_t dash = part.find('-');
    if (dash != std::string::npos) part = part.substr(0, dash);
    if (part.empty()) return {};
    for (char c : part)
      if (c < '0' || c > '9') return {};
    parts.push_back(std::stoi(part));
    if (j == std::string::npos) break;
    i = j + 1;
  }
  while (parts.size() < 3) parts.push_back(0);
  return parts;
}
int CompareVersions(const std::string& a, const std::string& b) {
  std::vector<int> va = ParseVersion(a), vb = ParseVersion(b);
  if (va.empty() || vb.empty()) return 0;
  size_t n = std::max(va.size(), vb.size());
  for (size_t i = 0; i < n; ++i) {
    int x = i < va.size() ? va[i] : 0;
    int y = i < vb.size() ? vb[i] : 0;
    if (x != y) return x > y ? 1 : -1;
  }
  return 0;
}

struct HttpsResult {
  bool ok = false;
  int status = 0;
  std::string body;
  std::string error;
};
// GET HTTPS con redirect (asset GitHub -> storage), limite dimensione e
// callback progresso (byte scaricati, totale da Content-Length o 0).
HttpsResult DownloadHttps(const std::string& url, size_t maxBytes,
                          const std::function<void(size_t, size_t)>& progress) {
  HttpsResult result;
  if (!StartsWith(url, "https://")) {
    result.error = "URL non HTTPS rifiutato";
    return result;
  }
  std::string rest = url.substr(8);
  size_t slash = rest.find('/');
  std::string host = slash == std::string::npos ? rest : rest.substr(0, slash);
  std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
  if (host.empty()) {
    result.error = "URL aggiornamento non valido";
    return result;
  }
  HINTERNET session = WinHttpOpen(
      L"FraBrowser/2.1.0 (+https://github.com/superonepro/FraBrowser)",
      WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
      WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    result.error = "WinHTTP non disponibile";
    return result;
  }
  WinHttpSetTimeouts(session, 20000, 20000, 20000, 60000);
  DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
  WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy,
                   sizeof(redirectPolicy));
  HINTERNET conn =
      WinHttpConnect(session, Utf8ToWide(host).c_str(),
                     INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(
                             conn, L"GET", Utf8ToWide(path).c_str(), nullptr,
                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             WINHTTP_FLAG_SECURE)
                       : nullptr;
  const wchar_t* headers =
      L"Accept: application/vnd.github+json\r\n"
      L"X-GitHub-Api-Version: 2022-11-28\r\n";
  if (req && WinHttpSendRequest(req, headers, (DWORD)-1,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, statusSize = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    result.status = (int)status;
    DWORD64 contentLength = 0;
    DWORD clSize = sizeof(contentLength);
    WinHttpQueryHeaders(req,
                        WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                        WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &clSize,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
      result.error = "HTTP " + std::to_string(status);
      if (status == 404)
        result.error +=
            " (repo o release non trovati: serve una release pubblica "
            "superonepro/FraBrowser)";
      else if (status == 403)
        result.error += " (limite GitHub API o accesso negato)";
    } else {
      result.ok = true;
      char buf[65536];
      DWORD got = 0;
      size_t total = 0;
      while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
        total += got;
        if (total > maxBytes) {
          result.ok = false;
          result.error = "download troppo grande";
          result.body.clear();
          break;
        }
        result.body.append(buf, got);
        if (progress) progress(total, (size_t)contentLength);
      }
      if (result.ok && contentLength && total < contentLength) {
        result.ok = false;
        result.error = "download interrotto";
        result.body.clear();
      }
    }
  } else {
    result.error = "rete non raggiungibile (GetLastError=" +
                   std::to_string(GetLastError()) + ")";
  }
  if (req) WinHttpCloseHandle(req);
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(session);
  return result;
}

void StartUpdateCheck(bool manual) {
  if (g_updateBusy.exchange(true)) {
    LogLine("Updater: controllo gia in corso, ignorato");
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_updateMutex);
    g_update.manual = manual;
    g_update.progress = 0;
  }
  SetUpdateState("checking", "Controllo aggiornamenti su GitHub…", 0);
  std::thread([manual]() {
    const std::string api =
        "https://api.github.com/repos/superonepro/FraBrowser/releases/latest";
    HttpsResult res = DownloadHttps(api, 2u * 1024 * 1024, nullptr);
    if (!res.ok) {
      SetUpdateState("error",
                     "Controllo aggiornamenti fallito: " + res.error, 0);
      g_updateBusy.store(false);
      return;
    }
    Json release;
    if (!ParseJson(res.body, release) || release.type != Json::Obj) {
      SetUpdateState("error", "Risposta GitHub non valida", 0);
      g_updateBusy.store(false);
      return;
    }
    std::string tag = release.GetStr("tag_name");
    std::string latest = tag;
    if (!latest.empty() && (latest[0] == 'v' || latest[0] == 'V'))
      latest = latest.substr(1);
    std::string assetUrl;
    int64_t assetSize = 0;
    const Json* assets = release.Find("assets");
    if (assets && assets->type == Json::Arr) {
      for (const Json& a : assets->arr) {
        if (a.GetStr("name") == "FraBrowser-Windows.zip") {
          assetUrl = a.GetStr("browser_download_url");
          assetSize = (int64_t)a.GetNum("size", 0);
          break;
        }
      }
    }
    {
      std::lock_guard<std::mutex> lock(g_updateMutex);
      g_update.latest = latest;
      g_update.assetUrl = assetUrl;
      g_update.assetSize = assetSize;
      g_update.manual = manual;
    }
    if (latest.empty() || ParseVersion(latest).empty()) {
      SetUpdateState("error", "Versione release GitHub non valida: " + tag, 0);
    } else if (CompareVersions(latest, kAppVersion) <= 0) {
      SetUpdateState("uptodate",
                     std::string("FraBrowser è aggiornato (versione ") +
                         kAppVersion + ")",
                     100);
    } else if (assetUrl.empty()) {
      SetUpdateState("error",
                     "Disponibile v" + latest +
                         " ma manca l'asset FraBrowser-Windows.zip nella release",
                     0);
    } else {
      SetUpdateState("available",
                     "Aggiornamento disponibile: v" + latest +
                         " (hai v" + kAppVersion + ")",
                     0);
    }
    g_updateBusy.store(false);
  }).detach();
}

std::wstring CurrentExePath() {
  wchar_t buf[MAX_PATH] = {};
  DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return std::wstring();
  return std::wstring(buf, n);
}
// Pulisce il backup .old lasciato dall'aggiornamento precedente.
void CleanupOldExe() {
  std::wstring exe = CurrentExePath();
  if (exe.empty()) return;
  std::wstring old = exe + L".old";
  if (!FileExists(old)) return;
  for (int i = 0; i < 10; ++i) {
    if (DeleteFileW(old.c_str())) {
      LogLine("Updater: backup .old rimosso");
      return;
    }
    Sleep(300);
  }
  LogLine("Updater: backup .old non rimovibile ora, GetLastError=" +
          std::to_string(GetLastError()));
}

void StartUpdateInstall() {
  std::string assetUrl, latest;
  int64_t assetSize = 0;
  {
    std::lock_guard<std::mutex> lock(g_updateMutex);
    assetUrl = g_update.assetUrl;
    latest = g_update.latest;
    assetSize = g_update.assetSize;
    g_update.manual = true;
  }
  if (assetUrl.empty() || latest.empty()) {
    SetUpdateState("error",
                   "Nessun aggiornamento pronto: prima Controlla aggiornamenti",
                   0);
    return;
  }
  if (g_updateBusy.exchange(true)) {
    LogLine("Updater: installazione gia in corso, ignorata");
    return;
  }
  SetUpdateState("downloading", "Scaricamento v" + latest + "…", 0);
  std::thread([assetUrl, latest, assetSize]() {
    auto fail = [](const std::string& message) {
      SetUpdateState("error", message, 0);
      g_updateBusy.store(false);
    };
    int lastPct = -1;
    HttpsResult res = DownloadHttps(
        assetUrl, 100u * 1024 * 1024,
        [&](size_t got, size_t total) {
          size_t denom = total ? total : (size_t)std::max<int64_t>(assetSize, 1);
          int pct = denom ? (int)std::min<size_t>(100, got * 100 / denom) : 0;
          if (pct != lastPct) {
            lastPct = pct;
            SetUpdateState("downloading",
                           "Scaricamento v" + latest + "… " +
                               std::to_string(pct) + "%",
                           pct);
          }
        });
    if (!res.ok) {
      fail("Download aggiornamento fallito: " + res.error);
      return;
    }
    SetUpdateState("installing", "Installazione v" + latest + "…", 100);
    std::vector<unsigned char> zip(res.body.begin(), res.body.end());
    std::vector<unsigned char> exeBytes;
    std::string zipError;
    if (!fbzip::ExtractEntry(zip, "FraBrowser.exe", exeBytes, zipError)) {
      fail("Aggiornamento non valido: " + zipError);
      return;
    }
    if (exeBytes.size() < 100000 || exeBytes[0] != 'M' || exeBytes[1] != 'Z') {
      fail("Aggiornamento non valido: FraBrowser.exe estratto non è un exe");
      return;
    }
    std::wstring exePath = CurrentExePath();
    if (exePath.empty()) {
      fail("Percorso exe corrente non trovato");
      return;
    }
    std::wstring updateDir = g_baseDir + L"\\update";
    EnsureDir(updateDir);
    std::wstring staged = updateDir + L"\\FraBrowser.exe.new";
    if (!WriteFileBytes(staged, exeBytes.data(), exeBytes.size())) {
      fail("Impossibile salvare l'aggiornamento in " + WideToUtf8(updateDir) +
           " (GetLastError=" + std::to_string(GetLastError()) + ")");
      return;
    }
    std::wstring oldPath = exePath + L".old";
    DeleteFileW(oldPath.c_str());
    if (!MoveFileExW(exePath.c_str(), oldPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING)) {
      DWORD err = GetLastError();
      fail("Impossibile sostituire FraBrowser.exe (GetLastError=" +
           std::to_string(err) +
           "). Se è in una cartella protetta, spostalo in una cartella "
           "scrivibile o aggiorna a mano dallo zip GitHub.");
      return;
    }
    bool copied = CopyFileW(staged.c_str(), exePath.c_str(), FALSE) != FALSE;
    if (!copied) {
      DWORD err = GetLastError();
      // Rollback: rimetti il vecchio exe al suo posto.
      MoveFileExW(oldPath.c_str(), exePath.c_str(), MOVEFILE_REPLACE_EXISTING);
      fail("Copia nuovo exe fallita (GetLastError=" + std::to_string(err) +
           "), ripristinata la versione precedente");
      return;
    }
    DeleteFileW(staged.c_str());
    LogLine("Updater: v" + latest + " installata, riavvio");
    // Pronto: la UI mostra lo stato e il nativo riavvia subito.
    SetUpdateState("ready",
                   "Aggiornamento v" + latest + " installato, riavvio…", 100,
                   true);
    g_updateBusy.store(false);
  }).detach();
}

void HandleUiMessage(const Json& msg) {
  const std::string type = msg.GetStr("type");
  if (type.rfind("tab-", 0) == 0 || type == "layout" || type == "ready")
    LogLine("bridge UI->nativo: " + type +
            " id=" + std::to_string((long long)msg.GetNum("id", 0)));
  const int64_t id = (int64_t)msg.GetNum("id", 0);
  if (type == "ready") {
    if (g_uiReady) return;
    g_uiReady = true;
    SendInit();
    std::vector<std::wstring> queued;
    queued.swap(g_uiQueue);
    for (const std::wstring& w : queued) PostToUiRaw(w);
  } else if (type == "layout") {
    g_layoutTop = msg.GetNum("top", 0);
    g_layoutPanel = msg.GetNum("panel", 0);
    LayoutTabs();
  } else if (type == "tab-create") {
    CreateTab(id, msg.GetStr("url"), msg.GetNum("zoom", 1.0));
  } else if (type == "tab-navigate") {
    NavigateTab(id, msg.GetStr("url"));
  } else if (type == "tab-close") {
    CloseTab(id);
  } else if (type == "tab-activate") {
    ActivateTab(id);
  } else if (type == "tab-back") {
    std::shared_ptr<Tab> t = FindTab(id);
    if (t && t->web) t->web->GoBack();
  } else if (type == "tab-forward") {
    std::shared_ptr<Tab> t = FindTab(id);
    if (t && t->web) t->web->GoForward();
  } else if (type == "tab-reload") {
    std::shared_ptr<Tab> t = FindTab(id);
    if (t && t->web) t->web->Reload();
  } else if (type == "tab-zoom") {
    std::shared_ptr<Tab> t = FindTab(id);
    double zoom = msg.GetNum("zoom", 1.0);
    if (t && zoom > 0) {
      t->zoom = zoom;
      if (t->ctrl) t->ctrl->put_ZoomFactor(zoom);
    }
  } else if (type == "save-data") {
    const Json* json = msg.Find("json");
    if (json && json->type == Json::Str) {
      Json check;
      if (ParseJson(json->str, check)) WriteFileAtomic(g_dataFile, json->str);
    }
  } else if (type == "settings-sync") {
    if (const Json* s = msg.Find("settings")) ApplySettingsJson(*s);
    if (const Json* w = msg.Find("whitelist")) ApplyWhitelistJson(*w);
    ReinjectShieldsAll();
  } else if (type == "update-check") {
    StartUpdateCheck(msg.GetBool("manual", true));
  } else if (type == "update-install") {
    StartUpdateInstall();
  } else if (type == "update-lists") {
    StartListUpdate(true, true, (int64_t)msg.GetNum("reqId", 0));
  } else if (type == "clear-data") {
    ClearData(msg.GetBool("history", false), msg.GetBool("bookmarks", false),
              msg.GetBool("cookies", false),
              (int64_t)msg.GetNum("reqId", 0));
  } else if (type == "open-downloads") {
    EnsureDir(g_downloadDir);
    ShellExecuteW(g_hwnd, L"open", g_downloadDir.c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
  } else if (type == "relaunch") {
    Relaunch();
  }
}
void CreateUiController() {
  if (!g_uiContainer) g_uiContainer = CreateContainer();
  auto* h = MakeHandler<CtrlCompletedHandler>(
      [](HRESULT hr, ICoreWebView2Controller* ctrl) -> HRESULT {
        if (FAILED(hr) || !ctrl) {
          SetErrorDetail(L"CreateCoreWebView2Controller fallita, HRESULT " +
                         HrHex(hr));
          std::wstring text =
              L"Impossibile avviare WebView2 (codice " + HrHex(hr) +
              L").\n\nDettagli nel log:\n" + g_logFile +
              L"\n\nMandami quel file log.txt e correggo.";
          MessageBoxW(g_hwnd, text.c_str(), L"FraBrowser",
                      MB_OK | MB_ICONERROR);
          if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
          return S_OK;
        }
        ctrl->AddRef();
        g_uiCtrl = ComPtr<ICoreWebView2Controller>(ctrl);
        ComPtr<ICoreWebView2> web;
        if (FAILED(ctrl->get_CoreWebView2(web.Out())) || !web) return S_OK;
        g_ui = web;
        ConfigureWebView(web.Get(), true);
        AttachAccelerator(ctrl);
        EventRegistrationToken tok{};
        auto* mh = MakeHandler<WebMessageHandler>(
            [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a)
                -> HRESULT {
              LPWSTR jsonP = nullptr;
              if (!a || FAILED(a->get_WebMessageAsJson(&jsonP))) return S_OK;
              std::string text = TakeCoString(jsonP);
              Json msg;
              if (ParseJson(text, msg)) HandleUiMessage(msg);
              return S_OK;
            });
        web->add_WebMessageReceived(mh, &tok);
        ReleaseHandler(mh);
        auto* nh = MakeHandler<NewWindowHandler>(
            [](ICoreWebView2*,
               ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
              LPWSTR uriP = nullptr;
              std::string url;
              if (a && SUCCEEDED(a->get_Uri(&uriP))) url = TakeCoString(uriP);
              if (a) a->put_Handled(TRUE);
              Json m = TabEventBase(0, "new-window");
              m.Set("url", Json::MakeStr(url));
              SendToUi(m);
              return S_OK;
            });
        web->add_NewWindowRequested(nh, &tok);
        ReleaseHandler(nh);
        LayoutTabs();
        web->Navigate(L"https://frabrowser.local/index.html");
        ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return S_OK;
      });
  g_env->CreateCoreWebView2Controller(
      g_uiContainer ? g_uiContainer : g_hwnd, h);
  ReleaseHandler(h);
}

// -------------------------------------------------------------------- finestra
const UINT_PTR TIMER_LISTS_FIRST = 2;
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_SIZE:
      LayoutTabs();
      return 0;
    case WM_DPICHANGED: {
      RECT* r = (RECT*)lParam;
      if (r)
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left,
                     r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      LayoutTabs();
      return 0;
    }
    case WM_GETMINMAXINFO: {
      MINMAXINFO* mmi = (MINMAXINFO*)lParam;
      const double dpr = DpiScale();
      RECT r{0, 0, (int)std::lround(800 * dpr), (int)std::lround(500 * dpr)};
      AdjustWindowRectEx(&r, (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE), FALSE,
                         (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
      mmi->ptMinTrackSize.x = r.right - r.left;
      mmi->ptMinTrackSize.y = r.bottom - r.top;
      return 0;
    }
    case WM_ERASEBKGND: {
      RECT r;
      GetClientRect(hwnd, &r);
      HBRUSH brush = CreateSolidBrush(RGB(0x20, 0x21, 0x24));
      FillRect((HDC)wParam, &r, brush);
      DeleteObject(brush);
      return 1;
    }
    case WM_TIMER:
      if (wParam == TIMER_LISTS_FIRST) {
        KillTimer(hwnd, TIMER_LISTS_FIRST);
      KillTimer(hwnd, TIMER_UPDATE_FIRST);
        StartListUpdate(false, false, 0);
      } else if (wParam == TIMER_LISTS) {
        StartListUpdate(false, false, 0);
      } else if (wParam == TIMER_UPDATE_FIRST) {
        KillTimer(hwnd, TIMER_UPDATE_FIRST);
        if (g_settings.autoUpdateCheck) StartUpdateCheck(false);
        else LogLine("Updater: controllo automatico disattivato");
      }
      return 0;
    case WM_APP_LISTS_DONE:
      OnListsDone((ListsResult*)lParam);
      return 0;
    case WM_APP_UPDATE:
      OnUpdateMessage((UpdateEvent*)lParam);
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd, TIMER_LISTS);
      KillTimer(hwnd, TIMER_LISTS_FIRST);
      for (auto& kv : g_tabs) {
        kv.second->closed = true;
        if (kv.second->ctrl) kv.second->ctrl->Close();
      }
      g_tabs.clear();
      if (g_uiCtrl) g_uiCtrl->Close();
      g_ui.Reset();
      g_uiCtrl.Reset();
      g_env.Reset();
      g_hwnd = nullptr;
      PostQuitMessage(0);
      return 0;
    default:
      return DefWindowProcW(hwnd, msg, wParam, lParam);
  }
}
bool ShowRuntimeMissing() {
  std::wstring text =
      L"FraBrowser non e riuscito ad avviare il runtime Microsoft Edge "
      L"WebView2.\n";
  if (!g_lastErrorDetail.empty())
    text += L"\nDettaglio: " + g_lastErrorDetail + L"\n";
  text += L"\nLog diagnostico:\n" + g_logFile +
          L"\n\nMandami quel file log.txt (o una foto di questa finestra) "
          L"e correggo. In alternativa scarica il runtime gratis da:\n"
          L"https://developer.microsoft.com/microsoft-edge/webview2/\n\n"
          L"Poi riapri FraBrowser.";
  MessageBoxW(nullptr, text.c_str(), L"FraBrowser", MB_OK | MB_ICONERROR);
  return false;
}

// ------------------------------------------------- bootstrap runtime WebView2
// Se il runtime manca, FraBrowser lo installa da solo: Evergreen
// Bootstrapper ufficiale Microsoft incorporato nell'exe
// (MicrosoftEdgeWebview2Setup.exe da go.microsoft.com/fwlink/?LinkId=2124703),
// eseguito con /silent /install. Se quello incorporato fallisce, ne scarica
// una copia fresca dallo stesso URL ufficiale e riprova.
bool RuntimeAvailable(bool verbose = true) {
  if (!g_getVersion) {
    if (verbose) LogLine("GetAvailableCoreWebView2BrowserVersionString: export assente nel loader");
    return false;
  }
  LPWSTR versionP = nullptr;
  HRESULT hr = g_getVersion(nullptr, &versionP);
  if (FAILED(hr) || !versionP || !*versionP) {
    if (verbose)
      LogLineW(L"GetAvailableCoreWebView2BrowserVersionString HRESULT " +
               HrHex(hr) + L" (runtime non rilevato dal loader)");
    if (versionP) CoTaskMemFree(versionP);
    return false;
  }
  g_webview2Version = TakeCoString(versionP);
  if (verbose) LogLine("Runtime WebView2 rilevato, versione " + g_webview2Version);
  return true;
}
// Diagnostica registro/file: su Windows 11 il runtime Evergreen e' quasi
// sempre presente; se il loader non lo rileva, qui si vede se e' davvero
// assente o se e' il rilevamento a essere rotto.
void LogRuntimeDiagnostics() {
  const wchar_t* guids[] = {
      L"{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",  // Edge WebView2 Runtime
      L"{56EB18F8-B008-4CBD-B6D2-8C97FE7E9062}",  // Microsoft Edge
  };
  struct Root { HKEY key; const wchar_t* name; const wchar_t* sub; };
  const Root roots[] = {
      {HKEY_LOCAL_MACHINE, L"HKLM", L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\"},
      {HKEY_LOCAL_MACHINE, L"HKLM", L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\"},
      {HKEY_CURRENT_USER, L"HKCU", L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\"},
  };
  for (const Root& r : roots) {
    for (const wchar_t* guid : guids) {
      std::wstring path = std::wstring(r.sub) + guid;
      wchar_t pv[128] = {};
      DWORD bytes = sizeof(pv);
      LSTATUS st = RegGetValueW(r.key, path.c_str(), L"pv", RRF_RT_REG_SZ,
                                nullptr, pv, &bytes);
      LogLineW(std::wstring(L"Registro ") + r.name + L"\\" + path +
               L" pv=" + (st == ERROR_SUCCESS ? pv : L"(assente)"));
    }
  }
  const wchar_t* envs[] = {L"ProgramFiles(x86)", L"ProgramFiles", L"LOCALAPPDATA"};
  for (const wchar_t* env : envs) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(env, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) continue;
    std::wstring pattern = std::wstring(buf) +
        L"\\Microsoft\\EdgeWebView\\Application\\*\\msedgewebview2.exe";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
      LogLineW(L"File runtime trovato: " + pattern + L" -> " + fd.cFileName);
      FindClose(h);
    } else {
      LogLineW(L"Nessun msedgewebview2.exe sotto " + std::wstring(buf) +
               L"\\Microsoft\\EdgeWebView");
    }
  }
}
struct BootResult {
  bool launched = false;
  DWORD exitCode = 0xFFFFFFFF;
  DWORD lastError = 0;
  DWORD waitResult = 0xFFFFFFFF;
};
BootResult RunBootstrapper(const std::wstring& path, bool silent,
                           bool elevated, const char* label) {
  BootResult res;
  const wchar_t* params = silent ? L"/silent /install" : L"/install";
  LogLine(std::string("Bootstrapper ") + label + (silent ? " silent" : " visibile") +
          (elevated ? " elevato (UAC)" : "") + ": " + WideToUtf8(path));
  HANDLE process = nullptr;
  if (elevated) {
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = path.c_str();
    sei.lpParameters = params;
    sei.lpDirectory = g_baseDir.c_str();
    sei.nShow = silent ? SW_HIDE : SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
      res.lastError = GetLastError();
      LogLine("ShellExecuteEx runas fallita, GetLastError=" +
              std::to_string(res.lastError) +
              (res.lastError == ERROR_CANCELLED ? " (UAC rifiutata)" : ""));
      return res;
    }
    process = sei.hProcess;
  } else {
    std::wstring cmd = L"\"" + path + L"\" " + params;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(path.c_str(), &cmd[0], nullptr, nullptr, FALSE,
                        silent ? CREATE_NO_WINDOW : 0, nullptr,
                        g_baseDir.c_str(), &si, &pi)) {
      res.lastError = GetLastError();
      LogLine("CreateProcess bootstrapper fallita, GetLastError=" +
              std::to_string(res.lastError));
      return res;
    }
    CloseHandle(pi.hThread);
    process = pi.hProcess;
  }
  res.launched = true;
  res.waitResult = WaitForSingleObject(process, 10 * 60 * 1000);
  if (res.waitResult == WAIT_OBJECT_0) {
    GetExitCodeProcess(process, &res.exitCode);
  } else {
    LogLine("Bootstrapper timeout/attesa anomala, wait=" +
            std::to_string(res.waitResult) + ": lo termino");
    TerminateProcess(process, 1);
    WaitForSingleObject(process, 5000);
    GetExitCodeProcess(process, &res.exitCode);
  }
  CloseHandle(process);
  LogLine(std::string("Bootstrapper ") + label + " exit code=" +
          std::to_string(res.exitCode) + " (0x" +
          [&]{ char b[16]; snprintf(b, sizeof(b), "%08lX", (unsigned long)res.exitCode); return std::string(b); }() +
          ")");
  if (res.exitCode != 0)
    SetErrorDetail(L"bootstrapper WebView2 (" +
                   Utf8ToWide(label) + (silent ? L", silent" : L", visibile") +
                   (elevated ? L", elevato" : L"") + L") exit code " +
                   std::to_wstring(res.exitCode));
  return res;
}
bool WaitForRuntime(int seconds) {
  for (int i = 0; i < seconds; ++i) {
    if (RuntimeAvailable(false)) return true;
    Sleep(1000);
  }
  return RuntimeAvailable(true);
}
// Sequenza robusta: silent -> visibile (l'utente vede l'errore vero
// dell'installer Microsoft) -> silent elevato con UAC.
bool AttemptInstall(const std::wstring& path, const char* label) {
  if (!FileExists(path)) {
    LogLine(std::string("Bootstrapper ") + label + " assente su disco: " +
            WideToUtf8(path));
    return false;
  }
  BootResult r = RunBootstrapper(path, true, false, label);
  if (WaitForRuntime(5)) return true;
  if (r.exitCode == 0) return true;  // installato: sara' l'environment a decidere
  r = RunBootstrapper(path, false, false, label);
  if (WaitForRuntime(5)) return true;
  if (r.exitCode == 0) return true;
  r = RunBootstrapper(path, true, true, label);
  if (WaitForRuntime(10)) return true;
  return r.exitCode == 0;
}
bool DownloadBootstrapper(const std::wstring& path) {
  HINTERNET session = WinHttpOpen(L"FraBrowser/2.1.0",
                                  WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                  WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) { LogLine("Download bootstrapper: WinHttpOpen fallita, GetLastError=" + std::to_string(GetLastError())); return false; }
  WinHttpSetTimeouts(session, 30000, 30000, 30000, 60000);
  HINTERNET conn = WinHttpConnect(session, L"go.microsoft.com",
                                  INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(
                             conn, L"GET", L"/fwlink/p/?LinkId=2124703",
                             nullptr, WINHTTP_NO_REFERER,
                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                       : nullptr;
  bool ok = false;
  std::string data;
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, statusSize = sizeof(status);
    WinHttpQueryHeaders(req,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    if (status == 200) {
      char buf[65536];
      DWORD got = 0;
      ok = true;
      while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
        data.append(buf, got);
        if (data.size() > 20u * 1024 * 1024) { ok = false; break; }
      }
    }
  }
  if (req) WinHttpCloseHandle(req);
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(session);
  // Sanita': eseguibile Windows plausibile (MZ, almeno 500 KB).
  LogLine("Download bootstrapper: ok=" + std::string(ok ? "si" : "no") +
          " byte=" + std::to_string(data.size()));
  if (!ok || data.size() < 500u * 1024 || data[0] != 'M' || data[1] != 'Z')
    return false;
  return WriteFileBytes(path, data.data(), data.size());
}
bool InstallRuntimeWorker() {
  // Il rilevamento runtime dal thread worker richiede COM inizializzata.
  HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool coInit = SUCCEEDED(coHr);
  LogLine("Bootstrap runtime: inizio tentativi di installazione");
  bool ok = false;
  const std::wstring embedded = g_baseDir + L"\\MicrosoftEdgeWebview2Setup.exe";
  if (kBootstrapperExeSize > 0) {
    bool wrote = WriteFileBytes(embedded, kBootstrapperExe, kBootstrapperExeSize);
    LogLine(std::string("Estrazione bootstrapper incorporato: ") +
            (wrote ? "ok" : "FALLITA") + ", byte=" +
            std::to_string((long long)FileSizeOf(embedded)) + " attesi=" +
            std::to_string((long long)kBootstrapperExeSize));
    if (wrote) ok = AttemptInstall(embedded, "incorporato");
  }
  if (!ok && !RuntimeAvailable(false)) {
    const std::wstring fresh =
        g_baseDir + L"\\MicrosoftEdgeWebview2Setup-download.exe";
    if (DownloadBootstrapper(fresh)) ok = AttemptInstall(fresh, "scaricato");
    else LogLine("Download bootstrapper fresco fallito");
  }
  LogRuntimeDiagnostics();
  const bool available = RuntimeAvailable(true);
  LogLine(std::string("Bootstrap runtime: fine, installOk=") +
          (ok ? "si" : "no") + " rilevato=" + (available ? "si" : "no"));
  if (coInit) CoUninitialize();
  return ok || available;
}
const UINT WM_APP_BOOTSTRAP_DONE = WM_APP + 50;
std::atomic<bool> g_bootstrapOk{false};
LRESULT CALLBACK BootstrapWndProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam) {
  if (msg == WM_CTLCOLORSTATIC) {
    SetTextColor((HDC)wParam, RGB(0xe8, 0xea, 0xed));
    SetBkColor((HDC)wParam, RGB(0x20, 0x21, 0x24));
    return (LRESULT)GetStockObject(NULL_BRUSH);
  }
  if (msg == WM_CLOSE) return 0;  // niente chiusura durante l'installazione
  if (msg == WM_APP_BOOTSTRAP_DONE) {
    DestroyWindow(hwnd);
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
bool EnsureRuntimeInstalled(HINSTANCE instance) {
  // Niente gate sul solo rilevamento: qui si arriva solo dopo che la
  // creazione vera dell'environment WebView2 e' gia' fallita.
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS};
  InitCommonControlsEx(&icc);
  WNDCLASSW wc{};
  wc.lpfnWndProc = BootstrapWndProc;
  wc.hInstance = instance;
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hbrBackground = CreateSolidBrush(RGB(0x20, 0x21, 0x24));
  wc.lpszClassName = L"FraBrowserBootstrap";
  RegisterClassW(&wc);
  const int winW = 440, winH = 170;
  const int x = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - winW) / 2);
  const int y = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - winH) / 2);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"FraBrowser",
                              WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, winW,
                              winH, nullptr, nullptr, instance, nullptr);
  if (!hwnd) return InstallRuntimeWorker();
  HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
  HWND label = CreateWindowExW(
      0, L"STATIC",
      L"Installazione componenti necessari...\n\nFraBrowser sta scaricando "
      L"e installando il runtime Microsoft Edge WebView2. Ci vuole circa "
      L"un minuto, non chiudere la finestra. Se Windows chiede conferma "
      L"amministratore, accettala.",
      WS_CHILD | WS_VISIBLE, 24, 20, winW - 48, 64, hwnd, nullptr, instance,
      nullptr);
  SendMessageW(label, WM_SETFONT, (WPARAM)font, TRUE);
  HWND bar = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
                             WS_CHILD | WS_VISIBLE | PBS_MARQUEE, 24, 100,
                             winW - 48, 18, hwnd, nullptr, instance, nullptr);
  SendMessageW(bar, PBM_SETMARQUEE, TRUE, 30);
  ShowWindow(hwnd, SW_SHOW);
  UpdateWindow(hwnd);
  std::thread worker([hwnd]() {
    g_bootstrapOk.store(InstallRuntimeWorker());
    PostMessageW(hwnd, WM_APP_BOOTSTRAP_DONE, 0, 0);
  });
  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  worker.join();
  return g_bootstrapOk.load();
}

// Avvio environment WebView2 con retry robusti. Il test vero e' la
// creazione dell'environment, non il rilevamento versione: se fallisce
// si prova userData alternativa, poi bootstrap runtime, poi di nuovo.
void StartEnvironment(bool alternateUserData);
void HandleEnvFailure(HRESULT hr, const char* where) {
  SetErrorDetail(L"creazione environment WebView2 fallita (" +
                 Utf8ToWide(where) + L", tentativo " +
                 std::to_wstring(g_envAttempt) + L"), HRESULT " + HrHex(hr));
  LogRuntimeDiagnostics();
  if (g_envAttempt == 1) {
    LogLine("Retry environment con cartella userData alternativa");
    StartEnvironment(true);
    return;
  }
  if (!g_bootstrapTried) {
    g_bootstrapTried = true;
    if (g_hwnd) ShowWindow(g_hwnd, SW_HIDE);
    bool ok = EnsureRuntimeInstalled(g_instance);
    LogLine(std::string("Bootstrap runtime esito: ") + (ok ? "ok" : "fallito"));
    if (g_hwnd) { ShowWindow(g_hwnd, SW_SHOW); UpdateWindow(g_hwnd); }
    StartEnvironment(false);
    return;
  }
  if (g_envAttempt == 3) {
    LogLine("Retry post-bootstrap con cartella userData alternativa");
    StartEnvironment(true);
    return;
  }
  ShowRuntimeMissing();
  if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
}
void StartEnvironment(bool alternateUserData) {
  ++g_envAttempt;
  const std::wstring userData =
      g_baseDir + (alternateUserData ? L"\\WebView2-alt" : L"\\WebView2");
  EnsureDir(userData);
  LogLine("CreateCoreWebView2EnvironmentWithOptions tentativo " +
          std::to_string(g_envAttempt) +
          " (browserExecutableFolder=nullptr, options=nullptr), userData=" +
          WideToUtf8(userData));
  auto* envHandler = MakeHandler<EnvCompletedHandler>(
      [](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
        if (FAILED(hr) || !env) {
          HandleEnvFailure(hr, "callback");
          return S_OK;
        }
        LogLine("Environment WebView2 creato");
        env->AddRef();
        g_env = ComPtr<ICoreWebView2Environment>(env);
        if (g_webview2Version.empty()) {
          LPWSTR versionP = nullptr;
          if (SUCCEEDED(env->get_BrowserVersionString(&versionP)))
            g_webview2Version = TakeCoString(versionP);
        }
        LogLine("Versione runtime in uso: " + g_webview2Version);
        CreateUiController();
        return S_OK;
      });
  // Forma piu' semplice documentata: niente opzioni COM fatte a mano.
  // Nella 2.0.2 passavamo un EnvOptions artigianale (getter che
  // restituivano nullptr per Language/TargetCompatibleBrowserVersion
  // non impostati): il loader lo validava e falliva sincrono con
  // E_INVALIDARG (0x80070057) anche con runtime presente e valido.
  HRESULT hr = g_createEnv(nullptr, userData.c_str(), nullptr, envHandler);
  ReleaseHandler(envHandler);
  if (FAILED(hr)) HandleEnvFailure(hr, "sincrono");
}
}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR cmdLine, int showCmd) {
  g_instance = instance;
  if (cmdLine && strstr(cmdLine, "--fb-relaunch")) Sleep(1200);
  // DPI per-monitor v2 (dinamico: niente dipendenza da header recenti).
  typedef BOOL(WINAPI * SetDpiContextFn)(HANDLE);
  if (SetDpiContextFn fn = (SetDpiContextFn)GetProcAddress(
          GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"))
    fn((HANDLE)(INT_PTR)-4);  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  const std::wstring local = KnownFolder(FOLDERID_LocalAppData);
  const std::wstring roaming = KnownFolder(FOLDERID_RoamingAppData);
  g_downloadDir = KnownFolder(FOLDERID_Downloads);
  if (local.empty()) { ShowRuntimeMissing(); CoUninitialize(); return 1; }
  g_baseDir = local + L"\\FraBrowser";
  g_uiDir = g_baseDir + L"\\ui";
  g_dataFile = g_baseDir + L"\\frabrowser-data.json";
  g_listCache = g_baseDir + L"\\frabrowser-adblock-lists.json";
  if (g_downloadDir.empty()) g_downloadDir = g_baseDir;
  EnsureDir(g_baseDir);
  EnsureDir(g_uiDir);
  g_logFile = g_baseDir + L"\\log.txt";
  if (FileSizeOf(g_logFile) > 1024 * 1024) DeleteFileW(g_logFile.c_str());
  {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    LogLine(std::string("=== FraBrowser ") + kAppVersion + " avvio ===");
    LogLineW(std::wstring(L"Exe: ") + exePath);
    LogLineW(L"BaseDir: " + g_baseDir);
  }
  CleanupOldExe();

  // Migrazione dati (e cache liste) dalla versione Electron in %APPDATA%.
  if (!roaming.empty()) {
    const std::wstring oldDir = roaming + L"\\FraBrowser";
    if (!FileExists(g_dataFile) &&
        FileExists(oldDir + L"\\frabrowser-data.json"))
      CopyFileW((oldDir + L"\\frabrowser-data.json").c_str(),
                g_dataFile.c_str(), TRUE);
    if (!FileExists(g_listCache) &&
        FileExists(oldDir + L"\\frabrowser-adblock-lists.json"))
      CopyFileW((oldDir + L"\\frabrowser-adblock-lists.json").c_str(),
                g_listCache.c_str(), TRUE);
  }
  {
    std::string content;
    Json data;
    if (ReadFileBytes(g_dataFile, content) && ParseJson(content, data))
      ApplyDataJson(data);
  }
  LoadListCache();

  // Estrazione loader + UI incorporati. Il loader viene verificato byte
  // per byte: una copia vecchia/corrupta/bloccata non deve far fallire
  // il rilevamento runtime in silenzio.
  auto extractEmbedded = [](const std::wstring& path, const unsigned char* data,
                            size_t size, const char* label) -> bool {
    std::string existing;
    if (ReadFileBytes(path, existing) && existing.size() == size &&
        memcmp(existing.data(), data, size) == 0) {
      LogLine(std::string(label) + " gia presente e integro: " + WideToUtf8(path));
      return true;
    }
    std::wstring tmp = path + L".tmp";
    bool ok = WriteFileBytes(tmp, data, size) &&
              MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) {
      LogLine(std::string(label) + " estrazione via tmp fallita, GetLastError=" +
              std::to_string(GetLastError()) + ": provo scrittura diretta");
      DeleteFileW(tmp.c_str());
      ok = WriteFileBytes(path, data, size);
    }
    LogLine(std::string(label) + " estrazione " + (ok ? "ok" : "FALLITA") +
            ", byte su disco=" + std::to_string((long long)FileSizeOf(path)) +
            " attesi=" + std::to_string((long long)size));
    return ok;
  };
  std::wstring loaderPath = g_baseDir + L"\\WebView2Loader.dll";
  extractEmbedded(loaderPath, kLoaderDll, kLoaderDllSize, "WebView2Loader.dll");
  if (kIndexHtmlSize > 0)
    WriteFileBytes(g_uiDir + L"\\index.html", kIndexHtml, kIndexHtmlSize);
  if (kNewtabHtmlSize > 0)
    WriteFileBytes(g_uiDir + L"\\newtab.html", kNewtabHtml, kNewtabHtmlSize);

  HMODULE loader = LoadLibraryExW(
      loaderPath.c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!loader) {
    LogLine("LoadLibrary loader fallita, GetLastError=" +
            std::to_string(GetLastError()) + ": provo nome versionato");
    loaderPath = g_baseDir + L"\\WebView2Loader-2.1.0.dll";
    extractEmbedded(loaderPath, kLoaderDll, kLoaderDllSize, "WebView2Loader-2.1.0.dll");
    loader = LoadLibraryExW(
        loaderPath.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  }
  if (!loader) {
    SetErrorDetail(L"caricamento WebView2Loader.dll fallito, GetLastError " +
                   std::to_wstring(GetLastError()));
    ShowRuntimeMissing();
    CoUninitialize();
    return 1;
  }
  LogLineW(L"Loader caricato: " + loaderPath);
  g_createEnv = (CreateEnvFn)GetProcAddress(
      loader, "CreateCoreWebView2EnvironmentWithOptions");
  g_getVersion = (GetVersionFn)GetProcAddress(
      loader, "GetAvailableCoreWebView2BrowserVersionString");
  LogLine(std::string("Export loader: CreateEnv=") +
          (g_createEnv ? "ok" : "ASSENTE") + " GetVersion=" +
          (g_getVersion ? "ok" : "ASSENTE"));
  if (!g_createEnv) {
    SetErrorDetail(L"export CreateCoreWebView2EnvironmentWithOptions assente nel loader");
    ShowRuntimeMissing();
    CoUninitialize();
    return 1;
  }
  // Solo diagnostica: il gate vero e' la creazione dell'environment
  // (StartEnvironment), con bootstrap runtime solo se quella fallisce.
  RuntimeAvailable(true);
  LogRuntimeDiagnostics();

  WNDCLASSW wc{};
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = instance;
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hbrBackground = CreateSolidBrush(RGB(0x20, 0x21, 0x24));
  wc.lpszClassName = L"FraBrowserWindow";
  RegisterClassW(&wc);
  const DWORD style = WS_OVERLAPPEDWINDOW;
  typedef UINT(WINAPI * GetDpiForSystemFn)();
  UINT sysDpi = 96;
  if (GetDpiForSystemFn fn = (GetDpiForSystemFn)GetProcAddress(
          GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"))
    sysDpi = fn() ? fn() : 96;
  RECT wr{0, 0, (int)std::lround(1280 * sysDpi / 96.0),
          (int)std::lround(800 * sysDpi / 96.0)};
  AdjustWindowRectEx(&wr, style, FALSE, 0);
  const int winW = wr.right - wr.left;
  const int winH = wr.bottom - wr.top;
  const int x = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - winW) / 2);
  const int y = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - winH) / 2);
  g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"FraBrowser", style, x, y,
                           winW, winH, nullptr, nullptr, instance, nullptr);
  if (!g_hwnd) { CoUninitialize(); return 1; }
  ShowWindow(g_hwnd, showCmd);
  UpdateWindow(g_hwnd);

  // Niente AdditionalBrowserArguments: l'environment si crea con
  // options=nullptr (vedi StartEnvironment). Gli argomenti Chromium
  // (--disable-features/--disable-gpu) non sono applicabili dopo la
  // creazione via settings WebView2, quindi per ora non vengono
  // passati: priorita' all'avvio affidabile.
  if (!g_settings.hardwareAcceleration)
    LogLine("Nota: accelerazione hardware disattivata nelle impostazioni, "
            "ma --disable-gpu non applicato (environment senza options)");

  StartEnvironment(false);
  SetTimer(g_hwnd, TIMER_LISTS_FIRST, 45000, nullptr);
  SetTimer(g_hwnd, TIMER_UPDATE_FIRST, 8000, nullptr);
  SetTimer(g_hwnd, TIMER_LISTS, 6 * 60 * 60 * 1000, nullptr);

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return (int)msg.wParam;
}
