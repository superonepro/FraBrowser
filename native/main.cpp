// FraBrowser 4.3.2 - UI Zen-like nativa moderna Win32/GDI + WebView2 solo per le pagine web.
// Nessun controller WebView2 per toolbar/menu/pannelli/Nuova scheda:
// l'environment nasce alla prima navigazione web (o all'avvio se la
// scheda iniziale e' una pagina), cosi' Nuova scheda resta leggerissima
// e l'interfaccia e' gia' visibile prima del motore.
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
#include <commdlg.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <bcrypt.h>
#include "WebView2.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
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

// Array incorporati generati in embedded.h (loader, template Shields,
// bootstrapper runtime): kLoaderDll/kShieldsJs/kBootstrapperExe.
#include "embedded.h"
#include "update_zip.h"
#include "shortcut_logic.h"
#include "report_logic.h"
#include "default_browser.h"
#include "env_logic.h"
#include "ext_refresh_logic.h"
#include "ext_state_logic.h"
#include "updater_logic.h"
#include "perf_logic.h"
#include "zen_layout_logic.h"
#include "liquid_glass_presenter.h"

const char* const kAppVersion = "4.3.2";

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
FB_HANDLER(TrySuspendHandler, ICoreWebView2TrySuspendCompletedHandler,
           HRESULT, BOOL);
FB_HANDLER(PrintToPdfHandler, ICoreWebView2PrintToPdfCompletedHandler,
           HRESULT, BOOL);
FB_HANDLER(ExecuteScriptHandler, ICoreWebView2ExecuteScriptCompletedHandler,
           HRESULT, LPCWSTR);
FB_HANDLER(DownloadBytesHandler, ICoreWebView2BytesReceivedChangedEventHandler,
           ICoreWebView2DownloadOperation*, IUnknown*);
FB_HANDLER(DownloadStateHandler, ICoreWebView2StateChangedEventHandler,
           ICoreWebView2DownloadOperation*, IUnknown*);
FB_HANDLER(FindCountHandler, ICoreWebView2FindMatchCountChangedEventHandler,
           ICoreWebView2Find*, IUnknown*);
FB_HANDLER(FindIndexHandler, ICoreWebView2FindActiveMatchIndexChangedEventHandler,
           ICoreWebView2Find*, IUnknown*);
FB_HANDLER(ExtensionAddHandler, ICoreWebView2ProfileAddBrowserExtensionCompletedHandler,
           HRESULT, ICoreWebView2BrowserExtension*);
FB_HANDLER(ExtensionListHandler, ICoreWebView2ProfileGetBrowserExtensionsCompletedHandler,
           HRESULT, ICoreWebView2BrowserExtensionList*);
FB_HANDLER(GetCookiesHandler, ICoreWebView2GetCookiesCompletedHandler,
           HRESULT, ICoreWebView2CookieList*);
FB_HANDLER(GetPermissionsHandler,
           ICoreWebView2GetNonDefaultPermissionSettingsCompletedHandler,
           HRESULT, ICoreWebView2PermissionSettingCollectionView*);
#undef FB_HANDLER
#define FB_HANDLER1(Name, Iface) \
  struct Name : HandlerBase<Iface, &IID_##Iface> { \
    std::function<HRESULT(HRESULT)> fn; \
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr) override { \
      return fn ? fn(hr) : S_OK; \
    } \
  }
FB_HANDLER1(CapturePreviewHandler, ICoreWebView2CapturePreviewCompletedHandler);
FB_HANDLER1(FindStartHandler, ICoreWebView2FindStartCompletedHandler);
FB_HANDLER1(ExtensionEnableHandler, ICoreWebView2BrowserExtensionEnableCompletedHandler);
FB_HANDLER1(ExtensionRemoveHandler, ICoreWebView2BrowserExtensionRemoveCompletedHandler);
FB_HANDLER1(SetPermissionHandler,
            ICoreWebView2SetPermissionStateCompletedHandler);
#undef FB_HANDLER1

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
H* MakeHandler() {
  H* h = new H();
  h->deleter = [](void* p) { delete static_cast<H*>(p); };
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
// Percorso esteso Windows per file con percorso lungo (>240 caratteri,
// es. file profondi dentro un'estensione Web Store).
std::wstring LongPathW(const std::wstring& path) {
  if (path.size() < 240 || path.rfind(L"\\\\?\\", 0) == 0) return path;
  if (path.size() > 2 && path[1] == L':') return L"\\\\?\\" + path;
  return path;
}
bool EnsureDir(const std::wstring& path) {
  if (path.empty()) return false;
  if (path.size() >= 240 && path.size() > 2 && path[1] == L':') {
    // Segmento per segmento con prefisso esteso: la ricorsione normale
    // si fermerebbe oltre MAX_PATH.
    size_t pos = 3;
    while (pos <= path.size()) {
      size_t next = path.find(L'\\', pos);
      std::wstring part = path.substr(
          0, next == std::wstring::npos ? path.size() : next);
      if (!CreateDirectoryW(LongPathW(part).c_str(), nullptr) &&
          GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
      if (next == std::wstring::npos) break;
      pos = next + 1;
    }
    return true;
  }
  if (CreateDirectoryW(path.c_str(), nullptr)) return true;
  if (GetLastError() == ERROR_ALREADY_EXISTS) return true;
  size_t pos = path.find_last_of(L"\\/");
  if (pos == std::wstring::npos || pos <= 2) return false;
  if (!EnsureDir(path.substr(0, pos))) return false;
  return CreateDirectoryW(path.c_str(), nullptr) ||
         GetLastError() == ERROR_ALREADY_EXISTS;
}
bool FileExists(const std::wstring& path) {
  DWORD a = GetFileAttributesW(LongPathW(path).c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
int64_t FileSizeOf(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(LongPathW(path).c_str(), GetFileExInfoStandard, &d)) return -1;
  return (int64_t)(((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow);
}
bool ReadFileBytes(const std::wstring& path, std::string& out) {
  HANDLE h = CreateFileW(LongPathW(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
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
  HANDLE h = CreateFileW(LongPathW(path).c_str(), GENERIC_WRITE, 0, nullptr,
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
  std::string searchEngine = "google";
  std::string homepage;
  std::string startup = "newtab";  // newtab/session/homepage
  std::string theme = "light";     // 4.1.0 Liquid Glass chiaro (dark/light/system)
  int zoom = 100;
  bool adblock = true;
  bool cosmetic = true;
  bool aggressive = false;  // shieldsMode == "aggressive"
  bool fingerprint = true;
  bool httpsUpgrade = true;
  bool blockThirdPartyCookies = true;
  bool hardwareAcceleration = true;
  bool lightMode = true;  // GPU software di default (meno RAM)
  bool memorySaver = true;
  bool prewarmEngine = true;  // 3.5.6: environment WebView2 in idle/intent
  bool autoUpdateCheck = true;
  bool bookmarksBar = false;
  bool sidebarCompact = false;  // 4.1.0 sidebar Zen compatta
  bool liquidGlass401 = false; // migrazione tema chiaro una tantum
  bool material420 = false;    // migrazione Material Expressive una tantum
  std::string customSearch;  // template con %s
  std::string secureDns = "off";  // off/cloudflare/google/quad9
  bool autofill = false;
  bool passwordSave = false;
  bool extensions = true;  // 3.4.6: attive di default (niente loop riavvio)
  bool extensionsMigrated358 = false;  // 3.5.8: migrazione una tantum
  std::vector<std::string> pinnedExtensions;  // icone toolbar (per profilo)
  bool extPinsSet = false;  // false = mostra le prime attive in automatico
  std::string accent = "orange";  // preset oppure custom
  bool forceDark = false;
  bool trackingPrevention = true;
  std::string language = "en";  // en/it/es/fr/de/pt (default inglese)
  // Tema personalizzato per profilo (3.4.0). I colori sono #RRGGBB;
  // customTheme=false conserva esattamente palette 3.3.1.
  bool customTheme = false;
  std::string customBg = "#17181c";
  std::string customSurface = "#24262b";
  std::string customText = "#f1f3f4";
  std::string customAccent = "#f45d22";
  std::string customNtBg1 = "#24262b";
  std::string customNtBg2 = "#111216";
  std::string newTabBg = "gradient";  // gradient/solid/glow/dots/minimal
  int cornerRadius = 16;              // 0..28, scala i raggi UI
  std::string density = "comfortable";  // compact/comfortable/spacious
  std::vector<std::string> whitelist;
};

HWND g_hwnd = nullptr;
ComPtr<ICoreWebView2Environment> g_env;

std::wstring g_baseDir;    // %LOCALAPPDATA%\FraBrowser
std::wstring g_profileDir; // ...\WebView2 (profilo stabile, cookie/login)
std::wstring g_dataFile;   // ...\frabrowser-data.json
HANDLE g_instanceMutex = nullptr;  // un solo processo sul profilo
std::wstring g_listCache;  // ...\frabrowser-adblock-lists.json
std::wstring g_downloadDir;
std::string g_webview2Version;

Settings g_settings;
int64_t g_adblockTotal = 0;
// Profilo WebView2 attivo ("" = principale storico). La UI lo aggiorna
// a ogni cambio profilo: estensioni/cancellazione dati senza scheda web
// devono colpire il profilo attivo, mai per sbaglio il principale.
std::string g_activeWebProfile;
// Liste Shields compatte (3.0.2): ~103k domini in un unico blob ordinato
// + offset, invece di unordered_set<string> con una allocazione per
// dominio (decine di MB e frammentazione nel processo nativo).
struct DomainStore {
  std::string blob;
  std::vector<uint32_t> offsets;
  size_t size() const { return offsets.size(); }
  bool empty() const { return offsets.empty(); }
  std::string_view At(size_t i) const {
    size_t begin = offsets[i];
    size_t end = (i + 1 < offsets.size() ? offsets[i + 1] - 1 : blob.size());
    return std::string_view(blob.data() + begin, end - begin);
  }
  bool Contains(std::string_view needle) const {
    size_t lo = 0, hi = offsets.size();
    while (lo < hi) {
      size_t mid = lo + (hi - lo) / 2;
      int cmp = At(mid).compare(needle);
      if (cmp == 0) return true;
      if (cmp < 0) lo = mid + 1; else hi = mid;
    }
    return false;
  }
  static DomainStore Build(std::vector<std::string>&& domains) {
    std::sort(domains.begin(), domains.end());
    domains.erase(std::unique(domains.begin(), domains.end()), domains.end());
    DomainStore out;
    size_t total = 0;
    for (const std::string& d : domains) total += d.size() + 1;
    out.blob.reserve(total);
    out.offsets.reserve(domains.size());
    for (const std::string& d : domains) {
      out.offsets.push_back((uint32_t)out.blob.size());
      out.blob += d;
      out.blob.push_back('\0');
    }
    if (!out.blob.empty()) out.blob.pop_back();
    return out;
  }
  static DomainStore BuildFromSet(const std::unordered_set<std::string>& set) {
    std::vector<std::string> domains(set.begin(), set.end());
    return Build(std::move(domains));
  }
};
DomainStore g_blockedDomains;
struct ListInfo {
  int64_t count = 0;
  int64_t updated = 0;  // ms epoch, 0 = mai
  std::string source = "incorporata";
} g_listInfo;
std::atomic<bool> g_updatingLists{false};
std::unordered_map<std::string, ULONGLONG> g_upgradedRecently;  // anti-loop

bool g_osFullscreen = false;
WINDOWPLACEMENT g_savedPlacement{};
LONG_PTR g_savedStyle = 0;
LONG_PTR g_savedExStyle = 0;
bool g_savedPlacementValid = false;
bool g_envRequested = false;  // environment chiesto (prima pagina web)
bool g_envReady = false;
HRESULT g_envLastHr = S_OK;    // ultimo HRESULT creazione environment
bool g_envFallbackUsed = false;  // environment nato senza options
int64_t g_envFirstFailUs = 0;    // primo fallimento (budget retry)
int64_t g_envRequestUs = 0;
bool g_envPrewarmed = false;
int64_t g_perfStartQpc = 0;   // misura avvio (log diagnostico)
int64_t g_activeTabId = 0;

// API UI nativa (native_ui.inc, inclusa piu' sotto nello stesso TU).
void NativeDispatch(const Json& msg);
void NativeShortcut(const char* action);
void NativeBlocked(int64_t tabId, int64_t count, int64_t total);
void NativeEnvironmentReady();
void NativeLayoutOverlay();
bool NativeIsFullscreen();
void NativeSetFullscreenFlag(bool fs);
RECT NativeContentRectPx(int cw, int ch, bool fullscreen);
int NativeContentRadiusPx();
void NativeLoadData();
bool NativeProbeTrueGlass();
void NativeCreateControls();
bool NativeGlassAttachFailed();
void NativeRelaunchOpaque(const char* reason);
void NativeStartBrowser();
void NativeOpenExternalUrl(const std::string& url);
std::string g_externalUrl;  // link/file passato da Windows (predefinito)
void NativeBeforeDestroy();
namespace nativeui { void CloseExtPopup(); }  // native_ui.inc
void NativeOnTimer(UINT_PTR id);
void NativeThemeChanged();
void NativeSaveDataNow();
LRESULT NativeWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                      bool& handled);
void EnsureEnvironment(const char* reason = "pagina");
void PrewarmEnvironment(const char* reason);
bool NativeIsProfileLocked();
void StartEnvironment(int mode);
void CleanupOldExe();
void PerfMark(const char* label);
void PerfDuration(const char* label, int64_t startUs);
void PerfSlow(const char* label, double ms);
int64_t PerfNowUs();
void SetOsFullscreen(bool on);
bool FocusActiveWebView();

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
HANDLE g_logHandle = INVALID_HANDLE_VALUE;
HINSTANCE g_instance = nullptr;
bool g_bootstrapTried = false;
bool g_runtimeDetected = false;  // runtime gia presente: mai installer
bool g_envDiagLogged = false;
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
  char head[80];
  snprintf(head, sizeof(head), "[%04d-%02d-%02d %02d:%02d:%02d.%03d] ",
           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
           st.wMilliseconds);
  std::string line = std::string(head) + msg + "\r\n";
  // 3.5.6: handle persistente. Prima ogni riga apriva/scriveva/chiudeva
  // il file sul thread UI: con antivirus/disco lento il log stesso
  // ritardava avvio environment e prima navigazione.
  if (g_logHandle == INVALID_HANDLE_VALUE)
    g_logHandle = CreateFileW(g_logFile.c_str(), FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (g_logHandle == INVALID_HANDLE_VALUE) return;
  DWORD wrote = 0;
  if (!WriteFile(g_logHandle, line.data(), (DWORD)line.size(), &wrote,
                 nullptr)) {
    CloseHandle(g_logHandle);
    g_logHandle = INVALID_HANDLE_VALUE;
  }
}
void LogLineW(const std::wstring& msg) { LogLine(WideToUtf8(msg)); }
// 4.2.0 candidata: se il processo muore prima della finestra, il
// log deve dirlo. Registra codice/indirizzo/thread e lascia poi
// proseguire la gestione normale di Windows (WER).
LONG WINAPI StartupCrashFilter(EXCEPTION_POINTERS* ep) {
  char buf[256];
  DWORD code = ep && ep->ExceptionRecord
                   ? ep->ExceptionRecord->ExceptionCode : 0;
  void* addr = ep && ep->ExceptionRecord
                   ? ep->ExceptionRecord->ExceptionAddress : nullptr;
  snprintf(buf, sizeof(buf),
           "CRASH non gestito: codice=0x%08lX indirizzo=%p thread=%lu",
           (unsigned long)code, addr,
           (unsigned long)GetCurrentThreadId());
  LogLine(buf);
  // 4.2.1: stack trace come RVA rispetto alla base exe, cosi' il
  // log da solo basta a simbolizzare il ciclo (niente PDB sul PC
  // dell'utente). Buffer statico: con stack overflow lo stack e'
  // quasi esaurito, niente allocazioni.
  static void* frames[24];
  USHORT n = CaptureStackBackTrace(0, 24, frames, nullptr);
  uintptr_t base = (uintptr_t)GetModuleHandleW(nullptr);
  char line[192];
  snprintf(line, sizeof(line), "CRASH stack: base=%p frame=%u",
           (void*)base, (unsigned)n);
  LogLine(line);
  for (USHORT i = 0; i < n && i < 24; ++i) {
    uintptr_t rva = (uintptr_t)frames[i] - base;
    snprintf(line, sizeof(line), "CRASH frame %u RVA=0x%llX", (unsigned)i,
             (unsigned long long)rva);
    LogLine(line);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

// ------------------------------------------------- collegamenti Windows
// Nome fisso "FraBrowser.lnk": la ricerca Start mostra FraBrowser, mai
// FraBrowser.exe. Ogni avvio aggiorna lo stesso file (niente doppioni),
// cosi' percorso/icona seguono update e spostamenti dell'exe portable.
// Preferenza globale in %LOCALAPPDATA%\FraBrowser\shortcuts.ini, fuori
// dai profili: cambiare profilo non crea/cancella collegamenti.
bool ShortcutEnabled(bool desktop) {
  std::string text;
  bool startMenu = true, desk = true;
  if (ReadFileBytes(g_baseDir + L"\\shortcuts.ini", text))
    fblogic::ParseShortcutPrefs(text, startMenu, desk);
  return desktop ? desk : startMenu;
}
bool CreateOrUpdateShortcut(const std::wstring& linkPath,
                            const std::wstring& exePath) {
  size_t slash = linkPath.find_last_of(L"\\/");
  if (slash != std::wstring::npos) EnsureDir(linkPath.substr(0, slash));
  IShellLinkW* link = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IShellLinkW, (void**)&link);
  if (FAILED(hr) || !link) return false;
  std::wstring workDir = exePath;
  size_t exeSlash = workDir.find_last_of(L"\\/");
  if (exeSlash != std::wstring::npos) workDir = workDir.substr(0, exeSlash);
  link->SetPath(exePath.c_str());
  link->SetWorkingDirectory(workDir.c_str());
  link->SetIconLocation(exePath.c_str(), 0);
  link->SetDescription(L"FraBrowser");
  IPersistFile* file = nullptr;
  hr = link->QueryInterface(IID_IPersistFile, (void**)&file);
  if (SUCCEEDED(hr) && file) {
    hr = file->Save(linkPath.c_str(), TRUE);
    file->Release();
  }
  link->Release();
  return SUCCEEDED(hr);
}
bool RemoveOurShortcut(const std::wstring& linkPath) {
  if (!FileExists(linkPath)) return true;
  IShellLinkW* link = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IShellLinkW, (void**)&link);
  if (FAILED(hr) || !link) return false;
  IPersistFile* file = nullptr;
  hr = link->QueryInterface(IID_IPersistFile, (void**)&file);
  bool ours = false;
  if (SUCCEEDED(hr) && file && SUCCEEDED(file->Load(linkPath.c_str(), STGM_READ))) {
    wchar_t target[32768] = {};
    if (SUCCEEDED(link->GetPath(target, 32768, nullptr, 0)))
      ours = fblogic::IsFraBrowserExePath(WideToUtf8(target));
  }
  if (file) file->Release();
  link->Release();
  // Cancella solo un FraBrowser.lnk che punta davvero a FraBrowser.exe:
  // un collegamento omonimo dell'utente verso altro resta intatto.
  return !ours || DeleteFileW(linkPath.c_str()) != FALSE;
}
void SyncShortcuts() {
  wchar_t exeBuf[32768] = {};
  DWORD n = GetModuleFileNameW(nullptr, exeBuf, 32768);
  if (!n || n >= 32768) return;
  const std::wstring exePath = exeBuf;
  struct Target { KNOWNFOLDERID folder; bool desktop; const char* label; };
  const Target targets[] = {{FOLDERID_Programs, false, "Start"},
                            {FOLDERID_Desktop, true, "Desktop"}};
  for (const Target& t : targets) {
    std::wstring dir = KnownFolder(t.folder);
    if (dir.empty()) continue;
    std::wstring linkPath = dir + L"\\FraBrowser.lnk";
    bool ok = ShortcutEnabled(t.desktop)
                  ? CreateOrUpdateShortcut(linkPath, exePath)
                  : RemoveOurShortcut(linkPath);
    LogLine(std::string("Collegamento ") + t.label + ": " +
            (ok ? "ok" : "FALLITO") + " " + WideToUtf8(linkPath));
  }
}
void SetShortcutEnabled(bool desktop, bool enabled) {
  bool startMenu = ShortcutEnabled(false);
  bool desk = ShortcutEnabled(true);
  if (desktop) desk = enabled; else startMenu = enabled;
  WriteFileAtomic(g_baseDir + L"\\shortcuts.ini",
                  fblogic::ShortcutPrefsText(startMenu, desk));
  SyncShortcuts();
}
// Candidatura browser predefinito (3.5.3): registrata a ogni avvio
// come i collegamenti, cosi' percorso exe segue update/spostamenti
// portable. Registrarsi NON cambia il predefinito: la scelta resta
// all'utente in Impostazioni Windows (UserChoice protetto).
void SyncDefaultBrowserRegistration() {
  wchar_t exeBuf[32768] = {};
  DWORD n = GetModuleFileNameW(nullptr, exeBuf, 32768);
  if (!n || n >= 32768) return;
  bool ok = fbdefault::RegisterDefaultBrowser(exeBuf);
  LogLine(std::string("Browser predefinito: registrazione ") +
          (ok ? "ok" : "FALLITA"));
}
// Primo argomento esterno (URL http/https o file .html/.htm) passato
// da Windows quando FraBrowser e' il predefinito / "Apri con".
std::string ExternalUrlFromCommandLine() {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return "";
  std::string found;
  for (int i = 1; i < argc && found.empty(); ++i) {
    std::string arg = WideToUtf8(argv[i]);
    found = fblogic::ExternalArgToUrl(arg);
    if (found.empty() && !arg.empty() && arg[0] != '-') {
      // Percorso relativo a un file HTML esistente.
      std::string low = ToLower(arg);
      if ((EndsWith(low, ".html") || EndsWith(low, ".htm")) &&
          FileExists(argv[i])) {
        wchar_t full[32768] = {};
        if (GetFullPathNameW(argv[i], 32768, full, nullptr))
          found = fblogic::ExternalArgToUrl(WideToUtf8(full));
      }
    }
  }
  LocalFree(argv);
  return found;
}

// ------------------------------------------------- profilo stabile (3.0.7)
// Cookie/login WebView2 vivono in %LOCALAPPDATA%\FraBrowser\WebView2,
// indipendenti da dove sta FraBrowser.exe e dalla versione. L'updater
// sostituisce solo l'exe: mai ClearBrowsingData, mai cartella profilo
// alternativa vuota (era il bug: al riavvio post-update il nuovo
// processo partiva mentre il vecchio chiudeva, l'environment sul
// profilo occupato falliva e il fallback WebView2-alt mostrava un
// profilo senza cookie).
bool DirExists(const std::wstring& path) {
  DWORD a = GetFileAttributesW(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
int64_t FileMtimeOf(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d))
    return 0;
  ULARGE_INTEGER u;
  u.LowPart = d.ftLastWriteTime.dwLowDateTime;
  u.HighPart = d.ftLastWriteTime.dwHighDateTime;
  return (int64_t)(u.QuadPart / 10000);  // ms circa, solo confronti
}
std::wstring CookieFileOf(const std::wstring& profileDir) {
  std::wstring modern = profileDir + L"\\EBWebView\\Default\\Network\\Cookies";
  if (FileExists(modern)) return modern;
  std::wstring legacy = profileDir + L"\\EBWebView\\Default\\Cookies";
  return FileExists(legacy) ? legacy : modern;
}
int64_t ProfileCookieBytes(const std::wstring& profileDir) {
  int64_t n = FileSizeOf(CookieFileOf(profileDir));
  return n < 0 ? 0 : n;
}
bool ProfileHasCookies(const std::wstring& profileDir) {
  // Un profilo WebView2 appena creato ha un DB cookie piccolo/vuoto:
  // sopra questa soglia ci sono cookie veri da preservare.
  return ProfileCookieBytes(profileDir) > 8192;
}
bool CopyTree(const std::wstring& src, const std::wstring& dst) {
  if (!EnsureDir(dst)) return false;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((src + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return false;
  bool ok = true;
  do {
    std::wstring name = fd.cFileName;
    if (name == L"." || name == L"..") continue;
    std::wstring from = src + L"\\" + name;
    std::wstring to = dst + L"\\" + name;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      if (!CopyTree(from, to)) ok = false;
    } else if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) {
      ok = false;
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return ok;
}
std::wstring TimestampSuffix() {
  SYSTEMTIME st;
  GetLocalTime(&st);
  wchar_t buf[32];
  swprintf(buf, 32, L"%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth,
           st.wDay, st.wHour, st.wMinute, st.wSecond);
  return buf;
}
// Recupero una tantum: se il profilo stabile e' vuoto ma un profilo
// alternativo/legacy (WebView2-alt delle versioni precedenti, roaming,
// accanto all'exe) contiene cookie veri, lo si promuove a profilo
// stabile senza cancellare nulla: l'eventuale profilo vuoto viene
// rinominato in backup. Se il profilo stabile ha gia' cookie, non si
// tocca niente (gli altri restano su disco come backup).
void RecoverProfileIfNeeded(const std::wstring& exeDir,
                            const std::wstring& roamingDir) {
  LogLineW(L"Profilo WebView2 stabile: " + g_profileDir + L" (cookie " +
           std::to_wstring(ProfileCookieBytes(g_profileDir)) + L" byte)");
  if (ProfileHasCookies(g_profileDir)) return;
  std::vector<std::wstring> candidates;
  candidates.push_back(g_baseDir + L"\\WebView2-alt");
  if (!roamingDir.empty())
    candidates.push_back(roamingDir + L"\\FraBrowser\\WebView2");
  if (!exeDir.empty()) {
    candidates.push_back(exeDir + L"\\WebView2");
    candidates.push_back(exeDir + L"\\FraBrowser\\WebView2");
  }
  for (const std::wstring& cand : candidates) {
    if (cand == g_profileDir || !DirExists(cand) ||
        !ProfileHasCookies(cand))
      continue;
    LogLineW(L"Recupero profilo con cookie da: " + cand + L" (cookie " +
             std::to_wstring(ProfileCookieBytes(cand)) + L" byte)");
    std::wstring backup;
    if (DirExists(g_profileDir)) {
      backup = g_baseDir + L"\\WebView2-backup-" + TimestampSuffix();
      if (!MoveFileExW(g_profileDir.c_str(), backup.c_str(), 0)) {
        LogLine("Recupero profilo: rinomina profilo vuoto in backup "
                "fallita, GetLastError=" +
                std::to_string(GetLastError()) + ", non tocco nulla");
        return;
      }
      LogLineW(L"Profilo vuoto conservato in: " + backup);
    }
    bool moved = MoveFileExW(cand.c_str(), g_profileDir.c_str(), 0) != FALSE;
    if (!moved) moved = CopyTree(cand, g_profileDir);
    if (moved && ProfileHasCookies(g_profileDir)) {
      LogLineW(L"Profilo recuperato in: " + g_profileDir);
      return;
    }
    LogLine("Recupero profilo fallito: ripristino il profilo precedente");
    if (DirExists(g_profileDir)) {
      std::wstring failed =
          g_baseDir + L"\\WebView2-failed-" + TimestampSuffix();
      MoveFileExW(g_profileDir.c_str(), failed.c_str(), 0);
    }
    if (!backup.empty())
      MoveFileExW(backup.c_str(), g_profileDir.c_str(), 0);
    return;
  }
}
// Se frabrowser-data.json manca/e' vuoto dopo un update, ripristina
// l'ultimo backup pre-update invece di ripartire da zero.
void RestoreDataBackupIfNeeded() {
  if (FileSizeOf(g_dataFile) > 2) return;
  std::wstring dir = g_baseDir + L"\\backup";
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\frabrowser-data-before-*.json").c_str(),
                            &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  std::wstring best;
  int64_t bestMtime = -1;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    std::wstring path = dir + L"\\" + fd.cFileName;
    int64_t mt = FileMtimeOf(path);
    if (FileSizeOf(path) > 2 && mt > bestMtime) {
      bestMtime = mt;
      best = path;
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  if (!best.empty() &&
      CopyFileW(best.c_str(), g_dataFile.c_str(), FALSE))
    LogLineW(L"Dati ripristinati da backup pre-update: " + best);
}
// Perf UI (3.0.3): log solo operazioni lente (>8 ms), max 1/sec, cosi'
// il log diagnostico dice cosa blocca click/menu senza diventare lui
// stesso il collo di bottiglia (LogLine apre/scrive/chiude il file).
int64_t PerfNowUs() {
  static const int64_t freq = [] {
    LARGE_INTEGER f{};
    QueryPerformanceFrequency(&f);
    return (int64_t)f.QuadPart;
  }();
  LARGE_INTEGER now{};
  QueryPerformanceCounter(&now);
  return freq ? now.QuadPart * 1000000 / freq : 0;
}
void PerfSlow(const char* label, double ms) {
  if (ms < 8.0) return;
  static int64_t lastLogUs = 0;
  int64_t now = PerfNowUs();
  if (now - lastLogUs < 1000000) return;
  lastLogUs = now;
  char buf[192];
  snprintf(buf, sizeof(buf), "Perf: %s lento %.1f ms", label, ms);
  LogLine(buf);
}
struct PerfScope {
  const char* label;
  int64_t startUs;
  explicit PerfScope(const char* l) : label(l), startUs(PerfNowUs()) {}
  ~PerfScope() { PerfSlow(label, (PerfNowUs() - startUs) / 1000.0); }
};
void SetErrorDetail(const std::wstring& detail) {
  g_lastErrorDetail = detail;
  LogLineW(L"ERRORE: " + detail);
}

const UINT WM_APP_LISTS_DONE = WM_APP + 1;
const UINT WM_APP_UPDATE = WM_APP + 2;
const UINT WM_APP_EXT = WM_APP + 3;  // job estensioni Web Store (3.2.0)
const UINT WM_APP_EXT_SEARCH = WM_APP + 4;  // ricerca Web Store (3.2.1)
const UINT WM_APP_ENV_RETRY = WM_APP + 51;
int g_envRetryMode = 0;
int g_envCurrentMode = 0;
const UINT_PTR TIMER_LISTS = 1;
const UINT_PTR TIMER_UPDATE_FIRST = 3;
const UINT_PTR TIMER_PREWARM = 4;
const UINT_PTR TIMER_DEFERRED_SYNC = 5;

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
DomainStore BuiltinStore() {
  std::vector<std::string> domains;
  domains.reserve(sizeof(kBuiltinDomains) / sizeof(kBuiltinDomains[0]));
  for (const char* d : kBuiltinDomains) domains.emplace_back(d);
  return DomainStore::Build(std::move(domains));
}

// ---------------------------------------------------------------------- URL
std::string HostOf(const std::string& url) {
  // Una sola allocazione (3.5.14): indici su url, niente substr auth/host
  // intermedi; gira su ogni richiesta web (Shields).
  size_t scheme = url.find("://");
  if (scheme == std::string::npos) return std::string();
  size_t begin = scheme + 3;
  size_t end = url.find_first_of("/?#", begin);
  if (end == std::string::npos) end = url.size();
  size_t at = url.rfind('@', end - 1);
  if (at != std::string::npos && at >= begin) begin = at + 1;
  size_t hostEnd = end;
  if (begin < end && url[begin] == '[') {  // IPv6
    size_t close = url.find(']', begin);
    if (close != std::string::npos && close < end) {
      begin += 1;
      hostEnd = close;
    }
  } else {
    size_t colon = url.find(':', begin);
    if (colon != std::string::npos && colon < end) hostEnd = colon;
  }
  std::string host = ToLower(url.substr(begin, hostEnd - begin));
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
bool SuffixMatch(const std::string& host, const DomainStore& set) {
  std::string_view h(host);
  while (true) {
    if (set.Contains(h)) return true;
    size_t dot = h.find('.');
    if (dot == std::string_view::npos) return false;
    h.remove_prefix(dot + 1);
  }
}
bool IsWhitelisted(const std::string& host) {
  if (host.empty()) return false;
  for (const std::string& w : g_settings.whitelist)
    if (fbperf::HostMatchesDomain(host, w)) return true;
  return false;
}
// Domini core mai bloccati da Shields: senza questi YouTube perde header,
// miniature, avatar o video. Gli annunci restano bloccati sui domini ad
// veri (doubleclick, googlesyndication, googleadservices, ecc.).
bool IsCriticalDomain(const std::string& host) {
  static const char* const kCritical[] = {
      "youtube.com", "youtu.be", "youtube-nocookie.com", "ytimg.com",
      "googlevideo.com", "ggpht.com", "googleusercontent.com", "gstatic.com",
  };
  for (const char* d : kCritical)
    if (fbperf::HostMatchesDomain(host, d)) return true;
  return false;
}
// Vista senza allocazioni (perf_logic.h): confronti per richiesta.
std::string_view Registrable(const std::string& host) {
  return fbperf::RegistrableView(host);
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
  // Cambio profilo (3.4.0): riparti dai default, altrimenti campi
  // assenti nel nuovo profilo erediterebbero valori del precedente.
  std::vector<std::string> keepWhitelist = g_settings.whitelist;
  g_settings = Settings{};
  g_settings.whitelist = std::move(keepWhitelist);
  g_settings.searchEngine = settings.GetStr("searchEngine", g_settings.searchEngine);
  g_settings.homepage = settings.GetStr("homepage", g_settings.homepage);
  g_settings.startup = settings.GetStr("startup", g_settings.startup);
  g_settings.theme = settings.GetStr("theme", g_settings.theme);
  if (settings.HasNum("zoom")) g_settings.zoom = (int)settings.GetNum("zoom", 100);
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
  g_settings.lightMode = settings.GetBool("lightMode", g_settings.lightMode);
  g_settings.memorySaver =
      settings.GetBool("memorySaver", g_settings.memorySaver);
  g_settings.prewarmEngine =
      settings.GetBool("prewarmEngine", g_settings.prewarmEngine);
  g_settings.autoUpdateCheck =
      settings.GetBool("autoUpdateCheck", g_settings.autoUpdateCheck);
  g_settings.bookmarksBar =
      settings.GetBool("bookmarksBar", g_settings.bookmarksBar);
  g_settings.sidebarCompact =
      settings.GetBool("sidebarCompact", g_settings.sidebarCompact);
  g_settings.customSearch = settings.GetStr("customSearch", g_settings.customSearch);
  g_settings.secureDns = settings.GetStr("secureDns", g_settings.secureDns);
  g_settings.autofill = settings.GetBool("autofill", g_settings.autofill);
  g_settings.passwordSave =
      settings.GetBool("passwordSave", g_settings.passwordSave);
  g_settings.extensions = settings.GetBool("extensions", g_settings.extensions);
  g_settings.extensionsMigrated358 =
      settings.GetBool("extensionsMigrated358", false);
  // 3.5.8 migrazione una tantum: le versioni <=3.4.5 salvavano
  // "extensions":false (vecchio default) a ogni salvataggio dati,
  // quindi il falso restava per sempre anche dopo il nuovo default
  // attivo della 3.4.6 e il motore nasceva senza estensioni.
  // Senza marker forziamo attivo una volta sola; dopo, il toggle in
  // Impostazioni torna a essere rispettato.
  if (!g_settings.extensionsMigrated358) {
    if (!g_settings.extensions)
      LogLine("Estensioni: migrazione 3.5.8, impostazione salvata "
              "spenta da vecchia versione -> attiva");
    g_settings.extensions = true;
    g_settings.extensionsMigrated358 = true;
  }
  g_settings.extPinsSet = settings.GetBool("extPinsSet", false);
  g_settings.pinnedExtensions.clear();
  if (const Json* pins = settings.Find("pinnedExtensions");
      pins && pins->type == Json::Arr)
    for (const Json& v : pins->arr)
      if (v.type == Json::Str && !v.str.empty())
        g_settings.pinnedExtensions.push_back(ToLower(v.str));
  g_settings.accent = settings.GetStr("accent", g_settings.accent);
  g_settings.forceDark = settings.GetBool("forceDark", g_settings.forceDark);
  g_settings.trackingPrevention =
      settings.GetBool("trackingPrevention", g_settings.trackingPrevention);
  // Lingua: default inglese per i nuovi utenti. Chi ha gia' dati salvati
  // senza la chiave (versioni <=3.1.0, UI italiana) resta in italiano:
  // niente cambio a sorpresa, dati/cookie intatti, scelta in Impostazioni.
  if (settings.Find("language"))
    g_settings.language = settings.GetStr("language", "en");
  else
    g_settings.language = "it";
  const Json* mode = settings.Find("shieldsMode");
  if (mode && mode->type == Json::Str)
    g_settings.aggressive = (mode->str == "aggressive");
  g_settings.customTheme =
      settings.GetBool("customTheme", g_settings.customTheme);
  g_settings.customBg = settings.GetStr("customBg", g_settings.customBg);
  g_settings.customSurface =
      settings.GetStr("customSurface", g_settings.customSurface);
  g_settings.customText =
      settings.GetStr("customText", g_settings.customText);
  g_settings.customAccent =
      settings.GetStr("customAccent", g_settings.customAccent);
  g_settings.customNtBg1 =
      settings.GetStr("customNtBg1", g_settings.customNtBg1);
  g_settings.customNtBg2 =
      settings.GetStr("customNtBg2", g_settings.customNtBg2);
  g_settings.newTabBg = settings.GetStr("newTabBg", g_settings.newTabBg);
  if (settings.HasNum("cornerRadius"))
    g_settings.cornerRadius =
        std::max(0, std::min(28, (int)settings.GetNum("cornerRadius", 16)));
  g_settings.density = settings.GetStr("density", g_settings.density);
  g_settings.liquidGlass401 = settings.GetBool("liquidGlass401", false);
  // 4.1.0: rivoluzione Liquid Glass chiaro confermata da Valerio.
  // Migrazione esplicita una tantum per profilo: tema chiaro se non
  // c'e' un tema personalizzato; dati/cookie intatti. Dopo, qualunque
  // scelta tema dell'utente viene rispettata (flag salvato).
  if (!g_settings.liquidGlass401) {
    if (!g_settings.customTheme) g_settings.theme = "light";
    g_settings.liquidGlass401 = true;
  }
  g_settings.material420 = settings.GetBool("material420", false);
  // 4.2.0 Material 3 Expressive richiesto da Valerio: chiaro tonale
  // una tantum per profilo, tema personalizzato rispettato; dopo la
  // scelta tema resta dell'utente. Dati/cookie intatti.
  if (!g_settings.material420) {
    if (!g_settings.customTheme) g_settings.theme = "light";
    g_settings.material420 = true;
  }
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
  g_settings.whitelist.clear();
  if (const Json* w = data.Find("adblockWhitelist")) ApplyWhitelistJson(*w);
  g_adblockTotal = data.HasNum("adblockTotal")
                       ? (int64_t)data.GetNum("adblockTotal", 0)
                       : 0;
}

// Script Shields con la config corrente al posto di __FB_CONFIG__.
std::wstring ShieldsScript() {
  // Cache: script+config ricostruiti solo se cambia la configurazione.
  static std::wstring cached;
  static std::string cachedKey;
  std::string key = std::string(g_settings.adblock ? "1" : "0") +
                    (g_settings.cosmetic ? "1" : "0") +
                    (g_settings.aggressive ? "1" : "0") +
                    (g_settings.fingerprint ? "1" : "0") +
                    (g_settings.forceDark ? "1" : "0");
  for (const std::string& w : g_settings.whitelist) key += "|" + w;
  if (!cached.empty() && key == cachedKey) return cached;
  Json cfg = Json::MakeObj();
  cfg.Set("enabled", Json::MakeBool(g_settings.adblock));
  cfg.Set("cosmetic", Json::MakeBool(g_settings.cosmetic));
  cfg.Set("aggressive", Json::MakeBool(g_settings.aggressive));
  cfg.Set("fingerprint", Json::MakeBool(g_settings.fingerprint));
  cfg.Set("forceDark", Json::MakeBool(g_settings.forceDark));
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
  cached = Utf8ToWide(script);
  cachedKey = key;
  return cached;
}

// ------------------------------------------- opzioni environment (manuale)
// WebView2EnvironmentOptions.h richiede WRL: implementazione COM a mano.
struct EnvOptions : ICoreWebView2EnvironmentOptions,
                    ICoreWebView2EnvironmentOptions2,
                    ICoreWebView2EnvironmentOptions3,
                    ICoreWebView2EnvironmentOptions4,
                    ICoreWebView2EnvironmentOptions5,
                    ICoreWebView2EnvironmentOptions6,
                    ICoreWebView2EnvironmentOptions7,
                    ICoreWebView2EnvironmentOptions8 {
  std::atomic<long> ref{1};
  void (*deleter)(void*) = nullptr;
  std::wstring additionalArgs, language, targetVersion;
  bool hasArgs = false, hasLanguage = false, hasTarget = false;
  BOOL allowSso = FALSE;
  BOOL exclusiveFolder = FALSE;
  BOOL customCrash = FALSE;
  BOOL trackingPrevention = TRUE;
  BOOL extensionsEnabled = FALSE;
  COREWEBVIEW2_CHANNEL_SEARCH_KIND channelSearchKind =
      COREWEBVIEW2_CHANNEL_SEARCH_KIND_MOST_STABLE;
  COREWEBVIEW2_RELEASE_CHANNELS releaseChannels =
      (COREWEBVIEW2_RELEASE_CHANNELS)(
          COREWEBVIEW2_RELEASE_CHANNELS_STABLE |
          COREWEBVIEW2_RELEASE_CHANNELS_BETA |
          COREWEBVIEW2_RELEASE_CHANNELS_DEV |
          COREWEBVIEW2_RELEASE_CHANNELS_CANARY);
  COREWEBVIEW2_SCROLLBAR_STYLE scrollbarStyle =
      COREWEBVIEW2_SCROLLBAR_STYLE_DEFAULT;
  std::vector<ComPtr<ICoreWebView2CustomSchemeRegistration>> schemes;
  EnvOptions() {
    // 3.5.9 root cause E_INVALIDARG: la vecchia implementazione
    // restituiva TargetCompatibleBrowserVersion="" allocata. L'SDK
    // ufficiale inizializza sempre una versione valida; una stringa
    // vuota viene rifiutata dal loader. Usa il runtime rilevato (mai
    // una versione SDK futura rispetto al runtime installato).
    std::wstring runtime = Utf8ToWide(g_webview2Version);
    bool valid = !runtime.empty();
    for (wchar_t c : runtime)
      if (!((c >= L'0' && c <= L'9') || c == L'.')) valid = false;
    targetVersion = valid ? runtime : L"120.0.0.0";
    hasTarget = true;
  }
  static HRESULT CopyOut(const std::wstring& v, bool has, LPWSTR* out) {
    if (!out) return E_POINTER;
    // Come WebView2EnvironmentOptions.h: proprieta' non impostata =
    // nullptr con S_OK, MAI stringa vuota allocata.
    if (!has || v.empty()) { *out = nullptr; return S_OK; }
    size_t bytes = (v.size() + 1) * sizeof(wchar_t);
    *out = (LPWSTR)CoTaskMemAlloc(bytes);
    if (!*out) return E_OUTOFMEMORY;
    memcpy(*out, v.c_str(), bytes);
    return S_OK;
  }
  static HRESULT SetString(std::wstring& dst, bool& has, LPCWSTR v) {
    has = v != nullptr && v[0] != L'\0';
    dst = has ? v : L"";
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_ICoreWebView2EnvironmentOptions)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions2)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions2*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions3)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions3*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions4)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions4*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions5)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions5*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions6)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions6*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions7)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions7*>(this);
    else if (riid == IID_ICoreWebView2EnvironmentOptions8)
      *ppv = static_cast<ICoreWebView2EnvironmentOptions8*>(this);
    else { *ppv = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)++ref; }
  ULONG STDMETHODCALLTYPE Release() override {
    long r = --ref;
    if (r == 0 && deleter) deleter(this);
    return (ULONG)r;
  }
  HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* v) override {
    return CopyOut(additionalArgs, hasArgs, v);
  }
  HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR v) override {
    return SetString(additionalArgs, hasArgs, v);
  }
  HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* v) override {
    return CopyOut(language, hasLanguage, v);
  }
  HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR v) override {
    return SetString(language, hasLanguage, v);
  }
  HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* v) override {
    return CopyOut(targetVersion, hasTarget, v);
  }
  HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR v) override {
    // Mai vuota: ricadi sulla versione valida di default.
    if (!v || !v[0]) {
      EnvOptions fresh;
      targetVersion = fresh.targetVersion;
      hasTarget = true;
      return S_OK;
    }
    return SetString(targetVersion, hasTarget, v);
  }
  HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* v) override {
    if (!v) return E_POINTER; *v = allowSso; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL v) override {
    allowSso = v ? TRUE : FALSE; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_ExclusiveUserDataFolderAccess(BOOL* v) override {
    if (!v) return E_POINTER; *v = exclusiveFolder; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_ExclusiveUserDataFolderAccess(BOOL v) override {
    exclusiveFolder = v ? TRUE : FALSE; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_IsCustomCrashReportingEnabled(BOOL* v) override {
    if (!v) return E_POINTER; *v = customCrash; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_IsCustomCrashReportingEnabled(BOOL v) override {
    customCrash = v ? TRUE : FALSE; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetCustomSchemeRegistrations(
      UINT32* count, ICoreWebView2CustomSchemeRegistration*** regs) override {
    if (!count || !regs) return E_POINTER;
    *count = 0; *regs = nullptr;
    if (schemes.empty()) return S_OK;
    *regs = (ICoreWebView2CustomSchemeRegistration**)CoTaskMemAlloc(
        schemes.size() * sizeof(ICoreWebView2CustomSchemeRegistration*));
    if (!*regs) return E_OUTOFMEMORY;
    for (size_t i = 0; i < schemes.size(); ++i) {
      (*regs)[i] = schemes[i].Get();
      if ((*regs)[i]) (*regs)[i]->AddRef();
    }
    *count = (UINT32)schemes.size();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetCustomSchemeRegistrations(
      UINT32 count, ICoreWebView2CustomSchemeRegistration** regs) override {
    if (count && !regs) return E_POINTER;
    schemes.clear();
    for (UINT32 i = 0; i < count; ++i)
      if (regs[i]) {
        regs[i]->AddRef();
        schemes.push_back(ComPtr<ICoreWebView2CustomSchemeRegistration>(regs[i]));
      }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_EnableTrackingPrevention(BOOL* v) override {
    if (!v) return E_POINTER; *v = trackingPrevention; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_EnableTrackingPrevention(BOOL v) override {
    trackingPrevention = v ? TRUE : FALSE; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_AreBrowserExtensionsEnabled(BOOL* v) override {
    if (!v) return E_POINTER; *v = extensionsEnabled; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_AreBrowserExtensionsEnabled(BOOL v) override {
    extensionsEnabled = v ? TRUE : FALSE; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_ChannelSearchKind(
      COREWEBVIEW2_CHANNEL_SEARCH_KIND* v) override {
    if (!v) return E_POINTER; *v = channelSearchKind; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_ChannelSearchKind(
      COREWEBVIEW2_CHANNEL_SEARCH_KIND v) override {
    channelSearchKind = v; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_ReleaseChannels(
      COREWEBVIEW2_RELEASE_CHANNELS* v) override {
    if (!v) return E_POINTER; *v = releaseChannels; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_ReleaseChannels(
      COREWEBVIEW2_RELEASE_CHANNELS v) override {
    releaseChannels = v; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_ScrollBarStyle(
      COREWEBVIEW2_SCROLLBAR_STYLE* v) override {
    if (!v) return E_POINTER; *v = scrollbarStyle; return S_OK;
  }
  HRESULT STDMETHODCALLTYPE put_ScrollBarStyle(
      COREWEBVIEW2_SCROLLBAR_STYLE v) override {
    scrollbarStyle = v; return S_OK;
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
  bool suspended = false;
  bool controllerRequested = false;
  RECT lastContainerRect{0, 0, -1, -1};
  bool lastContainerVisible = false;
  int lastContainerRadius = -1;
  bool lastContainerFullscreen = false;
  RECT lastBounds{0, 0, -1, -1};
  bool lastCtrlVisible = false;
  bool ctrlVisibleSet = false;
  bool incognito = false;
  std::string profile;           // "" = profilo principale
  bool muted = false;
  std::string pageHost;          // cache host pagina (niente SourceOf per richiesta)
  int memoryLevel = -1;          // -1 ignoto, 0 normal, 1 low
  ULONGLONG lastBlockedNotify = 0;
  int64_t controllerRequestUs = 0;
  int64_t navStartUs = 0;
};
std::map<int64_t, std::shared_ptr<Tab>> g_tabs;
int64_t g_splitTabId = 0;  // seconda scheda in split view (0 = nessuna)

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

// Argomenti Chromium per ridurre RAM (2.1.5). Misura reale 2.1.0:
// 160,7 MB Nuova scheda, processo GPU separato 64,8 MB.
// --in-process-gpu: GPU nel processo browser, niente processo GPU
// separato (accelerazione hardware resta attiva). Toggle spento:
// --disable-gpu. Niente argomenti che toccano video/DRM/codec/Shields.
// Se la creazione environment con options fallisce, HandleEnvFailure
// riprova con options=nullptr: l'avvio non si rompe mai per gli args.
std::wstring BuildBrowserArguments() {
  // 3.0.2: YouTube home reale 529,0 MB / 9 processi. Non e' la UI
  // nativa (10,7 MB Nuova scheda): sono renderer/site-isolation,
  // utility, GPU/software raster e cache del motore. Modalita'
  // leggera (default) stringe processi/cache/heap senza disattivare
  // site isolation (sicurezza) e senza toccare codec/DRM/Shields.
  // Se environment con options fallisce si riprova options=nullptr.
  const bool light = g_settings.lightMode || !g_settings.hardwareAcceleration;
  std::wstring args =
      L"--disable-features=Translate,MediaRouter,OptimizationHints,"
      L"AutofillServerCommunication,InterestFeedContentSuggestions,"
      L"CalculateNativeWinOcclusion,msSmartScreenProtection,"
      L"EdgeShoppingAssistant,msEdgeCollections,BackForwardCache,"
      L"SpareRendererForSitePerProcess,Prerender2,SpeculationRules,"
      L"NoStatePrefetch,NetworkPrediction ";
  if (light)
    args += L"--disable-features=AudioServiceOutOfProcess ";
  args +=
      L"--disable-component-update --disable-domain-reliability "
      L"--disable-sync --disable-breakpad --no-first-run "
      L"--disable-default-apps "
      L"--disable-gpu-shader-disk-cache "
      L"--disable-gpu-process-high-mem-buffer "
      L"--max-unused-resource-memory-usage-percentage=5 ";
  args += light ? L"--renderer-process-limit=2 "
                  L"--disk-cache-size=67108864 --media-cache-size=16777216 "
                  L"--js-flags=--max-old-space-size=192 "
                  L"--enable-low-end-device-mode "
                : L"--renderer-process-limit=4 "
                  L"--disk-cache-size=134217728 --media-cache-size=33554432 "
                  L"--js-flags=--max-old-space-size=256 "
                  L"--force-gpu-mem-available-mb=96 ";
  if (!g_settings.extensions) args += L"--disable-extensions ";
  if (g_settings.secureDns == "cloudflare")
    args += L"--enable-features=DnsOverHttps "
            L"--dns-over-https-templates=https://cloudflare-dns.com/dns-query ";
  else if (g_settings.secureDns == "google")
    args += L"--enable-features=DnsOverHttps "
            L"--dns-over-https-templates=https://dns.google/dns-query ";
  else if (g_settings.secureDns == "quad9")
    args += L"--enable-features=DnsOverHttps "
            L"--dns-over-https-templates=https://dns.quad9.net/dns-query ";
  if (light)
    args += L"--disable-gpu --disable-gpu-compositing "
            L"--disable-accelerated-2d-canvas "
            L"--disable-accelerated-video-decode "
            L"--disable-accelerated-video-encode "
            L"--disable-gpu-rasterization --disable-oop-rasterization "
            L"--num-raster-threads=2";
  return args;
}
void SetMemoryLevel(const std::shared_ptr<Tab>& tab, bool low) {
  if (!tab || !tab->web) return;
  const int level = low ? 1 : 0;
  if (tab->memoryLevel == level) return;
  ComPtr<ICoreWebView2_19> web19 =
      QueryTo<ICoreWebView2_19>(tab->web.Get(), IID_ICoreWebView2_19);
  if (web19 &&
      SUCCEEDED(web19->put_MemoryUsageTargetLevel(
          low ? COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW
              : COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL)))
    tab->memoryLevel = level;
}


void SuspendTab(const std::shared_ptr<Tab>& tab) {
  if (!tab || !tab->web || tab->suspended || tab->id == g_activeTabId) return;
  ComPtr<ICoreWebView2_3> web3 =
      QueryTo<ICoreWebView2_3>(tab->web.Get(), IID_ICoreWebView2_3);
  if (!web3) return;
  const int64_t id = tab->id;
  auto* h = MakeHandler<TrySuspendHandler>(
      [id](HRESULT hr, BOOL ok) -> HRESULT {
        std::shared_ptr<Tab> t = FindTab(id);
        if (t && SUCCEEDED(hr) && ok) {
          t->suspended = true;
          LogLine("tab sospesa id=" + std::to_string((long long)id));
        }
        return S_OK;
      });
  web3->TrySuspend(h);
  ReleaseHandler(h);
}
void ResumeTab(const std::shared_ptr<Tab>& tab) {
  if (!tab || !tab->web || !tab->suspended) return;
  ComPtr<ICoreWebView2_3> web3 =
      QueryTo<ICoreWebView2_3>(tab->web.Get(), IID_ICoreWebView2_3);
  if (web3) web3->Resume();
  tab->suspended = false;
}

// ---------------------------------------------------------------- bridge UI
Json ListInfoJson() {
  Json j = Json::MakeObj();
  j.Set("count", Json::MakeNum((double)g_listInfo.count));
  j.Set("updated", Json::MakeNum((double)g_listInfo.updated));
  j.Set("source", Json::MakeStr(g_listInfo.source));
  return j;
}
void SendToUi(const Json& msg) { NativeDispatch(msg); }
void SendShortcut(const char* action) { NativeShortcut(action); }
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

// ------------------------------------------------------- opzioni sito (3.5.7)
// Pulsante tune/lucchetto stile Chrome: connessione, cookie del sito e
// permessi persistenti per origine via ICoreWebView2Profile4. Nessun
// handler PermissionRequested: senza handler WebView2 mostra il suo
// prompt di default e onora lo stato salvato nel profilo.
std::string OriginOfUrl(const std::string& url) {
  size_t scheme = url.find("://");
  if (scheme == std::string::npos) return std::string();
  std::string proto = ToLower(url.substr(0, scheme));
  if (proto != "http" && proto != "https") return std::string();
  size_t begin = scheme + 3;
  size_t end = url.find_first_of("/?#", begin);
  std::string auth = url.substr(begin, end == std::string::npos
                                           ? std::string::npos
                                           : end - begin);
  size_t at = auth.rfind('@');
  if (at != std::string::npos) auth = auth.substr(at + 1);
  if (auth.empty()) return std::string();
  return proto + "://" + ToLower(auth);
}
const char* SitePermissionName(COREWEBVIEW2_PERMISSION_KIND kind) {
  switch (kind) {
    case COREWEBVIEW2_PERMISSION_KIND_CAMERA: return "camera";
    case COREWEBVIEW2_PERMISSION_KIND_MICROPHONE: return "microphone";
    case COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS: return "notifications";
    case COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION: return "geolocation";
    default: return nullptr;
  }
}
bool SitePermissionKind(const std::string& name,
                        COREWEBVIEW2_PERMISSION_KIND& kind) {
  if (name == "camera") kind = COREWEBVIEW2_PERMISSION_KIND_CAMERA;
  else if (name == "microphone") kind = COREWEBVIEW2_PERMISSION_KIND_MICROPHONE;
  else if (name == "notifications") kind = COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS;
  else if (name == "geolocation") kind = COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION;
  else return false;
  return true;
}
ComPtr<ICoreWebView2Profile4> SiteProfile4(ICoreWebView2* web) {
  ComPtr<ICoreWebView2_13> web13 =
      web ? QueryTo<ICoreWebView2_13>(web, IID_ICoreWebView2_13)
          : ComPtr<ICoreWebView2_13>();
  ComPtr<ICoreWebView2Profile> profile;
  if (web13) web13->get_Profile(profile.Out());
  return profile ? QueryTo<ICoreWebView2Profile4>(
                       profile.Get(), IID_ICoreWebView2Profile4)
                 : ComPtr<ICoreWebView2Profile4>();
}
ComPtr<ICoreWebView2CookieManager> SiteCookieManager(ICoreWebView2* web) {
  ComPtr<ICoreWebView2_2> web2 =
      web ? QueryTo<ICoreWebView2_2>(web, IID_ICoreWebView2_2)
          : ComPtr<ICoreWebView2_2>();
  ComPtr<ICoreWebView2CookieManager> manager;
  if (web2) web2->get_CookieManager(manager.Out());
  return manager;
}
struct SiteInfoRequest {
  int64_t tabId = 0;
  std::string url;
  std::string origin;
  int pending = 0;
  int cookieCount = -1;
  bool permissionsSupported = false;
  std::map<std::string, int> permissions;
  std::string error;
};
void FinishSiteInfoPart(const std::shared_ptr<SiteInfoRequest>& req) {
  if (--req->pending > 0) return;
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("site-info"));
  m.Set("id", Json::MakeNum((double)req->tabId));
  m.Set("url", Json::MakeStr(req->url));
  m.Set("origin", Json::MakeStr(req->origin));
  m.Set("cookieCount", Json::MakeNum((double)req->cookieCount));
  m.Set("permissionsSupported", Json::MakeBool(req->permissionsSupported));
  Json perms = Json::MakeObj();
  for (const auto& kv : req->permissions)
    perms.Set(kv.first, Json::MakeNum((double)kv.second));
  m.Set("permissions", std::move(perms));
  if (!req->error.empty()) m.Set("error", Json::MakeStr(req->error));
  SendToUi(m);
}
void RequestSiteInfo(int64_t tabId) {
  auto tab = FindTab(tabId);
  auto req = std::make_shared<SiteInfoRequest>();
  req->tabId = tabId;
  req->url = tab && tab->web ? SourceOf(tab->web.Get())
                             : tab ? tab->url : std::string();
  req->origin = OriginOfUrl(req->url);
  if (!tab || !tab->web || req->origin.empty()) {
    req->pending = 1;
    if (req->origin.empty()) req->error = "internal";
    FinishSiteInfoPart(req);
    return;
  }
  // Cookie per URL corrente (conteggio reale, valori mai esposti alla UI).
  if (auto manager = SiteCookieManager(tab->web.Get())) {
    ++req->pending;
    auto* h = MakeHandler<GetCookiesHandler>(
        [req](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
          if (SUCCEEDED(hr) && list) {
            UINT32 count = 0;
            if (SUCCEEDED(list->get_Count(&count)))
              req->cookieCount = (int)count;
          }
          FinishSiteInfoPart(req);
          return S_OK;
        });
    HRESULT hr = manager->GetCookies(Utf8ToWide(req->url).c_str(), h);
    ReleaseHandler(h);
    if (FAILED(hr)) FinishSiteInfoPart(req);
  }
  // Permessi non-default del profilo, filtrati sull'origine corrente.
  if (auto profile4 = SiteProfile4(tab->web.Get())) {
    req->permissionsSupported = true;
    ++req->pending;
    std::string origin = req->origin;
    auto* h = MakeHandler<GetPermissionsHandler>(
        [req, origin](HRESULT hr,
                      ICoreWebView2PermissionSettingCollectionView* list)
            -> HRESULT {
          if (SUCCEEDED(hr) && list) {
            UINT32 count = 0;
            list->get_Count(&count);
            for (UINT32 i = 0; i < count; ++i) {
              ComPtr<ICoreWebView2PermissionSetting> setting;
              if (FAILED(list->GetValueAtIndex(i, setting.Out())) || !setting)
                continue;
              COREWEBVIEW2_PERMISSION_KIND kind =
                  COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
              COREWEBVIEW2_PERMISSION_STATE state =
                  COREWEBVIEW2_PERMISSION_STATE_DEFAULT;
              LPWSTR originP = nullptr;
              setting->get_PermissionKind(&kind);
              setting->get_PermissionState(&state);
              std::string settingOrigin;
              if (SUCCEEDED(setting->get_PermissionOrigin(&originP)))
                settingOrigin = TakeCoString(originP);
              while (!settingOrigin.empty() && settingOrigin.back() == '/')
                settingOrigin.pop_back();
              const char* name = SitePermissionName(kind);
              if (name && ToLower(settingOrigin) == origin)
                req->permissions[name] = (int)state;
            }
          }
          FinishSiteInfoPart(req);
          return S_OK;
        });
    HRESULT hr = profile4->GetNonDefaultPermissionSettings(h);
    ReleaseHandler(h);
    if (FAILED(hr)) FinishSiteInfoPart(req);
  }
  if (req->pending == 0) {
    req->pending = 1;
    req->error = "unsupported";
    FinishSiteInfoPart(req);
  }
}
void SendSiteToast(const std::string& title, const std::string& body) {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("toast"));
  m.Set("title", Json::MakeStr(title));
  m.Set("body", Json::MakeStr(body));
  SendToUi(m);
}
void SetSitePermission(int64_t tabId, const std::string& name, int state) {
  auto tab = FindTab(tabId);
  COREWEBVIEW2_PERMISSION_KIND kind;
  std::string url = tab && tab->web ? SourceOf(tab->web.Get()) : std::string();
  std::string origin = OriginOfUrl(url);
  auto profile4 = tab && tab->web ? SiteProfile4(tab->web.Get())
                                  : ComPtr<ICoreWebView2Profile4>();
  if (!profile4 || origin.empty() || !SitePermissionKind(name, kind) ||
      state < 0 || state > 2) {
    SendSiteToast("Opzioni sito",
                  "Permessi non disponibili per questa pagina o runtime.");
    RequestSiteInfo(tabId);
    return;
  }
  auto* h = MakeHandler<SetPermissionHandler>(
      [tabId](HRESULT hr) -> HRESULT {
        if (FAILED(hr))
          SendSiteToast("Opzioni sito",
                        "WebView2 non ha salvato il permesso.");
        RequestSiteInfo(tabId);
        return S_OK;
      });
  HRESULT hr = profile4->SetPermissionState(
      kind, Utf8ToWide(origin).c_str(),
      (COREWEBVIEW2_PERMISSION_STATE)state, h);
  ReleaseHandler(h);
  if (FAILED(hr)) {
    SendSiteToast("Opzioni sito", "WebView2 non ha salvato il permesso.");
    RequestSiteInfo(tabId);
  }
}
void DeleteSiteCookies(int64_t tabId) {
  auto tab = FindTab(tabId);
  std::string url = tab && tab->web ? SourceOf(tab->web.Get()) : std::string();
  auto manager = tab && tab->web ? SiteCookieManager(tab->web.Get())
                                 : ComPtr<ICoreWebView2CookieManager>();
  if (!manager || OriginOfUrl(url).empty()) {
    SendSiteToast("Cookie del sito", "Cookie non disponibili qui.");
    RequestSiteInfo(tabId);
    return;
  }
  auto* h = MakeHandler<GetCookiesHandler>(
      [tabId, manager](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
        int deleted = 0;
        if (SUCCEEDED(hr) && list) {
          UINT32 count = 0;
          list->get_Count(&count);
          for (UINT32 i = 0; i < count; ++i) {
            ComPtr<ICoreWebView2Cookie> cookie;
            if (SUCCEEDED(list->GetValueAtIndex(i, cookie.Out())) && cookie &&
                SUCCEEDED(manager->DeleteCookie(cookie.Get())))
              ++deleted;
          }
        }
        SendSiteToast(
            "Cookie del sito",
            deleted ? "Eliminati " + std::to_string(deleted) +
                          " cookie di questo sito. Potrebbe servirti "
                          "accedere di nuovo."
                    : "Nessun cookie da eliminare per questo sito.");
        RequestSiteInfo(tabId);
        return S_OK;
      });
  HRESULT hr = manager->GetCookies(Utf8ToWide(url).c_str(), h);
  ReleaseHandler(h);
  if (FAILED(hr)) {
    SendSiteToast("Cookie del sito", "Eliminazione non riuscita.");
    RequestSiteInfo(tabId);
  }
}

// -------------------------------------------------------------------- layout
double g_dpiScaleCache = 0;
double DpiScale() {
  // Cache (3.0.3): S() e' chiamato centinaia di volte per paint/input;
  // GetDpiForWindow a ogni chiamata era lavoro ripetuto sul percorso
  // caldo. Invalidata in WM_DPICHANGED (NativeInvalidateDpiCache).
  if (g_dpiScaleCache > 0) return g_dpiScaleCache;
  typedef UINT(WINAPI * GetDpiForWindowFn)(HWND);
  static GetDpiForWindowFn fn = (GetDpiForWindowFn)GetProcAddress(
      GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
  UINT dpi = (fn && g_hwnd) ? fn(g_hwnd) : 96;
  g_dpiScaleCache = dpi ? dpi / 96.0 : 1.0;
  return g_dpiScaleCache;
}
void NativeInvalidateDpiCache() { g_dpiScaleCache = 0; }
// Contenitori HWND separati per UI e per ogni scheda: i controller
// WebView2 sono finestre figlie del contenitore, cosi' z-order,
// visibilita' e bounds del contenuto sono sotto il nostro controllo
// esplicito (prima UI e schede condividevano lo stesso HWND padre e
// la UI a tutto schermo restava sopra il contenuto delle schede:
// navigazione ok, pagina invisibile).
bool FocusActiveWebView();  // definita sotto, dopo LayoutTabs
LRESULT CALLBACK ContainerProc(HWND hwnd, UINT msg, WPARAM wParam,
                               LPARAM lParam) {
  if (msg == WM_SETFOCUS || msg == WM_LBUTTONDOWN ||
      msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN) {
    // Il click sulla pagina deve dare il focus alla WebView, non al
    // contenitore nativo: altrimenti frecce volume/seek e shortcut
    // del sito (YouTube) non arrivano mai al player.
    FocusActiveWebView();
    if (msg == WM_SETFOCUS) return 0;
  }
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
  // 4.1.0: stessa geometria Zen della UI (sidebar + card flottante).
  return NativeContentRectPx(cw, ch, fullscreen);
}
void LayoutTabs() {
  if (!g_hwnd) return;
  RECT client{};
  GetClientRect(g_hwnd, &client);
  const int cw = client.right - client.left;
  const int ch = client.bottom - client.top;
  if (cw <= 0 || ch <= 0) return;
  RECT full = ContentRect(cw, ch, false);
  bool split = g_splitTabId != 0 && g_splitTabId != g_activeTabId &&
               FindTab(g_splitTabId) != nullptr;
  int mid = (full.left + full.right) / 2;
  for (auto& kv : g_tabs) {
    Tab& t = *kv.second;
    const bool active = (t.id == g_activeTabId);
    const bool splitTab = split && t.id == g_splitTabId;
    if (active || splitTab) {
      RECT rect = t.fullscreen && active ? ContentRect(cw, ch, true)
                  : !split ? full
                  : active ? RECT{full.left, full.top, mid - 6, full.bottom}
                           : RECT{mid + 6, full.top, full.right, full.bottom};
      const int w = std::max(0L, rect.right - rect.left);
      const int h = std::max(0L, rect.bottom - rect.top);
      {
        // 4.3.2: regione aggiornata anche a bounds invariati se
        // raggio/fullscreen cambiano; maschere overlay coprono il
        // visual WebView2 se resta squadrato sopra la shell.
        int radius = (t.fullscreen && active) ? 0 : NativeContentRadiusPx();
        bool boundsChanged = !EqualRect(&t.lastContainerRect, &rect) ||
                             !t.lastContainerVisible;
        bool regionChanged = boundsChanged ||
                             t.lastContainerRadius != radius ||
                             t.lastContainerFullscreen != (t.fullscreen && active);
        if (t.container && boundsChanged) {
          SetWindowPos(t.container, HWND_BOTTOM, rect.left, rect.top, w, h,
                       SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
        }
        if (t.container && regionChanged) {
          if (radius <= 0) {
            SetWindowRgn(t.container, nullptr, FALSE);
          } else {
            HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1,
                                          radius * 2, radius * 2);
            if (rgn) SetWindowRgn(t.container, rgn, FALSE);
          }
          t.lastContainerRadius = radius;
          t.lastContainerFullscreen = (t.fullscreen && active);
        }
        if (t.container && boundsChanged) {
          t.lastContainerRect = rect;
          t.lastContainerVisible = true;
        }
      }
      SetMemoryLevel(kv.second, g_settings.memorySaver || g_settings.lightMode);
      if (t.ctrl) {
        RECT r{0, 0, w, h};
        bool boundsChanged = !EqualRect(&t.lastBounds, &r);
        if (boundsChanged) {
          t.ctrl->put_Bounds(r);
          t.lastBounds = r;
        }
        if (!t.ctrlVisibleSet || !t.lastCtrlVisible) {
          t.ctrl->put_IsVisible(TRUE);
          t.lastCtrlVisible = true;
          t.ctrlVisibleSet = true;
          boundsChanged = true;
        }
        if (boundsChanged) t.ctrl->NotifyParentWindowPositionChanged();
      }
    } else {
      SetMemoryLevel(kv.second, true);
      if (t.ctrl && (!t.ctrlVisibleSet || t.lastCtrlVisible)) {
        t.ctrl->put_IsVisible(FALSE);
        t.lastCtrlVisible = false;
        t.ctrlVisibleSet = true;
        t.ctrl->NotifyParentWindowPositionChanged();
      }
      if (t.container && t.lastContainerVisible) {
        ShowWindow(t.container, SW_HIDE);
        t.lastContainerVisible = false;
      }
    }
  }
  NativeLayoutOverlay();
}
bool FocusActiveWebView() {
  std::shared_ptr<Tab> t = FindTab(g_activeTabId);
  if (!t || !t->ctrl) return false;
  return SUCCEEDED(t->ctrl->MoveFocus(
      COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC));
}
void ActivateTab(int64_t id) {
  g_activeTabId = id;
  LayoutTabs();
  std::shared_ptr<Tab> t = FindTab(id);
  ResumeTab(t);
  if (!FocusActiveWebView() && id == 0 && g_hwnd) SetFocus(g_hwnd);
}

// Vero fullscreen OS: niente barra titolo ne' taskbar. Salva stile,
 // ex-style e WINDOWPLACEMENT (posizione, dimensioni, massimizzata) e
 // li ripristina all'uscita. La finestra copre il monitor intero ed e'
 // topmost solo durante il fullscreen.
void SetOsFullscreen(bool on) {
  if (!g_hwnd || on == g_osFullscreen) {
    if (on == g_osFullscreen) LayoutTabs();
    return;
  }
  if (on) {
    g_savedPlacement.length = sizeof(g_savedPlacement);
    g_savedPlacementValid =
        GetWindowPlacement(g_hwnd, &g_savedPlacement) != FALSE;
    g_savedStyle = GetWindowLongPtrW(g_hwnd, GWL_STYLE);
    g_savedExStyle = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
    HMONITOR monitor =
        MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor, &mi)) return;
    // Da massimizzata, Windows clampa SetWindowPos all'area di lavoro:
    // prima ripristina (placement salvato sopra), poi popup monitor.
    if (IsZoomed(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
    g_osFullscreen = true;
    NativeSetFullscreenFlag(true);
    SetWindowLongPtrW(g_hwnd, GWL_STYLE,
                      (g_savedStyle & ~(WS_CAPTION | WS_THICKFRAME |
                                        WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                                        WS_SYSMENU)) |
                          WS_POPUP);
    SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE,
                      g_savedExStyle & ~(WS_EX_DLGMODALFRAME |
                                         WS_EX_WINDOWEDGE |
                                         WS_EX_CLIENTEDGE |
                                         WS_EX_STATICEDGE));
    SetWindowPos(g_hwnd, HWND_TOPMOST, mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left,
                 mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    LogLine("Fullscreen OS attivo");
  } else {
    g_osFullscreen = false;
    NativeSetFullscreenFlag(false);
    if (g_savedStyle)
      SetWindowLongPtrW(g_hwnd, GWL_STYLE, g_savedStyle);
    if (g_savedExStyle)
      SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, g_savedExStyle);
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    if (g_savedPlacementValid)
      SetWindowPlacement(g_hwnd, &g_savedPlacement);
    LogLine("Fullscreen OS disattivo, finestra ripristinata");
  }
  LayoutTabs();
  if (g_hwnd) {
    InvalidateRect(g_hwnd, nullptr, FALSE);
    UpdateWindow(g_hwnd);
  }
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
  if (vk == VK_ESCAPE && g_osFullscreen) {
    args->put_Handled(TRUE);
    std::shared_ptr<Tab> t = FindTab(g_activeTabId);
    if (t && t->web)
      t->web->ExecuteScript(
          L"if(document.fullscreenElement)document.exitFullscreen();",
          nullptr);
    SetOsFullscreen(false);
    return S_OK;
  }
  const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
  const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
  const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
  const char* action = nullptr;
  if (vk == VK_F11) action = "fullscreen";
  else if (vk == VK_F12) action = "devtools";
  else if (vk == VK_F5 && !ctrl && !alt) action = "reload";
  else if (alt && !ctrl && vk == VK_LEFT) action = "back";
  else if (alt && !ctrl && vk == VK_RIGHT) action = "forward";
  else if (ctrl && !alt && shift) {
    switch (vk) {
      case 'T': action = "reopen-tab"; break;
      case 'N': action = "incognito"; break;
      case 'M': action = "profiles"; break;
      case 'B': action = "bookmarks-bar"; break;
      case 'O': action = "bookmarks"; break;
      case 'I': action = "devtools"; break;
      case VK_TAB: action = "prev-tab"; break;
      default: break;
    }
  } else if (ctrl && !alt && !shift) {
    switch (vk) {
      case 'T': action = "new-tab"; break;
      case 'W': action = "close-tab"; break;
      case 'L': action = "focus-address"; break;
      case 'R': action = "reload"; break;
      case 'D': action = "bookmark"; break;
      case 'F': action = "find"; break;
      case 'P': action = "print"; break;
      case 'S': action = "save-pdf"; break;
      case 'J': action = "downloads"; break;
      case 'H': action = "history"; break;
      case VK_TAB: action = "next-tab"; break;
      case VK_OEM_PLUS: case VK_ADD: action = "zoom-in"; break;
      case VK_OEM_MINUS: case VK_SUBTRACT: action = "zoom-out"; break;
      case '0': action = "zoom-reset"; break;
      default:
        if (vk >= '1' && vk <= '8') {
          std::string a = "tab-" + std::to_string(vk - '0');
          args->put_Handled(TRUE);
          SendShortcut(a.c_str());
          return S_OK;
        }
        break;
    }
  }
  if (!action) return S_OK;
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
void ConfigureWebView(ICoreWebView2* web) {
  ComPtr<ICoreWebView2Settings> settings;
  if (SUCCEEDED(web->get_Settings(settings.Out())) && settings) {
    settings->put_IsStatusBarEnabled(FALSE);
    settings->put_IsWebMessageEnabled(FALSE);
    settings->put_AreHostObjectsAllowed(FALSE);
    // Autofill/password solo se Valerio li attiva in Impostazioni:
    // di default off (meno processi utility e superficie).
    ComPtr<ICoreWebView2Settings4> settings4 =
        QueryTo<ICoreWebView2Settings4>(settings.Get(),
                                        IID_ICoreWebView2Settings4);
    if (settings4) {
      settings4->put_IsGeneralAutofillEnabled(g_settings.autofill ? TRUE : FALSE);
      settings4->put_IsPasswordAutosaveEnabled(g_settings.passwordSave ? TRUE : FALSE);
    }
  }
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
  // Endpoint annunci YouTube first-party sicuri da bloccare: statistiche
  // annuncio e pagead. NON googlevideo.com: li' viaggia anche il video
  // vero, bloccarlo romperebbe la riproduzione (pre-roll gestito da
  // Shields sul player: skip/mute/velocita').
  if (fbperf::HostMatchesDomain(host, "youtube.com") &&
      (url.find("/api/stats/ads") != std::string::npos ||
       url.find("/pagead/") != std::string::npos ||
       url.find("/ptracking") != std::string::npos)) {
    SetSyntheticResponse(args, 403, L"Forbidden", L"");
    ++tab->blocked;
    ++g_adblockTotal;
    return S_OK;
  }

  if (tab->pageHost.empty()) tab->pageHost = HostOf(SourceOf(sender));
  const std::string& pageHost = tab->pageHost;
  if (pageHost == "frabrowser.local" || IsWhitelisted(pageHost)) return S_OK;

  // Mai bloccare domini core o richieste first-party dello stesso sito:
  // le regole EasyList/EasyPrivacy con opzioni ($domain=, $third-party...)
  // qui sono ridotte a soli domini, quindi senza questa guardia una regola
  // contestuale potrebbe rompere parti essenziali della pagina.
  bool block = false;
  if (!IsCriticalDomain(host) && Registrable(host) != Registrable(pageHost)) {
    block = SuffixMatch(host, g_blockedDomains);
    if (!block && g_settings.aggressive)
      block = AggressiveMatch(ToLower(url));
  }
  if (block) {
    SetSyntheticResponse(args, 403, L"Forbidden", L"");
    ++tab->blocked;
    ++g_adblockTotal;
    const ULONGLONG now = GetTickCount64();
    if (now - tab->lastBlockedNotify >= 250) {
      tab->lastBlockedNotify = now;
      NativeBlocked(tabId, tab->blocked, g_adblockTotal);
    }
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
struct DownloadItem {
  int64_t id = 0;
  std::string name;
  std::string path;
  std::string url;
  int state = 0;  // 0 in corso, 1 completato, 2 interrotto
  int64_t received = 0;
  int64_t total = 0;
  bool canResume = false;
  std::string profile;  // profilo utente proprietario del download
  ComPtr<ICoreWebView2DownloadOperation> op;
};
std::vector<DownloadItem> g_downloads;
int64_t g_nextDownloadId = 1;
void NotifyDownloads() {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("downloads"));
  SendToUi(m);
}
void RefreshDownload(DownloadItem& d) {
  if (!d.op) return;
  INT64 v = 0;
  if (SUCCEEDED(d.op->get_BytesReceived(&v))) d.received = v;
  if (SUCCEEDED(d.op->get_TotalBytesToReceive(&v))) d.total = v;
  COREWEBVIEW2_DOWNLOAD_STATE st;
  if (SUCCEEDED(d.op->get_State(&st)))
    d.state = st == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED ? 1
              : st == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED ? 2 : 0;
  BOOL cr = FALSE;
  if (SUCCEEDED(d.op->get_CanResume(&cr))) d.canResume = cr != FALSE;
}
HRESULT OnDownloadStarting(ICoreWebView2DownloadStartingEventArgs* args,
                           const std::string& profile = "") {
  if (!args) return S_OK;
  LPWSTR pathP = nullptr;
  std::wstring suggested;
  if (SUCCEEDED(args->get_ResultFilePath(&pathP)) && pathP) {
    suggested = pathP;
    CoTaskMemFree(pathP);
  }
  ComPtr<ICoreWebView2DownloadOperation> op;
  args->get_DownloadOperation(op.Out());
  std::string uri;
  if (op) {
    LPWSTR uriP = nullptr;
    if (SUCCEEDED(op->get_Uri(&uriP))) uri = TakeCoString(uriP);
  }
  if (suggested.empty() && !uri.empty()) {
    std::string u = uri;
    size_t q = u.find_first_of("?#");
    if (q != std::string::npos) u = u.substr(0, q);
    size_t sl = u.find_last_of('/');
    if (sl != std::string::npos && sl + 1 < u.size())
      suggested = Utf8ToWide(u.substr(sl + 1));
  }
  std::wstring finalPath = UniqueDownloadPath(suggested);
  args->put_ResultFilePath(finalPath.c_str());
  args->put_Handled(TRUE);
  DownloadItem d;
  d.id = g_nextDownloadId++;
  d.path = WideToUtf8(finalPath);
  size_t sl = d.path.find_last_of("\\/");
  d.name = sl == std::string::npos ? d.path : d.path.substr(sl + 1);
  d.url = uri;
  d.profile = profile;
  d.op = op;
  RefreshDownload(d);
  const int64_t did = d.id;
  g_downloads.insert(g_downloads.begin(), std::move(d));
  if (g_downloads.size() > 60) g_downloads.resize(60);
  if (op) {
    EventRegistrationToken tok{};
    auto* hb = MakeHandler<DownloadBytesHandler>(
        [did](ICoreWebView2DownloadOperation*, IUnknown*) -> HRESULT {
          for (auto& it : g_downloads)
            if (it.id == did) { RefreshDownload(it); break; }
          NotifyDownloads();
          return S_OK;
        });
    op->add_BytesReceivedChanged(hb, &tok);
    ReleaseHandler(hb);
    auto* hs = MakeHandler<DownloadStateHandler>(
        [did](ICoreWebView2DownloadOperation*, IUnknown*) -> HRESULT {
          for (auto& it : g_downloads)
            if (it.id == did) { RefreshDownload(it); break; }
          NotifyDownloads();
          return S_OK;
        });
    op->add_StateChanged(hs, &tok);
    ReleaseHandler(hs);
  }
  NotifyDownloads();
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
          if (t && !url.empty()) { t->url = url; t->pageHost = HostOf(url); t->navStartUs = PerfNowUs(); }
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
          if (t && !url.empty()) { t->url = url; t->pageHost = HostOf(url); }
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
          if (t && t->navStartUs) { PerfDuration("navigazione completata", t->navStartUs); t->navStartUs = 0; }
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
          if (id == g_activeTabId) SetOsFullscreen(fs != FALSE);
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
    std::string downloadProfile = tab->incognito ? "\x01incognito"
                                                 : tab->profile;
    auto* h = MakeHandler<DownloadHandler>(
        [downloadProfile](ICoreWebView2*,
                          ICoreWebView2DownloadStartingEventArgs* a) -> HRESULT {
          return OnDownloadStarting(a, downloadProfile);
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

void CreateWebController(const std::shared_ptr<Tab>& tab);
void CreateTab(int64_t id, const std::string& url, double zoom,
               bool incognito = false, const std::string& profile = "",
               bool muted = false) {
  if (id == 0) return;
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
  tab->incognito = incognito;
  tab->profile = profile;
  tab->muted = muted;
  tab->container = CreateContainer();
  g_tabs[id] = tab;
  LogLine("tab-create id=" + std::to_string((long long)id) + " url=" + url);
  if (g_envReady && g_env) CreateWebController(tab);
  else EnsureEnvironment();
}
void CreateWebController(const std::shared_ptr<Tab>& tab) {
  if (!tab || tab->closed || tab->ctrl || tab->controllerRequested || !g_env)
    return;
  tab->controllerRequested = true;
  tab->controllerRequestUs = PerfNowUs();
  auto* h = MakeHandler<CtrlCompletedHandler>(
      [tab](HRESULT hr, ICoreWebView2Controller* ctrl) -> HRESULT {
        tab->controllerRequested = false;
        LogLine("tab controller completato id=" +
                std::to_string((long long)tab->id) + " hr=" +
                WideToUtf8(HrHex(hr)) + " ctrl=" + (ctrl ? "si" : "no"));
        if (FAILED(hr) || !ctrl || tab->closed) {
          if (ctrl && tab->closed) ctrl->Close();
          if (FindTab(tab->id) == tab) g_tabs.erase(tab->id);
          return S_OK;
        }
        tab->ctrl = ComPtr<ICoreWebView2Controller>(ctrl);
        ctrl->AddRef();
        ComPtr<ICoreWebView2> web;
        if (FAILED(ctrl->get_CoreWebView2(web.Out())) || !web) {
          g_tabs.erase(tab->id);
          return S_OK;
        }
        tab->web = web;
        PerfDuration("controller WebView2 pronto", tab->controllerRequestUs);
        ConfigureWebView(web.Get());
        AttachTabEvents(tab);
        AttachAccelerator(ctrl);
        if (tab->zoom > 0) ctrl->put_ZoomFactor(tab->zoom);
        if (tab->muted) {
          ComPtr<ICoreWebView2_8> web8 =
              QueryTo<ICoreWebView2_8>(web.Get(), IID_ICoreWebView2_8);
          if (web8) web8->put_IsMuted(TRUE);
        }
        InjectShields(tab);
        LayoutTabs();
        std::string target = tab->pendingUrl.empty() ? tab->url : tab->pendingUrl;
        tab->pendingUrl.clear();
        if (!target.empty()) {
          HRESULT navHr = web->Navigate(Utf8ToWide(target).c_str());
          PerfMark("prima navigazione inviata");
          LogLine("tab Navigate id=" + std::to_string((long long)tab->id) +
                  " target=" + target + " hr=" + WideToUtf8(HrHex(navHr)));
        }
        if (tab->id == g_activeTabId)
          ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        NativeDispatch([&] {
          Json m = TabEventBase(tab->id, "controller-ready");
          return m;
        }());
        return S_OK;
      });
  bool usedOptions = false;
  if (tab->incognito || !tab->profile.empty()) {
    ComPtr<ICoreWebView2Environment10> env10 =
        QueryTo<ICoreWebView2Environment10>(g_env.Get(),
                                            IID_ICoreWebView2Environment10);
    ComPtr<ICoreWebView2ControllerOptions> opts;
    if (env10 && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(opts.Out())) &&
        opts) {
      if (!tab->profile.empty())
        opts->put_ProfileName(Utf8ToWide(tab->profile).c_str());
      opts->put_IsInPrivateModeEnabled(tab->incognito ? TRUE : FALSE);
      usedOptions = SUCCEEDED(env10->CreateCoreWebView2ControllerWithOptions(
          tab->container ? tab->container : g_hwnd, opts.Get(), h));
    }
  }
  if (!usedOptions)
    g_env->CreateCoreWebView2Controller(
        tab->container ? tab->container : g_hwnd, h);
  ReleaseHandler(h);
}
void CloseTab(int64_t id) {
  if (g_splitTabId == id) g_splitTabId = 0;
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
  tab->pageHost = HostOf(url);
  LogLine("tab-navigate id=" + std::to_string((long long)id) + " url=" + url +
          " web=" + (tab->web ? "si" : "in attesa controller"));
  ResumeTab(tab);
  if (tab->web)
    tab->web->Navigate(Utf8ToWide(url).c_str());
  else
    tab->pendingUrl = url;
}

// --------------------------------------------------------------------- liste
struct ListsResult;
bool ParseListCache(DomainStore& outStore, int64_t& outUpdated) {
  std::vector<std::string> domains;
  domains.reserve(110000);
  for (const char* d : kBuiltinDomains) domains.emplace_back(d);
  outStore = DomainStore::Build(std::vector<std::string>(domains));
  outUpdated = 0;
  std::string content;
  if (!ReadFileBytes(g_listCache, content) || content.empty()) return false;
  // Parser veloce dedicato: niente DOM JSON per ~100k domini all'avvio.
  // Formato nostro: {"updated":N,"domains":["a.it",...]}.
  size_t up = content.find("\"updated\"");
  if (up != std::string::npos) {
    size_t colon = content.find(':', up);
    if (colon != std::string::npos)
      outUpdated = (int64_t)strtoll(content.c_str() + colon + 1,
                                    nullptr, 10);
  }
  size_t pos = content.find("\"domains\"");
  if (pos == std::string::npos) return false;
  pos = content.find('[', pos);
  if (pos == std::string::npos) return false;
  size_t added = 0;
  while (pos < content.size()) {
    size_t q1 = content.find('"', pos);
    if (q1 == std::string::npos) break;
    size_t q2 = content.find('"', q1 + 1);
    if (q2 == std::string::npos) break;
    if (q2 > q1 + 1 && q2 - q1 < 256) {
      domains.push_back(ToLower(content.substr(q1 + 1, q2 - q1 - 1)));
      ++added;
    }
    pos = q2 + 1;
    size_t bracket = content.find(']', q2);
    size_t nextQuote = content.find('"', pos);
    if (bracket != std::string::npos &&
        (nextQuote == std::string::npos || bracket < nextQuote))
      break;
  }
  if (added > 0) outStore = DomainStore::Build(std::move(domains));
  return added > 0;
}
// Liste cache caricate DOPO la finestra visibile, su thread separato:
// il parsing di ~100k domini non deve ritardare l'avvio (3.0.2).
// Fino ad allora valgono i domini incorporati.
void StartListCacheLoadAsync();  // definita dopo ListsResult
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
  HINTERNET session = WinHttpOpen(L"FraBrowser/4.3.2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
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
  DomainStore domains;
  int64_t updated = 0;
  std::string source = "EasyList + EasyPrivacy";
};
void StartListCacheLoadAsync() {
  std::thread([]() {
    ListsResult* result = new ListsResult();
    result->source = "EasyList + EasyPrivacy (cache)";
    result->ok = ParseListCache(result->domains, result->updated);
    if (!result->ok || !g_hwnd ||
        !PostMessageW(g_hwnd, WM_APP_LISTS_DONE, 0, (LPARAM)result)) {
      delete result;
      return;
    }
    PerfMark("liste cache caricate (async)");
  }).detach();
}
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
      result->domains = DomainStore::BuildFromSet(set);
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
    g_listInfo.source = result->source;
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
void ClearBrowsingDataWithWeb(ICoreWebView2* web, int64_t reqId,
                              const std::vector<std::string>& done,
                              const std::function<void()>& after) {
  ComPtr<ICoreWebView2_13> web13 =
      web ? QueryTo<ICoreWebView2_13>(web, IID_ICoreWebView2_13)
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
    if (after) after();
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
      [reqId, done, after](HRESULT hr) -> HRESULT {
        SendClearDone(reqId, SUCCEEDED(hr), done,
                      SUCCEEDED(hr) ? "" : "cancellazione cookie e cache fallita");
        if (after) after();
        return S_OK;
      });
  HRESULT hr = profile2->ClearBrowsingData(kinds, h);
  ReleaseHandler(h);
  if (FAILED(hr)) {
    SendClearDone(reqId, false, done, "cancellazione cookie e cache fallita");
    if (after) after();
  }
}
struct PendingClear {
  bool active = false;
  int64_t reqId = 0;
  std::vector<std::string> done;
  std::string profile;  // profilo attivo al momento della richiesta
};
PendingClear g_pendingClear;
void ClearData(bool history, bool bookmarks, bool cookies, int64_t reqId) {
  std::vector<std::string> done;
  if (history) done.push_back("cronologia");
  if (bookmarks) done.push_back("preferiti");
  if (!cookies) {
    SendClearDone(reqId, true, done, "");
    return;
  }
  done.push_back("cookie e cache");
  for (auto& kv : g_tabs) {
    if (kv.second->web && !kv.second->incognito &&
        kv.second->profile == g_activeWebProfile) {
      ClearBrowsingDataWithWeb(kv.second->web.Get(), reqId, done, nullptr);
      return;
    }
  }
  // Nessuna pagina web aperta: controller temporaneo solo per il profilo,
  // chiuso subito dopo la cancellazione. La UI resta nativa.
  g_pendingClear.active = true;
  g_pendingClear.reqId = reqId;
  g_pendingClear.done = done;
  g_pendingClear.profile = g_activeWebProfile;
  if (g_envReady && g_env) NativeEnvironmentReady();
  else EnsureEnvironment();
}
void RunPendingClearIfAny() {
  if (!g_pendingClear.active || !g_env) return;
  for (auto& kv : g_tabs) {
    if (kv.second->web && !kv.second->incognito &&
        kv.second->profile == g_pendingClear.profile) {
      PendingClear pc = g_pendingClear;
      g_pendingClear.active = false;
      ClearBrowsingDataWithWeb(kv.second->web.Get(), pc.reqId, pc.done,
                               nullptr);
      return;
    }
  }
  PendingClear pc = g_pendingClear;
  g_pendingClear.active = false;
  HWND container = CreateContainer();
  if (container) ShowWindow(container, SW_HIDE);
  auto* h = MakeHandler<CtrlCompletedHandler>(
      [pc, container](HRESULT hr, ICoreWebView2Controller* ctrl) -> HRESULT {
        ComPtr<ICoreWebView2> web;
        if (SUCCEEDED(hr) && ctrl) ctrl->get_CoreWebView2(web.Out());
        auto cleanup = [ctrl, container]() {
          if (ctrl) ctrl->Close();
          if (container) DestroyWindow(container);
        };
        if (!web) {
          SendClearDone(pc.reqId, false, pc.done,
                        "profilo WebView2 non disponibile");
          cleanup();
          return S_OK;
        }
        ClearBrowsingDataWithWeb(web.Get(), pc.reqId, pc.done, cleanup);
        return S_OK;
      });
  bool usedOptions = false;
  if (!pc.profile.empty()) {
    ComPtr<ICoreWebView2Environment10> env10 =
        QueryTo<ICoreWebView2Environment10>(g_env.Get(),
                                            IID_ICoreWebView2Environment10);
    ComPtr<ICoreWebView2ControllerOptions> opts;
    if (env10 &&
        SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(opts.Out())) &&
        opts) {
      opts->put_ProfileName(Utf8ToWide(pc.profile).c_str());
      opts->put_IsInPrivateModeEnabled(FALSE);
      usedOptions = SUCCEEDED(env10->CreateCoreWebView2ControllerWithOptions(
          container ? container : g_hwnd, opts.Get(), h));
    }
  }
  if (!usedOptions)
    g_env->CreateCoreWebView2Controller(container ? container : g_hwnd, h);
  ReleaseHandler(h);
}
// ------------------------------------------------------------ bridge in arrivo
void Relaunch() {
  wchar_t exePath[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return;
  // Dati salvati prima di spawnare il nuovo processo; il nuovo aspetta
  // l'uscita vera di questo (PID in argomento) prima di aprire il
  // profilo WebView2: niente profilo occupato, niente cookie persi.
  NativeSaveDataNow();
  std::wstring cmd = L"\"" + std::wstring(exePath) +
                     L"\" --fb-relaunch=" +
                     std::to_wstring(GetCurrentProcessId());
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
  std::string location;  // header Location (redirect non seguito)
};
// Richiesta HTTPS. followRedirect=false: restituisce status+Location
// senza scaricare il corpo (controllo release/asset senza GitHub API,
// quindi niente HTTP 403 da limite API anonimo).
HttpsResult HttpsRequest(const std::string& url, const wchar_t* method,
                         bool followRedirect, size_t maxBytes,
                         const std::function<void(size_t, size_t)>& progress,
                         bool noCache = false) {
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
      L"FraBrowser/4.3.2 (+https://github.com/superonepro/FraBrowser)",
      WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
      WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    result.error = "WinHTTP non disponibile";
    return result;
  }
  WinHttpSetTimeouts(session, 20000, 20000, 20000, 60000);
  DWORD redirectPolicy = followRedirect
      ? WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP
      : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy,
                   sizeof(redirectPolicy));
  HINTERNET conn =
      WinHttpConnect(session, Utf8ToWide(host).c_str(),
                     INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(
                             conn, method, Utf8ToWide(path).c_str(), nullptr,
                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             WINHTTP_FLAG_SECURE |
                                 (noCache ? WINHTTP_FLAG_REFRESH : 0))
                       : nullptr;
  // Updater (3.5.11): niente cache WinHTTP/proxy/CDN per controllo
  // release e asset. WINHTTP_FLAG_REFRESH forza reload; header
  // no-cache impediscono risposte stale da intermediari.
  const wchar_t* headers =
      noCache ? L"Accept: */*\r\nCache-Control: no-cache, no-store, "
                L"max-age=0\r\nPragma: no-cache\r\n"
              : L"Accept: */*\r\n";
  if (req && WinHttpSendRequest(req, headers, (DWORD)-1,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, statusSize = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    result.status = (int)status;
    wchar_t locBuf[4096] = {};
    DWORD locSize = sizeof(locBuf);
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION,
                            WINHTTP_HEADER_NAME_BY_INDEX, locBuf, &locSize,
                            WINHTTP_NO_HEADER_INDEX))
      result.location = WideToUtf8(locBuf);
    DWORD64 contentLength = 0;
    DWORD clSize = sizeof(contentLength);
    WinHttpQueryHeaders(req,
                        WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                        WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &clSize,
                        WINHTTP_NO_HEADER_INDEX);
    bool redirect = status >= 300 && status < 400;
    if (!followRedirect && redirect) {
      result.ok = !result.location.empty();
      if (!result.ok) result.error = "redirect senza destinazione";
    } else if (status != 200) {
      result.error = "HTTP " + std::to_string(status);
      if (status == 404) result.error += " (non trovato su GitHub)";
      else if (status == 403)
        result.error += " (GitHub ha rifiutato la richiesta)";
    } else if (std::wstring(method) == L"HEAD") {
      result.ok = true;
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
HttpsResult DownloadHttps(const std::string& url, size_t maxBytes,
                          const std::function<void(size_t, size_t)>& progress,
                          bool noCache = false) {
  return HttpsRequest(url, L"GET", true, maxBytes, progress, noCache);
}
// Tag da URL .../releases/tag/vX.Y.Z: logica pura testata.
std::string TagFromReleaseUrl(const std::string& url) {
  return fbupdater::TagFromReleaseUrl(url);
}
uint64_t UpdateCacheNonce() {
  static std::atomic<uint64_t> counter{0};
  uint64_t now = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
                     std::chrono::system_clock::now().time_since_epoch())
                     .count();
  return now * 1000 + (++counter % 1000);
}

void StartUpdateCheck(bool manual) {
  if (g_updateBusy.exchange(true)) {
    LogLine("Updater: controllo gia in corso");
    if (manual)
      SetUpdateState("checking", "Controllo aggiornamenti già in corso su GitHub…", 0);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_updateMutex);
    g_update.manual = manual;
    g_update.progress = 0;
  }
  SetUpdateState("checking", "Controllo aggiornamenti su GitHub…", 0);
  std::thread([manual]() {
    // 3.5.4: NIENTE GitHub API (limite anonimo -> HTTP 403 visto da
    // Valerio). releases/latest redirige a .../releases/tag/vX.Y.Z:
    // leggiamo solo l'header Location. Fallback: pagina HTML release.
    const std::string base =
        "https://github.com/superonepro/FraBrowser/releases";
    std::string tag, lastError;
    uint64_t nonce = UpdateCacheNonce();
    {
      HttpsResult res = HttpsRequest(
          fbupdater::CacheBustUrl(base + "/latest", nonce), L"HEAD", false,
          0, nullptr, true);
      LogLine("Updater: HEAD releases/latest status=" +
              std::to_string(res.status) + " location=" + res.location +
              (res.error.empty() ? "" : " error=" + res.error) +
              " current=" + kAppVersion);
      tag = TagFromReleaseUrl(res.location);
      if (tag.empty()) lastError = res.error.empty() ? "redirect release non letto" : res.error;
    }
    if (tag.empty()) {  // alcuni proxy rifiutano HEAD: riprova GET
      HttpsResult res = HttpsRequest(
          fbupdater::CacheBustUrl(base + "/latest", UpdateCacheNonce()),
          L"GET", false, 0, nullptr, true);
      LogLine("Updater: GET releases/latest status=" +
              std::to_string(res.status) + " location=" + res.location +
              (res.error.empty() ? "" : " error=" + res.error));
      tag = TagFromReleaseUrl(res.location);
      if (tag.empty() && !res.error.empty()) lastError = res.error;
    }
    // Controllo incrociato anti-cache (3.5.14): se il redirect manca
    // oppure dice una versione <= attuale, leggi anche la pagina
    // release cache-bust/no-cache e prendi il tag numerico piu' alto.
    // Cosi' un latest stale (3.5.9 dopo pubblicazione 3.5.10) non
    // nasconde la release nuova.
    std::string redirectLatest = tag;
    if (!redirectLatest.empty() &&
        (redirectLatest[0] == 'v' || redirectLatest[0] == 'V'))
      redirectLatest = redirectLatest.substr(1);
    if (tag.empty() || CompareVersions(redirectLatest, kAppVersion) <= 0) {
      HttpsResult res = DownloadHttps(
          fbupdater::CacheBustUrl(base, UpdateCacheNonce()),
          4u * 1024 * 1024, nullptr, true);
      std::string pageTag = fbupdater::HighestReleaseTag(res.body);
      LogLine("Updater: GET releases no-cache status=" +
              std::to_string(res.status) +
              " bytes=" + std::to_string(res.body.size()) +
              " pageTag=" + pageTag +
              (res.error.empty() ? "" : " error=" + res.error));
      if (!pageTag.empty() &&
          (tag.empty() || CompareVersions(pageTag, tag) > 0))
        tag = pageTag;
      if (tag.empty())
        lastError = res.error.empty() ? "nessuna release trovata su GitHub" : res.error;
    }
    if (tag.empty()) {
      SetUpdateState("error",
                     "Controllo aggiornamenti fallito: " + lastError +
                         ". Controlla la connessione e riprova, oppure scarica "
                         "FraBrowser-Setup.exe da github.com/superonepro/FraBrowser/releases.",
                     0);
      g_updateBusy.store(false);
      return;
    }
    std::string latest = tag;
    if (!latest.empty() && (latest[0] == 'v' || latest[0] == 'V'))
      latest = latest.substr(1);
    // Download diretto asset (niente API): zip per l'update in-place,
    // Setup come fallback se lo zip manca nella release.
    std::string zipUrl = base + "/download/" + tag + "/FraBrowser-Windows.zip";
    std::string setupUrl = base + "/download/" + tag + "/FraBrowser-Setup.exe";
    std::string assetUrl;
    if (CompareVersions(latest, kAppVersion) > 0) {
      HttpsResult z = HttpsRequest(
          fbupdater::CacheBustUrl(zipUrl, UpdateCacheNonce()), L"HEAD",
          false, 0, nullptr, true);
      LogLine("Updater: HEAD zip status=" + std::to_string(z.status));
      if (z.ok || z.status == 200) assetUrl = zipUrl;
      else {
        HttpsResult su = HttpsRequest(
            fbupdater::CacheBustUrl(setupUrl, UpdateCacheNonce()), L"HEAD",
            false, 0, nullptr, true);
        LogLine("Updater: HEAD setup status=" + std::to_string(su.status));
        if (su.ok || su.status == 200) assetUrl = setupUrl;
      }
    }
    LogLine("Updater: tag=" + tag + " latest=" + latest +
            " asset=" + (assetUrl.empty() ? std::string("(manca)") : assetUrl));
    {
      std::lock_guard<std::mutex> lock(g_updateMutex);
      g_update.latest = latest;
      g_update.assetUrl = assetUrl;
      g_update.assetSize = 0;
      g_update.manual = manual;
    }
    if (latest.empty() || ParseVersion(latest).empty()) {
      SetUpdateState("error", "Versione release GitHub non valida: " + tag, 0);
    } else if (CompareVersions(latest, kAppVersion) <= 0) {
      SetUpdateState("uptodate",
                     std::string("FraBrowser è aggiornato: hai v") +
                         kAppVersion + ", GitHub latest v" + latest,
                     100);
    } else if (assetUrl.empty()) {
      SetUpdateState("error",
                     "Disponibile v" + latest +
                         " ma mancano zip e Setup nella release: scaricala da "
                         "github.com/superonepro/FraBrowser/releases/tag/" + tag,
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
        fbupdater::CacheBustUrl(assetUrl, UpdateCacheNonce()),
        100u * 1024 * 1024,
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
        },
        true);
    if (!res.ok) {
      fail("Download aggiornamento fallito: " + res.error + ". Riprova o scarica FraBrowser-Setup.exe da github.com/superonepro/FraBrowser/releases.");
      return;
    }
    SetUpdateState("installing", "Installazione v" + latest + "…", 100);
    // Fallback Setup (zip assente nella release): salva e avvia il
    // wizard, che aggiorna senza perdere dati/cookie.
    if (assetUrl.size() > 4 &&
        assetUrl.compare(assetUrl.size() - 4, 4, ".exe") == 0) {
      if (res.body.size() < 100000 || res.body[0] != 'M' || res.body[1] != 'Z') {
        fail("Aggiornamento non valido: Setup scaricato non è un exe");
        return;
      }
      std::wstring updateDir = g_baseDir + L"\\update";
      EnsureDir(updateDir);
      std::wstring setupPath = updateDir + L"\\FraBrowser-Setup.exe";
      if (!WriteFileBytes(setupPath, (const unsigned char*)res.body.data(),
                          res.body.size())) {
        fail("Impossibile salvare il Setup di aggiornamento");
        return;
      }
      HINSTANCE launched = ShellExecuteW(nullptr, L"open", setupPath.c_str(),
                                         nullptr, nullptr, SW_SHOWNORMAL);
      if ((INT_PTR)launched <= 32) {
        fail("Setup scaricato in " + WideToUtf8(setupPath) +
             " ma non si è avviato: aprilo a mano");
        return;
      }
      SetUpdateState("ready",
                     "Setup v" + latest + " avviato: completa il wizard per aggiornare",
                     100);
      g_updateBusy.store(false);
      return;
    }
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
    // Backup pre-update (3.0.7): dati JSON copiati, profilo WebView2
    // solo verificato e registrato nel manifest, MAI cancellato o
    // svuotato. Se il backup dati fallisce, update annullato.
    {
      std::wstring backupDir = g_baseDir + L"\\backup";
      EnsureDir(backupDir);
      if (FileExists(g_dataFile)) {
        std::wstring dataBackup =
            backupDir + L"\\frabrowser-data-before-v" +
            Utf8ToWide(latest) + L".json";
        if (!CopyFileW(g_dataFile.c_str(), dataBackup.c_str(), FALSE)) {
          fail("Backup dati pre-aggiornamento fallito (GetLastError=" +
               std::to_string(GetLastError()) +
               "): aggiornamento annullato, cookie e dati intatti");
          return;
        }
        LogLineW(L"Updater: backup dati in " + dataBackup);
      }
      Json manifest = Json::MakeObj();
      manifest.Set("fromVersion", Json::MakeStr(kAppVersion));
      manifest.Set("toVersion", Json::MakeStr(latest));
      manifest.Set("exePath", Json::MakeStr(WideToUtf8(exePath)));
      manifest.Set("baseDir", Json::MakeStr(WideToUtf8(g_baseDir)));
      manifest.Set("profileDir", Json::MakeStr(WideToUtf8(g_profileDir)));
      manifest.Set("cookieBytes",
                   Json::MakeNum((double)ProfileCookieBytes(g_profileDir)));
      manifest.Set("dataFile", Json::MakeStr(WideToUtf8(g_dataFile)));
      WriteFileAtomic(backupDir + L"\\update-backup.json",
                      ToJson(manifest));
      LogLine("Updater: profilo preservato " + WideToUtf8(g_profileDir) +
              " cookieBytes=" +
              std::to_string(ProfileCookieBytes(g_profileDir)));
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
    if (copied && FileSizeOf(exePath) != (int64_t)exeBytes.size())
      copied = false;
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


// ------------------------------------------------------------ azioni pagina (3.1.2)
std::shared_ptr<Tab> ActiveBackendTab() { return FindTab(g_activeTabId); }
std::wstring SafeFileStem(const std::string& title, const std::string& url) {
  std::string base = title.empty() ? HostOf(url) : title;
  std::wstring w = Utf8ToWide(base);
  for (wchar_t& c : w)
    if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
  if (w.size() > 60) w.resize(60);
  while (!w.empty() && (w.back() == L' ' || w.back() == L'.')) w.pop_back();
  return w.empty() ? L"pagina" : w;
}
void ToastToUi(const std::string& title, const std::string& body) {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("toast"));
  m.Set("title", Json::MakeStr(title));
  m.Set("body", Json::MakeStr(body));
  SendToUi(m);
}
void PrintActivePage() {
  auto t = ActiveBackendTab();
  if (!t || !t->web) return;
  ComPtr<ICoreWebView2_16> web16 =
      QueryTo<ICoreWebView2_16>(t->web.Get(), IID_ICoreWebView2_16);
  if (web16)
    web16->ShowPrintUI(COREWEBVIEW2_PRINT_DIALOG_KIND_BROWSER);
  else
    t->web->ExecuteScript(L"window.print();", nullptr);
}
void SavePdfActive(const std::string& title) {
  auto t = ActiveBackendTab();
  if (!t || !t->web) return;
  ComPtr<ICoreWebView2_7> web7 =
      QueryTo<ICoreWebView2_7>(t->web.Get(), IID_ICoreWebView2_7);
  if (!web7) { ToastToUi("PDF non disponibile", "Runtime WebView2 troppo vecchio."); return; }
  std::wstring path = UniqueDownloadPath(SafeFileStem(title, t->url) + L".pdf");
  std::string pathUtf8 = WideToUtf8(path);
  auto* h = MakeHandler<PrintToPdfHandler>(
      [pathUtf8](HRESULT hr, BOOL ok) -> HRESULT {
        ToastToUi(SUCCEEDED(hr) && ok ? "PDF salvato" : "PDF non riuscito",
                  pathUtf8);
        return S_OK;
      });
  web7->PrintToPdf(path.c_str(), nullptr, h);
  ReleaseHandler(h);
}
void ScreenshotActive(const std::string& title) {
  auto t = ActiveBackendTab();
  if (!t || !t->web) return;
  std::wstring path = UniqueDownloadPath(SafeFileStem(title, t->url) + L".png");
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    ToastToUi("Screenshot non riuscito", WideToUtf8(path));
    return;
  }
  IStream* stream = nullptr;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) {
    CloseHandle(file);
    return;
  }
  std::string pathUtf8 = WideToUtf8(path);
  auto* h = MakeHandler<CapturePreviewHandler>(
      [stream, file, pathUtf8](HRESULT hr) -> HRESULT {
        bool ok = false;
        if (SUCCEEDED(hr)) {
          LARGE_INTEGER zero{};
          ULARGE_INTEGER size{};
          stream->Seek(zero, STREAM_SEEK_END, &size);
          stream->Seek(zero, STREAM_SEEK_SET, nullptr);
          std::string data;
          data.resize((size_t)size.QuadPart);
          ULONG read = 0;
          if (data.empty() ||
              SUCCEEDED(stream->Read(&data[0], (ULONG)data.size(), &read))) {
            DWORD wrote = 0;
            ok = WriteFile(file, data.data(), read, &wrote, nullptr) &&
                 wrote == read && read > 0;
          }
        }
        stream->Release();
        CloseHandle(file);
        ToastToUi(ok ? "Screenshot salvato" : "Screenshot non riuscito",
                  pathUtf8);
        return S_OK;
      });
  HRESULT hr = t->web->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
                                      stream, h);
  ReleaseHandler(h);
  if (FAILED(hr)) {
    stream->Release();
    CloseHandle(file);
    ToastToUi("Screenshot non riuscito", pathUtf8);
  }
}
void SavePageActive(const std::string& title) {
  auto t = ActiveBackendTab();
  if (!t || !t->web) return;
  std::wstring path = UniqueDownloadPath(SafeFileStem(title, t->url) + L".html");
  std::string pathUtf8 = WideToUtf8(path);
  auto* h = MakeHandler<ExecuteScriptHandler>(
      [path, pathUtf8](HRESULT hr, LPCWSTR result) -> HRESULT {
        bool ok = false;
        if (SUCCEEDED(hr) && result) {
          Json parsed;
          if (ParseJson(WideToUtf8(result), parsed) &&
              parsed.type == Json::Str)
            ok = WriteFileBytes(path, parsed.str.data(), parsed.str.size());
        }
        ToastToUi(ok ? "Pagina salvata" : "Salvataggio non riuscito", pathUtf8);
        return S_OK;
      });
  t->web->ExecuteScript(
      L"('<!DOCTYPE html>\\n'+document.documentElement.outerHTML)", h);
  ReleaseHandler(h);
}
void ExecOnActive(const std::wstring& js) {
  auto t = ActiveBackendTab();
  if (t && t->web) t->web->ExecuteScript(js.c_str(), nullptr);
}
void SetTabMuted(int64_t id, bool muted) {
  auto t = FindTab(id);
  if (!t) return;
  t->muted = muted;
  if (t->web) {
    ComPtr<ICoreWebView2_8> web8 =
        QueryTo<ICoreWebView2_8>(t->web.Get(), IID_ICoreWebView2_8);
    if (web8) web8->put_IsMuted(muted ? TRUE : FALSE);
  }
}
void OpenDevToolsActive() {
  auto t = ActiveBackendTab();
  if (t && t->web) t->web->OpenDevToolsWindow();
}
void ReconfigureAllWebViews() {
  for (auto& kv : g_tabs)
    if (kv.second->web) ConfigureWebView(kv.second->web.Get());
}
// Trova in pagina: API nativa Find (evidenzia + conteggio), fallback JS.
struct FindState {
  ComPtr<ICoreWebView2Find> find;
  std::string term;
};
FindState g_findState;
void SendFindCount() {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("find-count"));
  int count = -1, index = -1;
  if (g_findState.find) {
    INT32 v = -1;
    if (SUCCEEDED(g_findState.find->get_MatchCount(&v))) count = v;
    if (SUCCEEDED(g_findState.find->get_ActiveMatchIndex(&v))) index = v;
  }
  m.Set("count", Json::MakeNum(count));
  m.Set("index", Json::MakeNum(index));
  SendToUi(m);
}
void FindInPage(const std::string& term, bool next, bool previous) {
  auto t = ActiveBackendTab();
  if (!t || !t->web || term.empty()) return;
  if (g_findState.find && g_findState.term == term) {
    if (previous) g_findState.find->FindPrevious();
    else if (next) g_findState.find->FindNext();
    SendFindCount();
    return;
  }
  ComPtr<ICoreWebView2_28> web28 =
      QueryTo<ICoreWebView2_28>(t->web.Get(), IID_ICoreWebView2_28);
  ComPtr<ICoreWebView2Environment15> env15 =
      g_env ? QueryTo<ICoreWebView2Environment15>(
                  g_env.Get(), IID_ICoreWebView2Environment15)
            : ComPtr<ICoreWebView2Environment15>();
  if (!web28 || !env15) {
    // Fallback: window.find del browser.
    std::string js = "window.find(" + ToJson(Json::MakeStr(term)) +
                     ",false," + (previous ? "true" : "false") + ",true)";
    ExecOnActive(Utf8ToWide(js));
    return;
  }
  ComPtr<ICoreWebView2Find> find;
  ComPtr<ICoreWebView2FindOptions> opts;
  if (FAILED(web28->get_Find(find.Out())) || !find ||
      FAILED(env15->CreateFindOptions(opts.Out())) || !opts)
    return;
  opts->put_FindTerm(Utf8ToWide(term).c_str());
  opts->put_ShouldHighlightAllMatches(TRUE);
  opts->put_SuppressDefaultFindDialog(TRUE);
  if (g_findState.find) g_findState.find->Stop();
  g_findState.find = find;
  g_findState.term = term;
  EventRegistrationToken tok{};
  auto* hc = MakeHandler<FindCountHandler>(
      [](ICoreWebView2Find*, IUnknown*) -> HRESULT {
        SendFindCount();
        return S_OK;
      });
  find->add_MatchCountChanged(hc, &tok);
  ReleaseHandler(hc);
  auto* hi = MakeHandler<FindIndexHandler>(
      [](ICoreWebView2Find*, IUnknown*) -> HRESULT {
        SendFindCount();
        return S_OK;
      });
  find->add_ActiveMatchIndexChanged(hi, &tok);
  ReleaseHandler(hi);
  auto* hs = MakeHandler<FindStartHandler>(
      [](HRESULT) -> HRESULT {
        SendFindCount();
        return S_OK;
      });
  find->Start(opts.Get(), hs);
  ReleaseHandler(hs);
}
void StopFindInPage() {
  if (g_findState.find) g_findState.find->Stop();
  g_findState.find.Reset();
  g_findState.term.clear();
}
// ------------------------------------------------------------- estensioni
// Cartelle unpacked (manifest.json) + Chrome Web Store (3.2.1): scarica
// il CRX ufficiale da Google (solo HTTPS, redirect solo su host Google),
// verifica header CRX/ID/manifest/percorsi zip, chiede conferma con i
// permessi dichiarati, estrae in una cartella versionata NUOVA sotto
// %LOCALAPPDATA%\FraBrowser\Extensions\<id>\<versione> e la registra con
// AddBrowserExtension. WebView2 NON copia il contenuto nel profilo:
// modificare una cartella già installata puo' far rimuovere
// l'estensione, quindi aggiornamento = nuova cartella + Add (stesso ID:
// resta l'ultima aggiunta), mai modifiche in-place; la vecchia cartella
// si cancella solo dopo l'Add riuscito. Metadata locale in
// Extensions\installed.json (fonte, versione, cartella, profilo).
// Limiti onesti: niente firma CRX verificata da FraBrowser (integrita'
// da HTTPS Google + confronto ID + conferma utente), niente
// aggiornamenti automatici, pulsante/badge/popup/side-panel
// dell'estensione possono non avere un punto di accesso in FraBrowser,
// non tutte le API chrome.* sono supportate da WebView2.
const std::wstring& TrW(const std::wstring& text);  // definita in i18n.inc

struct ExtensionItem {
  std::string id;         // ID Web Store/metadata
  std::string profileId;  // ID reale WebView2 (unpacked senza key: da percorso)
  std::string name;
  std::string version;
  std::string source;  // "webstore", "folder" o "" (solo profilo)
  bool enabled = true;
  bool desiredEnabled = true;
  bool inProfile = false;
  bool hasPopup = false;
  std::string iconPath;     // relativo alla cartella estensione
  std::string popupPath;    // action.default_popup
  std::string optionsPath;  // options_page / options_ui / side_panel
  std::wstring folderAbs;   // cartella su disco (icone toolbar)
  ComPtr<ICoreWebView2BrowserExtension> ext;
};
std::vector<ExtensionItem> g_extensions;
std::function<void()> g_pendingExtAction;  // toggle/popup dopo lista vera
std::string g_pendingExtActionId;
int g_extRefreshGeneration = 0;
void ToggleExtensionItem(size_t index);
namespace nativeui { void OpenExtensionAction(size_t index); }
std::string g_extensionMsg;
bool g_extensionBusy = false;       // download/conferma/install in corso
bool g_extensionModalOpen = false;  // MessageBox conferma: pannello resta
bool g_extensionsPanelOpen = false;  // evita controller temporaneo inutile
std::atomic<bool> g_extBusy{false};
bool g_envExtensionsEnabled = false;  // valore alla creazione environment
bool g_envExtensionsPlanned = false;  // options dell'ultimo tentativo env

ComPtr<ICoreWebView2Profile7> ActiveProfile7() {
  auto t = ActiveBackendTab();
  if (!t || !t->web) return ComPtr<ICoreWebView2Profile7>();
  ComPtr<ICoreWebView2_13> web13 =
      QueryTo<ICoreWebView2_13>(t->web.Get(), IID_ICoreWebView2_13);
  ComPtr<ICoreWebView2Profile> profile;
  if (web13) web13->get_Profile(profile.Out());
  if (!profile) return ComPtr<ICoreWebView2Profile7>();
  return QueryTo<ICoreWebView2Profile7>(profile.Get(),
                                        IID_ICoreWebView2Profile7);
}
struct ExtContext {
  ComPtr<ICoreWebView2Profile7> profile;
  std::string profileName;  // "" = principale
  int64_t tabId = 0;
  bool incognito = false;
  bool hasTab = false;
};
ExtContext CurrentExtContext() {
  ExtContext ctx;
  auto t = ActiveBackendTab();
  if (t && t->web) {
    ctx.hasTab = true;
    ctx.tabId = t->id;
    ctx.profileName = t->profile;
    ctx.incognito = t->incognito;
    // Solo la scheda del profilo utente attivo: una vecchia scheda di
    // un altro profilo WebView2 non deve ricevere le estensioni.
    if (!t->incognito && t->profile == g_activeWebProfile)
      ctx.profile = ActiveProfile7();
  }
  return ctx;
}
// True se installare ora puo' funzionare. BUG 3.4.5 (loop riavvio):
// da Nuova scheda l'environment WebView2 non esiste ancora (nasce
// pigro alla prima pagina), quindi g_envExtensionsEnabled=false e
// ogni Installa chiedeva il riavvio; dopo il riavvio, di nuovo Nuova
// scheda senza environment: loop infinito, niente installato.
// Ora: se l'environment non e' ancora nato, nascera' con le
// estensioni attive (options) e l'installazione puo' partire subito
// (WithExtProfile crea environment+profilo temporaneo). Serve il
// riavvio solo se l'environment esistente e' nato senza estensioni.
bool ExtensionsReadyForInstall() {
  if (!g_settings.extensions) return false;
  if (!g_envRequested) return true;   // nascera' con options giuste
  if (!g_envReady) return g_envExtensionsPlanned;
  return g_envExtensionsEnabled;
}
std::string ExtDiagnosticsText();  // definita sotto, dopo i metadata
// Controller nascosto solo per ottenere ICoreWebView2Profile7 quando
// l'utente installa da Nuova scheda/Impostazioni (nessuna pagina web
// aperta). Senza questo, l'installazione falliva con un messaggio che
// poteva restare nascosto dietro l'esito della ricerca: fail silenzioso.
struct ExtProfileHost {
  ComPtr<ICoreWebView2Controller> ctrl;
  HWND container = nullptr;
  std::string profileName;
};
std::unique_ptr<ExtProfileHost> g_extProfileHost;
bool g_extProfileHostCreating = false;
std::string g_extProfileHostCreatingFor;
std::vector<std::pair<std::string, std::function<void(ExtContext)>>>
    g_extProfileWaiters;
void CloseExtProfileHost() {
  if (!g_extProfileHost) return;
  LogLine("Estensioni: chiusura controller profilo temporaneo");
  if (g_extProfileHost->ctrl) g_extProfileHost->ctrl->Close();
  if (g_extProfileHost->container)
    DestroyWindow(g_extProfileHost->container);
  g_extProfileHost.reset();
}
ExtContext ExtHostContext() {
  ExtContext ctx;
  if (!g_extProfileHost || !g_extProfileHost->ctrl) return ctx;
  ComPtr<ICoreWebView2> web;
  g_extProfileHost->ctrl->get_CoreWebView2(web.Out());
  if (!web) return ctx;
  ComPtr<ICoreWebView2_13> web13 =
      QueryTo<ICoreWebView2_13>(web.Get(), IID_ICoreWebView2_13);
  ComPtr<ICoreWebView2Profile> profile;
  if (web13) web13->get_Profile(profile.Out());
  if (!profile) return ctx;
  ctx.profile = QueryTo<ICoreWebView2Profile7>(
      profile.Get(), IID_ICoreWebView2Profile7);
  ctx.profileName = g_extProfileHost->profileName;
  ctx.hasTab = false;
  return ctx;
}
void RunExtProfileWaiters() {
  auto waiters = std::move(g_extProfileWaiters);
  g_extProfileWaiters.clear();
  for (auto& waiter : waiters) {
    ExtContext ctx = CurrentExtContext();
    if (!ctx.profile && !ctx.incognito &&
        waiter.first == g_activeWebProfile)
      ctx = ExtHostContext();
    try { waiter.second(ctx); } catch (const std::exception& e) {
      LogLine(std::string("Estensioni: eccezione waiter: ") + e.what());
    } catch (...) { LogLine("Estensioni: eccezione waiter sconosciuta"); }
  }
}
void WithExtProfile(
    const std::string& profileName,
    std::function<void(ExtContext)> callback) {
  ExtContext ctx = CurrentExtContext();
  if (ctx.incognito || (ctx.profile && ctx.profileName == profileName)) {
    callback(ctx);
    return;
  }
  if (g_extProfileHost &&
      g_extProfileHost->profileName == profileName) {
    ExtContext host = ExtHostContext();
    if (host.profile) {
      callback(host);
      return;
    }
    CloseExtProfileHost();
  }
  g_extProfileWaiters.push_back({profileName, std::move(callback)});
  if (g_extProfileHostCreating) return;
  if (!g_envReady || !g_env) {
    LogLine("Estensioni: environment non pronto, richiesta in attesa");
    EnsureEnvironment();
    return;
  }
  g_extProfileHostCreating = true;
  g_extProfileHostCreatingFor = profileName;
  HWND container = CreateContainer();
  if (container) ShowWindow(container, SW_HIDE);
  LogLine("Estensioni: creo controller profilo temporaneo per " +
          (profileName.empty() ? std::string("principale") : profileName));
  auto* h = MakeHandler<CtrlCompletedHandler>(
      [container, profileName](HRESULT hr,
                               ICoreWebView2Controller* ctrl) -> HRESULT {
        g_extProfileHostCreating = false;
        g_extProfileHostCreatingFor.clear();
        if (SUCCEEDED(hr) && ctrl) {
          auto host = std::make_unique<ExtProfileHost>();
          host->ctrl = ComPtr<ICoreWebView2Controller>(ctrl);
          ctrl->AddRef();
          host->container = container;
          host->profileName = profileName;
          g_extProfileHost = std::move(host);
          LogLine("Estensioni: profilo temporaneo pronto");
        } else {
          LogLine("Estensioni: controller profilo temporaneo fallito hr=" +
                  WideToUtf8(HrHex(hr)));
          if (container) DestroyWindow(container);
        }
        RunExtProfileWaiters();
        return S_OK;
      });
  bool started = false;
  ComPtr<ICoreWebView2Environment10> env10 =
      QueryTo<ICoreWebView2Environment10>(g_env.Get(),
                                          IID_ICoreWebView2Environment10);
  ComPtr<ICoreWebView2ControllerOptions> opts;
  if (env10 &&
      SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(opts.Out())) &&
      opts) {
    if (!profileName.empty())
      opts->put_ProfileName(Utf8ToWide(profileName).c_str());
    opts->put_IsInPrivateModeEnabled(FALSE);
    HRESULT hr = env10->CreateCoreWebView2ControllerWithOptions(
        container ? container : g_hwnd, opts.Get(), h);
    started = SUCCEEDED(hr);
    if (!started)
      LogLine("Estensioni: controller con options sincrono fallito hr=" +
              WideToUtf8(HrHex(hr)) + ", fallback handler fresco");
  }
  ReleaseHandler(h);
  if (!started && !profileName.empty()) {
    // Mai fallback senza options per un profilo nominato: creerebbe
    // il profilo principale e la lista direbbe "non trovata".
    LogLine("Estensioni: controller profilo nominato non creato, niente fallback profilo principale");
    if (container) DestroyWindow(container);
    RunExtProfileWaiters();
    return;
  }
  if (!started) {
    // Handler FRESCO: riusare lo stesso dopo un fallimento sincrono
    // puo' dare doppia callback/container gia' distrutto.
    auto* h2 = MakeHandler<CtrlCompletedHandler>(
        [container, profileName](HRESULT hr,
                                 ICoreWebView2Controller* ctrl) -> HRESULT {
          g_extProfileHostCreating = false;
          g_extProfileHostCreatingFor.clear();
          if (SUCCEEDED(hr) && ctrl) {
            auto host = std::make_unique<ExtProfileHost>();
            ctrl->AddRef();
            host->ctrl = ComPtr<ICoreWebView2Controller>(ctrl);
            host->container = container;
            host->profileName = profileName;
            g_extProfileHost = std::move(host);
            LogLine("Estensioni: profilo temporaneo pronto (fallback)");
          } else {
            LogLine("Estensioni: controller fallback fallito hr=" +
                    WideToUtf8(HrHex(hr)));
            if (container) DestroyWindow(container);
          }
          RunExtProfileWaiters();
          return S_OK;
        });
    HRESULT hr = g_env->CreateCoreWebView2Controller(
        container ? container : g_hwnd, h2);
    ReleaseHandler(h2);
    if (FAILED(hr)) {
      g_extProfileHostCreating = false;
      g_extProfileHostCreatingFor.clear();
      LogLine("Estensioni: creazione controller fallita hr=" +
              WideToUtf8(HrHex(hr)));
      if (container) DestroyWindow(container);
      RunExtProfileWaiters();
    }
  }
}
void RunPendingExtProfileHosts() {
  if (g_extProfileWaiters.empty() || g_extProfileHostCreating) return;
  auto waiters = std::move(g_extProfileWaiters);
  g_extProfileWaiters.clear();
  for (auto& waiter : waiters)
    WithExtProfile(waiter.first, std::move(waiter.second));
}

std::wstring ExtensionsDir() { return g_baseDir + L"\\Extensions"; }
std::wstring ExtMetadataPath() {
  return ExtensionsDir() + L"\\installed.json";
}
// Installazione in attesa di riavvio (3.4.6): se serve riavviare per
// attivare le estensioni nel motore, la richiesta sopravvive al
// riavvio e riparte da sola (conferma permessi inclusa). Prima il
// riavvio buttava via la richiesta: "dice riavviare, poi nulla".
struct PendingExtInstall {
  bool valid = false;
  std::string id;       // Web Store (vuoto se cartella)
  std::string folder;   // cartella unpacked assoluta (vuoto se Web Store)
  std::string profile;  // profilo utente WebView2 ("" = principale)
  bool isUpdate = false;
};
std::wstring PendingExtInstallPath() {
  return ExtensionsDir() + L"\\pending-install.json";
}
void SavePendingExtInstall(const PendingExtInstall& pending) {
  EnsureDir(ExtensionsDir());
  Json root = Json::MakeObj();
  root.Set("id", Json::MakeStr(pending.id));
  root.Set("folder", Json::MakeStr(pending.folder));
  root.Set("profile", Json::MakeStr(pending.profile));
  root.Set("isUpdate", Json::MakeBool(pending.isUpdate));
  root.Set("time", Json::MakeNum((double)NowMs()));
  if (!WriteFileAtomic(PendingExtInstallPath(), ToJson(root)))
    LogLine("Estensioni: salvataggio installazione pendente fallito");
  else
    LogLine("Estensioni: installazione pendente salvata id=" + pending.id +
            " folder=" + pending.folder);
}
PendingExtInstall LoadPendingExtInstall() {
  PendingExtInstall pending;
  std::string text;
  Json root;
  if (!ReadFileBytes(PendingExtInstallPath(), text) ||
      !ParseJson(text, root) || root.type != Json::Obj)
    return pending;
  pending.id = ToLower(root.GetStr("id"));
  pending.folder = root.GetStr("folder");
  pending.profile = root.GetStr("profile");
  pending.isUpdate = root.GetBool("isUpdate", false);
  pending.valid = !pending.id.empty() || !pending.folder.empty();
  return pending;
}
void ClearPendingExtInstall() {
  DeleteFileW(PendingExtInstallPath().c_str());
}
bool DeleteTree(const std::wstring& path) {
  DWORD attrs = GetFileAttributesW(LongPathW(path).c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) return true;  // già assente
  if (!(attrs & FILE_ATTRIBUTE_DIRECTORY))
    return DeleteFileW(LongPathW(path).c_str()) != FALSE;
  bool ok = true;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(LongPathW(path + L"\\*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      std::wstring name = fd.cFileName;
      if (name == L"." || name == L"..") continue;
      if (!DeleteTree(path + L"\\" + name)) ok = false;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  if (!RemoveDirectoryW(LongPathW(path).c_str())) ok = false;
  return ok;
}

struct ExtMetadata {
  std::string id;
  std::string profileId;
  std::string name;
  std::string version;
  std::string source;   // webstore | folder
  std::string folder;   // webstore: relativo "id/versione"; folder: assoluto
  std::string profile;  // "" = principale
  bool hasPopup = false;
  bool desiredEnabled = true;  // scelta utente; assente in vecchi metadata = attiva
  std::string iconPath;
  std::string popupPath;
  std::string optionsPath;
  std::vector<std::string> permissions;
  std::vector<std::string> hostPermissions;
};
std::vector<ExtMetadata> LoadExtMetadata() {
  std::vector<ExtMetadata> out;
  std::string text;
  Json root;
  if (!ReadFileBytes(ExtMetadataPath(), text) || !ParseJson(text, root))
    return out;
  const Json* arr = root.Find("extensions");
  if (!arr || arr->type != Json::Arr) return out;
  for (const Json& e : arr->arr) {
    if (e.type != Json::Obj) continue;
    ExtMetadata m;
    m.id = e.GetStr("id");
    m.profileId = ToLower(e.GetStr("profileId"));
    m.name = e.GetStr("name");
    m.version = e.GetStr("version");
    m.source = e.GetStr("source");
    m.folder = e.GetStr("folder");
    m.profile = e.GetStr("profile");
    m.hasPopup = e.GetBool("hasPopup", false);
    m.desiredEnabled = e.GetBool("desiredEnabled", true);
    m.iconPath = e.GetStr("iconPath");
    m.popupPath = e.GetStr("popupPath");
    m.optionsPath = e.GetStr("optionsPath");
    auto readArr = [&e](const char* key, std::vector<std::string>& dst) {
      const Json* a = e.Find(key);
      if (a && a->type == Json::Arr)
        for (const Json& v : a->arr)
          if (v.type == Json::Str) dst.push_back(v.str);
    };
    readArr("permissions", m.permissions);
    readArr("hostPermissions", m.hostPermissions);
    if (!m.id.empty()) out.push_back(std::move(m));
  }
  return out;
}
bool SaveExtMetadata(const std::vector<ExtMetadata>& list) {
  EnsureDir(ExtensionsDir());
  Json root = Json::MakeObj();
  Json arr = Json::MakeArr();
  for (const ExtMetadata& m : list) {
    Json e = Json::MakeObj();
    e.Set("id", Json::MakeStr(m.id));
    e.Set("profileId", Json::MakeStr(m.profileId));
    e.Set("name", Json::MakeStr(m.name));
    e.Set("version", Json::MakeStr(m.version));
    e.Set("source", Json::MakeStr(m.source));
    e.Set("folder", Json::MakeStr(m.folder));
    e.Set("profile", Json::MakeStr(m.profile));
    e.Set("hasPopup", Json::MakeBool(m.hasPopup));
    e.Set("desiredEnabled", Json::MakeBool(m.desiredEnabled));
    e.Set("iconPath", Json::MakeStr(m.iconPath));
    e.Set("popupPath", Json::MakeStr(m.popupPath));
    e.Set("optionsPath", Json::MakeStr(m.optionsPath));
    Json perms = Json::MakeArr();
    for (const std::string& p : m.permissions)
      perms.arr.push_back(Json::MakeStr(p));
    e.Set("permissions", std::move(perms));
    Json hosts = Json::MakeArr();
    for (const std::string& p : m.hostPermissions)
      hosts.arr.push_back(Json::MakeStr(p));
    e.Set("hostPermissions", std::move(hosts));
    arr.arr.push_back(std::move(e));
  }
  root.Set("extensions", std::move(arr));
  return WriteFileAtomic(ExtMetadataPath(), ToJson(root));
}
const ExtMetadata* FindExtMetadata(const std::vector<ExtMetadata>& list,
                                   const std::string& id,
                                   const std::string& profile) {
  for (const ExtMetadata& m : list)
    if (ToLower(m.id) == ToLower(id) && m.profile == profile) return &m;
  return nullptr;
}
void UpsertExtMetadata(const ExtMetadata& meta) {
  std::vector<ExtMetadata> list = LoadExtMetadata();
  list.erase(std::remove_if(list.begin(), list.end(),
                            [&meta](const ExtMetadata& m) {
                              return ToLower(m.id) == ToLower(meta.id) &&
                                     m.profile == meta.profile;
                            }),
             list.end());
  list.push_back(meta);
  if (!SaveExtMetadata(list))
    LogLine("Estensioni: salvataggio installed.json fallito");
}
void RemoveExtMetadata(const std::string& id, const std::string& profile) {
  std::vector<ExtMetadata> list = LoadExtMetadata();
  list.erase(std::remove_if(list.begin(), list.end(),
                            [&id, &profile](const ExtMetadata& m) {
                              return ToLower(m.id) == ToLower(id) &&
                                     m.profile == profile;
                            }),
             list.end());
  SaveExtMetadata(list);
}
void SetExtDesiredEnabled(const std::string& id,
                          const std::string& profile, bool enabled) {
  std::vector<ExtMetadata> list = LoadExtMetadata();
  bool changed = false;
  for (ExtMetadata& m : list)
    if (ToLower(m.id) == ToLower(id) && m.profile == profile) {
      m.desiredEnabled = enabled;
      changed = true;
    }
  if (changed && !SaveExtMetadata(list))
    LogLine("Estensioni: salvataggio stato desiderato fallito id=" + id);
}
// Cartella assoluta di un metadata Web Store (relativo a Extensions\).
std::wstring ExtFolderAbs(const ExtMetadata& m) {
  if (m.source != "webstore") return Utf8ToWide(m.folder);
  std::wstring rel = Utf8ToWide(m.folder);
  for (wchar_t& c : rel)
    if (c == L'/') c = L'\\';
  return ExtensionsDir() + L"\\" + rel;
}
// Cancella la cartella Web Store solo se nessun altro metadata (altro
// profilo) la sta usando.
void DeleteExtFolderIfUnreferenced(const ExtMetadata& meta) {
  if (meta.source != "webstore" || meta.folder.empty()) return;
  for (const ExtMetadata& m : LoadExtMetadata())
    if (m.source == "webstore" && m.folder == meta.folder &&
        !(ToLower(m.id) == ToLower(meta.id) && m.profile == meta.profile))
      return;
  std::wstring abs = ExtFolderAbs(meta);
  // Sicurezza: cancella solo dentro Extensions\<id>\.
  std::wstring prefix = ExtensionsDir() + L"\\" + Utf8ToWide(meta.id) + L"\\";
  if (abs.rfind(prefix, 0) != 0) {
    LogLineW(L"Estensioni: rifiuto cancellazione fuori cartella: " + abs);
    return;
  }
  if (!DeleteTree(abs))
    LogLineW(L"Estensioni: cartella non cancellata (in uso?): " + abs);
}

// Diagnostica visibile (pannello + log + copia): stato vero di
// impostazione, environment e profilo, niente fail silenziosi.
std::string ExtDiagnosticsText() {
  PendingExtInstall pending = LoadPendingExtInstall();
  std::string out = "Estensioni: impostazione ";
  out += g_settings.extensions ? "attiva" : "spenta";
  out += ", motore ";
  if (!g_envRequested) out += "non ancora avviato (parte alla prima pagina)";
  else if (!g_envReady)
    out += g_envExtensionsPlanned ? "in avvio con estensioni"
                                  : "in avvio SENZA estensioni";
  else
    out += g_envExtensionsEnabled ? "attivo con estensioni"
                                  : "attivo SENZA estensioni (riavvio serve)";
  out += ", profilo ";
  out += g_activeWebProfile.empty() ? "principale" : g_activeWebProfile;
  out += ", installate " + std::to_string(g_extensions.size());
  out += ", tentativi motore " + std::to_string(g_envAttempt);
  out += ", modo motore " + std::string(fbenv::EnvModeName(g_envCurrentMode));
  if (g_envFallbackUsed) out += ", FALLBACK senza options";
  if (FAILED(g_envLastHr))
    out += ", ultimo errore motore HRESULT " +
           WideToUtf8(HrHex(g_envLastHr));
  if (pending.valid)
    out += ", installazione in attesa: " +
           (pending.id.empty() ? pending.folder : pending.id);
  if (!g_webview2Version.empty()) out += ", WebView2 " + g_webview2Version;
  out += ". Log: %LOCALAPPDATA%\\FraBrowser\\log.txt";
  return out;
}
void OpenExtLogFile() {
  LogLine("Estensioni diagnostica: " + ExtDiagnosticsText());
  HINSTANCE r = ShellExecuteW(g_hwnd, L"open", g_logFile.c_str(), nullptr,
                              nullptr, SW_SHOWNORMAL);
  LogLine("Estensioni: apertura log ShellExecute=" +
          std::to_string((intptr_t)r));
}
// Icone toolbar senza avviare WebView2: all'avvio (Nuova scheda
// leggerissima) la lista viene dai metadata su disco; la lista vera
// del profilo la sostituisce appena l'environment esiste.
void LoadToolbarExtMetadata() {
  if (!g_extensions.empty()) return;
  for (const ExtMetadata& m : LoadExtMetadata()) {
    if (m.profile != g_activeWebProfile) continue;
    ExtensionItem item;
    item.id = m.id;
    item.profileId = m.profileId;
    item.name = m.name;
    item.version = m.version;
    item.source = m.source;
    item.hasPopup = m.hasPopup;
    item.desiredEnabled = m.desiredEnabled;
    item.iconPath = m.iconPath;
    item.popupPath = m.popupPath;
    item.optionsPath = m.optionsPath;
    item.folderAbs = ExtFolderAbs(m);
    item.inProfile = false;
    item.enabled = m.desiredEnabled;  // presunto: verificato alla prima lista vera
    g_extensions.push_back(std::move(item));
  }
}
void NotifyExtensions() {
  Json m = Json::MakeObj();
  m.Set("type", Json::MakeStr("extensions"));
  SendToUi(m);
}
void SetExtMsg(const std::string& msg) {
  if (msg != g_extensionMsg) LogLine("Estensioni UI: " + msg);
  g_extensionMsg = msg;
  NotifyExtensions();
}
void CleanupExtStaging() {
  if (g_extBusy.load()) return;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((ExtensionsDir() + L"\\.tmp-*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    std::wstring name = fd.cFileName;
    if (name == L"." || name == L"..") continue;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
      DeleteTree(ExtensionsDir() + L"\\" + name);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}
struct ManifestInfo {
  std::string name;
  std::string description;
  std::string version;
  int manifestVersion = 0;
  std::string minChromeVersion;
  std::string keyId;  // ID ricavato dal campo "key", se presente
  std::vector<std::string> permissions;
  std::vector<std::string> hostPermissions;
  std::vector<std::string> optionalPermissions;
  std::vector<std::string> optionalHostPermissions;
  std::vector<std::string> contentMatches;
  bool hasPopup = false;
  std::string iconPath;
  std::string popupPath;
  std::string optionsPath;
};
bool ParseManifest(
    const std::string& manifestText,
    const std::function<bool(const std::string&, std::string&)>& readFile,
    ManifestInfo& info, std::string& error);
// Chromium unpacked senza manifest key: ID = SHA256(percorso assoluto
// UTF-16LE, drive maiuscolo) primi 16 byte mappati a-p. Diverso da ID
// Web Store (es. Free Game Claimer mndg... -> ID profilo da percorso).
std::string ExtIdForPath(std::wstring path) {
  if (path.size() >= 2 && path[1] == L':' &&
      path[0] >= L'a' && path[0] <= L'z')
    path[0] = (wchar_t)(path[0] - L'a' + L'A');
  unsigned char digest[32];
  fbext::Sha256((const unsigned char*)path.data(),
                path.size() * sizeof(wchar_t), digest);
  return fbext::IdFromHashBytes(digest);
}
std::vector<std::string> ExtPathIdCandidates(const std::wstring& folder) {
  std::vector<std::string> out;
  auto add = [&out](std::wstring path) {
    std::string id = ExtIdForPath(path);
    if (std::find(out.begin(), out.end(), id) == out.end())
      out.push_back(id);
  };
  add(folder);
  if (!folder.empty() && folder.back() != L'\\') add(folder + L"\\");
  std::wstring fwd = folder;
  for (wchar_t& c : fwd) if (c == L'\\') c = L'/';
  add(fwd);
  return out;
}
std::string NormalizeExtName(std::string name) {
  name = ToLower(name);
  std::string out;
  bool space = false;
  for (char c : name) {
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      if (space && !out.empty()) out += ' ';
      space = false; out += c;
    } else space = true;
  }
  return out;
}
void RefreshExtensions() {
  // Guard anti-ricorsione (3.5.10): da Nuova scheda il callback del
  // profilo temporaneo richiama RefreshExtensions, ma CurrentExtContext
  // senza scheda web non vede quel profilo: prima si rientrava in
  // WithExtProfile con callback sincrono infinito -> stack overflow
  // appena si apriva il menu Estensioni (motore ora attivo, 3.5.9).
  static int refreshDepth = 0;
  if (!fbextrefresh::RefreshAllowed(refreshDepth)) {
    LogLine("Estensioni: RefreshExtensions ricorsivo bloccato");
    return;
  }
  ++refreshDepth;
  struct DepthGuard { int& d; ~DepthGuard() { --d; } } depthGuard{refreshDepth};
  CleanupExtStaging();
  ExtContext ctx = CurrentExtContext();
  if (!ctx.profile && !ctx.incognito) {
    ExtContext host = ExtHostContext();
    if (fbextrefresh::UseHostProfile(false, ctx.incognito, !!host.profile,
                                      host.profileName == g_activeWebProfile))
      ctx = host;
  }
  std::vector<ExtMetadata> metadata = LoadExtMetadata();
  // In incognito non mostrare/gestire i metadata del profilo
  // principale: sentinella che non combacia con nessun profilo vero.
  // Profilo autorevole: quello del contesto solo se abbiamo davvero
  // il Profile7; altrimenti profilo utente attivo. Prima una scheda
  // web di altro profilo filtrava metadata del profilo sbagliato.
  std::string profileName =
      ctx.incognito ? "\x01incognito"
                    : (ctx.profile ? ctx.profileName : g_activeWebProfile);
  auto metadataItems = [&metadata, &profileName]() {
    std::vector<ExtensionItem> items;
    for (const ExtMetadata& m : metadata) {
      if (m.profile != profileName) continue;
      ExtensionItem item;
      item.id = m.id;
      item.profileId = m.profileId;
      item.name = m.name;
      item.version = m.version;
      item.source = m.source;
      item.hasPopup = m.hasPopup;
      item.desiredEnabled = m.desiredEnabled;
      item.iconPath = m.iconPath;
      item.popupPath = m.popupPath;
      item.optionsPath = m.optionsPath;
      item.folderAbs = ExtFolderAbs(m);
      item.inProfile = false;
      item.enabled = m.desiredEnabled;
      items.push_back(std::move(item));
    }
    return items;
  };
  if (!ctx.profile) {
    // NON sovrascrivere stato verificato nel profilo con metadata-only:
    // era il bug "installata ma non nel profilo attivo" dopo Add ok:
    // un Refresh da Nuova scheda/pannello chiuso azzerava inProfile/ext.
    std::vector<ExtensionItem> merged = metadataItems();
    for (ExtensionItem& item : merged)
      for (const ExtensionItem& old : g_extensions)
        if (ToLower(old.id) == ToLower(item.id) && old.inProfile) {
          item.inProfile = true;
          item.enabled = old.enabled;
          item.ext = old.ext;
          if (item.popupPath.empty()) item.popupPath = old.popupPath;
          if (item.optionsPath.empty()) item.optionsPath = old.optionsPath;
          if (item.iconPath.empty()) item.iconPath = old.iconPath;
          item.hasPopup = item.hasPopup || old.hasPopup;
        }
    // Estensioni solo-profilo senza metadata restano visibili.
    for (const ExtensionItem& old : g_extensions) {
      bool present = false;
      for (const ExtensionItem& item : merged)
        if (ToLower(item.id) == ToLower(old.id)) present = true;
      if (!present && old.inProfile) merged.push_back(old);
    }
    g_extensions = std::move(merged);
    if (ctx.incognito) {
      if (g_extensionMsg.empty())
        g_extensionMsg =
            "In incognito le estensioni non si gestiscono: apri una "
            "scheda normale.";
      NotifyExtensions();
      return;
    }
    // Da Nuova scheda/Impostazioni: prepara il profilo in background,
    // poi ricarica la lista vera. Feedback immediato, mai silenzio.
    static bool acquiring = false;
    if (!g_extensionsPanelOpen && !g_extensionBusy) {
      NotifyExtensions();
      return;
    }
    if (!acquiring) {
      acquiring = true;
      if (g_extensionMsg.empty())
        g_extensionMsg = "Preparazione profilo estensioni…";
      WithExtProfile(g_activeWebProfile, [](ExtContext ready) {
        acquiring = false;
        if (ready.profile) {
          if (g_extensionMsg == "Preparazione profilo estensioni…")
            g_extensionMsg.clear();
          RefreshExtensions();
        } else {
          SetExtMsg(
              "Profilo estensioni non disponibile: controlla che "
              "WebView2 sia avviato e riprova. Dettagli nel log.");
        }
      });
    }
    NotifyExtensions();
    return;
  }
  int generation = ++g_extRefreshGeneration;
  auto* h = MakeHandler<ExtensionListHandler>(
      [metadata, profileName, generation, keepProfile = ctx.profile](HRESULT hr,
                              ICoreWebView2BrowserExtensionList* list)
          -> HRESULT {
        if (FAILED(hr) || !list)
          LogLine("Estensioni: GetBrowserExtensions fallito hr=" +
                  WideToUtf8(HrHex(hr)) +
                  " (motore senza estensioni?)");
        LogLine("Estensioni: callback lista profilo hr=" +
                WideToUtf8(HrHex(hr)));
        if (generation != g_extRefreshGeneration ||
            profileName != g_activeWebProfile) {
          LogLine("Estensioni: callback lista stale ignorata profilo=" +
                  profileName);
          return S_OK;
        }
        std::vector<ExtensionItem> items;
        if (SUCCEEDED(hr) && list) {
          UINT32 count = 0;
          list->get_Count(&count);
          if (count > 1000) count = 1000;  // cap anti-dati corrotti
          for (UINT32 i = 0; i < count; ++i) {
            ComPtr<ICoreWebView2BrowserExtension> ext;
            if (FAILED(list->GetValueAtIndex(i, ext.Out())) || !ext)
              continue;
            ExtensionItem item;
            LPWSTR p = nullptr;
            if (SUCCEEDED(ext->get_Id(&p))) item.id = ToLower(TakeCoString(p));
            p = nullptr;
            if (SUCCEEDED(ext->get_Name(&p))) item.name = TakeCoString(p);
            BOOL en = TRUE;
            if (SUCCEEDED(ext->get_IsEnabled(&en))) item.enabled = en != FALSE;
            item.inProfile = true;
            item.ext = ext;
            item.profileId = item.id;
            const ExtMetadata* m = nullptr;
            for (const ExtMetadata& cand : metadata) {
              if (cand.profile != profileName) continue;
              if (ToLower(cand.id) == item.id ||
                  (!cand.profileId.empty() && cand.profileId == item.id)) {
                m = &cand; break;
              }
            }
            if (!m) {
              // Match per ID-da-percorso cartella metadata.
              for (const ExtMetadata& cand : metadata) {
                if (cand.profile != profileName || cand.folder.empty())
                  continue;
                auto ids = ExtPathIdCandidates(ExtFolderAbs(cand));
                if (std::find(ids.begin(), ids.end(), item.id) != ids.end()) {
                  m = &cand; break;
                }
              }
            }
            if (!m && !item.name.empty()) {
              // Fallback: nome esatto univoco tra metadata non matchati.
              const ExtMetadata* found = nullptr;
              int matches = 0;
              for (const ExtMetadata& cand : metadata) {
                if (cand.profile != profileName) continue;
                if (NormalizeExtName(cand.name) ==
                    NormalizeExtName(item.name)) {
                  found = &cand; ++matches;
                }
              }
              if (matches == 1) m = found;
            }
            if (m) {
              LogLine("Estensioni: match metadata id=" + m->id +
                      " profileId=" + item.id + " nome=" + item.name);
              item.id = m->id;  // UI/pin/search: ID Web Store stabile
              item.version = m->version;
              item.source = m->source;
              item.hasPopup = m->hasPopup;
              item.desiredEnabled = m->desiredEnabled;
              item.iconPath = m->iconPath;
              item.popupPath = m->popupPath;
              item.optionsPath = m->optionsPath;
              item.folderAbs = ExtFolderAbs(*m);
              if (item.name.empty()) item.name = m->name;
            }
            LogLine("Estensioni: profilo id=" + item.profileId +
                    " attiva=" + (item.enabled ? "si" : "no") +
                    " metadata=" + (m ? "si" : "no"));
            items.push_back(std::move(item));
          }
        }
        // Metadata non presenti nel profilo (rimosse fuori da
        // FraBrowser o installate ma non registrate): mostrate comunque
        // per poterle aggiornare/rimuovere davvero.
        for (const ExtMetadata& m : metadata) {
          if (m.profile != profileName) continue;
          bool present = false;
          for (const ExtensionItem& it : items)
            if (ToLower(it.id) == ToLower(m.id) ||
                (!m.profileId.empty() && it.profileId == m.profileId))
              present = true;
          if (present) continue;
          ExtensionItem item;
          item.id = m.id;
          item.profileId = m.profileId;
          item.name = m.name;
          item.version = m.version;
          item.source = m.source;
          item.hasPopup = m.hasPopup;
          item.desiredEnabled = m.desiredEnabled;
          item.iconPath = m.iconPath;
          item.popupPath = m.popupPath;
          item.optionsPath = m.optionsPath;
          item.folderAbs = ExtFolderAbs(m);
          item.inProfile = false;
          item.enabled = m.desiredEnabled;
          items.push_back(std::move(item));
        }
        // Manifest su disco = fonte autorevole per popup/opzioni/icona.
        // Rileggilo SEMPRE: prima, se iconPath era presente ma
        // popupPath vuoto/stale, il controllo saltava la rilettura e
        // il click diceva "nessun popup" anche con default_popup vero.
        bool metadataRepaired = false;
        for (ExtensionItem& item : items) {
          if (item.folderAbs.empty()) continue;
          std::string manifestText;
          if (!ReadFileBytes(item.folderAbs + L"\\manifest.json",
                             manifestText) ||
              manifestText.size() > 1024 * 1024)
            continue;
          ManifestInfo info;
          std::string err;
          auto readFile = [&item](const std::string& path,
                                  std::string& out) -> bool {
            std::wstring rel = Utf8ToWide(path);
            for (wchar_t& c : rel)
              if (c == L'/') c = L'\\';
            return ReadFileBytes(item.folderAbs + L"\\" + rel, out) &&
                   out.size() <= 1024 * 1024;
          };
          if (!ParseManifest(manifestText, readFile, info, err)) {
            LogLine("Estensioni: manifest non riletto id=" + item.id +
                    " errore=" + err);
            continue;
          }
          if (!item.profileId.empty()) metadataRepaired = true;
          if (item.iconPath != info.iconPath ||
              item.popupPath != info.popupPath ||
              item.optionsPath != info.optionsPath ||
              item.hasPopup != info.hasPopup)
            metadataRepaired = true;
          item.iconPath = info.iconPath;
          item.popupPath = info.popupPath;
          item.optionsPath = info.optionsPath;
          item.hasPopup = info.hasPopup;
          if (!info.version.empty()) item.version = info.version;
          LogLine("Estensioni: manifest id=" + item.id +
                  " popup=" + (item.popupPath.empty() ? std::string("(nessuno)") : item.popupPath) +
                  " opzioni=" + (item.optionsPath.empty() ? std::string("(nessuna)") : item.optionsPath) +
                  " attiva=" + (item.enabled ? "si" : "no") +
                  " desiderata=" + (item.desiredEnabled ? "si" : "no"));
        }
        if (metadataRepaired) {
          // Ricarica: snapshot catturato prima callback async potrebbe
          // cancellare metadata installati nel frattempo.
          std::vector<ExtMetadata> repaired = LoadExtMetadata();
          for (ExtMetadata& m : repaired) {
            if (m.profile != profileName) continue;
            for (const ExtensionItem& item : items)
              if (ToLower(item.id) == ToLower(m.id)) {
                m.iconPath = item.iconPath;
                m.popupPath = item.popupPath;
                m.optionsPath = item.optionsPath;
                m.hasPopup = item.hasPopup;
                if (!item.profileId.empty()) m.profileId = item.profileId;
                if (!item.version.empty()) m.version = item.version;
              }
          }
          if (SaveExtMetadata(repaired))
            LogLine("Estensioni: metadata popup/opzioni riparati da manifest");
        }
        // Se WebView2/profilo l'ha disattivata da solo ma l'utente non
        // l'aveva disattivata, riattivala una volta per sessione. La
        // scelta esplicita Disattiva salva desiredEnabled=false e
        // viene rispettata.
        static std::unordered_set<std::string> reenableTried;
        for (ExtensionItem& item : items) {
          std::string key = profileName + "/" + ToLower(item.id);
          if (!fbextstate::ShouldReenable(item.inProfile, item.enabled,
                                           item.desiredEnabled,
                                           reenableTried.count(key) != 0) ||
              !item.ext)
            continue;
          reenableTried.insert(key);
          LogLine("Estensioni: riattivazione automatica id=" + item.id +
                  " (disattivata nel profilo, desiderata attiva)");
          ComPtr<ICoreWebView2BrowserExtension> keep = item.ext;
          std::string id = item.id;
          auto* eh = MakeHandler<ExtensionEnableHandler>(
              [id](HRESULT hr) -> HRESULT {
                LogLine("Estensioni: riattivazione id=" + id + " hr=" +
                        WideToUtf8(HrHex(hr)));
                if (SUCCEEDED(hr)) {
                  SetExtMsg("Estensione riattivata automaticamente.");
                  RefreshExtensions();
                }
                return S_OK;
              });
          HRESULT ehr = keep->Enable(TRUE, eh);
          ReleaseHandler(eh);
          if (FAILED(ehr))
            LogLine("Estensioni: Enable sincrono fallito id=" + id +
                    " hr=" + WideToUtf8(HrHex(ehr)));
        }
        // Auto-riparazione: metadata presente ma WebView2 non la lista
        // piu' nel profilo (cartella cambiata/registrazione persa).
        // Ri-Add dalla cartella intatta, una volta/sessione; pending
        // toggle/popup resta in attesa e riparte dopo lista vera.
        static std::unordered_set<std::string> repairTried;
        for (const ExtensionItem& item : items) {
          std::string key = profileName + "/" + ToLower(item.id);
          bool manifestOk = !item.folderAbs.empty() &&
              FileExists(item.folderAbs + L"\\manifest.json");
          if (!fbextstate::ShouldRepairMissing(
                  item.inProfile, item.desiredEnabled, manifestOk,
                  repairTried.count(key) != 0))
            continue;
          repairTried.insert(key);
          LogLine("Estensioni: auto-riparazione id=" + item.id +
                  " assente da profilo=" +
                  (profileName.empty() ? std::string("principale") : profileName) +
                  " cartella-manifest=si");
          g_extensions = items;
          NotifyExtensions();
          SetExtMsg("Estensione non trovata nel profilo: la registro di nuovo dalla cartella salvata…");
          std::string repairId = item.id;
          std::wstring repairFolder = item.folderAbs;
          auto* rh = MakeHandler<ExtensionAddHandler>(
              [repairId, keepProfile](HRESULT hr,
                  ICoreWebView2BrowserExtension* ext) -> HRESULT {
                LogLine("Estensioni: auto-riparazione id=" + repairId +
                        " hr=" + WideToUtf8(HrHex(hr)) +
                        (ext ? " ext=si" : " ext=no"));
                if (SUCCEEDED(hr) && ext) {
                  SetExtMsg("Estensione registrata di nuovo nel profilo.");
                  RefreshExtensions();
                } else {
                  SetExtMsg("Auto-riparazione fallita: reinstalla l'estensione dal pannello. Dettagli nel log.");
                  if (g_pendingExtAction) {
                    auto pending = std::move(g_pendingExtAction);
                    g_pendingExtAction = nullptr;
                    g_pendingExtActionId.clear();
                    pending();
                  }
                }
                return S_OK;
              });
          HRESULT repairHr = keepProfile->AddBrowserExtension(
              repairFolder.c_str(), rh);
          ReleaseHandler(rh);
          if (FAILED(repairHr)) {
            LogLine("Estensioni: auto-riparazione sincrona fallita id=" +
                    repairId + " hr=" + WideToUtf8(HrHex(repairHr)));
            SetExtMsg("Auto-riparazione fallita: reinstalla l'estensione dal pannello. Dettagli nel log.");
            if (g_pendingExtAction) {
              auto pending = std::move(g_pendingExtAction);
              g_pendingExtAction = nullptr;
              g_pendingExtActionId.clear();
              pending();
            }
          }
          return S_OK;
        }
        for (const ExtensionItem& item : items)
          if (!item.inProfile)
            LogLine("Estensioni: assente da profilo id=" + item.id +
                    " desiderata=" + (item.desiredEnabled ? "si" : "no") +
                    " manifest=" +
                    ((!item.folderAbs.empty() &&
                      FileExists(item.folderAbs + L"\\manifest.json"))
                         ? "si" : "no"));
        LogLine("Estensioni: lista profilo aggiornata, " +
                std::to_string(items.size()) + " voci");
        g_extensions = std::move(items);
        NotifyExtensions();
        if (g_pendingExtAction) {
          auto pending = std::move(g_pendingExtAction);
          std::string pendingId = g_pendingExtActionId;
          g_pendingExtAction = nullptr;
          g_pendingExtActionId.clear();
          LogLine("Estensioni: eseguo azione pendente id=" + pendingId);
          pending();
        }
        return S_OK;
      });
  LogLine("Estensioni: richiesta lista profilo");
  HRESULT listHr = ctx.profile->GetBrowserExtensions(h);
  if (FAILED(listHr))
    LogLine("Estensioni: GetBrowserExtensions sincrono fallito hr=" +
            WideToUtf8(HrHex(listHr)));
  ReleaseHandler(h);
}

// ---------------------------------------------------------- manifest.json
void CollectManifestStrings(const Json& root, const char* key,
                            std::vector<std::string>& out) {
  const Json* a = root.Find(key);
  if (!a || a->type != Json::Arr) return;
  for (const Json& v : a->arr) {
    if (v.type == Json::Str) out.push_back(v.str);
    else if (v.type == Json::Obj)
      out.push_back("(permesso speciale nel manifest)");
  }
}
// Risolve __MSG_chiave__ leggendo _locales/<lingua>/messages.json
// tramite il reader fornito (zip CRX o cartella su disco).
std::string ResolveManifestMsg(
    const std::string& value, const std::string& defaultLocale,
    const std::function<bool(const std::string&, std::string&)>& readFile) {
  if (!StartsWith(value, "__MSG_") || !EndsWith(value, "__") ||
      value.size() < 10)
    return value;
  std::string key = value.substr(6, value.size() - 8);
  std::vector<std::string> locales;
  if (!defaultLocale.empty()) locales.push_back(defaultLocale);
  locales.push_back("en");
  locales.push_back("en_US");
  for (const std::string& loc : locales) {
    std::string text;
    if (!readFile("_locales/" + loc + "/messages.json", text)) continue;
    Json msgs;
    if (!ParseJson(text, msgs) || msgs.type != Json::Obj) continue;
    for (const auto& kv : msgs.obj) {
      if (ToLower(kv.first) != ToLower(key)) continue;
      std::string message = kv.second.GetStr("message");
      if (!message.empty()) return message;
    }
  }
  return value;  // non risolto: il chiamante usa un fallback
}
bool ParseManifest(
    const std::string& manifestText,
    const std::function<bool(const std::string&, std::string&)>& readFile,
    ManifestInfo& info, std::string& error) {
  Json root;
  if (!ParseJson(manifestText, root) || root.type != Json::Obj) {
    error = "manifest.json non valido";
    return false;
  }
  std::string defaultLocale = root.GetStr("default_locale");
  info.name = ResolveManifestMsg(root.GetStr("name"), defaultLocale, readFile);
  if (StartsWith(info.name, "__MSG_")) info.name.clear();
  info.description =
      ResolveManifestMsg(root.GetStr("description"), defaultLocale, readFile);
  if (StartsWith(info.description, "__MSG_")) info.description.clear();
  info.version = root.GetStr("version");
  bool versionOk = !info.version.empty() && info.version.size() <= 32 &&
                   !ParseVersion(info.version).empty();
  int dots = 0;
  for (char c : info.version) {
    if (c == '.') ++dots;
    else if (c < '0' || c > '9') versionOk = false;
  }
  if (!versionOk || dots > 3) {
    error = "versione nel manifest non valida: " + info.version;
    return false;
  }
  const Json* mv = root.Find("manifest_version");
  info.manifestVersion =
      (mv && mv->type == Json::Num) ? (int)mv->num : 0;
  if (info.manifestVersion != 2 && info.manifestVersion != 3) {
    error = "manifest_version non supportata (" +
            std::to_string(info.manifestVersion) + "): servono MV2 o MV3";
    return false;
  }
  info.minChromeVersion = root.GetStr("minimum_chrome_version");
  CollectManifestStrings(root, "permissions", info.permissions);
  CollectManifestStrings(root, "host_permissions", info.hostPermissions);
  CollectManifestStrings(root, "optional_permissions",
                         info.optionalPermissions);
  CollectManifestStrings(root, "optional_host_permissions",
                         info.optionalHostPermissions);
  // MV2: i pattern host stanno dentro permissions/optional_permissions.
  auto partitionHosts = [](std::vector<std::string>& perms,
                           std::vector<std::string>& hosts) {
    std::vector<std::string> kept;
    for (const std::string& perm : perms) {
      if (perm == "<all_urls>" || perm.find("://") != std::string::npos)
        hosts.push_back(perm);
      else
        kept.push_back(perm);
    }
    perms = std::move(kept);
  };
  partitionHosts(info.permissions, info.hostPermissions);
  partitionHosts(info.optionalPermissions, info.optionalHostPermissions);
  const Json* scripts = root.Find("content_scripts");
  if (scripts && scripts->type == Json::Arr)
    for (const Json& s : scripts->arr) {
      const Json* matches = s.Find("matches");
      if (matches && matches->type == Json::Arr)
        for (const Json& m : matches->arr)
          if (m.type == Json::Str) info.contentMatches.push_back(m.str);
    }
  auto iconFromValue = [](const Json* v) -> std::string {
    if (!v) return "";
    if (v->type == Json::Str) return v->str;
    if (v->type != Json::Obj) return "";
    // Oggetto {"16": "...", "32": "...", "48": "...", "128": "..."}:
    // preferisci 32/48 per la toolbar, poi la piu' grande <= 128.
    for (const char* size : {"32", "48", "16", "64", "128"}) {
      std::string path = v->GetStr(size);
      if (!path.empty()) return path;
    }
    for (const auto& kv : v->obj)
      if (kv.second.type == Json::Str && !kv.second.str.empty())
        return kv.second.str;
    return "";
  };
  for (const char* key : {"action", "browser_action", "page_action"}) {
    const Json* a = root.Find(key);
    if (!a || a->type != Json::Obj) continue;
    if (info.popupPath.empty()) info.popupPath = a->GetStr("default_popup");
    if (info.iconPath.empty())
      info.iconPath = iconFromValue(a->Find("default_icon"));
  }
  if (info.iconPath.empty()) info.iconPath = iconFromValue(root.Find("icons"));
  const Json* optionsUi = root.Find("options_ui");
  if (optionsUi && optionsUi->type == Json::Obj)
    info.optionsPath = optionsUi->GetStr("page");
  if (info.optionsPath.empty()) info.optionsPath = root.GetStr("options_page");
  const Json* sidePanel = root.Find("side_panel");
  if (info.optionsPath.empty() && sidePanel &&
      sidePanel->type == Json::Obj)
    info.optionsPath = sidePanel->GetStr("default_path");
  info.iconPath = fbextstate::NormalizeManifestPath(info.iconPath);
  info.popupPath = fbextstate::NormalizeManifestPath(info.popupPath);
  info.optionsPath = fbextstate::NormalizeManifestPath(info.optionsPath);
  info.hasPopup = !info.popupPath.empty() || !info.optionsPath.empty();
  std::string key = root.GetStr("key");
  if (!key.empty()) {
    std::vector<unsigned char> der;
    if (fbext::DecodeBase64(key, der))
      info.keyId = fbext::IdFromPublicKey(der.data(), der.size());
  }
  return true;
}

// ------------------------------------------------- download CRX da Google
struct CrxDownload {
  bool ok = false;
  std::string error;
  std::vector<unsigned char> body;
};
// GET HTTPS con redirect manuali: ogni salto deve restare su host
// Google (clients2.google.com -> googleusercontent.com ecc.), mai
// downgrade a HTTP, limite dimensione, progresso.
CrxDownload DownloadCrxHttps(
    const std::string& startUrl, size_t maxBytes,
    const std::function<void(size_t, size_t)>& progress) {
  CrxDownload result;
  std::string url = startUrl;
  for (int hop = 0; hop <= 5; ++hop) {
    if (!StartsWith(url, "https://")) {
      result.error = "redirect non HTTPS rifiutato";
      return result;
    }
    std::string rest = url.substr(8);
    size_t slash = rest.find('/');
    std::string host = slash == std::string::npos ? rest
                                                  : rest.substr(0, slash);
    std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
    std::string hostOnly = host.substr(0, host.find(':'));
    if (!fbext::IsGoogleHost(hostOnly)) {
      result.error = "host non Google rifiutato: " + hostOnly;
      return result;
    }
    HINTERNET session = WinHttpOpen(
        L"FraBrowser/4.3.2 (+https://github.com/superonepro/FraBrowser)",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
      result.error = "WinHTTP non disponibile";
      return result;
    }
    WinHttpSetTimeouts(session, 20000, 20000, 20000, 60000);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY,
                     &redirectPolicy, sizeof(redirectPolicy));
    HINTERNET conn = WinHttpConnect(session, Utf8ToWide(hostOnly).c_str(),
                                    INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = conn ? WinHttpOpenRequest(
                               conn, L"GET", Utf8ToWide(path).c_str(),
                               nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES,
                               WINHTTP_FLAG_SECURE)
                         : nullptr;
    const wchar_t* headers =
        L"Accept: application/x-chrome-extension, */*\r\n";
    bool sent = req && WinHttpSendRequest(req, headers, (DWORD)-1,
                                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(req, nullptr);
    if (!sent) {
      result.error = "rete non raggiungibile (GetLastError=" +
                     std::to_string(GetLastError()) + ")";
      if (req) WinHttpCloseHandle(req);
      if (conn) WinHttpCloseHandle(conn);
      WinHttpCloseHandle(session);
      return result;
    }
    DWORD status = 0, statusSize = sizeof(status);
    WinHttpQueryHeaders(req,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    if (status == 301 || status == 302 || status == 303 ||
        status == 307 || status == 308) {
      DWORD locSize = 0;
      WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION,
                          WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &locSize,
                          WINHTTP_NO_HEADER_INDEX);
      std::wstring location;
      if (locSize > 0) {
        location.assign(locSize / sizeof(wchar_t), L'\0');
        WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION,
                            WINHTTP_HEADER_NAME_BY_INDEX, &location[0],
                            &locSize, WINHTTP_NO_HEADER_INDEX);
        while (!location.empty() && location.back() == L'\0')
          location.pop_back();
      }
      WinHttpCloseHandle(req);
      if (conn) WinHttpCloseHandle(conn);
      WinHttpCloseHandle(session);
      std::string loc = WideToUtf8(location);
      if (loc.empty()) {
        result.error = "redirect Google senza destinazione";
        return result;
      }
      if (StartsWith(loc, "https://")) url = loc;
      else if (StartsWith(loc, "//")) url = "https:" + loc;
      else if (StartsWith(loc, "/")) url = "https://" + hostOnly + loc;
      else {
        result.error = "redirect Google non valido";
        return result;
      }
      continue;
    }
    if (status != 200) {
      result.error = "HTTP " + std::to_string(status) +
                     " da Google: estensione non trovata o non "
                     "disponibile per questa versione del motore";
      WinHttpCloseHandle(req);
      if (conn) WinHttpCloseHandle(conn);
      WinHttpCloseHandle(session);
      return result;
    }
    // Content-Type HTML = pagina di errore, non un CRX.
    {
      wchar_t ctype[256] = {};
      DWORD ctypeSize = sizeof(ctype);
      if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE,
                              WINHTTP_HEADER_NAME_BY_INDEX, ctype,
                              &ctypeSize, WINHTTP_NO_HEADER_INDEX)) {
        std::string ct = ToLower(WideToUtf8(ctype));
        if (ct.find("text/html") != std::string::npos) {
          result.error =
              "Google ha restituito una pagina HTML invece del CRX: "
              "estensione non disponibile";
          WinHttpCloseHandle(req);
          if (conn) WinHttpCloseHandle(conn);
          WinHttpCloseHandle(session);
          return result;
        }
      }
    }
    DWORD64 contentLength = 0;
    DWORD clSize = sizeof(contentLength);
    WinHttpQueryHeaders(
        req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
        WINHTTP_HEADER_NAME_BY_INDEX, &contentLength, &clSize,
        WINHTTP_NO_HEADER_INDEX);
    result.ok = true;
    char buf[65536];
    DWORD got = 0;
    size_t total = 0;
    while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
      total += got;
      if (total > maxBytes) {
        result.ok = false;
        result.error = "CRX troppo grande (limite 100 MB)";
        result.body.clear();
        break;
      }
      result.body.insert(result.body.end(), buf, buf + got);
      if (progress) progress(total, (size_t)contentLength);
    }
    if (result.ok && contentLength && total < contentLength) {
      result.ok = false;
      result.error = "download CRX interrotto";
      result.body.clear();
    }
    WinHttpCloseHandle(req);
    if (conn) WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return result;
  }
  result.error = "troppi redirect da Google";
  return result;
}
std::string CrxDownloadUrl(const std::string& id) {
  std::string prodVersion;
  for (char c : g_webview2Version)
    if ((c >= '0' && c <= '9') || c == '.') prodVersion += c;
  if (prodVersion.empty() || ParseVersion(prodVersion).empty())
    prodVersion = "131.0.0.0";
  return "https://clients2.google.com/service/update2/crx?response="
         "redirect&prodversion=" +
         prodVersion +
         "&acceptformat=crx2,crx3&x=id%3D" + id +
         "%26installsource%3Dondemand%26uc";
}

// ------------------------------------------------------- job installazione
struct ExtJob {
  std::string id;
  bool isUpdate = false;
  std::string profileName;
  int64_t tabId = 0;
  std::vector<unsigned char> crx;
  size_t zipOffset = 0;
  std::vector<fbzip::Entry> entries;
  ManifestInfo info;
  bool hadExisting = false;
  std::string oldVersion;
  std::string oldFolderRel;
  std::vector<std::string> oldPermissions;
  std::vector<std::string> oldHostPermissions;
  bool wasEnabled = true;
  std::wstring finalFolder;     // assoluto, dopo estrazione
  std::string finalFolderRel;   // "id/versione[-suffisso]"
  std::string error;
  std::atomic<bool> finished{false};
  std::atomic<int> stage{0};
};
struct ExtEvent {
  int stage = 0;  // 0 progresso, 1 scaricato, 2 estratto, 3 fallito
  int pct = 0;
  ExtJob* job = nullptr;
};
void PostExtEvent(int stage, int pct, ExtJob* job) {
  ExtEvent* ev = new ExtEvent();
  ev->stage = stage;
  ev->pct = pct;
  ev->job = job;
  if (!g_hwnd || !PostMessageW(g_hwnd, WM_APP_EXT, 0, (LPARAM)ev)) {
    // Finestra chiusa: niente UI a cui consegnare, libera tutto.
    if (job) delete job;
    delete ev;
  }
}
void FinishExtJob(ExtJob* job) {
  if (!job) return;
  if (job->finished.exchange(true)) {
    LogLine("Estensioni: FinishExtJob duplicato ignorato id=" + job->id);
    return;
  }
  LogLine("Estensioni: job finito id=" + job->id);
  g_extBusy.store(false);
  g_extensionBusy = false;
  delete job;
  NotifyExtensions();
}
// Verifica pacchetto scaricato: header CRX, ID, entry zip sicure,
// manifest. Gira sul thread di download (niente UI/COM).
bool ValidateCrxPackage(ExtJob* job, std::string& error) {
  fbext::CrxInfo crx;
  if (!fbext::ParseCrx(job->crx.data(), job->crx.size(), crx, error))
    return false;
  job->zipOffset = crx.zipOffset;
  if (!crx.id.empty() && crx.id != job->id) {
    error = "il CRX scaricato ha un ID diverso da quello richiesto (" +
            crx.id + ")";
    return false;
  }
  const unsigned char* zip = job->crx.data() + job->zipOffset;
  size_t zipSize = job->crx.size() - job->zipOffset;
  if (!fbzip::ListEntries(zip, zipSize, job->entries, error)) return false;
  if (job->entries.empty() || job->entries.size() > 20000) {
    error = "pacchetto con numero di file non valido (" +
            std::to_string(job->entries.size()) + ")";
    return false;
  }
  std::unordered_set<std::string> seen;
  uint64_t totalUncomp = 0;
  const fbzip::Entry* manifestEntry = nullptr;
  for (const fbzip::Entry& e : job->entries) {
    std::string normalized;
    if (!fbext::SafeRelativePath(e.name, e.isDir, normalized)) {
      error = "percorso non sicuro nel pacchetto: " + e.name;
      return false;
    }
    if (!seen.insert(ToLower(normalized)).second) {
      error = "file duplicato nel pacchetto: " + normalized;
      return false;
    }
    uint32_t unixMode = (e.externalAttrs >> 16) & 0xFFFF;
    if ((unixMode & 0xF000) == 0xA000) {
      error = "link simbolico nel pacchetto rifiutato: " + normalized;
      return false;
    }
    if (!e.isDir && fbext::IsNativeExecutableName(normalized)) {
      error = "eseguibile nativo nel pacchetto rifiutato: " + normalized +
              " (FraBrowser non installa estensioni con .exe/.dll)";
      return false;
    }
    if (e.uncompSize > 128u * 1024 * 1024) {
      error = "file troppo grande nel pacchetto: " + normalized;
      return false;
    }
    totalUncomp += e.uncompSize;
    if (totalUncomp > 300ull * 1024 * 1024) {
      error = "pacchetto troppo grande da estrarre (limite 300 MB)";
      return false;
    }
    if (normalized == "manifest.json") manifestEntry = &e;
  }
  if (!manifestEntry) {
    error = "manifest.json assente alla radice del pacchetto";
    return false;
  }
  auto readEntry = [job, zip, zipSize](const std::string& path,
                                       std::string& out) -> bool {
    for (const fbzip::Entry& e : job->entries) {
      std::string normalized;
      if (!fbext::SafeRelativePath(e.name, e.isDir, normalized)) continue;
      if (ToLower(normalized) != ToLower(path)) continue;
      std::vector<unsigned char> bytes;
      std::string err;
      if (!fbzip::ExtractEntryData(zip, zipSize, e, 1024 * 1024, bytes,
                                   err))
        return false;
      out.assign(bytes.begin(), bytes.end());
      return true;
    }
    return false;
  };
  std::string manifestText;
  if (!readEntry("manifest.json", manifestText)) {
    error = "manifest.json non leggibile nel pacchetto";
    return false;
  }
  if (!ParseManifest(manifestText, readEntry, job->info, error))
    return false;
  if (!job->info.keyId.empty() && job->info.keyId != job->id) {
    error = "la chiave nel manifest corrisponde a un altro ID (" +
            job->info.keyId + ")";
    return false;
  }
  return true;
}
// Estrazione su staging + rinomina a cartella versionata finale.
// Thread separato: scrive solo file, niente UI/COM.
bool ExtractExtJob(ExtJob* job, std::string& error) {
  EnsureDir(ExtensionsDir());
  std::wstring idDir = ExtensionsDir() + L"\\" + Utf8ToWide(job->id);
  EnsureDir(idDir);
  std::wstring staging =
      ExtensionsDir() + L"\\.tmp-" + Utf8ToWide(job->id) + L"-" +
      std::to_wstring(GetCurrentProcessId()) + L"-" +
      std::to_wstring((long long)NowMs());
  DeleteTree(staging);
  if (!EnsureDir(staging)) {
    error = "impossibile creare la cartella di installazione";
    return false;
  }
  const unsigned char* zip = job->crx.data() + job->zipOffset;
  size_t zipSize = job->crx.size() - job->zipOffset;
  for (const fbzip::Entry& e : job->entries) {
    std::string normalized;
    if (!fbext::SafeRelativePath(e.name, e.isDir, normalized)) {
      error = "percorso non sicuro nel pacchetto: " + e.name;
      DeleteTree(staging);
      return false;
    }
    std::wstring rel = Utf8ToWide(normalized);
    for (wchar_t& c : rel)
      if (c == L'/') c = L'\\';
    std::wstring dest = staging + L"\\" + rel;
    if (e.isDir) {
      EnsureDir(dest);
      continue;
    }
    std::vector<unsigned char> bytes;
    if (!fbzip::ExtractEntryData(zip, zipSize, e, 128u * 1024 * 1024,
                                 bytes, error)) {
      DeleteTree(staging);
      return false;
    }
    if (!WriteFileBytes(dest, bytes.data(), bytes.size())) {
      error = "scrittura fallita: " + normalized + " (GetLastError=" +
              std::to_string(GetLastError()) + ")";
      DeleteTree(staging);
      return false;
    }
  }
  if (!FileExists(staging + L"\\manifest.json")) {
    error = "manifest.json mancante dopo l'estrazione";
    DeleteTree(staging);
    return false;
  }
  // Cartella finale versionata: se esiste già (reinstallazione stessa
  // versione o altro profilo) usa un suffisso unico, MAI modificare la
  // cartella già registrata nel profilo.
  std::string folderName = job->info.version;
  std::wstring finalFolder = idDir + L"\\" + Utf8ToWide(folderName);
  if (DirExists(finalFolder) || FileExists(finalFolder)) {
    folderName = job->info.version + "-" +
                 std::to_string((long long)NowMs());
    finalFolder = idDir + L"\\" + Utf8ToWide(folderName);
  }
  if (!MoveFileExW(staging.c_str(), finalFolder.c_str(), 0)) {
    error = "impossibile completare l'installazione (GetLastError=" +
            std::to_string(GetLastError()) + ")";
    DeleteTree(staging);
    return false;
  }
  job->finalFolder = finalFolder;
  job->finalFolderRel = job->id + "/" + folderName;
  return true;
}
std::string PermissionGloss(const std::string& perm) {
  if (perm == "tabs") return " (titoli e indirizzi delle schede)";
  if (perm == "history") return " (cronologia di navigazione)";
  if (perm == "cookies") return " (cookie dei siti)";
  if (perm == "debugger") return " (controllo completo delle pagine)";
  if (perm == "nativeMessaging")
    return " (comunicazione con programmi sul PC)";
  if (perm == "webRequest" || perm == "webRequestBlocking")
    return " (osservare/bloccare le richieste di rete)";
  if (perm == "declarativeNetRequest" ||
      perm == "declarativeNetRequestWithHostAccess")
    return " (bloccare richieste, es. annunci)";
  if (perm == "clipboardRead") return " (leggere gli appunti)";
  if (perm == "geolocation") return " (posizione geografica)";
  if (perm == "downloads") return " (gestire i download)";
  if (perm == "bookmarks") return " (preferiti)";
  if (perm == "management") return " (gestire altre estensioni)";
  if (perm == "proxy") return " (impostazioni proxy)";
  if (perm == "privacy") return " (impostazioni privacy)";
  if (perm == "<all_urls>" || perm == "*://*/*" || perm == "http://*/*" ||
      perm == "https://*/*")
    return " (tutti i siti)";
  return "";
}
std::string JoinPermissionList(const std::vector<std::string>& list,
                               bool gloss) {
  if (list.empty()) return "- Nessuno dichiarato nel manifest.\n";
  std::string out;
  size_t shown = std::min<size_t>(list.size(), 30);
  for (size_t i = 0; i < shown; ++i)
    out += "- " + list[i] + (gloss ? PermissionGloss(list[i]) : "") + "\n";
  if (list.size() > shown)
    out += "- ... e altri " + std::to_string(list.size() - shown) + "\n";
  return out;
}
std::vector<std::string> DedupStrings(std::vector<std::string> in) {
  std::vector<std::string> out;
  for (const std::string& s : in)
    if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
  return out;
}
// Conferma utente con permessi (thread UI), poi estrazione in background.
void ConfirmExtJob(ExtJob* job) {
  const ManifestInfo& info = job->info;
  if (job->hadExisting && !job->oldVersion.empty()) {
    int cmp = CompareVersions(info.version, job->oldVersion);
    if (cmp < 0) {
      SetExtMsg("Il Web Store offre la v" + info.version +
                ", più vecchia della v" + job->oldVersion +
                " installata: downgrade non eseguito.");
      FinishExtJob(job);
      return;
    }
    if (cmp == 0 && job->isUpdate) {
      SetExtMsg("Estensione già aggiornata alla v" + info.version +
                ". Per reinstallarla, incolla di nuovo il link e premi "
                "Installa.");
      ToastToUi("Estensione aggiornata", info.name.empty() ? job->id
                                                           : info.name);
      FinishExtJob(job);
      return;
    }
  }
  std::string name = info.name.empty() ? job->id : info.name;
  std::vector<std::string> hosts = info.hostPermissions;
  hosts.insert(hosts.end(), info.contentMatches.begin(),
               info.contentMatches.end());
  hosts = DedupStrings(hosts);
  std::string text;
  text += job->isUpdate ? "Aggiornare questa estensione?\n\n"
                        : "Installare questa estensione?\n\n";
  text += "Nome: " + name + "\n";
  text += "Versione: " + info.version + " (Manifest V" +
          std::to_string(info.manifestVersion) + ")\n";
  if (job->hadExisting && !job->oldVersion.empty())
    text += "Versione installata: " + job->oldVersion + "\n";
  text += "ID: " + job->id + "\n";
  text += "Fonte: Chrome Web Store (scaricata da Google via HTTPS)\n";
  if (!info.description.empty()) {
    std::string desc = info.description;
    if (desc.size() > 300) desc = desc.substr(0, 300) + "...";
    text += "\n" + desc + "\n";
  }
  text += "\nPermessi richiesti:\n" +
          JoinPermissionList(info.permissions, true);
  text += "\nAccesso ai siti:\n" + JoinPermissionList(hosts, true);
  if (!info.optionalPermissions.empty() ||
      !info.optionalHostPermissions.empty()) {
    std::vector<std::string> optional = info.optionalPermissions;
    optional.insert(optional.end(), info.optionalHostPermissions.begin(),
                    info.optionalHostPermissions.end());
    text += "\nPermessi facoltativi dichiarati nel manifest:\n" +
            JoinPermissionList(DedupStrings(optional), true);
  }
  if (job->hadExisting) {
    std::vector<std::string> newPerms;
    for (const std::string& p : info.permissions)
      if (std::find(job->oldPermissions.begin(), job->oldPermissions.end(),
                    p) == job->oldPermissions.end())
        newPerms.push_back(p);
    for (const std::string& p : hosts)
      if (std::find(job->oldHostPermissions.begin(),
                    job->oldHostPermissions.end(),
                    p) == job->oldHostPermissions.end())
        newPerms.push_back(p);
    text += "\nNuovi permessi rispetto alla versione installata:\n" +
            JoinPermissionList(DedupStrings(newPerms), true);
  }
  text +=
      "\nAttenzione: le estensioni possono leggere e modificare le "
      "pagine che visiti, secondo i permessi sopra. Il Web Store non "
      "garantisce che sia sicura né che funzioni in FraBrowser: "
      "WebView2 non supporta tutte le API Chrome e il pulsante/popup "
      "dell'estensione potrebbe non avere un punto di accesso.\n";
  bool nativeMessaging =
      std::find(info.permissions.begin(), info.permissions.end(),
                "nativeMessaging") != info.permissions.end();
  if (nativeMessaging)
    text +=
        "Richiede native messaging: l'host nativo non viene installato "
        "da FraBrowser, alcune funzioni potrebbero non funzionare.\n";
  if (info.hasPopup)
    text +=
        "Ha un popup/pulsante o una pagina opzioni: in FraBrowser "
        "potrebbe non esserci un pulsante per aprirli.\n";
  if (info.manifestVersion == 2)
    text +=
        "Manifest V2 (vecchio formato): potrebbe non funzionare nelle "
        "versioni recenti del motore.\n";
  if (!info.minChromeVersion.empty() && !g_webview2Version.empty() &&
      CompareVersions(info.minChromeVersion, g_webview2Version) > 0)
    text += "Richiede Chrome " + info.minChromeVersion +
            " o superiore, il motore WebView2 è " + g_webview2Version +
            ": potrebbe non installarsi.\n";
  text += job->isUpdate ? "\nAggiornare?" : "\nInstallare?";
  g_extensionModalOpen = true;
  int answer = MessageBoxW(
      g_hwnd, TrW(Utf8ToWide(text)).c_str(),
      TrW(L"Estensioni Chrome Web Store").c_str(),
      MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND);
  g_extensionModalOpen = false;
  if (answer != IDYES) {
    SetExtMsg("Installazione annullata: non hai confermato i permessi.");
    ToastToUi("Estensione non installata", g_extensionMsg);
    FinishExtJob(job);
    return;
  }
  SetExtMsg("Installazione in corso: " + name + " v" + info.version + "...");
  std::thread([job]() {
   try {
    std::string error;
    if (!ExtractExtJob(job, error)) {
      job->error = error;
      PostExtEvent(3, 0, job);
      return;
    }
    PostExtEvent(2, 0, job);
   } catch (const std::exception& e) {
     job->error = std::string("eccezione estrazione: ") + e.what();
     LogLine("Estensioni: " + job->error);
     PostExtEvent(3, 0, job);
   } catch (...) {
     job->error = "eccezione sconosciuta estrazione";
     LogLine("Estensioni: " + job->error);
     PostExtEvent(3, 0, job);
   }
  }).detach();
}
// Nuova estensione: icona subito in toolbar (se i pin sono gia'
// stati scelti a mano, aggiungila; altrimenti vale l'automatico).
void AutoPinExtension(const std::string& id) {
  if (!g_settings.extPinsSet) return;
  std::string lower = ToLower(id);
  if (std::find(g_settings.pinnedExtensions.begin(),
                g_settings.pinnedExtensions.end(),
                lower) == g_settings.pinnedExtensions.end()) {
    g_settings.pinnedExtensions.push_back(lower);
    NativeSaveDataNow();
  }
}
// Registrazione nel profilo (thread UI) + metadata/cleanup/rollback.
void AddExtJobToProfile(ExtJob* job) {
  ExtContext ctx = CurrentExtContext();
  if (!ctx.profile && !ctx.incognito) ctx = ExtHostContext();
  // Il profilo deve essere quello da cui è partita l'installazione:
  // se la scheda attiva è cambiata profilo, annulla senza registrare.
  if (!ctx.profile || ctx.incognito ||
      ctx.profileName != job->profileName) {
    DeleteTree(job->finalFolder);
    SetExtMsg(
        "Profilo cambiato durante l'installazione: riapri il pannello "
        "Estensioni nel profilo giusto e riprova.");
    ToastToUi("Estensione non installata", g_extensionMsg);
    FinishExtJob(job);
    return;
  }
  auto* h = MakeHandler<ExtensionAddHandler>(
      [job](HRESULT hr, ICoreWebView2BrowserExtension* ext) -> HRESULT {
        std::string name = job->info.name.empty() ? job->id : job->info.name;
        if (SUCCEEDED(hr) && ext) {
          LPWSTR p = nullptr;
          std::string profileName;
          if (SUCCEEDED(ext->get_Name(&p))) profileName = TakeCoString(p);
          if (!profileName.empty()) name = profileName;
          std::vector<std::string> hosts = job->info.hostPermissions;
          hosts.insert(hosts.end(), job->info.contentMatches.begin(),
                       job->info.contentMatches.end());
          ExtMetadata meta;
          meta.id = job->id;
          {
            LPWSTR pid = nullptr;
            if (SUCCEEDED(ext->get_Id(&pid)))
              meta.profileId = ToLower(TakeCoString(pid));
          }
          meta.name = name;
          meta.version = job->info.version;
          meta.source = "webstore";
          meta.folder = job->finalFolderRel;
          meta.profile = job->profileName;
          meta.hasPopup = job->info.hasPopup;
          meta.desiredEnabled = job->wasEnabled;
          meta.iconPath = job->info.iconPath;
          meta.popupPath = job->info.popupPath;
          meta.optionsPath = job->info.optionsPath;
          meta.permissions = job->info.permissions;
          meta.hostPermissions = DedupStrings(hosts);
          UpsertExtMetadata(meta);
          AutoPinExtension(job->id);
          // Vecchia cartella: cancellata solo ora, dopo l'Add riuscito
          // (stesso ID: nel profilo resta l'ultima aggiunta).
          if (job->hadExisting && !job->oldFolderRel.empty() &&
              job->oldFolderRel != job->finalFolderRel) {
            ExtMetadata old;
            old.id = job->id;
            old.source = "webstore";
            old.folder = job->oldFolderRel;
            old.profile = job->profileName;
            DeleteExtFolderIfUnreferenced(old);
          }
          LogLine("Estensione Web Store installata: " + job->id + " v" +
                  job->info.version + " cartella " + job->finalFolderRel);
          auto done = [job, name]() {
            SetExtMsg(std::string(job->isUpdate ? "Estensione aggiornata: "
                                                : "Estensione installata: ") +
                      name + " v" + job->info.version + ".");
            ToastToUi(job->isUpdate ? "Estensione aggiornata"
                                    : "Estensione installata",
                      name + " v" + job->info.version);
            RefreshExtensions();
            FinishExtJob(job);
          };
          if (job->hadExisting && !job->wasEnabled) {
            // Mantieni lo stato disattivato dopo l'aggiornamento.
            ComPtr<ICoreWebView2BrowserExtension> keep;
            keep.p = ext;
            ext->AddRef();
            auto* eh = MakeHandler<ExtensionEnableHandler>(
                [done, keep](HRESULT) -> HRESULT {
                  done();
                  return S_OK;
                });
            keep->Enable(FALSE, eh);
            ReleaseHandler(eh);
          } else {
            done();
          }
          return S_OK;
        }
        // Add fallito: via la nuova cartella, vecchia versione intatta.
        // Se c'era una versione precedente, ri-registrala per sicurezza
        // (un Add fallito non dovrebbe averla rimossa, ma il rollback
        // costa poco e lascia il profilo com'era).
        DeleteTree(job->finalFolder);
        std::string message =
            "Installazione fallita: WebView2 ha rifiutato l'estensione "
            "(HRESULT " +
            WideToUtf8(HrHex(hr)) +
            "). Potrebbe usare API non supportate o richiedere un "
            "motore più recente.";
        LogLine("Estensione Web Store Add fallito: " + job->id + " hr=" +
                WideToUtf8(HrHex(hr)));
        ExtContext ctx2 = CurrentExtContext();
        if (!ctx2.profile && !ctx2.incognito) ctx2 = ExtHostContext();
        if (job->hadExisting && !job->oldFolderRel.empty() && ctx2.profile &&
            ctx2.profileName == job->profileName) {
          ExtMetadata old;
          old.id = job->id;
          old.source = "webstore";
          old.folder = job->oldFolderRel;
          std::wstring oldFolder = ExtFolderAbs(old);
          if (DirExists(oldFolder)) {
            auto* rh = MakeHandler<ExtensionAddHandler>(
                [job, message](HRESULT,
                               ICoreWebView2BrowserExtension*) -> HRESULT {
                  SetExtMsg(message +
                            " Versione precedente ripristinata.");
                  ToastToUi("Estensione non installata", message);
                  RefreshExtensions();
                  FinishExtJob(job);
                  return S_OK;
                });
            HRESULT rbHr =
                ctx2.profile->AddBrowserExtension(oldFolder.c_str(), rh);
            ReleaseHandler(rh);
            if (FAILED(rbHr)) {
              SetExtMsg(message);
              ToastToUi("Estensione non installata", message);
              RefreshExtensions();
              FinishExtJob(job);
            }
            return S_OK;
          }
        }
        SetExtMsg(message);
        ToastToUi("Estensione non installata", message);
        RefreshExtensions();
        FinishExtJob(job);
        return S_OK;
      });
  LogLine("Estensioni: AddBrowserExtension id=" + job->id +
          " cartella=" + job->finalFolderRel);
  HRESULT addHr = ctx.profile->AddBrowserExtension(job->finalFolder.c_str(), h);
  ReleaseHandler(h);
  if (FAILED(addHr)) {
    LogLine("Estensioni: AddBrowserExtension sincrono fallito hr=" +
            WideToUtf8(HrHex(addHr)));
    DeleteTree(job->finalFolder);
    SetExtMsg("Installazione fallita: WebView2 ha rifiutato l'estensione "
              "(HRESULT " + WideToUtf8(HrHex(addHr)) + ").");
    ToastToUi("Estensione non installata", g_extensionMsg);
    RefreshExtensions();
    FinishExtJob(job);
  }
}
void OnExtEvent(ExtEvent* ev) {
  if (!ev) return;
  ExtJob* job = ev->job;
  try {
  int stage = ev->stage;
  int pct = ev->pct;
  delete ev;
  if (stage == 0) {
    SetExtMsg("Download dal Chrome Web Store… " + std::to_string(pct) +
              "%");
    return;
  }
  if (!job) return;
  if (stage == 1) {
    ExtJob* owned = job; job = nullptr;  // ownership a Confirm/thread
    ConfirmExtJob(owned);
  } else if (stage == 2) {
    ExtJob* owned = job; job = nullptr;  // ownership a Add/callback
    AddExtJobToProfile(owned);
  } else {
    SetExtMsg("Installazione fallita: " + job->error);
    ToastToUi("Estensione non installata", job->error);
    RefreshExtensions();
    FinishExtJob(job);
  }
  } catch (const std::exception& e) {
    LogLine(std::string("Estensioni: eccezione OnExtEvent: ") + e.what());
    if (job) FinishExtJob(job);
  } catch (...) {
    LogLine("Estensioni: eccezione sconosciuta OnExtEvent");
    if (job) FinishExtJob(job);
  }
}
// Avvio installazione/aggiornamento da Web Store (thread UI).
void BeginWebStoreInstall(const std::string& id, bool isUpdate,
                          ExtContext ctx) {
  ExtJob* job = new ExtJob();
  job->id = id;
  job->isUpdate = isUpdate;
  job->profileName = ctx.profileName;
  job->tabId = ctx.tabId;
  std::vector<ExtMetadata> metadata = LoadExtMetadata();
  if (const ExtMetadata* m =
          FindExtMetadata(metadata, id, ctx.profileName)) {
    if (m->source == "webstore") {
      job->hadExisting = true;
      job->oldVersion = m->version;
      job->oldFolderRel = m->folder;
      job->oldPermissions = m->permissions;
      job->oldHostPermissions = m->hostPermissions;
    }
  }
  for (const ExtensionItem& item : g_extensions)
    if (ToLower(item.id) == id && item.inProfile) {
      job->hadExisting = true;
      job->wasEnabled = item.enabled;
      if (job->oldVersion.empty()) job->oldVersion = item.version;
    }
  g_extensionBusy = true;
  SetExtMsg(isUpdate ? "Controllo aggiornamento sul Chrome Web Store…"
                     : "Download dal Chrome Web Store…");
  LogLine("Estensione Web Store: download " + id +
          (isUpdate ? " (aggiornamento)" : ""));
  std::thread([job]() {
   try {
    int lastPct = -1;
    CrxDownload dl = DownloadCrxHttps(
        CrxDownloadUrl(job->id), 100u * 1024 * 1024,
        [&lastPct](size_t got, size_t total) {
          if (!total) return;
          int pct = (int)std::min<size_t>(100, got * 100 / total);
          if (pct >= lastPct + 10 || pct == 100) {
            lastPct = pct;
            PostExtEvent(0, pct, nullptr);
          }
        });
    if (!dl.ok) {
      job->error = dl.error;
      PostExtEvent(3, 0, job);
      return;
    }
    job->crx = std::move(dl.body);
    std::string error;
    if (!ValidateCrxPackage(job, error)) {
      job->error = error;
      PostExtEvent(3, 0, job);
      return;
    }
    LogLine("Estensione Web Store scaricata: " + job->id + " v" +
            job->info.version + " bytes=" +
            std::to_string(job->crx.size()));
    PostExtEvent(1, 0, job);
   } catch (const std::exception& e) {
     job->error = std::string("eccezione download/validazione: ") + e.what();
     LogLine("Estensioni: " + job->error);
     PostExtEvent(3, 0, job);
   } catch (...) {
     job->error = "eccezione sconosciuta download/validazione";
     LogLine("Estensioni: " + job->error);
     PostExtEvent(3, 0, job);
   }
  }).detach();
}
void StartWebStoreInstall(const std::string& id, bool isUpdate) {
  if (!fbext::IsValidExtensionId(id)) {
    SetExtMsg(
        "Link o ID non valido: incolla l'URL di una pagina del Chrome "
        "Web Store o l'ID di 32 caratteri.");
    ToastToUi("Estensione non installata", g_extensionMsg);
    return;
  }
  if (g_extBusy.exchange(true)) {
    SetExtMsg("Un'altra installazione è già in corso: attendi che finisca.");
    ToastToUi("Installazione in corso", g_extensionMsg);
    return;
  }
  g_extensionBusy = true;
  SetExtMsg("Preparazione installazione estensione…");
  LogLine("Estensione Web Store: richiesta installazione " + id +
          (isUpdate ? " (aggiornamento)" : ""));
  WithExtProfile(g_activeWebProfile, [id, isUpdate](ExtContext ctx) {
    if (!ctx.profile || ctx.incognito) {
      g_extBusy.store(false);
      g_extensionBusy = false;
      SetExtMsg(ctx.incognito
                    ? "In incognito le estensioni non si installano: "
                      "apri una scheda normale e riprova."
                    : "Profilo estensioni non disponibile: WebView2 "
                      "non ha fornito il profilo. Riprova tra qualche "
                      "secondo; dettagli in log.txt.");
      ToastToUi("Estensione non installata", g_extensionMsg);
      return;
    }
    BeginWebStoreInstall(id, isUpdate, ctx);
  });
}
// Cartella unpacked scelta dall'utente: mai cancellata da FraBrowser.
void AddExtensionFromFolderWithContext(const std::wstring& folder,
                                       ExtContext ctx) {
  std::string manifestText;
  if (!ReadFileBytes(folder + L"\\manifest.json", manifestText) ||
      manifestText.size() > 1024 * 1024) {
    SetExtMsg(
        "Cartella senza manifest.json valido: scegli la cartella "
        "dell'estensione (quella che contiene manifest.json).");
    ToastToUi("Estensione non aggiunta", g_extensionMsg);
    return;
  }
  auto readFile = [folder](const std::string& path,
                           std::string& out) -> bool {
    std::wstring rel = Utf8ToWide(path);
    for (wchar_t& c : rel)
      if (c == L'/') c = L'\\';
    return ReadFileBytes(folder + L"\\" + rel, out) &&
           out.size() <= 1024 * 1024;
  };
  ManifestInfo info;
  std::string error;
  if (!ParseManifest(manifestText, readFile, info, error)) {
    SetExtMsg("Manifest non valido: " + error);
    ToastToUi("Estensione non aggiunta", g_extensionMsg);
    return;
  }
  std::string profileName = ctx.profileName;
  auto* h = MakeHandler<ExtensionAddHandler>(
      [folder, info, profileName](HRESULT hr,
                                  ICoreWebView2BrowserExtension* ext)
          -> HRESULT {
        if (SUCCEEDED(hr) && ext) {
          LPWSTR p = nullptr;
          std::string id, name;
          if (SUCCEEDED(ext->get_Id(&p))) id = TakeCoString(p);
          p = nullptr;
          if (SUCCEEDED(ext->get_Name(&p))) name = TakeCoString(p);
          if (name.empty()) name = info.name;
          if (!id.empty()) {
            std::vector<std::string> hosts = info.hostPermissions;
            hosts.insert(hosts.end(), info.contentMatches.begin(),
                         info.contentMatches.end());
            ExtMetadata meta;
            meta.id = id;
            meta.profileId = ToLower(id);
            meta.name = name;
            meta.version = info.version;
            meta.source = "folder";
            meta.folder = WideToUtf8(folder);
            meta.profile = profileName;
            meta.hasPopup = info.hasPopup;
            meta.desiredEnabled = true;
            meta.iconPath = info.iconPath;
            meta.popupPath = info.popupPath;
            meta.optionsPath = info.optionsPath;
            meta.permissions = info.permissions;
            meta.hostPermissions = DedupStrings(hosts);
            UpsertExtMetadata(meta);
            AutoPinExtension(id);
          }
          SetExtMsg("Estensione aggiunta: " + name);
          ToastToUi("Estensione aggiunta", name);
        } else {
          SetExtMsg(
              "Aggiunta fallita: WebView2 ha rifiutato la cartella "
              "(HRESULT " +
              WideToUtf8(HrHex(hr)) +
              "). Servono manifest valido ed estensioni attive in "
              "Impostazioni (riavvio).");
          ToastToUi("Estensione non aggiunta", g_extensionMsg);
        }
        RefreshExtensions();
        return S_OK;
      });
  HRESULT addHr = ctx.profile->AddBrowserExtension(folder.c_str(), h);
  ReleaseHandler(h);
  if (FAILED(addHr)) {
    SetExtMsg("Aggiunta fallita: WebView2 ha rifiutato la cartella "
              "(HRESULT " + WideToUtf8(HrHex(addHr)) + ").");
    ToastToUi("Estensione non aggiunta", g_extensionMsg);
    RefreshExtensions();
  }
}
void AddExtensionFromFolder(const std::wstring& folder) {
  SetExtMsg("Preparazione aggiunta estensione da cartella…");
  WithExtProfile(g_activeWebProfile, [folder](ExtContext ctx) {
    if (!ctx.profile || ctx.incognito) {
      SetExtMsg(ctx.incognito
                    ? "In incognito le estensioni non si installano: "
                      "apri una scheda normale e riprova."
                    : "Profilo estensioni non disponibile: riprova tra "
                      "qualche secondo; dettagli in log.txt.");
      ToastToUi("Estensione non aggiunta", g_extensionMsg);
      return;
    }
    AddExtensionFromFolderWithContext(folder, ctx);
  });
}
void ToggleExtensionItem(size_t index) {
  if (index >= g_extensions.size()) return;
  ExtensionItem item = g_extensions[index];
  if (!item.ext || !item.inProfile) {
    std::string wantId = ToLower(item.id);
    g_pendingExtActionId = wantId;
    g_pendingExtAction = [wantId]() {
      for (size_t i = 0; i < g_extensions.size(); ++i)
        if (ToLower(g_extensions[i].id) == wantId) {
          if (g_extensions[i].ext && g_extensions[i].inProfile)
            ToggleExtensionItem(i);
          else
            SetExtMsg("Estensione non trovata nel profilo attivo dopo "
                      "la verifica: controlla log/diagnostica.");
          return;
        }
      SetExtMsg("Estensione non trovata dopo la verifica profilo.");
    };
    SetExtMsg("Preparazione profilo estensioni…");
    WithExtProfile(g_activeWebProfile, [](ExtContext ready) {
      if (ready.profile) RefreshExtensions();
      else {
        g_pendingExtAction = nullptr;
        SetExtMsg("Profilo estensioni non disponibile: riprova.");
        ToastToUi("Estensione non modificata", g_extensionMsg);
      }
    });
    return;
  }
  bool target = !item.enabled;
  std::string profileName = g_activeWebProfile;
  auto* h = MakeHandler<ExtensionEnableHandler>(
      [target, item, profileName](HRESULT hr) -> HRESULT {
        if (SUCCEEDED(hr)) {
          SetExtDesiredEnabled(item.id, profileName, target);
          LogLine("Estensioni: scelta utente id=" + item.id +
                  " desiderata=" + (target ? "attiva" : "disattivata"));
          SetExtMsg(target ? "Estensione attivata."
                           : "Estensione disattivata.");
        }
        else {
          SetExtMsg(std::string(target ? "Attivazione fallita (HRESULT "
                                       : "Disattivazione fallita (HRESULT ") +
                    WideToUtf8(HrHex(hr)) + ").");
          ToastToUi("Estensione non modificata", g_extensionMsg);
        }
        RefreshExtensions();
        return S_OK;
      });
  item.ext->Enable(target ? TRUE : FALSE, h);
  ReleaseHandler(h);
}
void RemoveExtensionItem(size_t index) {
  if (index >= g_extensions.size()) return;
  ExtensionItem item = g_extensions[index];
  ExtContext ctx = CurrentExtContext();
  if (ctx.incognito) {
    SetExtMsg(
        "In incognito le estensioni non si gestiscono: apri una scheda "
        "normale.");
    return;
  }
  std::string profileName =
      ctx.hasTab ? ctx.profileName : g_activeWebProfile;
  auto cleanupMetadata = [item, profileName]() {
    std::vector<ExtMetadata> metadata = LoadExtMetadata();
    const ExtMetadata* m = FindExtMetadata(metadata, item.id, profileName);
    ExtMetadata copy;
    bool have = m != nullptr;
    if (have) copy = *m;
    RemoveExtMetadata(item.id, profileName);
    // Solo le cartelle Web Store gestite da FraBrowser vengono
    // cancellate; le cartelle dell'utente restano dove sono.
    if (have) DeleteExtFolderIfUnreferenced(copy);
  };
  if (!item.ext) {
    cleanupMetadata();
    SetExtMsg("Estensione rimossa: " +
              (item.name.empty() ? item.id : item.name));
    RefreshExtensions();
    return;
  }
  auto* h = MakeHandler<ExtensionRemoveHandler>(
      [item, cleanupMetadata](HRESULT hr) -> HRESULT {
        if (SUCCEEDED(hr)) {
          cleanupMetadata();
          SetExtMsg("Estensione rimossa: " +
                    (item.name.empty() ? item.id : item.name));
        } else {
          SetExtMsg("Rimozione fallita (HRESULT " +
                    WideToUtf8(HrHex(hr)) +
                    "): cartella e dati conservati.");
          ToastToUi("Estensione non rimossa", g_extensionMsg);
        }
        RefreshExtensions();
        return S_OK;
      });
  item.ext->Remove(h);
  ReleaseHandler(h);
}

// ------------------------------------------------- ricerca Web Store (3.2.1)
// Google non offre un'API pubblica di ricerca Chrome Web Store. La
// ricerca legge la pagina di ricerca UFFICIALE
// (chromewebstore.google.com/search/<query>) e i dati strutturati che
// la pagina stessa incorpora (AF_initDataCallback, blocco ds:1):
// nome/icona/descrizione/valutazione/utenti quando presenti. E' un
// parsing dichiarato e fragile per natura: se Google cambia formato,
// la ricerca lo dice e offre il fallback "Apri ricerca nel Web Store"
// (pagina ufficiale in una scheda, installazione da li' come 3.2.0).
// Nessun servizio terzo, nessuna chiave, solo HTTPS su host Google,
// limite 4 MB, una richiesta per ricerca avviata dall'utente.
struct ExtSearchResult {
  std::string id;
  std::string name;
  std::string description;
  std::string iconUrl;
  double rating = -1;       // -1 = non disponibile
  int64_t ratingCount = -1;
  int64_t users = -1;
};
std::vector<ExtSearchResult> g_extSearchResults;
std::string g_extSearchQuery;
std::string g_extSearchMsg;
bool g_extSearchBusy = false;
bool g_extSearchDone = false;   // almeno una ricerca completata
bool g_extSearchFailed = false; // ultima ricerca senza risultati leggibili
int g_extSearchGen = 0;
struct ExtSearchDone {
  int gen = 0;
  std::string query;
  std::vector<ExtSearchResult> results;
  std::string error;
};
std::string ExtSearchPageUrl(const std::string& query,
                             const std::string& lang) {
  std::string enc;
  for (unsigned char c : query) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~')
      enc += (char)c;
    else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", c);
      enc += buf;
    }
  }
  return "https://chromewebstore.google.com/search/" + enc +
         "?hl=" + lang;
}
bool ExtSearchIconUrlOk(const std::string& url) {
  if (!StartsWith(url, "https://")) return false;
  std::string host = HostOf(url);
  return EndsWith(host, ".googleusercontent.com") ||
         EndsWith(host, ".gstatic.com") || host == "googleusercontent.com";
}
// Candidato scheda risultato: array con ID estensione in [0] (schema
// item del Web Store: [id, icona?, nome, valutazione, n. valutazioni,
// ..., utenti a [14]]). Estrazione difensiva: ogni campo solo se il
// tipo/posizione combacia, altrimenti resta "non disponibile".
bool ExtSearchCandidate(const Json& j, ExtSearchResult& out) {
  if (j.type != Json::Arr || j.arr.size() < 3) return false;
  if (j.arr[0].type != Json::Str ||
      !fbext::IsValidExtensionId(j.arr[0].str))
    return false;
  out = ExtSearchResult();
  out.id = j.arr[0].str;
  auto strAt = [&j](size_t i) -> std::string {
    return i < j.arr.size() && j.arr[i].type == Json::Str ? j.arr[i].str
                                                          : std::string();
  };
  auto numAt = [&j](size_t i, double& v) -> bool {
    if (i < j.arr.size() && j.arr[i].type == Json::Num) {
      v = j.arr[i].num;
      return true;
    }
    return false;
  };
  // Nome: [2] nello schema item; fallback prima stringa corta non-URL.
  out.name = strAt(2);
  if (out.name.empty() || StartsWith(out.name, "http")) {
    out.name.clear();
    for (size_t i = 1; i < j.arr.size() && i <= 4; ++i) {
      std::string v = strAt(i);
      if (v.size() >= 2 && v.size() <= 120 && !StartsWith(v, "http") &&
          !fbext::IsValidExtensionId(v)) {
        out.name = v;
        break;
      }
    }
  }
  if (out.name.empty() || out.name.size() > 200) return false;
  // Icona: prima URL immagine Google nelle prime posizioni.
  for (size_t i = 1; i < j.arr.size() && i <= 24; ++i) {
    std::string v = strAt(i);
    if (ExtSearchIconUrlOk(v)) { out.iconUrl = v; break; }
  }
  // Descrizione: stringa piu' lunga plausibile (niente URL/manifest).
  for (size_t i = 3; i < j.arr.size() && i <= 24; ++i) {
    std::string v = strAt(i);
    if (v.size() < 20 || v.size() > 400) continue;
    if (StartsWith(v, "http") || StartsWith(v, "{") ||
        v.find("manifest_version") != std::string::npos)
      continue;
    if (v == out.name) continue;
    if (v.size() > out.description.size()) out.description = v;
  }
  double v = 0;
  if (numAt(3, v) && v >= 0 && v <= 5) out.rating = v;
  if (numAt(4, v) && v >= 0 && v < 1e9) out.ratingCount = (int64_t)v;
  if (numAt(14, v) && v >= 0 && v < 1e10) out.users = (int64_t)v;
  return true;
}
void ExtSearchWalk(const Json& j, std::vector<ExtSearchResult>& out,
                   std::unordered_set<std::string>& seen, int depth) {
  if (depth > 40 || out.size() >= 60) return;
  ExtSearchResult cand;
  if (ExtSearchCandidate(j, cand)) {
    if (!seen.count(cand.id)) {
      seen.insert(cand.id);
      out.push_back(std::move(cand));
    } else {
      // Stesso ID visto due volte: tieni la scheda piu' completa.
      for (auto& r : out) {
        if (r.id != cand.id) continue;
        if (r.iconUrl.empty()) r.iconUrl = cand.iconUrl;
        if (r.description.empty()) r.description = cand.description;
        if (r.rating < 0) r.rating = cand.rating;
        if (r.ratingCount < 0) r.ratingCount = cand.ratingCount;
        if (r.users < 0) r.users = cand.users;
      }
    }
  }
  if (j.type == Json::Arr)
    for (const Json& v : j.arr) ExtSearchWalk(v, out, seen, depth + 1);
  else if (j.type == Json::Obj)
    for (const auto& kv : j.obj) ExtSearchWalk(kv.second, out, seen, depth + 1);
}
// Estrae i blocchi AF_initDataCallback({key:'ds:N', ..., data:[...]})
// e parsa il JSON data (prefisso: il parser si ferma a fine valore).
std::vector<Json> ExtSearchDataBlocks(const std::string& html,
                                      bool& sawDs1) {
  std::vector<Json> ds1, all;
  sawDs1 = false;
  size_t pos = 0;
  const std::string marker = "AF_initDataCallback(";
  while (true) {
    size_t at = html.find(marker, pos);
    if (at == std::string::npos) break;
    size_t keyAt = html.find("key:", at);
    size_t dataAt = html.find("data:", at);
    if (dataAt == std::string::npos) break;
    std::string key;
    if (keyAt != std::string::npos && keyAt < dataAt) {
      size_t q1 = html.find('\'', keyAt);
      size_t q2 = q1 == std::string::npos ? q1 : html.find('\'', q1 + 1);
      if (q1 != std::string::npos && q2 != std::string::npos)
        key = html.substr(q1 + 1, q2 - q1 - 1);
    }
    size_t start = dataAt + 5;
    while (start < html.size() &&
           (html[start] == ' ' || html[start] == '\t'))
      ++start;
    if (start >= html.size() || (html[start] != '[' && html[start] != '{')) {
      pos = dataAt + 5;
      continue;
    }
    std::string slice = html.substr(start, 4u * 1024 * 1024);
    JsonParser parser(slice);
    Json value;
    if (parser.ParseValue(value)) {
      if (key == "ds:1") { sawDs1 = true; ds1.push_back(std::move(value)); }
      else all.push_back(std::move(value));
    }
    pos = dataAt + 5;
  }
  return sawDs1 ? ds1 : all;
}
std::string ExtSearchSlugName(const std::string& slug) {
  std::string name;
  bool cap = true;
  for (char c : slug) {
    if (c == '-' || c == '_') { name += ' '; cap = true; continue; }
    name += cap && c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
    cap = false;
  }
  return name;
}
// Fallback link dettaglio nella pagina: ID + nome dallo slug. Meno
// ricco (niente icona/valutazione) ma installabile comunque.
void ExtSearchLinkFallback(const std::string& html,
                           std::vector<ExtSearchResult>& out) {
  std::unordered_set<std::string> seen;
  for (const auto& r : out) seen.insert(r.id);
  size_t pos = 0;
  while (out.size() < 30) {
    size_t at = html.find("/detail/", pos);
    if (at == std::string::npos) break;
    size_t segStart = at + 8;
    size_t segEnd = html.find('/', segStart);
    if (segEnd == std::string::npos) break;
    std::string slug = html.substr(segStart, segEnd - segStart);
    std::string id = html.substr(segEnd + 1, 32);
    pos = segEnd + 1;
    if (!fbext::IsValidExtensionId(id) || seen.count(id)) continue;
    seen.insert(id);
    ExtSearchResult r;
    r.id = id;
    r.name = ExtSearchSlugName(slug);
    if (r.name.empty()) r.name = id;
    out.push_back(std::move(r));
  }
}
std::vector<ExtSearchResult> ParseExtSearchHtml(const std::string& html) {
  std::vector<ExtSearchResult> out;
  std::unordered_set<std::string> seen;
  bool sawDs1 = false;
  for (const Json& block : ExtSearchDataBlocks(html, sawDs1))
    ExtSearchWalk(block, out, seen, 0);
  if (out.size() > 30) out.resize(30);
  if (out.empty()) ExtSearchLinkFallback(html, out);
  return out;
}
// GET pagina ricerca ufficiale: HTTPS, redirect manuali solo su host
// Google, cookie consenso (come un browser UE), limite 4 MB.
bool FetchExtSearchHtml(const std::string& query, const std::string& lang,
                        std::string& html, std::string& error) {
  std::string url = ExtSearchPageUrl(query, lang);
  for (int hop = 0; hop <= 5; ++hop) {
    if (!StartsWith(url, "https://")) {
      error = "redirect non HTTPS rifiutato";
      return false;
    }
    std::string rest = url.substr(8);
    size_t slash = rest.find('/');
    std::string host = slash == std::string::npos ? rest
                                                  : rest.substr(0, slash);
    std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
    std::string hostOnly = host.substr(0, host.find(':'));
    if (!fbext::IsGoogleHost(hostOnly)) {
      error = "host non Google rifiutato: " + hostOnly;
      return false;
    }
    HINTERNET session = WinHttpOpen(
        L"FraBrowser/4.3.2 (+https://github.com/superonepro/FraBrowser)",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { error = "WinHTTP non disponibile"; return false; }
    WinHttpSetTimeouts(session, 15000, 15000, 15000, 30000);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY,
                     &redirectPolicy, sizeof(redirectPolicy));
    HINTERNET conn = WinHttpConnect(session, Utf8ToWide(hostOnly).c_str(),
                                    INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = conn ? WinHttpOpenRequest(
                               conn, L"GET", Utf8ToWide(path).c_str(),
                               nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES,
                               WINHTTP_FLAG_SECURE)
                         : nullptr;
    bool ok = false;
    std::string location;
    long status = 0;
    if (req) {
      std::wstring headers =
          L"Accept: text/html\r\nAccept-Language: " +
          Utf8ToWide(lang) + L"\r\nCookie: CONSENT=YES+\r\n";
      if (WinHttpSendRequest(req, headers.c_str(), (DWORD)headers.size(),
                             WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
          WinHttpReceiveResponse(req, nullptr)) {
        DWORD st = 0, sz = sizeof(st);
        WinHttpQueryHeaders(req,
                            WINHTTP_QUERY_STATUS_CODE |
                                WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &st, &sz,
                            WINHTTP_NO_HEADER_INDEX);
        status = (long)st;
        if (status >= 300 && status < 400) {
          wchar_t buf[4096];
          DWORD len = sizeof(buf);
          if (WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION,
                                  WINHTTP_HEADER_NAME_BY_INDEX, buf, &len,
                                  WINHTTP_NO_HEADER_INDEX))
            location = WideToUtf8(buf);
        } else if (status == 200) {
          char buf[65536];
          DWORD got = 0;
          ok = true;
          html.clear();
          while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
            html.append(buf, got);
            if (html.size() > 4u * 1024 * 1024) {
              ok = false;
              error = "pagina di ricerca troppo grande";
              break;
            }
          }
        }
      }
    }
    if (req) WinHttpCloseHandle(req);
    if (conn) WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    if (ok) return true;
    if (!location.empty()) {
      if (StartsWith(location, "/"))
        location = "https://" + hostOnly + location;
      url = location;
      continue;
    }
    if (error.empty())
      error = status ? "HTTP " + std::to_string(status) + " dal Web Store"
                     : "rete non raggiungibile";
    return false;
  }
  error = "troppi redirect dal Web Store";
  return false;
}
void StartExtSearch(const std::string& rawQuery) {
  std::string query = fbext::Trim(rawQuery);
  if (query.empty()) {
    g_extSearchMsg = "Scrivi cosa cercare nel Chrome Web Store.";
    NotifyExtensions();
    return;
  }
  if (query.size() > 200) query.resize(200);
  int gen = ++g_extSearchGen;
  g_extSearchBusy = true;
  g_extSearchQuery = query;
  g_extSearchMsg = "Ricerca nel Chrome Web Store…";
  NotifyExtensions();
  std::string lang = g_settings.language;
  std::thread([gen, query, lang]() {
    ExtSearchDone* done = new ExtSearchDone();
    done->gen = gen;
    done->query = query;
    std::string html;
    if (FetchExtSearchHtml(query, lang, html, done->error))
      done->results = ParseExtSearchHtml(html);
    if (done->results.empty() && done->error.empty())
      done->error = "nessun risultato leggibile nella pagina ufficiale";
    LogLine("Ricerca Web Store '" + query + "': " +
            std::to_string(done->results.size()) + " risultati" +
            (done->error.empty() ? "" : " (" + done->error + ")"));
    if (!g_hwnd ||
        !PostMessageW(g_hwnd, WM_APP_EXT_SEARCH, 0, (LPARAM)done))
      delete done;
  }).detach();
}
void OnExtSearchDone(ExtSearchDone* done) {
  if (!done) return;
  if (done->gen == g_extSearchGen) {
    g_extSearchBusy = false;
    g_extSearchDone = true;
    g_extSearchResults = std::move(done->results);
    g_extSearchFailed = g_extSearchResults.empty();
    g_extSearchMsg = g_extSearchFailed
        ? "Ricerca non riuscita (" + done->error +
              "). Apri la ricerca nel Web Store e installa da li'."
        : std::to_string(g_extSearchResults.size()) +
              " risultati dal Chrome Web Store. Tocca un risultato per "
              "installarlo (permessi da confermare).";
    NotifyExtensions();
  }
  delete done;
}

#include "i18n.inc"
#include "native_ui.inc"

// -------------------------------------------------------------------- finestra
const UINT_PTR TIMER_LISTS_FIRST = 2;
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  bool handled = false;
  LRESULT nativeResult = NativeWndProc(hwnd, msg, wParam, lParam, handled);
  if (handled) return nativeResult;
  switch (msg) {
    case WM_COPYDATA: {
      // Seconda istanza (link cliccato fuori): apri in nuova scheda.
      COPYDATASTRUCT* cds = (COPYDATASTRUCT*)lParam;
      if (cds && cds->dwData == 0xFB350001 && cds->lpData &&
          cds->cbData > 0 && cds->cbData < 16384) {
        std::string url((const char*)cds->lpData, cds->cbData);
        ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        NativeOpenExternalUrl(url);
        return TRUE;
      }
      return FALSE;
    }
    case WM_SETTINGCHANGE:
      // Scelta predefinito cambiata in Impostazioni Windows: lo stato
      // in Impostazioni FraBrowser si aggiorna al prossimo paint.
      nativeui::InvalidateAll();
      return 0;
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
      if (!g_osFullscreen) {
        // Massimizzata = area di lavoro del monitor (taskbar libera),
        // con titlebar custom senza frame di sistema.
        HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(monitor, &mi)) {
          mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
          mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
          mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
          mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
          mmi->ptMaxTrackSize = mmi->ptMaxSize;
        }
      }
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;  // il paint copre tutto: niente erase = niente flash
    case WM_TIMER:
      if (wParam == TIMER_LISTS_FIRST) {
        KillTimer(hwnd, TIMER_LISTS_FIRST);
        StartListUpdate(false, false, 0);
      } else if (wParam == TIMER_LISTS) {
        StartListUpdate(false, false, 0);
      } else if (wParam == TIMER_PREWARM) {
        KillTimer(hwnd, TIMER_PREWARM);
        PrewarmEnvironment("idle dopo avvio");
        StartListCacheLoadAsync();
      } else if (wParam == TIMER_DEFERRED_SYNC) {
        KillTimer(hwnd, TIMER_DEFERRED_SYNC);
        // Collegamenti + registrazione predefinito fuori dal percorso
        // critico: prima giravano prima della finestra (COM ShellLink
        // + registro), ora in background dopo l'avvio visibile.
        std::thread([]() {
          HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
          SyncShortcuts();
          SyncDefaultBrowserRegistration();
          if (SUCCEEDED(coHr)) CoUninitialize();
        }).detach();
      } else if (wParam == TIMER_UPDATE_FIRST) {
        KillTimer(hwnd, TIMER_UPDATE_FIRST);
        if (g_settings.autoUpdateCheck) StartUpdateCheck(false);
        else LogLine("Updater: controllo automatico disattivato");
      } else {
        NativeOnTimer(wParam);
      }
      return 0;
    case WM_APP_LISTS_DONE:
      OnListsDone((ListsResult*)lParam);
      return 0;
    case WM_APP_UPDATE:
      OnUpdateMessage((UpdateEvent*)lParam);
      return 0;
    case WM_APP_EXT:
      OnExtEvent((ExtEvent*)lParam);
      return 0;
    case WM_APP_EXT_SEARCH:
      OnExtSearchDone((ExtSearchDone*)lParam);
      return 0;
    case WM_APP_ENV_RETRY:
      if (!g_envReady) StartEnvironment(g_envRetryMode);
      return 0;
    case WM_DESTROY:
      NativeBeforeDestroy();
      KillTimer(hwnd, TIMER_LISTS);
      KillTimer(hwnd, TIMER_LISTS_FIRST);
      CloseExtProfileHost();
      nativeui::CloseExtPopup();
      for (auto& kv : g_tabs) {
        kv.second->closed = true;
        if (kv.second->ctrl) kv.second->ctrl->Close();
      }
      g_tabs.clear();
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
  MessageBoxW(nullptr, TrW(text).c_str(), L"FraBrowser",
              MB_OK | MB_ICONERROR);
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
  g_runtimeDetected = true;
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
  HINTERNET session = WinHttpOpen(L"FraBrowser/4.3.2",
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
  WNDCLASSEXW wc{sizeof(WNDCLASSEXW)};
  wc.lpfnWndProc = BootstrapWndProc;
  wc.hInstance = instance;
  wc.hIcon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
  wc.hIconSm = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hbrBackground = CreateSolidBrush(RGB(0x20, 0x21, 0x24));
  wc.lpszClassName = L"FraBrowserBootstrap";
  RegisterClassExW(&wc);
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
      TrW(L"Installazione componenti necessari...\n\nFraBrowser sta "
          L"scaricando e installando il runtime Microsoft Edge WebView2. "
          L"Ci vuole circa un minuto, non chiudere la finestra. Se "
          L"Windows chiede conferma amministratore, accettala.")
          .c_str(),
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

// Avvio environment WebView2 con retry robusti SEMPRE sullo stesso
// profilo stabile (3.0.7): mai una cartella alternativa vuota, che
// farebbe sparire cookie/login. Se il profilo e' ancora occupato dal
// processo precedente si aspetta e si riprova li'.
void ScheduleEnvRetry(int mode, int delayMs, const char* why) {
  g_envRetryMode = mode;
  LogLine(std::string("Retry environment stesso profilo tra ") +
          std::to_string(delayMs) + " ms (" + why + ")");
  std::thread([delayMs]() {
    Sleep(delayMs);
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_ENV_RETRY, 0, 0);
  }).detach();
}
// Errori da processo browser precedente ancora vivo sullo stesso
// userDataFolder con options diverse (es. estensioni spente da una
// sessione fallback/vecchia versione): Microsoft documenta
// ERROR_INVALID_STATE per AreBrowserExtensionsEnabled diverso su
// environment gia' in esecuzione. In quel caso il fallback
// options=nullptr si aggancia proprio al processo SENZA estensioni:
// mai usarlo finche' quel processo non muore.
bool EnvErrorIsLingeringProcess(HRESULT hr) {
  return fbenv::IsLingeringProcessError((int32_t)hr);
}
void HandleEnvFailure(HRESULT hr, const char* where, int failedMode) {
  g_envLastHr = hr;
  if (!g_envFirstFailUs) g_envFirstFailUs = PerfNowUs();
  SetErrorDetail(L"creazione environment WebView2 fallita (" +
                 Utf8ToWide(where) + L", tentativo " +
                 std::to_wstring(g_envAttempt) + L"), HRESULT " + HrHex(hr));
  // 3.5.0: un environment che non nasce NON significa runtime assente.
  // Prima, dopo 3 tentativi, FraBrowser nascondeva la finestra e
  // avviava comunque l'installer Microsoft: ricerca bloccata, finestra
  // "chiusa" con avviso installazione, poi runtime gia presente e
  // tutto funzionava. Ora se il runtime e' rilevato l'installer non
  // parte mai: si aspetta il rilascio del profilo/processo precedente
  // con retry brevi e UI viva, poi fallback senza options.
  if (!g_envDiagLogged) {
    g_envDiagLogged = true;
    LogRuntimeDiagnostics();
  }
  const bool runtime = g_runtimeDetected || RuntimeAvailable(false);
  LogLine(std::string("Environment fallito tentativo ") +
          std::to_string(g_envAttempt) + " hr=" + WideToUtf8(HrHex(hr)) +
          " (" + where + ")" +
          (EnvErrorIsLingeringProcess(hr)
               ? " processo precedente con options diverse"
               : "") +
          ": runtime rilevato=" +
          (runtime ? "si (niente installer)" : "no"));
  if (!runtime && !g_bootstrapTried && g_envAttempt >= 3) {
    g_bootstrapTried = true;
    // Finestra principale visibile: niente effetto "browser chiuso".
    bool ok = EnsureRuntimeInstalled(g_instance);
    LogLine(std::string("Bootstrap runtime esito: ") + (ok ? "ok" : "fallito"));
    if (g_hwnd) { ShowWindow(g_hwnd, SW_SHOW); UpdateWindow(g_hwnd); }
    StartEnvironment(0);
    return;
  }
  // 3.5.9 ladder (vedi env_logic.h): E_INVALIDARG (log reale:
  // options sempre rifiutate, nullptr ok) degrada subito
  // complete -> minime -> nullptr, niente 5 retry identici/8 s.
  // Processo precedente vero (INVALID_STATE ecc.) riprova lo stesso
  // modo con estensioni fino a ~45 s.
  const double failSecs = (PerfNowUs() - g_envFirstFailUs) / 1000000.0;
  fbenv::EnvDecision next = fbenv::NextEnvAttempt(
      failedMode, (int32_t)hr, g_settings.extensions, failSecs, g_envAttempt);
  LogLine(std::string("Environment: prossimo tentativo modo=") +
          fbenv::EnvModeName(next.mode) + " tra " +
          std::to_string(next.delayMs) + " ms");
  if (next.giveUp) {
    ShowRuntimeMissing();
    if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
    return;
  }
  if (next.mode < 2 && g_settings.extensions &&
      fbenv::IsLingeringProcessError((int32_t)hr))
    SetExtMsg("Motore in avvio con estensioni: attendo che il "
              "processo WebView2 precedente si chiuda (tentativo " +
              std::to_string(g_envAttempt) + ")...");
  if (next.mode == 2) g_envFallbackUsed = true;
  ScheduleEnvRetry(next.mode, next.delayMs,
                   fbenv::IsInvalidArg((int32_t)hr)
                       ? "E_INVALIDARG: degrado options"
                       : "retry environment stesso profilo");
}
void StartEnvironment(int mode) {
  ++g_envAttempt;
  const std::wstring userData = g_profileDir;  // sempre lo stesso profilo
  EnsureDir(userData);
  if (mode < 0) mode = 0;
  if (mode > 2) mode = 2;
  g_envCurrentMode = mode;
  LogLine("CreateCoreWebView2EnvironmentWithOptions tentativo " +
          std::to_string(g_envAttempt) + " (" + fbenv::EnvModeName(mode) +
          "), userData=" + WideToUtf8(userData));
  const bool attemptUseOptions = mode < 2;
  const bool attemptExtensions = attemptUseOptions && g_settings.extensions;
  const int attemptMode = mode;
  auto* envHandler = MakeHandler<EnvCompletedHandler>(
      [attemptUseOptions, attemptExtensions, attemptMode](
          HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
        if (FAILED(hr) || !env) {
          HandleEnvFailure(hr, "callback", attemptMode);
          return S_OK;
        }
        LogLine("Environment WebView2 creato");
        LogLine("Profilo in uso: " + WideToUtf8(g_profileDir) +
                " cookieBytes=" +
                std::to_string(ProfileCookieBytes(g_profileDir)));
        CleanupOldExe();  // .old rimosso solo dopo avvio riuscito
        env->AddRef();
        g_env = ComPtr<ICoreWebView2Environment>(env);
        if (g_webview2Version.empty()) {
          LPWSTR versionP = nullptr;
          if (SUCCEEDED(env->get_BrowserVersionString(&versionP)))
            g_webview2Version = TakeCoString(versionP);
        }
        LogLine("Versione runtime in uso: " + g_webview2Version);
        // Stato vero di QUESTO tentativo (niente globali scritti
        // prima del completamento asincrono e ribaltati dai retry).
        g_envExtensionsEnabled = attemptExtensions;
        g_envFallbackUsed = !attemptUseOptions;
        g_envCurrentMode = attemptMode;
        g_envLastHr = S_OK;
        g_envReady = true;
        LogLine(std::string("Environment pronto: estensioni nel motore ") +
                (g_envExtensionsEnabled ? "ATTIVE" : "spente") +
                ", impostazione " +
                (g_settings.extensions ? "attiva" : "spenta"));
        if (g_settings.extensions && !g_envExtensionsEnabled)
          SetExtMsg(
              "Motore avviato senza estensioni in questa sessione: "
              "chiudi FraBrowser, aspetta qualche secondo e riaprilo. "
              "Dettagli con Apri log nel pannello Estensioni.");
        PerfMark("environment WebView2 pronto");
        PerfDuration("environment WebView2 (richiesta->pronto)", g_envRequestUs);
        for (auto& kv : g_tabs) CreateWebController(kv.second);
        RunPendingClearIfAny();
        RunPendingExtProfileHosts();
        NativeEnvironmentReady();
        return S_OK;
      });
  // EnvOptions SDK-corretti (3.5.9): unset=nullptr, target valida.
  // Modo 0: argomenti RAM completi. Modo 1: minime, niente
  // AdditionalBrowserArguments (isola COM/estensioni dagli args).
  EnvOptions* options = nullptr;
  g_envExtensionsPlanned = attemptExtensions;
  LogLine(std::string("Environment: tentativo ") +
          std::to_string(g_envAttempt) + " modo=" + fbenv::EnvModeName(mode) +
          " impostazioneEstensioni=" +
          (g_settings.extensions ? "attiva" : "spenta") +
          " AreBrowserExtensionsEnabled=" +
          (attemptExtensions ? "TRUE" : "FALSE"));
  if (attemptUseOptions) {
    options = MakeHandler<EnvOptions>();
    if (mode == 0) {
      std::wstring args = BuildBrowserArguments();
      options->put_AdditionalBrowserArguments(args.c_str());
      LogLineW(L"AdditionalBrowserArguments: " + args);
    }
    options->put_EnableTrackingPrevention(
        g_settings.trackingPrevention ? TRUE : FALSE);
    options->put_AreBrowserExtensionsEnabled(
        g_settings.extensions ? TRUE : FALSE);
    options->put_Language(Utf8ToWide(LangLocale()).c_str());
    LPWSTR target = nullptr;
    if (SUCCEEDED(options->get_TargetCompatibleBrowserVersion(&target)) &&
        target) {
      LogLineW(std::wstring(L"TargetCompatibleBrowserVersion: ") + target);
      CoTaskMemFree(target);
    }
  }
  HRESULT hr = g_createEnv(nullptr, userData.c_str(), options, envHandler);
  if (options) ReleaseHandler(options);
  ReleaseHandler(envHandler);
  if (FAILED(hr)) HandleEnvFailure(hr, "sincrono", attemptMode);
}
void EnsureEnvironment(const char* reason) {
  if (g_envReady || g_envRequested) return;
  g_envRequested = true;
  g_envRequestUs = PerfNowUs();
  PerfMark("environment WebView2 richiesto");
  LogLine(std::string("Environment richiesto: ") + reason +
          (g_envPrewarmed ? " (prewarm)" : ""));
  StartEnvironment(0);
}
// Prewarm intelligente (3.5.6, ritardo 400 ms dalla 3.5.14): crea SOLO l'environment (processo
// browser WebView2), nessun controller/renderer e nessuna pagina.
// La prima navigazione salta cosi' la parte piu' lenta (spawn del
// processo motore + apertura profilo/cookie) pagando solo controller
// + rete. Tradeoff RAM dichiarato: a Nuova scheda ferma il processo
// motore resta vivo (decine di MB, da misurare in Task Manager) invece
// dei ~5 MB della UI nativa da sola; disattivabile in Impostazioni >
// Prestazioni > Precarica motore. Mai se profilo bloccato o runtime
// assente (niente installer a sorpresa in idle).
void PrewarmEnvironment(const char* reason) {
  if (!g_settings.prewarmEngine || g_envReady || g_envRequested) return;
  if (!g_runtimeDetected || NativeIsProfileLocked()) return;
  g_envPrewarmed = true;
  EnsureEnvironment(reason);
}
void PerfMark(const char* label) {
  LARGE_INTEGER now{}, freq{};
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&freq);
  if (!g_perfStartQpc) g_perfStartQpc = now.QuadPart;
  double ms = freq.QuadPart
      ? (double)(now.QuadPart - g_perfStartQpc) * 1000.0 / (double)freq.QuadPart
      : 0;
  char buf[160];
  snprintf(buf, sizeof(buf), "Perf: %s a %.1f ms dall'avvio processo", label, ms);
  LogLine(buf);
}
void PerfDuration(const char* label, int64_t startUs) {
  if (!startUs) return;
  char buf[192];
  snprintf(buf, sizeof(buf), "Perf: %s in %.1f ms", label,
           (PerfNowUs() - startUs) / 1000.0);
  LogLine(buf);
}
}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR cmdLine, int showCmd) {
  g_instance = instance;
  {
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    g_perfStartQpc = q.QuadPart;
  }
  DWORD relaunchPid = 0;
  bool isRelaunch = false;
  g_externalUrl = ExternalUrlFromCommandLine();
  if (cmdLine) {
    const char* marker = strstr(cmdLine, "--fb-relaunch");
    if (marker) {
      isRelaunch = true;
      if (marker[13] == '=') relaunchPid = (DWORD)strtoul(marker + 14, nullptr, 10);
    }
  }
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
  g_profileDir = g_baseDir + L"\\WebView2";
  g_dataFile = g_baseDir + L"\\frabrowser-data.json";
  g_listCache = g_baseDir + L"\\frabrowser-adblock-lists.json";
  if (g_downloadDir.empty()) g_downloadDir = g_baseDir;
  EnsureDir(g_baseDir);
  g_logFile = g_baseDir + L"\\log.txt";
  if (FileSizeOf(g_logFile) > 1024 * 1024) DeleteFileW(g_logFile.c_str());
  {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    SetUnhandledExceptionFilter(StartupCrashFilter);
    LogLine(std::string("=== FraBrowser ") + kAppVersion + " avvio ===");
    LogLine(std::string("Fase avvio: start pid=") +
            std::to_string((unsigned long)GetCurrentProcessId()) +
            (isRelaunch ? " (relaunch post-update)" : ""));
    LogLineW(std::wstring(L"Exe: ") + exePath);
    LogLineW(L"BaseDir: " + g_baseDir);
  }
  // Riavvio post-update: aspetta l'uscita vera del processo precedente
  // (che sta chiudendo WebView2 e scaricando i cookie su disco) prima
  // di toccare il profilo. Prima bastavano 1,2 s fissi: se il vecchio
  // processo ci metteva di piu', il nuovo trovava il profilo occupato.
  if (isRelaunch && relaunchPid && relaunchPid != GetCurrentProcessId()) {
    HANDLE prev = OpenProcess(SYNCHRONIZE, FALSE, relaunchPid);
    if (prev) {
      DWORD wait = WaitForSingleObject(prev, 30000);
      LogLine("Relaunch: attesa processo precedente pid=" +
              std::to_string(relaunchPid) + " esito=" +
              std::to_string(wait));
      CloseHandle(prev);
    }
  } else if (isRelaunch) {
    Sleep(1200);  // argomento legacy senza PID
  }
  // Istanza singola sul profilo: due processi sullo stesso userData
  // WebView2 si contendono cookie/sessioni. Un secondo avvio normale
  // porta in primo piano la finestra esistente e si chiude.
  {
    wchar_t userName[128] = {};
    DWORD userLen = 128;
    GetUserNameW(userName, &userLen);
    std::wstring mutexName =
        L"Local\\FraBrowser.SingleInstance." + std::wstring(userName);
    g_instanceMutex = CreateMutexW(nullptr, FALSE, mutexName.c_str());
    bool already = g_instanceMutex &&
                   GetLastError() == ERROR_ALREADY_EXISTS;
    if (g_instanceMutex) {
      DWORD wait = WaitForSingleObject(g_instanceMutex,
                                       isRelaunch ? 30000 : 0);
      if (wait == WAIT_ABANDONED)
        LogLine("Fase avvio: mutex istanza abbandonato dal processo "
                "precedente (crash/terminato), acquisito");
      if (wait == WAIT_TIMEOUT && !isRelaunch) {
        HWND existing = FindWindowW(L"FraBrowserWindow", nullptr);
        if (!existing) existing = FindWindowW(L"FraBrowserBootstrap", nullptr);
        // 4.2.0 candidata: un processo precedente puo' tenere il
        // mutex senza aver mai mostrato la finestra (avvio appeso
        // o invisibile). Prima ogni nuovo avvio usciva in silenzio
        // con codice 0 anche senza finestra da portare davanti:
        // "non si apre" per sempre. Ora: breve attesa per una
        // finestra in creazione, poi messaggio esplicito con il
        // percorso del log invece dell'uscita muta.
        // 4.2.1: anche una finestra esistente ma mai visibile dopo
        // 5 s e' un processo residuo appeso (es. ricorsione avvio
        // prima del crash): non ripristinarla alla cieca.
        for (int i = 0; i < 50; ++i) {
          if (existing && IsWindowVisible(existing)) break;
          Sleep(100);
          existing = FindWindowW(L"FraBrowserWindow", nullptr);
          if (!existing)
            existing = FindWindowW(L"FraBrowserBootstrap", nullptr);
        }
        if (!existing || !IsWindowVisible(existing)) {
          if (existing) {
            DWORD pid = 0;
            GetWindowThreadProcessId(existing, &pid);
            LogLine("Avvio bloccato: processo residuo pid=" +
                    std::to_string((unsigned long)pid) +
                    " con finestra mai visibile dopo 5 s");
          }
          LogLine("Avvio bloccato: mutex istanza occupato ma nessuna "
                  "finestra FraBrowser trovata dopo 5 s (processo "
                  "precedente appeso/invisibile?). Esco con avviso.");
          MessageBoxW(
              nullptr,
              L"FraBrowser risulta gia in esecuzione ma senza "
              L"finestra visibile.\n\nApri Gestione attivita, "
              L"termina FraBrowser.exe se presente, poi riapri "
              L"FraBrowser.\n\nLog diagnostico:\n"
              L"%LOCALAPPDATA%\\FraBrowser\\log.txt",
              L"FraBrowser", MB_OK | MB_ICONWARNING);
          CoUninitialize();
          return 2;
        }
        if (existing) {
          if (!g_externalUrl.empty()) {
            COPYDATASTRUCT cds{};
            cds.dwData = 0xFB350001;
            cds.cbData = (DWORD)g_externalUrl.size();
            cds.lpData = (PVOID)g_externalUrl.data();
            SendMessageW(existing, WM_COPYDATA, 0, (LPARAM)&cds);
          }
          ShowWindow(existing, SW_RESTORE);
          SetForegroundWindow(existing);
        }
        LogLine("Avvio duplicato: finestra esistente in primo piano, "
                "profilo non toccato");
        CoUninitialize();
        return 0;
      }
      if (wait == WAIT_TIMEOUT)
        LogLine("Relaunch: mutex istanza ancora occupato dopo 30 s, "
                "proseguo sullo stesso profilo con retry");
      else
        LogLine("Fase avvio: mutex istanza acquisito");
      (void)already;
    }
  }
  {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring exeDir = exePath;
    size_t slash = exeDir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) exeDir = exeDir.substr(0, slash);
    RecoverProfileIfNeeded(exeDir, roaming);
  }
  RestoreDataBackupIfNeeded();
  // .old NON rimosso qui: resta come rollback finche' la nuova
  // versione non ha creato l'environment WebView2 con successo.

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
  NativeLoadData();
  if (!g_externalUrl.empty())
    LogLine("URL esterno da aprire: " + g_externalUrl);
  PerfMark("dati caricati");
  g_blockedDomains = BuiltinStore();
  g_listInfo.count = (int64_t)g_blockedDomains.size();
  g_listInfo.updated = 0;
  g_listInfo.source = "incorporata";

  // Estrazione loader + UI incorporati. Il loader viene verificato byte
  // per byte: una copia vecchia/corrupta/bloccata non deve far fallire
  // il rilevamento runtime in silenzio.
  auto extractEmbedded = [](const std::wstring& path, const unsigned char* data,
                            size_t size, const char* label) -> bool {
    if (FileSizeOf(path) == (int64_t)size) {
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

  HMODULE loader = LoadLibraryExW(
      loaderPath.c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!loader) {
    LogLine("LoadLibrary loader fallita, GetLastError=" +
            std::to_string(GetLastError()) + ": provo nome versionato");
    loaderPath = g_baseDir + L"\\WebView2Loader-4.3.2.dll";
    extractEmbedded(loaderPath, kLoaderDll, kLoaderDllSize, "WebView2Loader-4.3.2.dll");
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
  // Niente diagnostica registro/file a ogni avvio: solo su errore.
  g_runtimeDetected = RuntimeAvailable(false);
  LogLine(std::string("Runtime WebView2 all\'avvio: ") +
          (g_runtimeDetected ? "gia presente " + g_webview2Version
                             : "non rilevato"));

  WNDCLASSEXW wc{sizeof(WNDCLASSEXW)};
  // Niente CS_HREDRAW/CS_VREDRAW: ridisegno totale a ogni resize.
  wc.style = 0;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = instance;
  wc.hIcon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
  wc.hIconSm = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hbrBackground = nullptr;  // WM_ERASEBKGND gestito: return 1
  wc.lpszClassName = L"FraBrowserWindow";
  RegisterClassExW(&wc);
  // WS_CLIPCHILDREN: il paint della chrome non copre mai overlay,
  // controlli e pagina WebView (causa lampeggio 3.0.0).
  const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN |
                      WS_CLIPSIBLINGS;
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
  bool trueGlass = NativeProbeTrueGlass();
  g_hwnd = CreateWindowExW(trueGlass ? WS_EX_NOREDIRECTIONBITMAP : 0,
                           wc.lpszClassName, L"FraBrowser", style, x, y,
                           winW, winH, nullptr, nullptr, instance, nullptr);
  if (!g_hwnd) {
    LogLine("Fase avvio FALLITA: CreateWindowEx finestra principale, "
            "GetLastError=" + std::to_string(GetLastError()));
    CoUninitialize();
    return 1;
  }
  LogLine(std::string("Fase avvio: finestra principale creata, "
                      "trueGlass=") +
          (trueGlass ? "si" : "no (shell opaca)"));
  if (wc.hIcon) SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)wc.hIcon);
  if (wc.hIconSm) SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)wc.hIconSm);
  NativeCreateControls();
  if (NativeGlassAttachFailed()) {
    // Finestra NOREDIRECTION senza DComp = invisibile: mai mostrarla.
    NativeRelaunchOpaque("attach DComp fallito");
    DestroyWindow(g_hwnd);
    CoUninitialize();
    return 0;
  }
  PerfMark("controlli creati");
  LogLine("Fase avvio: controlli creati, avvio browser");
  NativeStartBrowser();
  LogLine("Fase avvio: browser avviato, mostro finestra");
  ShowWindow(g_hwnd, showCmd);
  UpdateWindow(g_hwnd);
  PerfMark("finestra UI nativa visibile");
  LogLine(std::string("Fase avvio: finestra mostrata, visibile=") +
          (IsWindowVisible(g_hwnd) ? "si" : "NO"));
  // Liste Shields: thread async, ma avviato dopo il prewarm per non
  // contendere CPU/disco con lo spawn del motore (builtin attivi).
  SetTimer(g_hwnd, TIMER_PREWARM, fbperf::kPrewarmDelayMs, nullptr);
  SetTimer(g_hwnd, TIMER_DEFERRED_SYNC, 3500, nullptr);

  LogLine(std::string("Accelerazione hardware: ") +
          (g_settings.lightMode ? "modalita leggera (GPU software)"
             : g_settings.hardwareAcceleration ? "attiva (GPU separata)"
                                           : "disattivata (--disable-gpu)"));
  // Environment WebView2 solo se serve gia' una pagina web: con Nuova
  // scheda iniziale non nasce nessun processo msedgewebview2.
  SetTimer(g_hwnd, TIMER_LISTS_FIRST, 45000, nullptr);
  SetTimer(g_hwnd, TIMER_UPDATE_FIRST, 20000, nullptr);
  SetTimer(g_hwnd, TIMER_LISTS, 6 * 60 * 60 * 1000, nullptr);

  LogLine("Fase avvio: pronto, entro nel loop messaggi");
  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return (int)msg.wParam;
}
