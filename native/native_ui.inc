// FraBrowser 4.3.3 - VERA Material 3 Expressive UI Zen-like interamente nativa Win32/GDI+ AA.
// Sidebar verticale glass, schede verticali, card web flottante,
// menu, pannelli,
// impostazioni, Nuova scheda, toast e modali sono disegnati dal processo
// principale: nessun controller WebView2 per l'interfaccia. WebView2
// resta solo per le pagine web (una scheda attiva alla volta visibile,
// inattive sospese/scartate). Paint con doppio buffer, animazioni con
// timer attivo solo quando serve, favicon scaricate fuori dal paint.

#include <dwmapi.h>
#include <objidl.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include "layout_guard_logic.h"

namespace nativeui {

constexpr UINT WM_APP_FAVICON = WM_APP + 40;
constexpr UINT WM_APP_COMBO_RESTORE = WM_APP + 41;
constexpr UINT WM_APP_FOCUS_EDIT = WM_APP + 42;
constexpr UINT WM_APP_LAYOUT = WM_APP + 43;  // layout differito anti-ricorsione (4.2.1)
constexpr UINT WM_APP_REFRESH_CONTROLS = WM_APP + 44;  // refresh combo/cue differito (4.2.2)
constexpr UINT_PTR TIMER_ANIM = 100;
constexpr UINT_PTR TIMER_SAVE = 101;
constexpr UINT_PTR TIMER_DISCARD = 102;
constexpr UINT_PTR TIMER_CLOCK = 103;
constexpr UINT_PTR TIMER_TOOLTIP = 104;
constexpr UINT_PTR TIMER_GLASS_WATCHDOG = 105;

enum class TabKind { NewTab, Web, Settings };
enum class PanelKind { None, Shields, History, Bookmarks, Downloads, Extensions, Profiles, Site };

struct UiTab {
  int64_t id = 0;
  TabKind kind = TabKind::NewTab;
  std::string url;
  std::string title = "Nuova scheda";
  std::string favicon;
  bool loading = false;
  bool canBack = false;
  bool canForward = false;
  bool discarded = false;
  bool backendCreated = false;
  bool pinned = false;
  bool muted = false;
  bool incognito = false;
  std::string profile;
  int group = 0;  // 0 nessuno, 1-5 colore gruppo
  bool closing = false;
  bool suspendSent = false;
  int64_t blocked = 0;
  int64_t lastActive = 0;
  double animW = 0;     // altezza animata px (schede verticali 4.1.0)
  double targetW = 38;
  RECT rect{};
  RECT closeRect{};
};

struct LinkItem {
  std::string url;
  std::string title;
  int64_t time = 0;
};
struct ShortcutItem {
  std::string name;
  std::string url;
};
struct Hit {
  RECT r{};
  std::string id;
  int64_t data = 0;
  const wchar_t* tip = nullptr;  // letterali, oppure tipOwned sotto
  std::wstring tipOwned;         // tooltip dinamico (nomi estensioni)
};
struct Palette {
  COLORREF strip, toolbar, tabActive, tabHover, pill, pillFocus, text, muted;
  COLORREF hover, border, panel, card, input, accent, shadow, ntBg1, ntBg2;
  // Material 3 Expressive roles (4.2.0), derivati tonalmente dall'accento.
  COLORREF primaryContainer, onPrimaryContainer, secondaryContainer;
  COLORREF onSecondaryContainer, tertiaryContainer, onTertiaryContainer;
  COLORREF surfaceContainerLow, surfaceContainer, surfaceContainerHigh;
  COLORREF surfaceContainerHighest, outlineVariant;
  bool light = false;
};

Json g_root = Json::MakeObj();
// Profili utente (3.4.0): registro + dati FraBrowser per profilo.
// webProfile "" = profilo WebView2 principale storico (cookie/login
// esistenti, mai spostato); gli altri sono ProfileName WebView2
// separati. data contiene history/bookmarks/session/pinned/settings/
// whitelist/shortcuts/prefs/adblockTotal del singolo profilo.
struct UserProfile {
  std::string id;
  std::string name;
  std::string avatar;       // iniziale o simbolo scelto
  std::string color = "#f45d22";
  std::string webProfile;   // "" principale, "Profilo 2" legacy, fb-...
  std::string accountUser;  // account locale, nessun server cloud
  std::string passwordSalt; // hex, PBKDF2-HMAC-SHA256 (BCrypt)
  std::string passwordHash; // hex, mai password in chiaro
  int passwordIterations = 0;
  std::string recoverySalt;
  std::string recoveryHash;
  int recoveryIterations = 0;
  Json data = Json::MakeObj();
};
std::vector<UserProfile> g_profiles;
std::string g_activeProfileId = "main";
std::vector<std::string> g_pendingProfileDeletes;
bool g_profileLocked = false;  // account locale attivo non sbloccato
enum class ModalKind {
  Shortcut, CreateProfile, EditProfile, UnlockProfile,
  CreateAccount, ChangePassword, RecoveryCode, BugReport
};
ModalKind g_modalKind = ModalKind::Shortcut;
std::string g_modalProfileId;
std::string g_modalColor = "#f45d22";
std::string g_modalError;
std::string g_modalRecoveryCode;
bool g_modalUseRecovery = false;
std::vector<LinkItem> g_history;
std::vector<LinkItem> g_bookmarks;
std::vector<std::string> g_session;
std::vector<std::string> g_pinnedUrls;
std::vector<ShortcutItem> g_customShortcuts;
bool g_prefGreeting = true;
int g_focusRemainingSec = 25 * 60;
bool g_focusRunning = false;
int64_t g_focusEndTick = 0;
bool g_prefShortcuts = true;

std::vector<UiTab> g_uiTabs;
int64_t g_activeUiId = 0;
int64_t g_nextUiId = 1;
bool g_started = false;
bool g_fullscreen = false;
bool g_dataDirty = false;

HWND g_overlay = nullptr;
// Vero Liquid Glass 4.1.0: DComp alpha + DWM acrylic se probe ok.
bool g_trueGlass = false;
bool g_trueGlassProbed = false;
bool g_glassAttachFailed = false;
bool g_glassRelaunching = false;
int g_glassMainFrames = 0;
int g_glassOverlayFrames = 0;
int g_glassPresentFailures = 0;
int g_glassMainMaxAlpha = 0;
int g_glassOverlayMaxAlpha = 0;
int g_glassWatchdogChecks = 0;
LiquidGlassPresenter g_glassPresenter;
HWND g_tooltip = nullptr;
HWND g_addressEdit = nullptr;
HWND g_ntSearchEdit = nullptr;
HWND g_homepageEdit = nullptr;
HWND g_whitelistEdit = nullptr;
HWND g_modalNameEdit = nullptr;
HWND g_modalUrlEdit = nullptr;
HWND g_modalExtraEdit = nullptr;    // avatar / conferma password
HWND g_modalPasswordEdit = nullptr; // password account (mascherata)
HWND g_modalConfirmEdit = nullptr;  // conferma / nuova password
HWND g_modalNewPasswordEdit = nullptr;  // conferma nuova password
HWND g_reportTitleEdit = nullptr;       // report bug: titolo (3.5.5)
HWND g_reportDescEdit = nullptr;        // report bug: descrizione multilinea
HWND g_comboReportType = nullptr;       // report bug: tipo
bool g_reportIncludeLog = false;        // log SOLO opt-in, reset a ogni apertura
int g_reportTypeIndex = 0;              // 0 bug, 1 idea, 2 altro
std::string g_reportStatus;
bool g_reportStatusError = false;
HWND g_comboTheme = nullptr;
HWND g_comboZoom = nullptr;
HWND g_comboEngine = nullptr;
HWND g_comboShieldsMode = nullptr;
HWND g_comboPanelMode = nullptr;
HWND g_findEdit = nullptr;
HWND g_customSearchEdit = nullptr;
HWND g_extStoreEdit = nullptr;  // URL/ID Chrome Web Store (3.2.0)
HWND g_extSearchEdit = nullptr;  // ricerca Chrome Web Store (3.2.1)
bool g_extShowResults = false;  // pannello: risultati ricerca vs installate
HWND g_comboDns = nullptr;
HWND g_comboAccent = nullptr;
HWND g_comboLanguage = nullptr;
HWND g_comboNewTabBg = nullptr;
HWND g_comboDensity = nullptr;
std::vector<HWND> g_allControls;
std::vector<HWND> g_comboControls;
std::vector<HWND> g_editControls;
HWND g_focusedEdit = nullptr;
HWND g_focusIntentEdit = nullptr;
bool g_focusIntentSelectAll = false;
int64_t g_focusIntentTick = 0;
bool g_forceControlLayout = false;
// 4.2.1 EMERGENZA AVVIO: log reale 4.2.0 = stack overflow
// (0xC00000FD) dopo "finestra principale creata", indirizzo
// simbolizzato in LayoutControls (firma HashStr64, native_ui.inc
// mixStr newTabBg). La signature guard da sola non basta: un
// rientro sincrono via messaggi Win32 (WM_SIZE/EndDeferWindowPos/
// ShowWindow/DWM) con firma alternata la aggira e ricorre fino a
// esaurire lo stack. Guardie di profondita' con layout differito:
// il rientro non esegue, segna pending e l'esterno ripete al
// massimo poche volte; oltre, WM_APP_LAYOUT in coda messaggi.
fblayout::Guard g_layoutControlsGuard;
fblayout::Guard g_layoutOverlayGuard;
int g_paintDepth = 0;
bool g_layoutGuardLogged = false;
void LogLayoutGuardOnce(const char* where) {
  if (g_layoutGuardLogged) return;
  g_layoutGuardLogged = true;
  LogLine(std::string("Layout: rientro sincrono bloccato in ") + where +
          " (guardia anti-ricorsione 4.2.1, layout differito)");
}
bool IsEditControl(HWND h) {
  for (HWND e : g_editControls) if (e == h) return true;
  return false;
}
bool IsComboControl(HWND h) {
  for (HWND c : g_comboControls) if (c == h) return true;
  return false;
}

Palette g_pal;
std::map<std::pair<int, int>, HFONT> g_fonts;  // (px, peso) -> font
HBRUSH g_editBrush = nullptr;
COLORREF g_editBrushColor = 0;
ULONG_PTR g_gdiplusToken = 0;

std::vector<Hit> g_mainHits;
std::vector<Hit> g_overlayHits;
std::string g_hoverId;
int64_t g_hoverData = 0;
std::string g_pressedId;
double g_hoverAnim = 1;  // fade hover 0..1 (3.3.0)
POINT g_mouse{-10000, -10000};
bool g_mouseInMain = false;
bool g_mouseInOverlay = false;
int g_captionHover = 0;  // 0 nessuno, 1 min, 2 max, 3 chiudi
int g_captionPressed = 0;  // pulsante caption premuto, in attesa mouse-up
bool g_captionPressInside = false;  // puntatore ancora sopra quel pulsante
bool g_addressFocused = false;
double g_tabScroll = 0;

PanelKind g_panel = PanelKind::None;
PanelKind g_panelShown = PanelKind::None;
double g_panelAnim = 0;  // 0 chiuso, 1 aperto
bool g_menuOpen = false;
RECT g_pressedRect{};
bool g_fastSurfacePaint = false;
int64_t g_menuOpenStartUs = 0;
int64_t g_panelOpenStartUs = 0;
double g_menuAnim = 0;
bool g_customizeOpen = false;
double g_customizeAnim = 0;
bool g_modalOpen = false;
double g_modalAnim = 0;
bool g_toastOpen = false;
double g_toastAnim = 0;
double g_contentAnim = 1;  // ingresso settings/newtab
double g_findAnim = 0;
double g_tabMenuAnim = 0;
double g_sidebarWidthAnim = -1;  // px durante slide, -1 = a riposo
double g_sidebarWidthTarget = -1;
double g_sidebarWidthFrom = -1;
double g_sidebarAnimT = 1;
int64_t g_lastAnimTick = 0;
bool g_animTimerOn = false;
int g_animInterval = 0;

bool g_findOpen = false;
std::string g_findCountText;
bool g_tabMenuOpen = false;
int64_t g_tabMenuTabId = 0;
POINT g_tabMenuPos{0, 0};
std::string g_toastTitle;
std::string g_toastBody;
bool g_toastIsUpdate = false;
struct ClosedTab { std::string url; std::string title; bool incognito = false; std::string profile; };
std::vector<ClosedTab> g_closedTabs;
int g_settingsScroll = 0;
int g_settingsContentH = 0;
bool g_settingsFastPaint = false;  // Impostazioni: niente ombre GDI+
HDWP g_deferPos = nullptr;         // batch SetWindowPos controlli
int g_panelScroll = 0;
int g_panelContentH = 0;
// Opzioni sito (3.5.7): stato async da WebView2 per la scheda attiva.
struct SiteInfoUi {
  int64_t tabId = 0;
  std::string url;
  std::string origin;
  int cookieCount = -1;
  bool permissionsSupported = false;
  bool loaded = false;
  std::map<std::string, int> permissions;
} g_siteInfo;
bool g_siteCookieConfirm = false;
bool g_dragScrollSettings = false;
bool g_dragScrollPanel = false;
int g_dragScrollStartY = 0;
int g_dragScrollStartVal = 0;

bool g_restartNeeded = false;
bool g_clearHistory = true;
bool g_clearBookmarks = false;
bool g_clearCookies = true;
std::string g_clearMsg;
std::string g_listMsg;
bool g_listBusy = false;

struct UpdateUi {
  std::string state = "idle";
  std::string latest;
  std::string message;
  int progress = 0;
  bool manual = false;
} g_updateUi;

int64_t g_starPopUntil = 0;
int64_t g_lastBlockedPaint = 0;
int64_t g_shieldPopUntil = 0;
std::wstring g_tooltipText;
RECT g_tooltipAnchor{};
bool g_tooltipShown = false;

std::map<std::string, HBITMAP> g_faviconCache;
std::unordered_set<std::string> g_faviconPending;

const ShortcutItem kDefaultShortcuts[] = {
    {"YouTube", "https://www.youtube.com"},
    {"Google", "https://www.google.com"},
    {"GitHub", "https://github.com"},
    {"Roblox", "https://www.roblox.com"},
};

// ------------------------------------------------------------ utilita' UI
double Dpi() {
  // 4.1.0: scala UI +8% sopra il DPI reale. Valerio percepiva tutto
  // piccolo/pixelato: geometria, font e icone vettoriali crescono
  // insieme (hit e paint condividono S()), niente bitmap stretch.
  return DpiScale() * 1.08;
}
int S(double v) { return (int)std::lround(v * Dpi()); }
// 3.5.2: schede con respiro sopra (feedback: troppo strette contro
// il "soffitto"): strip 44px, scheda alta 36px con 8px di padding
// superiore, toolbar 42px, omnibox 30px.
int TabStripH() { return S(44); }  // striscia caption/drag sopra la card
int ToolbarH() { return 0; }       // toolbar orizzontale rimossa (4.1.0)
int CaptionButtonW() { return S(44); }
int64_t TickMs() { return (int64_t)GetTickCount64(); }
uint64_t HashMix64(uint64_t h, uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  return h * 1099511628211ULL;
}
uint64_t HashStr64(uint64_t h, const std::string& v) {
  for (unsigned char c : v) h = HashMix64(h, c);
  return HashMix64(h, v.size());
}
bool ReducedMotion() {
  // Cache (3.0.3): chiamato da layout/paint/input di continuo.
  static int cached = -1;
  if (cached < 0) {
    BOOL anim = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0);
    cached = anim == FALSE ? 1 : 0;
  }
  return cached == 1;
}
void InvalidateMotionCache() { /* ricaricata al prossimo avvio/setting */ }
double EaseOut(double t) {
  t = std::max(0.0, std::min(1.0, t));
  return 1 - std::pow(1 - t, 3);
}
// Spring M3 visibile ma finito: overshoot controllato, mai loop.
double EaseSpring(double t) {
  t = std::max(0.0, std::min(1.0, t));
  if (ReducedMotion()) return 1.0;
  double u = t - 1.0;
  return 1.0 + 2.2 * u * u * u + 1.2 * u * u;
}
std::wstring W(const std::string& s) { return Utf8ToWide(s); }
std::string U(const std::wstring& w) { return WideToUtf8(w); }
std::wstring ControlText(HWND h) {
  if (!h) return L"";
  int n = GetWindowTextLengthW(h);
  std::wstring s((size_t)std::max(0, n) + 1, L'\0');
  GetWindowTextW(h, &s[0], n + 1);
  s.resize((size_t)std::max(0, n));
  return s;
}
void SetControlText(HWND h, const std::wstring& s) {
  if (!h) return;
  if (ControlText(h) != s) SetWindowTextW(h, s.c_str());
  // 4.1.5: svuotare un EDIT con selezione attiva (Ctrl+L su URL,
  // poi Nuova scheda) lasciava un range di selezione residuo:
  // Windows dipingeva un grande rettangolo azzurro sopra il
  // placeholder nostro ("Sear" + blocco blu). Testo vuoto =
  // selezione sempre collassata a caret 0.
  if (s.empty()) SendMessageW(h, EM_SETSEL, 0, 0);
}
bool RectContains(const RECT& r, POINT p) {
  return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}
RECT ClientRect(HWND h) {
  RECT r{};
  if (h) GetClientRect(h, &r);
  return r;
}
RECT ToRect(const fbzen::RectI& r) {
  return RECT{r.left, r.top, r.right, r.bottom};
}
// Geometria unica shell Zen (zen_layout_logic.h): paint, hit,
// controlli, overlay e bounds WebView2 leggono tutti da qui.
fbzen::Layout ZenLayout() {
  RECT c = ClientRect(g_hwnd);
  return fbzen::Compute(c.right, c.bottom, Dpi(),
                        g_settings.sidebarCompact,
                        g_settings.bookmarksBar,
                        (int)g_bookmarks.size(), g_fullscreen,
                        g_sidebarWidthAnim > 0 ? (int)std::lround(g_sidebarWidthAnim) : -1);
}
bool SidebarCompact() { return ZenLayout().compact; }
int ChromeTop() { return TabStripH(); }  // top della card flottante
bool ParseHexColor(const std::string& text, COLORREF& out) {
  std::string h = text;
  if (!h.empty() && h[0] == '#') h = h.substr(1);
  if (h.size() != 6) return false;
  unsigned v = 0;
  for (char c : h) {
    v <<= 4;
    if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
    else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
    else return false;
  }
  out = RGB((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff);
  return true;
}
COLORREF HexColorOr(const std::string& text, COLORREF fallback) {
  COLORREF c = fallback;
  return ParseHexColor(text, c) ? c : fallback;
}
std::string ColorHex(COLORREF c) {
  char buf[16];
  snprintf(buf, sizeof(buf), "#%02x%02x%02x", GetRValue(c), GetGValue(c),
           GetBValue(c));
  return buf;
}
COLORREF MixColor(COLORREF a, COLORREF b, double t) {
  t = std::max(0.0, std::min(1.0, t));
  auto mix = [t](int x, int y) {
    return (int)std::lround(x + (y - x) * t);
  };
  return RGB(mix(GetRValue(a), GetRValue(b)),
             mix(GetGValue(a), GetGValue(b)),
             mix(GetBValue(a), GetBValue(b)));
}
double ColorLuminance(COLORREF c) {
  auto lin = [](int v) {
    double x = v / 255.0;
    return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(GetRValue(c)) + 0.7152 * lin(GetGValue(c)) +
         0.0722 * lin(GetBValue(c));
}
COLORREF ContrastText(COLORREF bg) {
  return ColorLuminance(bg) > 0.42 ? RGB(0x1f, 0x20, 0x22)
                                   : RGB(0xff, 0xff, 0xff);
}
int UiRadius(int base) {
  if (!g_settings.customTheme) return S(base);
  double scaled = base * std::max(0, std::min(28, g_settings.cornerRadius)) /
                  16.0;
  return std::max(0, std::min(S(36), S(scaled)));
}
double DensityScale() {
  if (g_settings.density == "compact") return 0.94;
  if (g_settings.density == "spacious") return 1.20;
  return 1.08; // 4.3.2: comfortable con respiro reale
}
int DensityPx(int base) { return S(base * DensityScale()); }
bool EffectiveLight();
COLORREF AccentColor() {
  if (g_settings.accent == "custom" || g_settings.customTheme)
    return HexColorOr(g_settings.customAccent, RGB(0xf4, 0x5d, 0x22));
  if (g_settings.accent == "green") return RGB(0x1e, 0x8e, 0x3e);
  if (g_settings.accent == "violet") return RGB(0x7b, 0x1f, 0xa2);
  if (g_settings.accent == "red") return RGB(0xd9, 0x30, 0x25);
  if (g_settings.accent == "gray") return RGB(0x5f, 0x63, 0x68);
  if (g_settings.accent == "orange" && !g_settings.customTheme)
    return EffectiveLight() ? RGB(0x2f, 0x7c, 0xff)
                            : RGB(0xa8, 0xc7, 0xfa);
  return RGB(0xf4, 0x5d, 0x22);
}
UserProfile* ActiveProfilePtr();
COLORREF ProfileColor(const UserProfile& profile) {
  return HexColorOr(profile.color, AccentColor());
}
RECT ContentRectClient() { return ToRect(ZenLayout().content); }

bool SystemLightTheme() {
  DWORD value = 0, bytes = sizeof(value);
  LSTATUS st = RegGetValueW(
      HKEY_CURRENT_USER,
      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &bytes);
  return st == ERROR_SUCCESS && value != 0;
}
bool EffectiveLight() {
  if (g_settings.customTheme)
    return ColorLuminance(HexColorOr(g_settings.customBg,
                                     RGB(0x17, 0x18, 0x1c))) > 0.42;
  if (g_settings.theme == "light") return true;
  if (g_settings.theme == "system") return SystemLightTheme();
  return false;
}
void DeriveMaterialRoles() {
  COLORREF a = AccentColor();
  COLORREF base = g_pal.light ? RGB(255,255,255) : RGB(0x18,0x1a,0x20);
  // 4.3.2: container davvero tonali/saturi, non tinte quasi bianche.
  g_pal.primaryContainer = MixColor(base, a, g_pal.light ? 0.34 : 0.46);
  g_pal.onPrimaryContainer = g_pal.light ? MixColor(g_pal.text, a, 0.48)
                                          : MixColor(RGB(255,255,255), a, 0.18);
  g_pal.secondaryContainer = MixColor(base, RGB(0x7c,0x5c,0xff),
                                      g_pal.light ? 0.27 : 0.38);
  g_pal.onSecondaryContainer = g_pal.light
      ? MixColor(g_pal.text, RGB(0x5e,0x35,0xb1), 0.42)
      : MixColor(RGB(255,255,255), RGB(0xb3,0x9d,0xff), 0.22);
  g_pal.tertiaryContainer = MixColor(base, RGB(0x00,0xa8,0x96),
                                     g_pal.light ? 0.25 : 0.36);
  g_pal.onTertiaryContainer = g_pal.light
      ? MixColor(g_pal.text, RGB(0x00,0x77,0x6b), 0.42)
      : MixColor(RGB(255,255,255), RGB(0x5e,0xe6,0xd2), 0.20);
  g_pal.surfaceContainerLow = MixColor(g_pal.panel, a, g_pal.light ? 0.035 : 0.06);
  g_pal.surfaceContainer = MixColor(g_pal.panel, a, g_pal.light ? 0.08 : 0.11);
  g_pal.surfaceContainerHigh = MixColor(g_pal.card, a, g_pal.light ? 0.13 : 0.17);
  g_pal.surfaceContainerHighest = MixColor(g_pal.card, a, g_pal.light ? 0.19 : 0.24);
  g_pal.outlineVariant = MixColor(g_pal.border, a, 0.28);
}
void RefreshPalette() {
  g_pal.light = EffectiveLight();
  if (g_settings.customTheme) {
    COLORREF bg = HexColorOr(g_settings.customBg, RGB(0x17, 0x18, 0x1c));
    COLORREF surface =
        HexColorOr(g_settings.customSurface, RGB(0x24, 0x26, 0x2b));
    COLORREF text = HexColorOr(g_settings.customText, ContrastText(bg));
    COLORREF accent = AccentColor();
    g_pal.strip = bg;
    g_pal.toolbar = surface;
    g_pal.tabActive = surface;
    g_pal.tabHover = MixColor(bg, surface, 0.55);
    g_pal.pill = MixColor(surface, text, g_pal.light ? 0.07 : 0.10);
    g_pal.pillFocus = MixColor(surface, bg, 0.25);
    g_pal.text = text;
    g_pal.muted = MixColor(text, bg, 0.42);
    g_pal.hover = MixColor(surface, text, g_pal.light ? 0.08 : 0.12);
    g_pal.border = MixColor(surface, text, g_pal.light ? 0.16 : 0.20);
    g_pal.panel = MixColor(surface, bg, 0.12);
    g_pal.card = surface;
    g_pal.input = MixColor(surface, text, g_pal.light ? 0.05 : 0.10);
    g_pal.accent = text;
    g_pal.shadow = RGB(0, 0, 0);
    g_pal.ntBg1 = HexColorOr(g_settings.customNtBg1, surface);
    g_pal.ntBg2 = HexColorOr(g_settings.customNtBg2, bg);
    (void)accent;
    DeriveMaterialRoles();
    return;
  }
  if (g_pal.light) {
    // Liquid Glass chiaro azzurro/bianco (riferimento Valerio 4.1.0):
    // shell azzurro chiarissimo, card bianche, testo scuro minimale.
    // Material 3 Expressive chiaro: surface tonale azzurro/bianco,
    // primary container evidente per tab attiva/stati selezionati.
    g_pal.strip = RGB(0xd7, 0xe6, 0xff);
    g_pal.toolbar = RGB(0xea, 0xf2, 0xff);
    g_pal.tabActive = RGB(0xb9, 0xd4, 0xff);
    g_pal.tabHover = RGB(0xe1, 0xed, 0xff);
    g_pal.pill = RGB(0xdf, 0xea, 0xff);
    g_pal.pillFocus = RGB(0xff, 0xff, 0xff);
    g_pal.text = RGB(0x16, 0x1f, 0x33);
    g_pal.muted = RGB(0x5d, 0x6b, 0x82);
    g_pal.hover = RGB(0xc9, 0xdc, 0xff);
    g_pal.border = RGB(0xbd, 0xd2, 0xef);
    g_pal.panel = RGB(0xf2, 0xf6, 0xff);
    g_pal.card = RGB(0xff, 0xff, 0xff);
    g_pal.input = RGB(0xdf, 0xea, 0xff);
    g_pal.accent = RGB(0x1b, 0x5f, 0xd6);
    g_pal.shadow = RGB(0x7f, 0xa8, 0xd4);
    g_pal.ntBg1 = RGB(0xf2, 0xf7, 0xff);
    g_pal.ntBg2 = RGB(0xd9, 0xe9, 0xff);
  } else {
    // Chrome scuro neutro, non blu: frame #202124, toolbar #35363a,
    // omnibox #202124, menu/card #292a2d, testo #e8eaed.
    g_pal.strip = RGB(0x20, 0x21, 0x24);
    g_pal.toolbar = RGB(0x35, 0x36, 0x3a);
    g_pal.tabActive = RGB(0x35, 0x36, 0x3a);
    g_pal.tabHover = RGB(0x2b, 0x2c, 0x2f);
    g_pal.pill = RGB(0x20, 0x21, 0x24);
    g_pal.pillFocus = RGB(0x30, 0x31, 0x34);
    g_pal.text = RGB(0xe8, 0xea, 0xed);
    g_pal.muted = RGB(0xbd, 0xc1, 0xc6);
    g_pal.hover = RGB(0x3c, 0x40, 0x43);
    g_pal.border = RGB(0x3c, 0x40, 0x43);
    g_pal.panel = RGB(0x29, 0x2a, 0x2d);
    g_pal.card = RGB(0x29, 0x2a, 0x2d);
    g_pal.input = RGB(0x20, 0x21, 0x24);
    g_pal.accent = RGB(0xa8, 0xc7, 0xfa);
    g_pal.shadow = RGB(0x00, 0x00, 0x00);
    g_pal.ntBg1 = RGB(0x20, 0x21, 0x24);
    g_pal.ntBg2 = RGB(0x20, 0x21, 0x24);
  }
  DeriveMaterialRoles();
}
// Colore opaco centrale Liquid Glass (4.1.0, fix barra nera screenshot
// Valerio): l'EDIT Win32 e' un rettangolo opaco; se il suo bg e' pill
// #202124 mentre la pillola glass sopra la sidebar risulta #35363a,
// si vede una barra nera. Pillola e EDIT condividono ORA questo colore
// centrale esatto (banda centrale piatta in PaintGlassInput), highlight
// e rifrazione stanno sopra/sotto la banda, mai sotto l'EDIT.
COLORREF LiquidEditColor(COLORREF base) {
  // M3 filled text field: superficie tonale opaca, identica tra
  // pillola e EDIT nativo (niente blocco azzurro/nero/striscia).
  COLORREF c = MixColor(base, g_pal.surfaceContainerHigh, 0.55);
  return MixColor(c, AccentColor(), g_pal.light ? 0.03 : 0.06);
}
COLORREF NewTabSearchBg() { return LiquidEditColor(g_pal.pill); }
bool FontFamilyAvailable(const wchar_t* family) {
  struct Ctx { bool found = false; };
  Ctx ctx;
  LOGFONTW lf{};
  lf.lfCharSet = DEFAULT_CHARSET;
  wcsncpy_s(lf.lfFaceName, family, _TRUNCATE);
  HDC dc = GetDC(nullptr);
  EnumFontFamiliesExW(dc, &lf,
                      [](const LOGFONTW*, const TEXTMETRICW*, DWORD,
                         LPARAM p) -> int {
                        ((Ctx*)p)->found = true;
                        return 0;
                      },
                      (LPARAM)&ctx, 0);
  ReleaseDC(nullptr, dc);
  return ctx.found;
}
bool EnsureEmbeddedPoppins() {
  // BuilderSans (Roblox) e' licenziato solo per UGC Roblox e
  // promozioni di quell'UGC: non incorporabile legalmente in
  // FraBrowser. Fallback dichiarato: Poppins Regular/Medium (SIL
  // OFL 1.1), geometrico simile, incorporato nell'exe e registrato
  // in memoria per il solo processo. Se la registrazione fallisce,
  // si torna a Segoe UI Variable/Segoe UI.
  static int state = -1;
  if (state >= 0) return state == 1;
  DWORD added = 0;
  HANDLE regular = AddFontMemResourceEx(
      const_cast<unsigned char*>(kPoppinsRegular),
      (DWORD)kPoppinsRegularSize, nullptr, &added);
  DWORD addedMedium = 0;
  HANDLE medium = AddFontMemResourceEx(
      const_cast<unsigned char*>(kPoppinsMedium),
      (DWORD)kPoppinsMediumSize, nullptr, &addedMedium);
  state = (regular && medium && added > 0 && addedMedium > 0) ? 1 : 0;
  return state == 1;
}
std::map<std::pair<int,int>, TEXTMETRICW> g_fontMetricsCache;
HFONT Font(int px, int weight = FW_NORMAL) {
  int scaled = std::max(8, S(px <= 14 ? px + 1 : px));
  auto key = std::make_pair(scaled, weight);
  auto it = g_fonts.find(key);
  if (it != g_fonts.end()) return it->second;
  bool poppins = EnsureEmbeddedPoppins();
  // Enumerazione famiglie solo nel fallback Segoe (3.5.12): con
  // Poppins incorporato era lavoro a vuoto al primo paint.
  static int variableText = -1, variableDisplay = -1;
  if (!poppins && variableText < 0) {
    variableText = FontFamilyAvailable(L"Segoe UI Variable Text") ? 1 : 0;
    variableDisplay =
        FontFamilyAvailable(L"Segoe UI Variable Display") ? 1 : 0;
  }
  const wchar_t* family = poppins
                              ? (weight >= FW_MEDIUM ? L"Poppins Medium"
                                                     : L"Poppins")
                          : px >= 24 && variableDisplay
                              ? L"Segoe UI Variable Display"
                          : variableText ? L"Segoe UI Variable Text"
                                         : L"Segoe UI";
#ifndef CLEARTYPE_NATURAL_QUALITY
#define CLEARTYPE_NATURAL_QUALITY 6
#endif
  HFONT f = CreateFontW(-scaled, 0, 0, 0,
                        poppins && weight >= FW_MEDIUM ? FW_NORMAL : weight,
                        FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, family);
  g_fonts[key] = f;
  return f;
}
void ClearFonts() {
  for (auto& kv : g_fonts) DeleteObject(kv.second);
  g_fonts.clear();
  g_fontMetricsCache.clear();
}
// 3.4.5: font dedicato e inequivocabile per omnibox e ricerca Nuova
// scheda. Niente famiglia Variable e niente dipendenza dalla cache
// generale: Poppins incorporato 14px scalato DPI (fallback Segoe UI),
 // ricreato dopo ClearFonts/DPI.
HFONT EditBarFont() {
  static HFONT cached = nullptr;
  static int cachedPx = 0;
  int px = std::max(15, S(15));
  if (cached && cachedPx == px) return cached;
  if (cached) DeleteObject(cached);
  cached = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE,
                       EnsureEmbeddedPoppins() ? L"Poppins" : L"Segoe UI");
  cachedPx = px;
  return cached;
}
void ApplyBarFont(HWND h) {
  if (!h) return;
  HFONT f = EditBarFont();
  if ((HFONT)SendMessageW(h, WM_GETFONT, 0, 0) != f)
    SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
}

UiTab* ActiveTab() {
  for (auto& t : g_uiTabs)
    if (t.id == g_activeUiId) return &t;
  return nullptr;
}
UiTab* FindUiTab(int64_t id) {
  for (auto& t : g_uiTabs)
    if (t.id == id) return &t;
  return nullptr;
}
// 4.3.2: card WebView con tutti e 4 gli angoli curvi. La regione
// HWND del container non basta su Windows reale: il visual
// WebView2 puo' restare squadrato sopra la shell. L'overlay,
// sempre sopra la pagina, copre quindi solo i ritagli fuori dal
// rounded-rect di ogni card (singola o split) con lo sfondo shell:
// clipping visivo affidabile su tutti gli angoli, niente bordi
// squadrati e niente strisce sopra la card.
std::vector<RECT> WebCardRects() {
  std::vector<RECT> cards;
  UiTab* active = ActiveTab();
  if (!active || active->kind != TabKind::Web || g_fullscreen)
    return cards;
  RECT full = ContentRectClient();
  UiTab* split = g_splitTabId ? FindUiTab(g_splitTabId) : nullptr;
  if (split && split->id != active->id && split->kind == TabKind::Web) {
    long mid = (full.left + full.right) / 2;
    cards.push_back(RECT{full.left, full.top, mid - 6, full.bottom});
    cards.push_back(RECT{mid + 6, full.top, full.right, full.bottom});
  } else {
    cards.push_back(full);
  }
  return cards;
}
bool PointInWebCardCorner(POINT p) {
  int radius = ZenLayout().radius;
  if (radius <= 0) return false;
  for (RECT card : WebCardRects()) {
    if (!RectContains(card, p)) continue;
    long cx = p.x < card.left + radius ? card.left + radius
              : p.x >= card.right - radius ? card.right - radius : p.x;
    long cy = p.y < card.top + radius ? card.top + radius
              : p.y >= card.bottom - radius ? card.bottom - radius : p.y;
    long dx = p.x - cx, dy = p.y - cy;
    return dx * dx + dy * dy > (long)radius * radius;
  }
  return false;
}
// Focus tastiera: la pagina/player deve ricevere frecce, spazio e
// shortcut del sito. La UI nativa tiene il focus solo mentre l'utente
// usa barra indirizzi, campi, menu, pannelli o modali; appena finisce
// (Invio, cambio scheda, chiusura menu/pannello, back/forward/reload)
// il focus torna alla WebView attiva. Nessun tasto freccia viene mai
// intercettato dalla UI nativa.
bool NativeControlHasFocus() {
  HWND f = GetFocus();
  if (!f) return false;
  for (HWND h : g_allControls)
    if (h == f || IsChild(h, f)) return true;
  return false;
}
bool RestoreWebFocus(bool force = false) {
  UiTab* t = ActiveTab();
  if (!t || t->kind != TabKind::Web || !t->backendCreated) return false;
  if (g_menuOpen || g_panel != PanelKind::None || g_modalOpen ||
      g_customizeOpen)
    return false;
  if (!force && NativeControlHasFocus()) return false;
  return FocusActiveWebView();
}
bool IsNewTabUrl(const std::string& url) {
  return url.find("frabrowser.local/newtab.html") != std::string::npos;
}
std::string EngineUrl(const std::string& q) {
  std::string enc;
  for (unsigned char c : q) {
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
  if (g_settings.searchEngine == "bing")
    return "https://www.bing.com/search?q=" + enc;
  if (g_settings.searchEngine == "duckduckgo")
    return "https://duckduckgo.com/?q=" + enc;
  if (g_settings.searchEngine == "brave")
    return "https://search.brave.com/search?q=" + enc;
  if (g_settings.searchEngine == "custom" &&
      g_settings.customSearch.find("%s") != std::string::npos) {
    std::string url = g_settings.customSearch;
    size_t pos = url.find("%s");
    url.replace(pos, 2, enc);
    return url;
  }
  return "https://www.google.com/search?q=" + enc;
}
std::string NormalizeInput(const std::string& rawIn) {
  std::string v = rawIn;
  size_t b = v.find_first_not_of(" \t\r\n");
  size_t e = v.find_last_not_of(" \t\r\n");
  v = b == std::string::npos ? "" : v.substr(b, e - b + 1);
  if (v.empty()) return "";
  if (v == "frabrowser://settings") return v;
  std::string low = ToLower(v);
  if (StartsWith(low, "http://") || StartsWith(low, "https://") ||
      StartsWith(low, "file://") || StartsWith(low, "about:"))
    return v;
  if (v.find(' ') == std::string::npos) {
    // localhost / IP / dominio.tld[/percorso]
    std::string host = v.substr(0, v.find_first_of("/?#"));
    std::string hostOnly = host.substr(0, host.find(':'));
    bool domainLike = hostOnly.find('.') != std::string::npos &&
                      hostOnly.front() != '.' && hostOnly.back() != '.';
    for (char c : hostOnly)
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-'))
        domainLike = false;
    if (ToLower(hostOnly) == "localhost" || IsIpv4(hostOnly))
      return "http://" + v;
    if (domainLike) return "https://" + v;
  }
  return EngineUrl(v);
}
std::string HostOfUrl(const std::string& url) {
  if (IsNewTabUrl(url)) return "";
  return HostOf(url);
}
bool IsWhitelistedUi(const std::string& host) {
  return IsWhitelisted(host);
}
// ID estensione se la scheda attiva e' una pagina dettaglio del Chrome
// Web Store: pulsante nativo nel pannello, nessuna iniezione nella
// pagina e nessun bridge esposto ai siti (3.2.1).
std::string ActiveStoreId() {
  UiTab* t = ActiveTab();
  if (!t || t->kind != TabKind::Web) return std::string();
  return fbext::ExtractExtensionId(t->url);
}
struct ExtPanelGeom {
  RECT addFolder{};
  RECT searchEdit{};
  RECT searchBtn{};
  RECT storeEdit{};
  RECT install{};
  RECT installPage{};
  RECT openSearch{};
  RECT info{};
  RECT tabResults{};
  RECT tabInstalled{};
  RECT diagLog{};
  RECT diagCopy{};
  int listTop = 0;
  int itemH = 0;
  std::string storeId;
};
// Geometria unica pannello Estensioni: paint, hit test e posizione dei
// campi edit devono coincidere sempre. Ricerca (3.2.1) sopra il campo
// link/ID; schede Risultati/Installate sopra la lista.
ExtPanelGeom ExtPanelGeometry(RECT pr) {
  ExtPanelGeom g;
  g.storeId = ActiveStoreId();
  g.addFolder = RECT{pr.right - S(196), pr.top + S(12), pr.right - S(62),
                     pr.top + S(48)};
  g.searchEdit = RECT{pr.left + S(16), pr.top + S(82), pr.right - S(116),
                      pr.top + S(118)};
  g.searchBtn = RECT{pr.right - S(108), pr.top + S(82), pr.right - S(16),
                     pr.top + S(118)};
  g.storeEdit = RECT{pr.left + S(16), pr.top + S(146), pr.right - S(116),
                     pr.top + S(182)};
  g.install = RECT{pr.right - S(108), pr.top + S(146), pr.right - S(16),
                   pr.top + S(182)};
  int y = pr.top + S(190);
  if (!g.storeId.empty()) {
    g.installPage = RECT{pr.left + S(16), y, pr.right - S(16), y + S(36)};
    y += S(48);
  }
  if (g_extSearchFailed && g_extShowResults) {
    g.openSearch = RECT{pr.left + S(16), y, pr.right - S(16), y + S(36)};
    y += S(44);
  }
  g.info = RECT{pr.left + S(16), y, pr.right - S(16), y + S(64)};
  y += S(68);
  int mid = (pr.left + pr.right) / 2;
  g.tabResults = RECT{pr.left + S(16), y, mid - S(4), y + S(34)};
  g.tabInstalled = RECT{mid + S(4), y, pr.right - S(16), y + S(34)};
  y += S(40);
  g.diagLog = RECT{pr.left + S(16), y, mid - S(4), y + S(30)};
  g.diagCopy = RECT{mid + S(4), y, pr.right - S(16), y + S(30)};
  g.listTop = y + S(38);
  g.itemH = DensityPx(g_extShowResults ? 104 : 78);
  return g;
}
std::string FormatInt(int64_t v) {
  std::string s = std::to_string(v), out;
  int n = 0;
  for (int i = (int)s.size() - 1; i >= 0; --i) {
    out += s[(size_t)i];
    if (++n % 3 == 0 && i > 0 && s[(size_t)i - 1] != '-') out += '.';
  }
  std::reverse(out.begin(), out.end());
  return out;
}
std::string FmtTimeSaved(int64_t total) {
  int64_t sec = (int64_t)std::llround(total * 0.5);
  if (sec < 60) return std::to_string(sec) + " s";
  int64_t min = sec / 60;
  if (min < 60) return std::to_string(min) + " min";
  int64_t h = min / 60, m = min % 60;
  return std::to_string(h) + " h" + (m ? " " + std::to_string(m) + " min" : "");
}
std::string ListInfoText() {
  static std::string cache;
  static std::string cacheKey;
  std::string key = g_listInfo.source + std::to_string(g_listInfo.count) +
                    std::to_string(g_listInfo.updated);
  if (key == cacheKey) return cache;
  cacheKey = key;
  std::string txt = g_listInfo.source + ": " + FormatInt(g_listInfo.count) +
                    " domini bloccati";
  if (g_listInfo.updated) {
    // epoch ms -> data locale breve
    FILETIME ft;
    uint64_t v = (uint64_t)(g_listInfo.updated + 11644473600000LL) * 10000ULL;
    ft.dwLowDateTime = (DWORD)(v & 0xffffffffULL);
    ft.dwHighDateTime = (DWORD)(v >> 32);
    SYSTEMTIME utc{}, local{};
    FileTimeToSystemTime(&ft, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local);
    char buf[64];
    snprintf(buf, sizeof(buf), " · aggiornate il %02d/%02d/%04d %02d:%02d",
             local.wDay, local.wMonth, local.wYear, local.wHour,
             local.wMinute);
    txt += buf;
  }
  cache = txt;
  return cache;
}

// Invalidazioni mirate (3.0.2 anti-lampeggio): la finestra principale
// disegna solo la chrome (titlebar+toolbar+frame), l'overlay solo il
// contenuto. Mai InvalidateRect(nullptr) a ogni tick/mouse-move: era
// la causa principale del flicker (paint full-screen a 60fps sopra i
// figli, che poi ridisegnavano a loro volta).
RECT g_hoverRect{};
bool g_hoverOverlay = false;
void InvalidateMainRect(RECT r) {
  if (g_hwnd && r.right > r.left && r.bottom > r.top)
    InvalidateRect(g_hwnd, &r, FALSE);
}
void InvalidateOverlayRect(RECT r) {
  if (g_overlay && r.right > r.left && r.bottom > r.top)
    InvalidateRect(g_overlay, &r, FALSE);
}
void InvalidateMain() {
  if (!g_hwnd || g_fullscreen) return;
  fbzen::Layout z = ZenLayout();
  InvalidateMainRect(ToRect(z.sidebar));
  InvalidateMainRect(ToRect(z.caption));
  // Cornice/ombra card: solo i margini attorno al contenuto.
  RECT content = ToRect(z.content);
  RECT frame = content;
  InflateRect(&frame, S(12), S(12));
  InvalidateMainRect(RECT{frame.left, frame.top, frame.right, content.top});
  InvalidateMainRect(RECT{frame.left, content.bottom, frame.right, frame.bottom});
  InvalidateMainRect(RECT{frame.left, content.top, content.left, content.bottom});
  InvalidateMainRect(RECT{content.right, content.top, frame.right, content.bottom});
}
void RefreshAddressEdit() {
  // Pillola disegnata dal parent ed EDIT figlio devono cambiare colore
  // insieme (3.0.7): prima l'EDIT si ridipingeva subito al focus con
  // pillFocus quasi nero mentre la pillola restava grigia in coda paint,
  // quindi si vedeva un lungo rettangolo nero dentro la barra. Ora
  // invalidazione + repaint sincrono di entrambi, solo al cambio focus.
  if (!g_hwnd || g_fullscreen) return;
  RECT omni = ToRect(ZenLayout().address);
  InflateRect(&omni, S(4), S(4));
  InvalidateRect(g_hwnd, &omni, FALSE);
  if (g_addressEdit) InvalidateRect(g_addressEdit, nullptr, TRUE);
  UpdateWindow(g_hwnd);
  if (g_addressEdit) UpdateWindow(g_addressEdit);
}
void RefreshAllEditControls() {
  // Cambio tema/palette: gli EDIT figli non si ridipingono da soli con
  // i nuovi colori WM_CTLCOLOREDIT se nessuno li invalida.
  for (HWND h : g_allControls)
    if (h) InvalidateRect(h, nullptr, TRUE);
}
void InvalidateSettings();
void InvalidateOverlay() {
  if (!g_overlay || g_fullscreen) return;
  InvalidateOverlayRect(ContentRectClient());
}
void InvalidateAll() {
  InvalidateMain();
  InvalidateOverlay();
}
void InvalidateFull() {
  if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
  if (g_overlay) InvalidateRect(g_overlay, nullptr, FALSE);
}
void InvalidateCaption() {
  RECT c = ClientRect(g_hwnd);
  InvalidateMainRect(RECT{c.right - CaptionButtonW() * 3, 0, c.right, TabStripH()});
}
int CaptionButtonAtScreenPoint(HWND hwnd, POINT screen) {
  if (!hwnd || g_fullscreen) return 0;
  POINT p = screen;
  ScreenToClient(hwnd, &p);
  RECT c = ClientRect(hwnd);
  if (p.y < 0 || p.y >= TabStripH()) return 0;
  if (p.x >= c.right - CaptionButtonW() && p.x < c.right) return 3;
  if (p.x >= c.right - CaptionButtonW()*2 && p.x < c.right - CaptionButtonW()) return 2;
  if (p.x >= c.right - CaptionButtonW()*3 && p.x < c.right - CaptionButtonW()*2) return 1;
  return 0;
}
void UpdateCaptionPress(HWND hwnd, POINT screen) {
  if (!g_captionPressed) return;
  bool inside = CaptionButtonAtScreenPoint(hwnd, screen) == g_captionPressed;
  int hover = inside ? g_captionPressed : 0;
  if (inside != g_captionPressInside || hover != g_captionHover) {
    g_captionPressInside = inside;
    g_captionHover = hover;
    InvalidateCaption();
  }
}
void CancelCaptionPress(HWND hwnd, bool releaseCapture) {
  if (!g_captionPressed) return;
  g_captionPressed = 0;
  g_captionPressInside = false;
  g_captionHover = 0;
  InvalidateCaption();
  if (releaseCapture && GetCapture() == hwnd) ReleaseCapture();
}
void ActivateCaptionButton(HWND hwnd, int button) {
  if (button == 1) ShowWindow(hwnd, SW_MINIMIZE);
  else if (button == 2)
    ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
  else if (button == 3)
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}
bool AnimationsActive() {
  if (g_panelAnim > 0.001 && g_panelAnim < 0.999) return true;
  if (g_panel != g_panelShown) return true;
  if ((g_menuOpen && g_menuAnim < 0.999) ||
      (!g_menuOpen && g_menuAnim > 0.001))
    return true;
  if ((g_customizeOpen && g_customizeAnim < 0.999) ||
      (!g_customizeOpen && g_customizeAnim > 0.001))
    return true;
  if ((g_modalOpen && g_modalAnim < 0.999) ||
      (!g_modalOpen && g_modalAnim > 0.001))
    return true;
  if ((g_toastOpen && g_toastAnim < 0.999) ||
      (!g_toastOpen && g_toastAnim > 0.001))
    return true;
  if (g_contentAnim < 0.999) return true;
  if ((g_findOpen && g_findAnim < 0.999) || (!g_findOpen && g_findAnim > 0.001)) return true;
  if ((g_tabMenuOpen && g_tabMenuAnim < 0.999) || (!g_tabMenuOpen && g_tabMenuAnim > 0.001)) return true;
  if (g_sidebarWidthAnim > 0 && std::fabs(g_sidebarWidthAnim - g_sidebarWidthTarget) > 0.5) return true;
  if (!g_hoverId.empty() && g_hoverAnim < 0.999) return true;
  int64_t now = TickMs();
  if (now < g_starPopUntil || now < g_shieldPopUntil) return true;
  for (auto& t : g_uiTabs) {
    if (t.loading && t.id == g_activeUiId) return true;
    if (std::fabs(t.animW - t.targetW) > 0.5) return true;
    if (t.closing) return true;
  }
  return false;
}
bool OnlyLoadingSpinner() {
  if (g_panelAnim > 0.001 && g_panelAnim < 0.999) return false;
  if (g_panel != g_panelShown) return false;
  if ((g_menuOpen && g_menuAnim < 0.999) ||
      (!g_menuOpen && g_menuAnim > 0.001)) return false;
  if ((g_customizeOpen && g_customizeAnim < 0.999) ||
      (!g_customizeOpen && g_customizeAnim > 0.001)) return false;
  if ((g_modalOpen && g_modalAnim < 0.999) ||
      (!g_modalOpen && g_modalAnim > 0.001)) return false;
  if ((g_toastOpen && g_toastAnim < 0.999) ||
      (!g_toastOpen && g_toastAnim > 0.001)) return false;
  if (g_contentAnim < 0.999) return false;
  if ((g_findOpen && g_findAnim < 0.999) || (!g_findOpen && g_findAnim > 0.001)) return false;
  if ((g_tabMenuOpen && g_tabMenuAnim < 0.999) || (!g_tabMenuOpen && g_tabMenuAnim > 0.001)) return false;
  if (g_sidebarWidthAnim > 0 && std::fabs(g_sidebarWidthAnim - g_sidebarWidthTarget) > 0.5) return false;
  if (!g_hoverId.empty() && g_hoverAnim < 0.999) return false;
  int64_t now = TickMs();
  if (now < g_starPopUntil || now < g_shieldPopUntil) return false;
  for (auto& t : g_uiTabs) {
    if (std::fabs(t.animW - t.targetW) > 0.5) return false;
    if (t.closing) return false;
  }
  return true;
}
RECT PanelRect();
struct SitePanelGeom {
  RECT connection{}, cookies{}, deleteCookies{}, permissions[4]{};
  RECT shields{}, settings{};
};
SitePanelGeom SitePanelGeometry(RECT pr);
RECT NewTabSearchRect();
RECT MenuRect();
RECT TabMenuRect();
RECT FindRect();
void PaintDownloadsPanel(HDC dc, RECT pr);
void PaintExtensionsPanel(HDC dc, RECT pr);
RECT ToastRect();
RECT ToastPrimaryRect();
RECT ToastSecondaryRect();
RECT CustomizeRect();
RECT ModalRect();
RECT CloseButtonRect(RECT surface);
RECT ModalFieldRect(int index);
RECT ModalPrimaryRect();
RECT ModalCancelRect();
RECT ModalExtraRect();
struct ReportLayout {
  RECT subtitle{}, typeLabel{}, typeField{}, titleLabel{}, titleField{};
  RECT descLabel{}, descField{}, privacy{}, logRow{}, status{};
  RECT copyButton{}, saveButton{};
  bool compact = false;
};
ReportLayout GetReportLayout();
bool RectsIntersect(const RECT& a, const RECT& b) {
  return a.left < b.right && b.left < a.right && a.top < b.bottom &&
         b.top < a.bottom;
}
void InvalidateOverlayAnimAreas() {
  // Vecchia + nuova area (3.0.5): invalidare solo la posizione nuova
  // lasciava scie/ghosting del pannello nelle posizioni precedenti.
  static RECT lastPanel{}, lastMenu{}, lastCustomize{}, lastToast{}, lastModal{};
  static PanelKind lastPanelKind = PanelKind::None;
  static double lastPanelAnim = -1, lastMenuAnim = -1;
  static double lastCustomizeAnim = -1, lastToastAnim = -1;
  static double lastModalAnim = -1;
  bool any = false;
  auto inv = [&](RECT r, RECT& last, bool force = false) {
    // Margine >= ombra massima (menu blur10+offset3, pannello 18):
    // con 14 restava una striscia d'ombra/bordo non ridipinta.
    InflateRect(&r, S(20), S(20));
    // Solo se l'area si muove/cambia davvero: prima ogni tick di
    // animazione (es. toast) invalidava anche Personalizza/pannello
    // statici dietro, facendoli flickerare. Ma un cambio di pannello
    // (Shields -> Estensioni) ha la STESSA geometria: senza force
    // restavano i pixel del pannello precedente sovrapposti (3.4.1).
    if (!force && last.right > last.left && EqualRect(&r, &last)) return;
    if (last.right > last.left) InvalidateOverlayRect(last);
    InvalidateOverlayRect(r);
    last = r;
    any = true;
  };
  auto clear = [&](RECT& last) {
    if (last.right > last.left) { InvalidateOverlayRect(last); any = true; }
    last = RECT{};
  };
  PanelKind shownKind = g_panelAnim > 0.001 ? g_panelShown : PanelKind::None;
  bool panelForce = shownKind != lastPanelKind ||
                    std::fabs(g_panelAnim - lastPanelAnim) > 0.001;
  lastPanelKind = shownKind;
  lastPanelAnim = g_panelAnim;
  if (g_panelAnim > 0.001) inv(PanelRect(), lastPanel, panelForce);
  else clear(lastPanel);
  bool menuForce = std::fabs(g_menuAnim - lastMenuAnim) > 0.001;
  lastMenuAnim = g_menuAnim;
  if (g_menuAnim > 0.001) inv(MenuRect(), lastMenu, menuForce);
  else clear(lastMenu);
  bool customizeForce =
      std::fabs(g_customizeAnim - lastCustomizeAnim) > 0.001;
  lastCustomizeAnim = g_customizeAnim;
  if (g_customizeAnim > 0.001)
    inv(CustomizeRect(), lastCustomize, customizeForce);
  else clear(lastCustomize);
  bool toastForce = std::fabs(g_toastAnim - lastToastAnim) > 0.001;
  lastToastAnim = g_toastAnim;
  if (g_toastAnim > 0.001) inv(ToastRect(), lastToast, toastForce);
  else clear(lastToast);
  bool modalForce = std::fabs(g_modalAnim - lastModalAnim) > 0.001;
  lastModalAnim = g_modalAnim;
  if (g_modalAnim > 0.001) inv(ModalRect(), lastModal, modalForce);
  else clear(lastModal);
  if (!any && g_contentAnim < 0.999) InvalidateOverlay();
}
void SnapOverlayAnimations() {
  // Solo reduced-motion / stati che devono comparire subito.
  // Il percorso normale (3.3.0) anima menu/pannelli/toast/modali con
  // micro-slide brevi e invalidazione vecchia+nuova area: niente
  // slide a tutto pannello che in 3.0.5 lasciava scie.
  g_panelAnim = g_panel == PanelKind::None ? 0 : 1;
  g_panelShown = g_panel;
  g_menuAnim = g_menuOpen ? 1 : 0;
  g_customizeAnim = g_customizeOpen ? 1 : 0;
  g_modalAnim = g_modalOpen ? 1 : 0;
  g_toastAnim = g_toastOpen ? 1 : 0;
  g_findAnim = g_findOpen ? 1 : 0;
  g_tabMenuAnim = g_tabMenuOpen ? 1 : 0;
  g_contentAnim = 1;
}
void InvalidateChrome() { InvalidateMain(); }
void EnsureAnimTimer() {
  if (!g_hwnd) return;
  if (AnimationsActive()) {
    // Solo spinner di caricamento: 15fps bastano, niente paint chrome
    // a 60fps per tutta la durata del caricamento pagina.
    int interval = OnlyLoadingSpinner() ? 66 : fbperf::kAnimIntervalMs;
    if (!g_animTimerOn || interval != g_animInterval) {
      g_animTimerOn = true;
      g_animInterval = interval;
      g_lastAnimTick = TickMs();
      SetTimer(g_hwnd, TIMER_ANIM, interval, nullptr);
    }
  } else if (g_animTimerOn) {
    g_animTimerOn = false;
    g_animInterval = 0;
    KillTimer(g_hwnd, TIMER_ANIM);
  }
}
void KickAnim() {
  if (g_panel != PanelKind::None) g_panelShown = g_panel;
  {
    static int lastOverlaySig = -1;
    int sig = (int)g_panel + (g_menuOpen ? 10 : 0) +
              (g_customizeOpen ? 20 : 0) + (g_modalOpen ? 40 : 0) +
              (g_toastOpen ? 80 : 0);
    if (sig != lastOverlaySig) {
      lastOverlaySig = sig;
      NativeLayoutOverlay();
      // Hit voci deterministici dalla geometria: niente paint completo
      // obbligatorio per renderle cliccabili. Invalida vecchia+nuova
      // area dell'overlay animato e lascia partire il timer.
      InvalidateOverlayAnimAreas();
    }
  }
  if (ReducedMotion()) {
    g_panelAnim = g_panel == PanelKind::None ? 0 : 1;
    g_panelShown = g_panel;
    g_menuAnim = g_menuOpen ? 1 : 0;
    g_customizeAnim = g_customizeOpen ? 1 : 0;
    g_modalAnim = g_modalOpen ? 1 : 0;
    g_toastAnim = g_toastOpen ? 1 : 0;
    g_findAnim = g_findOpen ? 1 : 0;
    g_tabMenuAnim = g_tabMenuOpen ? 1 : 0;
    g_sidebarWidthAnim = -1;
    g_contentAnim = 1;
    for (auto& t : g_uiTabs) t.animW = t.targetW;
    InvalidateAll();
    NativeLayoutOverlay();
    return;
  }
  EnsureAnimTimer();
  // 4.1.3: niente repaint chrome intera a ogni KickAnim/hover;
  // le aree overlay animate e i rect hover sono gia' mirati.
  InvalidateOverlayAnimAreas();
}

// ------------------------------------------------------------ dati
Json SettingsJson() {
  Json s = Json::MakeObj();
  s.Set("searchEngine", Json::MakeStr(g_settings.searchEngine));
  s.Set("homepage", Json::MakeStr(g_settings.homepage));
  s.Set("startup", Json::MakeStr(g_settings.startup));
  s.Set("theme", Json::MakeStr(g_settings.theme));
  s.Set("zoom", Json::MakeNum(g_settings.zoom));
  s.Set("adblock", Json::MakeBool(g_settings.adblock));
  s.Set("cosmetic", Json::MakeBool(g_settings.cosmetic));
  s.Set("shieldsMode",
        Json::MakeStr(g_settings.aggressive ? "aggressive" : "standard"));
  s.Set("fingerprint", Json::MakeBool(g_settings.fingerprint));
  s.Set("httpsUpgrade", Json::MakeBool(g_settings.httpsUpgrade));
  s.Set("blockThirdPartyCookies",
        Json::MakeBool(g_settings.blockThirdPartyCookies));
  s.Set("memorySaver", Json::MakeBool(g_settings.memorySaver));
  s.Set("prewarmEngine", Json::MakeBool(g_settings.prewarmEngine));
  s.Set("hardwareAcceleration",
        Json::MakeBool(g_settings.hardwareAcceleration));
  s.Set("lightMode", Json::MakeBool(g_settings.lightMode));
  s.Set("autoUpdateCheck", Json::MakeBool(g_settings.autoUpdateCheck));
  s.Set("bookmarksBar", Json::MakeBool(g_settings.bookmarksBar));
  s.Set("sidebarCompact", Json::MakeBool(g_settings.sidebarCompact));
  s.Set("liquidGlass401", Json::MakeBool(g_settings.liquidGlass401));
  s.Set("material420", Json::MakeBool(g_settings.material420));
  s.Set("customSearch", Json::MakeStr(g_settings.customSearch));
  s.Set("secureDns", Json::MakeStr(g_settings.secureDns));
  s.Set("autofill", Json::MakeBool(g_settings.autofill));
  s.Set("passwordSave", Json::MakeBool(g_settings.passwordSave));
  s.Set("extensions", Json::MakeBool(g_settings.extensions));
  s.Set("extensionsMigrated358",
        Json::MakeBool(g_settings.extensionsMigrated358));
  s.Set("extPinsSet", Json::MakeBool(g_settings.extPinsSet));
  {
    Json pins = Json::MakeArr();
    for (const std::string& pin : g_settings.pinnedExtensions)
      pins.arr.push_back(Json::MakeStr(pin));
    s.Set("pinnedExtensions", std::move(pins));
  }
  s.Set("accent", Json::MakeStr(g_settings.accent));
  s.Set("forceDark", Json::MakeBool(g_settings.forceDark));
  s.Set("trackingPrevention", Json::MakeBool(g_settings.trackingPrevention));
  s.Set("language", Json::MakeStr(g_settings.language));
  s.Set("customTheme", Json::MakeBool(g_settings.customTheme));
  s.Set("customBg", Json::MakeStr(g_settings.customBg));
  s.Set("customSurface", Json::MakeStr(g_settings.customSurface));
  s.Set("customText", Json::MakeStr(g_settings.customText));
  s.Set("customAccent", Json::MakeStr(g_settings.customAccent));
  s.Set("customNtBg1", Json::MakeStr(g_settings.customNtBg1));
  s.Set("customNtBg2", Json::MakeStr(g_settings.customNtBg2));
  s.Set("newTabBg", Json::MakeStr(g_settings.newTabBg));
  s.Set("cornerRadius", Json::MakeNum(g_settings.cornerRadius));
  s.Set("density", Json::MakeStr(g_settings.density));
  return s;
}
std::string TrimCopy(const std::string& value) {
  size_t b = value.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return std::string();
  size_t e = value.find_last_not_of(" \t\r\n");
  return value.substr(b, e - b + 1);
}
std::string InitialAvatar(const std::string& name) {
  std::string n = TrimCopy(name);
  if (n.empty()) return "F";
  unsigned char c = (unsigned char)n[0];
  size_t len = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
  std::string out = n.substr(0, std::min(len, n.size()));
  if (out.size() == 1 && out[0] >= 'a' && out[0] <= 'z')
    out[0] = (char)(out[0] - 'a' + 'A');
  return out;
}
UserProfile* ActiveProfilePtr() {
  for (auto& profile : g_profiles)
    if (profile.id == g_activeProfileId) return &profile;
  return g_profiles.empty() ? nullptr : &g_profiles[0];
}
UserProfile* ProfileById(const std::string& id) {
  for (auto& profile : g_profiles)
    if (profile.id == id) return &profile;
  return nullptr;
}
UserProfile* MainProfilePtr() {
  for (auto& profile : g_profiles)
    if (profile.webProfile.empty()) return &profile;
  return g_profiles.empty() ? nullptr : &g_profiles[0];
}
std::string ActiveWebProfileName() {
  UserProfile* profile = ActiveProfilePtr();
  return profile ? profile->webProfile : std::string();
}
bool ProfileHasAccount(const UserProfile& profile) {
  return !profile.accountUser.empty() && !profile.passwordSalt.empty() &&
         !profile.passwordHash.empty() && profile.passwordIterations > 0;
}

// Credenziali account locale: PBKDF2-HMAC-SHA256 via BCrypt/CNG,
// sale casuale 16 byte, 600.000 iterazioni, confronto a tempo costante.
// Nel JSON finiscono solo sale/hash/iterazioni, mai la password.
std::string HexEncodeBytes(const unsigned char* data, size_t size) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out += digits[data[i] >> 4];
    out += digits[data[i] & 0x0f];
  }
  return out;
}
bool HexDecodeBytes(const std::string& hex, std::vector<unsigned char>& out) {
  if (hex.size() % 2) return false;
  out.clear();
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < hex.size(); i += 2) {
    int hi = nibble(hex[i]), lo = nibble(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    out.push_back((unsigned char)((hi << 4) | lo));
  }
  return true;
}
bool RandomBytes(std::vector<unsigned char>& out, size_t size) {
  out.assign(size, 0);
  return BCryptGenRandom(nullptr, out.data(), (ULONG)out.size(),
                         BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}
std::string RandomHex(size_t bytes) {
  std::vector<unsigned char> raw;
  if (!RandomBytes(raw, bytes)) {
    // Fallback mai usato per password se CNG fallisce: MakeCredential
    // controlla RandomBytes direttamente. Qui serve solo un ID.
    uint64_t v = (uint64_t)NowMs() ^ ((uint64_t)GetCurrentProcessId() << 32);
    raw.assign(bytes, 0);
    for (size_t i = 0; i < bytes; ++i) {
      v = v * 6364136223846793005ULL + 1442695040888963407ULL;
      raw[i] = (unsigned char)(v >> 56);
    }
  }
  return HexEncodeBytes(raw.data(), raw.size());
}
bool Pbkdf2Hex(const std::string& secret, const std::string& saltHex,
               int iterations, std::string& hashHex) {
  std::vector<unsigned char> salt;
  if (secret.empty() || iterations <= 0 || !HexDecodeBytes(saltHex, salt) ||
      salt.empty())
    return false;
  BCRYPT_ALG_HANDLE alg = nullptr;
  NTSTATUS st = BCryptOpenAlgorithmProvider(
      &alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
  if (st != 0 || !alg) return false;
  unsigned char derived[32] = {};
  st = BCryptDeriveKeyPBKDF2(
      alg, (PUCHAR)secret.data(), (ULONG)secret.size(), salt.data(),
      (ULONG)salt.size(), (ULONGLONG)iterations, derived,
      (ULONG)sizeof(derived), 0);
  BCryptCloseAlgorithmProvider(alg, 0);
  if (st != 0) return false;
  hashHex = HexEncodeBytes(derived, sizeof(derived));
  SecureZeroMemory(derived, sizeof(derived));
  return true;
}
bool MakeCredential(const std::string& secret, std::string& saltHex,
                    std::string& hashHex, int& iterations) {
  std::vector<unsigned char> salt;
  if (!RandomBytes(salt, 16)) return false;
  saltHex = HexEncodeBytes(salt.data(), salt.size());
  iterations = 600000;
  return Pbkdf2Hex(secret, saltHex, iterations, hashHex);
}
bool VerifyCredential(const std::string& secret, const std::string& saltHex,
                      const std::string& expectedHash, int iterations) {
  std::string actual;
  if (!Pbkdf2Hex(secret, saltHex, iterations, actual) ||
      actual.size() != expectedHash.size())
    return false;
  unsigned diff = 0;
  for (size_t i = 0; i < actual.size(); ++i)
    diff |= (unsigned)((unsigned char)actual[i] ^
                       (unsigned char)expectedHash[i]);
  return diff == 0;
}
std::string NormalizeRecoveryCode(const std::string& code) {
  std::string out;
  for (char c : code) {
    if (c >= 'a' && c <= 'z') out += (char)(c - 'a' + 'A');
    else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out += c;
  }
  return out;
}
std::string GenerateRecoveryCode() {
  static const char* alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  std::vector<unsigned char> raw;
  if (!RandomBytes(raw, 16)) return std::string();
  std::string code;
  for (size_t i = 0; i < raw.size(); ++i) {
    if (i && i % 4 == 0) code += '-';
    code += alphabet[raw[i] % 32];
  }
  return code;
}

Json SessionJson() {
  Json arr = Json::MakeArr();
  for (auto& t : g_uiTabs) {
    if (t.closing || t.kind != TabKind::Web || t.incognito ||
        t.profile != ActiveWebProfileName())
      continue;
    if ((StartsWith(t.url, "http://") || StartsWith(t.url, "https://")) &&
        !IsNewTabUrl(t.url))
      arr.arr.push_back(Json::MakeStr(t.url));
    if (arr.arr.size() >= 30) break;
  }
  return arr;
}
Json PinnedJson() {
  Json pinned = Json::MakeArr();
  for (auto& t : g_uiTabs)
    if (!t.closing && t.pinned && t.kind == TabKind::Web && !t.incognito &&
        t.profile == ActiveWebProfileName() &&
        (StartsWith(t.url, "http://") || StartsWith(t.url, "https://")))
      pinned.arr.push_back(Json::MakeStr(t.url));
  return pinned;
}
Json CaptureActiveProfileData() {
  if (g_profileLocked) {
    if (UserProfile* profile = ActiveProfilePtr()) return profile->data;
  }
  Json data = Json::MakeObj();
  Json hist = Json::MakeArr();
  for (auto& h : g_history) {
    Json o = Json::MakeObj();
    o.Set("url", Json::MakeStr(h.url));
    o.Set("title", Json::MakeStr(h.title));
    o.Set("time", Json::MakeNum((double)h.time));
    hist.arr.push_back(std::move(o));
  }
  data.Set("history", std::move(hist));
  Json bm = Json::MakeArr();
  for (auto& b : g_bookmarks) {
    Json o = Json::MakeObj();
    o.Set("url", Json::MakeStr(b.url));
    o.Set("title", Json::MakeStr(b.title));
    bm.arr.push_back(std::move(o));
  }
  data.Set("bookmarks", std::move(bm));
  data.Set("session", SessionJson());
  data.Set("pinned", PinnedJson());
  data.Set("settings", SettingsJson());
  Json wl = Json::MakeArr();
  for (auto& w : g_settings.whitelist) wl.arr.push_back(Json::MakeStr(w));
  data.Set("adblockWhitelist", std::move(wl));
  data.Set("adblockTotal", Json::MakeNum((double)g_adblockTotal));
  Json sc = Json::MakeArr();
  for (auto& c : g_customShortcuts) {
    Json o = Json::MakeObj();
    o.Set("name", Json::MakeStr(c.name));
    o.Set("url", Json::MakeStr(c.url));
    sc.arr.push_back(std::move(o));
  }
  data.Set("newTabShortcuts", std::move(sc));
  Json prefs = Json::MakeObj();
  prefs.Set("greeting", Json::MakeBool(g_prefGreeting));
  prefs.Set("shortcuts", Json::MakeBool(g_prefShortcuts));
  data.Set("newTabPrefs", std::move(prefs));
  return data;
}
void ApplyProfileData(const Json& data) {
  g_history.clear();
  g_bookmarks.clear();
  g_session.clear();
  g_pinnedUrls.clear();
  g_customShortcuts.clear();
  g_prefGreeting = true;
  g_prefShortcuts = true;
  g_settings = Settings{};
  g_adblockTotal = 0;
  if (data.type != Json::Obj) return;
  ApplyDataJson(data);
  auto loadLinks = [&data](const char* key, std::vector<LinkItem>& out) {
    const Json* arr = data.Find(key);
    if (!arr || arr->type != Json::Arr) return;
    for (const Json& item : arr->arr) {
      std::string url = item.GetStr("url");
      if (url.empty()) continue;
      out.push_back({url, item.GetStr("title", url),
                     (int64_t)item.GetNum("time", 0)});
    }
  };
  loadLinks("history", g_history);
  loadLinks("bookmarks", g_bookmarks);
  if (const Json* arr = data.Find("session");
      arr && arr->type == Json::Arr)
    for (const Json& v : arr->arr)
      if (v.type == Json::Str && !v.str.empty()) g_session.push_back(v.str);
  if (const Json* arr = data.Find("pinned");
      arr && arr->type == Json::Arr)
    for (const Json& v : arr->arr)
      if (v.type == Json::Str && !v.str.empty()) g_pinnedUrls.push_back(v.str);
  if (const Json* arr = data.Find("newTabShortcuts");
      arr && arr->type == Json::Arr)
    for (const Json& item : arr->arr) {
      std::string url = item.GetStr("url");
      if (!url.empty())
        g_customShortcuts.push_back({item.GetStr("name"), url});
    }
  if (const Json* prefs = data.Find("newTabPrefs");
      prefs && prefs->type == Json::Obj) {
    g_prefGreeting = prefs->GetBool("greeting", true);
    g_prefShortcuts = prefs->GetBool("shortcuts", true);
  }
}
Json DefaultProfileData() {
  Json data = Json::MakeObj();
  data.Set("history", Json::MakeArr());
  data.Set("bookmarks", Json::MakeArr());
  data.Set("session", Json::MakeArr());
  data.Set("pinned", Json::MakeArr());
  data.Set("settings", SettingsJson());
  Json wl = Json::MakeArr();
  for (auto& w : g_settings.whitelist) wl.arr.push_back(Json::MakeStr(w));
  data.Set("adblockWhitelist", std::move(wl));
  data.Set("adblockTotal", Json::MakeNum(0));
  data.Set("newTabShortcuts", Json::MakeArr());
  Json prefs = Json::MakeObj();
  prefs.Set("greeting", Json::MakeBool(true));
  prefs.Set("shortcuts", Json::MakeBool(true));
  data.Set("newTabPrefs", std::move(prefs));
  return data;
}
void EnsureProfiles() {
  if (!g_profiles.empty()) {
    if (!ProfileById(g_activeProfileId))
      g_activeProfileId = g_profiles[0].id;
    return;
  }
  UserProfile main;
  main.id = "main";
  main.name = g_settings.language == "it" ? "Valerio" : "Main";
  main.avatar = InitialAvatar(main.name);
  main.color = "#f45d22";
  main.webProfile = "";
  main.data = CaptureActiveProfileData();
  g_profiles.push_back(std::move(main));
  g_activeProfileId = "main";
  g_activeWebProfile = "";
}
void CaptureIntoActiveProfile() {
  EnsureProfiles();
  if (UserProfile* profile = ActiveProfilePtr())
    profile->data = CaptureActiveProfileData();
}
Json ProfileJson(const UserProfile& profile) {
  Json o = Json::MakeObj();
  o.Set("id", Json::MakeStr(profile.id));
  o.Set("name", Json::MakeStr(profile.name));
  o.Set("avatar", Json::MakeStr(profile.avatar));
  o.Set("color", Json::MakeStr(profile.color));
  o.Set("webProfile", Json::MakeStr(profile.webProfile));
  o.Set("accountUser", Json::MakeStr(profile.accountUser));
  o.Set("passwordSalt", Json::MakeStr(profile.passwordSalt));
  o.Set("passwordHash", Json::MakeStr(profile.passwordHash));
  o.Set("passwordIterations", Json::MakeNum(profile.passwordIterations));
  o.Set("recoverySalt", Json::MakeStr(profile.recoverySalt));
  o.Set("recoveryHash", Json::MakeStr(profile.recoveryHash));
  o.Set("recoveryIterations", Json::MakeNum(profile.recoveryIterations));
  o.Set("data", profile.data);
  return o;
}
void SetLegacyRootFromMain() {
  UserProfile* main = MainProfilePtr();
  Json data = main ? main->data : CaptureActiveProfileData();
  const char* keys[] = {"history", "bookmarks", "session", "pinned",
                        "settings", "adblockWhitelist", "adblockTotal",
                        "newTabShortcuts", "newTabPrefs"};
  for (const char* key : keys) {
    const Json* value = data.Find(key);
    if (value) g_root.Set(key, *value);
  }
}
std::string BuildSavePayload() {
  CaptureIntoActiveProfile();
  Json profiles = Json::MakeArr();
  for (const auto& profile : g_profiles)
    profiles.arr.push_back(ProfileJson(profile));
  g_root.Set("profiles", std::move(profiles));
  g_root.Set("activeProfileId", Json::MakeStr(g_activeProfileId));
  Json pending = Json::MakeArr();
  for (const auto& name : g_pendingProfileDeletes)
    pending.arr.push_back(Json::MakeStr(name));
  g_root.Set("pendingProfileDeletes", std::move(pending));
  // Campi legacy = profilo principale: downgrade/import vecchi e
  // migrazioni continuano a vedere dati/cookie principali intatti.
  SetLegacyRootFromMain();
  return ToJson(g_root);
}
bool SafeWebProfileName(const std::string& name) {
  if (name == "Profilo 2") return true;
  if (!StartsWith(name, "fb-") || name.size() < 8 || name.size() > 64)
    return false;
  for (char c : name)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
      return false;
  return true;
}
void CleanupPendingProfileDeletes() {
  std::vector<std::string> keep;
  for (const std::string& name : g_pendingProfileDeletes) {
    bool inUse = false;
    for (const auto& profile : g_profiles)
      if (profile.webProfile == name) inUse = true;
    if (inUse || !SafeWebProfileName(name)) continue;
    std::wstring path = g_profileDir + L"\\EBWebView\\" + W(name);
    if (DirExists(path) && !DeleteTree(path)) keep.push_back(name);
    else
      LogLine("Profilo WebView2 eliminato: " + name);
  }
  g_pendingProfileDeletes = std::move(keep);
}
bool LoadProfilesFromRoot() {
  const Json* arr = g_root.Find("profiles");
  if (!arr || arr->type != Json::Arr || arr->arr.empty()) return false;
  g_profiles.clear();
  g_pendingProfileDeletes.clear();
  if (const Json* pending = g_root.Find("pendingProfileDeletes");
      pending && pending->type == Json::Arr)
    for (const Json& v : pending->arr)
      if (v.type == Json::Str && SafeWebProfileName(v.str))
        g_pendingProfileDeletes.push_back(v.str);
  bool haveMain = false;
  for (const Json& item : arr->arr) {
    if (item.type != Json::Obj) continue;
    UserProfile profile;
    profile.id = TrimCopy(item.GetStr("id"));
    profile.name = TrimCopy(item.GetStr("name"));
    profile.avatar = TrimCopy(item.GetStr("avatar"));
    profile.color = item.GetStr("color", "#f45d22");
    profile.webProfile = item.GetStr("webProfile");
    profile.accountUser = TrimCopy(item.GetStr("accountUser"));
    profile.passwordSalt = item.GetStr("passwordSalt");
    profile.passwordHash = item.GetStr("passwordHash");
    profile.passwordIterations =
        (int)item.GetNum("passwordIterations", 0);
    profile.recoverySalt = item.GetStr("recoverySalt");
    profile.recoveryHash = item.GetStr("recoveryHash");
    profile.recoveryIterations =
        (int)item.GetNum("recoveryIterations", 0);
    if (const Json* data = item.Find("data");
        data && data->type == Json::Obj)
      profile.data = *data;
    if (profile.id.empty()) continue;
    if (profile.name.empty()) profile.name = "Profilo";
    if (profile.avatar.empty()) profile.avatar = InitialAvatar(profile.name);
    if (!profile.webProfile.empty() &&
        !SafeWebProfileName(profile.webProfile))
      continue;
    bool duplicate = false;
    for (const auto& existing : g_profiles)
      if (existing.id == profile.id ||
          existing.webProfile == profile.webProfile)
        duplicate = true;
    if (duplicate) continue;
    if (profile.webProfile.empty()) haveMain = true;
    g_profiles.push_back(std::move(profile));
  }
  if (g_profiles.empty() || !haveMain) {
    g_profiles.clear();
    return false;
  }
  g_activeProfileId = g_root.GetStr("activeProfileId", "main");
  if (!ProfileById(g_activeProfileId))
    g_activeProfileId = MainProfilePtr()->id;
  UserProfile* active = ActiveProfilePtr();
  ApplyProfileData(active->data);
  g_activeWebProfile = active->webProfile;
  g_profileLocked = ProfileHasAccount(*active);
  CleanupPendingProfileDeletes();
  return true;
}
void CreateDefaultProfiles(bool hadData) {
  g_profiles.clear();
  UserProfile main;
  main.id = "main";
  main.name = g_settings.language == "it" ? "Valerio" : "Main";
  main.avatar = InitialAvatar(main.name);
  main.color = "#f45d22";
  main.webProfile = "";
  main.data = CaptureActiveProfileData();
  g_profiles.push_back(std::move(main));
  // Migrazione Profilo 2 (3.1-3.3): se la sua cartella WebView2
  // esiste, diventa un vero profilo senza perdere cookie/login.
  std::wstring legacyPath =
      g_profileDir + L"\\EBWebView\\Profilo 2";
  if (DirExists(legacyPath)) {
    UserProfile legacy;
    legacy.id = "profile-2";
    legacy.name = "Profilo 2";
    legacy.avatar = "2";
    legacy.color = "#7b1fa2";
    legacy.webProfile = "Profilo 2";
    legacy.data = DefaultProfileData();
    legacy.data.Set("adblockWhitelist", Json::MakeArr());
    g_profiles.push_back(std::move(legacy));
    LogLine("Migrazione Profilo 2 a profilo utente completo");
  }
  g_activeProfileId = "main";
  g_activeWebProfile = "";
  g_profileLocked = false;
  (void)hadData;
}
bool g_saveTimerPending = false;
std::mutex g_saveWriteMutex;
uint64_t g_saveSeq = 0;
void FlushSaveData() {
  // Sincrono solo a chiusura/riavvio/installazione update.
  PerfScope perf("salvataggio dati sincrono");
  if (g_hwnd) KillTimer(g_hwnd, TIMER_SAVE);
  g_saveTimerPending = false;
  std::string payload = BuildSavePayload();
  std::lock_guard<std::mutex> lock(g_saveWriteMutex);
  ++g_saveSeq;
  WriteFileAtomic(g_dataFile, payload);
  g_dataDirty = false;
}
void FlushSaveDataAsync() {
  // Timer salvataggio (3.0.3): serializza in memoria, scrittura file
  // su thread separato. Prima JSON+WriteFileAtomic sincroni sul
  // thread UI potevano bloccare click/menu (antivirus/disco lento).
  if (!g_dataDirty) { g_saveTimerPending = false; return; }
  std::string payload = BuildSavePayload();
  g_dataDirty = false;
  g_saveTimerPending = false;
  uint64_t seq;
  {
    std::lock_guard<std::mutex> lock(g_saveWriteMutex);
    seq = ++g_saveSeq;
  }
  std::wstring path = g_dataFile;
  std::thread([payload = std::move(payload), path, seq]() {
    std::lock_guard<std::mutex> lock(g_saveWriteMutex);
    if (seq == g_saveSeq) WriteFileAtomic(path, payload);
  }).detach();
}
void SaveData() {
  g_dataDirty = true;
  // Debounce senza reset continuo: badge/eventi frequenti non devono
  // rimandare/riarmare il timer di continuo ne' scrivere spesso.
  if (g_hwnd && !g_saveTimerPending) {
    g_saveTimerPending = true;
    SetTimer(g_hwnd, TIMER_SAVE, 3000, nullptr);
  }
}
void SyncSettingsToBackend() {
  ReinjectShieldsAll();
}

// Migrazione scorciatoie/preferenze Nuova scheda dal localStorage della
// vecchia UI WebView2 (chiavi fb-shortcuts / fb-newtab-prefs in LevelDB).
// Scansione best-effort dei file .log/.ldb: i valori JSON restano leggibili
// in chiaro; si sceglie il candidato valido piu' lungo. Una tantum: dopo
// la migrazione i dati vivono in frabrowser-data.json.
bool ExtractJsonAfterKey(const std::string& hay, const std::string& key,
                         Json& out) {
  bool found = false;
  size_t bestLen = 0;
  size_t pos = 0;
  while ((pos = hay.find(key, pos)) != std::string::npos) {
    size_t i = pos + key.size();
    size_t limit = std::min(hay.size(), i + 65536);
    for (; i < limit; ++i) {
      if (hay[i] != '[' && hay[i] != '{') continue;
      // JSON bilanciato rispettando le stringhe.
      int depth = 0;
      bool inStr = false, esc = false;
      size_t j = i;
      for (; j < limit; ++j) {
        char c = hay[j];
        if (inStr) {
          if (esc) esc = false;
          else if (c == '\\') esc = true;
          else if (c == '"') inStr = false;
        } else if (c == '"') inStr = true;
        else if (c == '[' || c == '{') ++depth;
        else if (c == ']' || c == '}') {
          if (--depth == 0) { ++j; break; }
        }
      }
      if (depth != 0 || j <= i) continue;
      Json cand;
      if (ParseJson(hay.substr(i, j - i), cand) && j - i > bestLen) {
        out = cand;
        bestLen = j - i;
        found = true;
      }
      break;  // primo JSON dopo questa occorrenza della chiave
    }
    pos += key.size();
  }
  return found;
}
void ScanLevelDbDir(const std::wstring& dir, const std::string& key,
                    Json& out, bool& found) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    std::wstring name = fd.cFileName;
    if (!EndsWith(ToLower(WideToUtf8(name)), ".log") &&
        !EndsWith(ToLower(WideToUtf8(name)), ".ldb"))
      continue;
    std::string raw;
    if (!ReadFileBytes(dir + L"\\" + name, raw) || raw.empty()) continue;
    if (raw.size() > 32u * 1024 * 1024) raw.resize(32u * 1024 * 1024);
    // Variante UTF-16LE: rimuovi i byte zero per ritrovare chiavi/valori.
    std::string flat;
    flat.reserve(raw.size());
    for (char c : raw)
      if (c != '\0') flat += c;
    Json cand;
    if (ExtractJsonAfterKey(flat, key, cand)) {
      out = cand;
      found = true;
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}
void MigrateLocalStorageNewTab() {
  const wchar_t* profiles[] = {L"\\WebView2", L"\\WebView2-alt"};
  bool needShortcuts = !g_root.Find("newTabShortcuts");
  bool needPrefs = !g_root.Find("newTabPrefs");
  if (!needShortcuts && !needPrefs) return;
  for (const wchar_t* prof : profiles) {
    std::wstring dir = g_baseDir + prof +
                       L"\\EBWebView\\Default\\Local Storage\\leveldb";
    if (needShortcuts) {
      Json v;
      bool found = false;
      ScanLevelDbDir(dir, "fb-shortcuts", v, found);
      if (found && v.type == Json::Arr) {
        g_customShortcuts.clear();
        for (auto& item : v.arr) {
          std::string name = item.GetStr("name"), url = item.GetStr("url");
          if (!url.empty()) g_customShortcuts.push_back({name, url});
        }
        LogLine("Migrazione scorciatoie Nuova scheda da localStorage: " +
                std::to_string(g_customShortcuts.size()));
        needShortcuts = false;
      }
    }
    if (needPrefs) {
      Json v;
      bool found = false;
      ScanLevelDbDir(dir, "fb-newtab-prefs", v, found);
      if (found && v.type == Json::Obj) {
        g_prefGreeting = v.GetBool("greeting", true);
        g_prefShortcuts = v.GetBool("shortcuts", true);
        LogLine("Migrazione preferenze Nuova scheda da localStorage");
        needPrefs = false;
      }
    }
  }
  // Segna la migrazione come tentata: niente scansione LevelDB a ogni avvio.
  if (needShortcuts) g_root.Set("newTabShortcuts", Json::MakeArr());
  if (needPrefs) {
    Json prefs = Json::MakeObj();
    prefs.Set("greeting", Json::MakeBool(g_prefGreeting));
    prefs.Set("shortcuts", Json::MakeBool(g_prefShortcuts));
    g_root.Set("newTabPrefs", std::move(prefs));
  }
  g_dataDirty = true;
}

}  // namespace nativeui

void NativeLoadData() {
  using namespace nativeui;
  std::string content;
  Json data;
  bool hadData = ReadFileBytes(g_dataFile, content) &&
                 ParseJson(content, data) && data.type == Json::Obj;
  if (hadData) g_root = data;
  if (!LoadProfilesFromRoot()) {
    // Migrazione 3.3.1 -> 3.4.0: i campi legacy diventano il profilo
    // principale. La cartella WebView2 principale non viene spostata,
    // rinominata o cancellata: cookie/login restano esattamente li'.
    ApplyProfileData(g_root);
    MigrateLocalStorageNewTab();
    CreateDefaultProfiles(hadData);
    g_dataDirty = true;
  } else if (ActiveProfilePtr() && ActiveProfilePtr()->webProfile.empty()) {
    MigrateLocalStorageNewTab();
    CaptureIntoActiveProfile();
  }
  RefreshPalette();
}

namespace nativeui {
// ------------------------------------------------------------ azioni schede
void LayoutControls();
void SyncToolbar();
void ClosePanels();
void OpenSettingsTab();
UiTab* CreateUiTab(const std::string& url, bool lazy, bool activateIt,
                   bool incognito = false, const std::string& profile = "");
void ActivateUiTab(int64_t id);
void CloseUiTab(int64_t id);
void NavigateActive(const std::string& raw);
void ToggleBookmark();
void ReloadActive();
void ApplySettingsChange(bool reloadPage);
void SetPanel(PanelKind panel);
void HidePanelNativeControls();
void InvalidatePanelArea();
void SetMenu(bool open);
void HideTooltip();

void EnsureBackendTab(UiTab& t) {
  if (t.kind != TabKind::Web) return;
  if (!t.backendCreated) {
    CreateTab(t.id, t.url, g_settings.zoom / 100.0, t.incognito, t.profile, t.muted);
    t.backendCreated = true;
    t.discarded = false;
    t.suspendSent = false;
  }
}
UiTab* CreateUiTab(const std::string& url, bool lazy, bool activateIt,
                   bool incognito, const std::string& profile) {
  if (g_profileLocked) {
    if (!g_uiTabs.empty()) return ActiveTab();
    // Prima scheda da bloccato: solo placeholder, mai sessione/home.
    UiTab placeholder;
    placeholder.id = g_nextUiId++;
    placeholder.kind = TabKind::NewTab;
    placeholder.title = "Profilo bloccato";
    placeholder.profile = ActiveWebProfileName();
    placeholder.animW = fbzen::TabHeight(Dpi());
    placeholder.lastActive = TickMs();
    g_uiTabs.push_back(std::move(placeholder));
    if (activateIt) ActivateUiTab(g_uiTabs.back().id);
    return FindUiTab(g_uiTabs.back().id);
  }
  if (url == "frabrowser://settings") {
    OpenSettingsTab();
    return ActiveTab();
  }
  UiTab t;
  t.id = g_nextUiId++;
  t.incognito = incognito;
  // Default: profilo utente attivo. "" resta solo il principale
  // storico quando e' lui il profilo attivo.
  t.profile = profile.empty() && !incognito ? ActiveWebProfileName()
                                            : profile;
  t.lastActive = TickMs();
  // Prima scheda (avvio): larghezza piena subito, niente animazione
  // con repaint chrome a 60fps mentre la finestra sta nascendo.
  t.animW = (ReducedMotion() || g_uiTabs.empty()) ? fbzen::TabHeight(Dpi()) : 0;
  if (url.empty() || IsNewTabUrl(url)) {
    t.kind = TabKind::NewTab;
    t.url = "";
    t.title = incognito ? "Incognito" : "Nuova scheda";
  } else {
    t.kind = TabKind::Web;
    t.url = url;
    std::string host = HostOf(url);
    t.title = host.empty() ? url : host;
    if (StartsWith(t.title, "www.")) t.title = t.title.substr(4);
    t.discarded = lazy;
  }
  g_uiTabs.push_back(std::move(t));
  UiTab* tab = &g_uiTabs.back();
  if (!lazy && tab->kind == TabKind::Web) EnsureBackendTab(*tab);
  if (activateIt) ActivateUiTab(tab->id);
  SaveData();
  KickAnim();
  return FindUiTab(tab->id);
}
void OpenSettingsTab() {
  if (g_profileLocked) return;
  for (auto& t : g_uiTabs)
    if (t.kind == TabKind::Settings && !t.closing) {
      ActivateUiTab(t.id);
      return;
    }
  UiTab t;
  t.id = g_nextUiId++;
  t.kind = TabKind::Settings;
  t.url = "frabrowser://settings";
  t.title = "Impostazioni";
  t.lastActive = TickMs();
  t.animW = ReducedMotion() ? fbzen::TabHeight(Dpi()) : 0;
  g_uiTabs.push_back(std::move(t));
  ActivateUiTab(g_uiTabs.back().id);
  KickAnim();
}
void ActivateUiTab(int64_t id) {
  if (id == g_splitTabId && g_activeUiId && g_activeUiId != id)
    g_splitTabId = g_activeUiId;  // scambia i lati dello split
  UiTab* prev = ActiveTab();
  if (prev) prev->lastActive = TickMs();
  g_activeUiId = id;
  UiTab* t = ActiveTab();
  if (t) {
    t->lastActive = TickMs();
    t->suspendSent = false;
    if (t->kind == TabKind::Web) {
      EnsureBackendTab(*t);
      g_activeTabId = t->id;
      ResumeTab(FindTab(t->id));
    } else {
      g_activeTabId = 0;
    }
    // 4.1.4 entrance visibile Nuova scheda/Impostazioni (prima
    // forzata a 1: nessuna animazione percepibile).
    g_contentAnim = (t->kind != TabKind::Web && !ReducedMotion()) ? 0 : 1;
  }
  LayoutTabs();  // include NativeLayoutOverlay
  SyncToolbar();
  LayoutControls();
  InvalidateMain();
  {
    UiTab* nt = ActiveTab();
    if (nt && nt->kind != TabKind::Web) InvalidateOverlay();
    else InvalidateOverlayAnimAreas();
  }
  KickAnim();
  // Cambio scheda: tastiera subito alla pagina (frecce YouTube),
  // oppure alla finestra nativa per Nuova scheda/Impostazioni.
  if (t && t->kind == TabKind::Web) RestoreWebFocus(true);
  else if (g_hwnd) SetFocus(g_hwnd);
}
void CloseUiTab(int64_t id) {
  if (g_profileLocked) return;
  int idx = -1;
  for (int i = 0; i < (int)g_uiTabs.size(); ++i)
    if (g_uiTabs[(size_t)i].id == id) idx = i;
  if (idx < 0) return;
  UiTab& tab = g_uiTabs[(size_t)idx];
  if (tab.closing) return;
  if (tab.kind == TabKind::Web && !tab.url.empty()) {
    g_closedTabs.push_back({tab.url, tab.title, tab.incognito, tab.profile});
    if (g_closedTabs.size() > 25) g_closedTabs.erase(g_closedTabs.begin());
  }
  if (g_splitTabId == id) g_splitTabId = 0;
  tab.closing = true;
  tab.targetW = 0;
  if (g_activeUiId == id) {
    int64_t next = 0;
    for (int i = idx + 1; i < (int)g_uiTabs.size() && !next; ++i)
      if (!g_uiTabs[(size_t)i].closing) next = g_uiTabs[(size_t)i].id;
    for (int i = idx - 1; i >= 0 && !next; --i)
      if (!g_uiTabs[(size_t)i].closing) next = g_uiTabs[(size_t)i].id;
    if (next) ActivateUiTab(next);
    else {
      // Ultima scheda: apri subito la sostituta, niente finestra
      // vuota mentre quella chiusa anima via. (CreateUiTab puo'
      // riallocare g_uiTabs: 'tab' non va usato dopo.)
      g_activeUiId = 0;
      g_activeTabId = 0;
      CreateUiTab("", false, true);
      UiTab* closing = FindUiTab(id);
      if (closing) { closing->closing = true; closing->targetW = 0; }
    }
  }
  if (ReducedMotion()) {
    // Rimozione immediata senza animazione.
    if (tab.backendCreated) CloseTab(id);
    g_uiTabs.erase(g_uiTabs.begin() + idx);
    if (g_uiTabs.empty()) CreateUiTab("", false, true);
    else if (!ActiveTab()) ActivateUiTab(g_uiTabs.back().id);
    SaveData();
    InvalidateAll();
    return;
  }
  SaveData();
  KickAnim();
}
void FinishClosingTabs() {
  bool changed = false;
  for (int i = (int)g_uiTabs.size() - 1; i >= 0; --i) {
    UiTab& t = g_uiTabs[(size_t)i];
    if (t.closing && t.animW <= 1) {
      if (t.backendCreated) CloseTab(t.id);
      g_uiTabs.erase(g_uiTabs.begin() + i);
      changed = true;
    }
  }
  if (changed) {
    if (g_uiTabs.empty()) CreateUiTab("", false, true);
    else if (!ActiveTab()) ActivateUiTab(g_uiTabs.back().id);
    SaveData();
    LayoutControls();
    NativeLayoutOverlay();
  }
}
void NavigateActive(const std::string& raw) {
  if (g_profileLocked) return;
  std::string target = NormalizeInput(raw);
  if (target == "frabrowser://settings") {
    OpenSettingsTab();
    return;
  }
  UiTab* t = ActiveTab();
  if (!t) {
    CreateUiTab(target, false, true);
    return;
  }
  if (target.empty()) {
    // Home/Nuova scheda: chiudi il controller, libera RAM.
    if (t->backendCreated) {
      CloseTab(t->id);
      t->backendCreated = false;
    }
    t->kind = TabKind::NewTab;
    t->url = "";
    t->title = t->incognito ? "Incognito" : "Nuova scheda";
    t->favicon = "";
    t->loading = false;
    t->blocked = 0;
    t->canBack = t->canForward = false;
    ActivateUiTab(t->id);
    SaveData();
    return;
  }
  if (t->kind != TabKind::Web) {
    t->kind = TabKind::Web;
    t->url = target;
    t->title = "Nuova scheda";
    t->favicon = "";
    t->blocked = 0;
    EnsureBackendTab(*t);
    ActivateUiTab(t->id);
  } else {
    t->blocked = 0;
    t->url = target;
    if (!t->backendCreated) {
      EnsureBackendTab(*t);
      ActivateUiTab(t->id);
    } else {
      NavigateTab(t->id, target);
      SyncToolbar();
      InvalidateAll();
      RestoreWebFocus(true);
    }
  }
  SaveData();
}
void ReloadActive() {
  UiTab* t = ActiveTab();
  if (!t || t->kind != TabKind::Web || !t->backendCreated) return;
  std::shared_ptr<Tab> bt = FindTab(t->id);
  if (bt && bt->web) bt->web->Reload();
  RestoreWebFocus(true);
}
void ToggleBookmark() {
  UiTab* t = ActiveTab();
  if (!t || t->kind != TabKind::Web || t->url.empty() ||
      IsNewTabUrl(t->url))
    return;
  if (!StartsWith(t->url, "http://") && !StartsWith(t->url, "https://"))
    return;
  g_starPopUntil = TickMs() + 380;
  for (size_t i = 0; i < g_bookmarks.size(); ++i) {
    if (g_bookmarks[i].url == t->url) {
      g_bookmarks.erase(g_bookmarks.begin() + (int)i);
      SaveData();
      SyncToolbar();
      InvalidateAll();
      KickAnim();
      return;
    }
  }
  g_bookmarks.insert(g_bookmarks.begin(), {t->url, t->title, NowMs()});
  SaveData();
  SyncToolbar();
  InvalidateAll();
  KickAnim();
}
void AddHistory(const std::string& url, const std::string& title) {
  if (url.empty() || IsNewTabUrl(url) ||
      StartsWith(url, "frabrowser://") || StartsWith(url, "about:") ||
      StartsWith(url, "file:"))
    return;
  g_history.erase(std::remove_if(g_history.begin(), g_history.end(),
                                 [&](const LinkItem& h) {
                                   return h.url == url;
                                 }),
                  g_history.end());
  g_history.insert(g_history.begin(),
                   {url, title.empty() ? url : title, NowMs()});
  if (g_history.size() > 500) g_history.resize(500);
  SaveData();
}
void DiscardInactiveTabs() {
  if (!g_settings.memorySaver) return;
  int64_t now = TickMs();
  bool changed = false;
  for (auto& t : g_uiTabs) {
    if (t.id == g_activeUiId || t.id == g_splitTabId ||
        t.kind != TabKind::Web || !t.backendCreated || t.loading ||
        t.closing)
      continue;
    int64_t idle = now - t.lastActive;
    if (idle >= 60 * 1000 && !t.suspendSent) {
      t.suspendSent = true;
      SuspendTab(FindTab(t.id));
    }
    if (idle >= 5 * 60 * 1000) {
      CloseTab(t.id);
      t.backendCreated = false;
      t.discarded = true;
      t.blocked = 0;
      t.canBack = t.canForward = false;
      changed = true;
    }
  }
  if (changed) {
    SaveData();
    InvalidateAll();
  }
}
void SetPanel(PanelKind panel) {
  PerfScope perf("click pannello");
  if (g_profileLocked && panel != PanelKind::Profiles &&
      panel != PanelKind::None)
    return;
  PanelKind previousPanel = g_panel;
  if (g_panel == panel) panel = PanelKind::None;
  g_panel = panel;
  g_extensionsPanelOpen = panel == PanelKind::Extensions;
  if (previousPanel == PanelKind::Extensions &&
      panel != PanelKind::Extensions && !g_extensionBusy)
    CloseExtProfileHost();
  if (panel != PanelKind::None) {
    g_panelShown = panel;
    g_panelScroll = 0;
    // Un solo elemento overlay alla volta (3.4.1): menu/Personalizza/
    // menu scheda si chiudono subito, niente animazione di chiusura
    // disegnata sopra il pannello nuovo.
    g_menuOpen = false;
    g_menuAnim = 0;
    g_customizeOpen = false;
    g_customizeAnim = 0;
    g_tabMenuOpen = false;
    // Cambio diretto pannello->pannello: niente reveal, il nuovo
    // pannello sostituisce il vecchio in un repaint completo.
    if (previousPanel != PanelKind::None && previousPanel != panel)
      g_panelAnim = 1;
  }
  // Controlli nativi del pannello precedente nascosti subito e in
  // sincrono (combo Shields / edit Estensioni): mai entrambi visibili.
  HidePanelNativeControls();
  NativeLayoutOverlay();
  InvalidatePanelArea();
  if (g_overlay && panel != PanelKind::None) SetFocus(g_overlay);
  if (panel != PanelKind::None) { g_panelOpenStartUs = PerfNowUs(); g_panelAnim = std::max(g_panelAnim, 0.22); }
  KickAnim();
  InvalidatePanelArea(); // niente UpdateWindow sincrono: primo frame dal timer
  if (panel == PanelKind::None) RestoreWebFocus(true);
}
void ClosePanels() { SetPanel(PanelKind::None); }
void SetMenu(bool open) {
  PerfScope perf("click menu");
  if (g_profileLocked && open) return;
  if (open) {
    // Menu e pannello mai insieme (3.4.1).
    g_panel = PanelKind::None;
    g_panelShown = PanelKind::None;
    g_panelAnim = 0;
    g_extensionsPanelOpen = false;
    g_customizeOpen = false;
    g_customizeAnim = 0;
    g_tabMenuOpen = false;
    HidePanelNativeControls();
  }
  g_menuOpen = open;
  if (open) { g_menuOpenStartUs = PerfNowUs(); g_menuAnim = std::max(g_menuAnim, 0.25); }
  NativeLayoutOverlay();
  InvalidateOverlayAnimAreas();
  if (open) InvalidatePanelArea();
  if (g_overlay && open) SetFocus(g_overlay);
  KickAnim(); // niente paint sincrono bloccante
  if (!open) RestoreWebFocus(true);
}
void ApplySettingsChange(bool reloadPage) {
  // Impostazioni veloci (3.4.0): un toggle non deve reiniettare
  // Shields in tutte le schede, riapplicare lo zoom ovunque e
  // ridipingere finestra+controlli interi se palette/lingua non
  // sono cambiate. Solo le parti davvero interessate si aggiornano.
  Palette before = g_pal;
  static std::string lastLanguage;
  static int lastZoom = -1;
  static uint64_t lastShieldsKey = 0;
  static bool shieldsKeySet = false;
  bool languageChanged =
      !lastLanguage.empty() && lastLanguage != g_settings.language;
  lastLanguage = g_settings.language;
  RefreshPalette();
  bool paletteChanged = std::memcmp(&before, &g_pal, sizeof(Palette)) != 0;
  uint64_t shieldsKey = 1469598103934665603ULL;
  shieldsKey = HashMix64(shieldsKey, g_settings.adblock ? 1 : 0);
  shieldsKey = HashMix64(shieldsKey, g_settings.cosmetic ? 1 : 0);
  shieldsKey = HashMix64(shieldsKey, g_settings.aggressive ? 1 : 0);
  shieldsKey = HashMix64(shieldsKey, g_settings.fingerprint ? 1 : 0);
  shieldsKey = HashMix64(shieldsKey, g_settings.httpsUpgrade ? 1 : 0);
  shieldsKey =
      HashMix64(shieldsKey, g_settings.blockThirdPartyCookies ? 1 : 0);
  shieldsKey = HashMix64(shieldsKey, g_settings.forceDark ? 1 : 0);
  for (const std::string& host : g_settings.whitelist)
    shieldsKey = HashStr64(shieldsKey, host);
  if (!shieldsKeySet || shieldsKey != lastShieldsKey) {
    shieldsKeySet = true;
    lastShieldsKey = shieldsKey;
    SyncSettingsToBackend();
  }
  if (g_settings.zoom != lastZoom) {
    lastZoom = g_settings.zoom;
    double zoom = g_settings.zoom / 100.0;
    for (auto& kv : g_tabs) {
      kv.second->zoom = zoom;
      ApplyTabZoom(kv.second);
    }
  }
  SaveData();
  SyncToolbar();
  LayoutControls();
  NativeLayoutOverlay();
  UiTab* active = ActiveTab();
  if (paletteChanged || languageChanged) {
    InvalidateAll();
    RefreshAllEditControls();
    for (HWND h : g_comboControls) InvalidateRect(h, nullptr, TRUE);
  } else if (active && active->kind == TabKind::Settings) {
    InvalidateMain();
    InvalidateSettings();
  } else {
    InvalidateMain();
    InvalidateOverlayAnimAreas();
  }
  if (reloadPage) ReloadActive();
}

// ------------------------------------------------------------ disegno
// Doppio buffer vero e persistente (3.0.2): bitmap riusata per
// finestra (ricreata solo se la client area cresce), clip sul rect
// sporco di WM_PAINT e BitBlt solo di quel rect. Prima: bitmap
// full-screen allocata a ogni paint e BitBlt di tutta la finestra,
// anche per un hover su un pulsante.
struct BackBuffer {
  HWND hwnd = nullptr;
  HDC mem = nullptr;
  HBITMAP bmp = nullptr;
  HBITMAP oldBmp = nullptr;
  uint8_t* bits = nullptr;
  HDC maskMem = nullptr;
  HBITMAP maskBmp = nullptr;
  HBITMAP maskOldBmp = nullptr;
  uint8_t* maskBits = nullptr;
  int w = 0, h = 0;
};
std::vector<BackBuffer> g_backBuffers;
HBITMAP MakeDib32(HDC refDc, int w, int h, uint8_t** bits) {
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;  // top-down BGRA
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* p = nullptr;
  HBITMAP bmp = CreateDIBSection(refDc, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
  *bits = (uint8_t*)p;
  return bmp;
}
void AllocBackBuffer(BackBuffer& b, HDC refDc) {
  if (!b.mem) b.mem = CreateCompatibleDC(refDc);
  if (!b.maskMem) b.maskMem = CreateCompatibleDC(refDc);
  if (b.bmp) { SelectObject(b.mem, b.oldBmp); DeleteObject(b.bmp); }
  if (b.maskBmp) { SelectObject(b.maskMem, b.maskOldBmp); DeleteObject(b.maskBmp); }
  b.bmp = MakeDib32(refDc, b.w, b.h, &b.bits);
  b.oldBmp = (HBITMAP)SelectObject(b.mem, b.bmp);
  b.maskBmp = MakeDib32(refDc, b.w, b.h, &b.maskBits);
  b.maskOldBmp = (HBITMAP)SelectObject(b.maskMem, b.maskBmp);
}
BackBuffer* GetBackBuffer(HWND hwnd, HDC refDc, int w, int h) {
  for (auto& b : g_backBuffers)
    if (b.hwnd == hwnd) {
      if (b.w < w || b.h < h) {
        b.w = std::max(b.w, w);
        b.h = std::max(b.h, h);
        AllocBackBuffer(b, refDc);
      }
      return &b;
    }
  BackBuffer b;
  b.hwnd = hwnd;
  b.w = std::max(1, w);
  b.h = std::max(1, h);
  AllocBackBuffer(b, refDc);
  g_backBuffers.push_back(b);
  return &g_backBuffers.back();
}
void FreeBackBuffers() {
  for (auto& b : g_backBuffers) {
    if (b.mem) { SelectObject(b.mem, b.oldBmp); DeleteObject(b.bmp); DeleteDC(b.mem); }
    if (b.maskMem) { SelectObject(b.maskMem, b.maskOldBmp); DeleteObject(b.maskBmp); DeleteDC(b.maskMem); }
  }
  g_backBuffers.clear();
}

// ------------------------------------------------------------ GDI+ AA
// 3.3.0: il GDI classico disegna cerchi/angoli/linee diagonali senza
// anti-aliasing: a 100% DPI si vedono i pixel ("UI vecchia"). Tutte le
// forme passano ora da GDI+ con smoothing anti-alias, pixel offset
// mezzo pixel e compositing di qualita'. Un solo Graphics per paint
// (Painter), creato sul back-buffer esistente: niente nuovi buffer,
// paint sempre mirati sulle aree sporche.
bool EnsureGdiplus() {
  static std::once_flag once;
  std::call_once(once, []() {
    // 3.3.1: NON SuppressBackgroundThread=TRUE senza
    // GdiplusStartupOutput/NotificationHook: cosi' GdiplusStartup
    // falliva sul PC vero, token=0, ogni alpha veniva ignorata dal
    // fallback GDI (ombre = blob neri pieni) e DrawEllipse/DrawArc
    // sparivano (logo globo ridotto a due linee, ricerca/history
    // senza cerchio). Input di default + status verificato/loggato.
    Gdiplus::GdiplusStartupInput in;
    Gdiplus::Status st =
        Gdiplus::GdiplusStartup(&g_gdiplusToken, &in, nullptr);
    if (st != Gdiplus::Ok) {
      g_gdiplusToken = 0;
      LogLine("GDI+ startup FALLITO status=" + std::to_string((int)st) +
              " (UI in fallback GDI senza alpha/ombre)");
    }
  });
  return g_gdiplusToken != 0;
}
Gdiplus::Graphics* g_paintGraphics = nullptr;
HDC g_paintGraphicsDc = nullptr;
void ConfigureGraphics(Gdiplus::Graphics* g) {
  // 4.1.3 performance: AA resta, ma niente modalita' HighQuality
  // GDI+ su ogni primitiva (log reale: chrome 245-502 ms, overlay
  // 75-80 ms su GPU software). Bilanciato come 3.5.12: smoothing AA,
  // pixel offset mezzo pixel, compositing veloce, favicon bilineari.
  g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  g->SetCompositingMode(Gdiplus::CompositingModeSourceOver);
  g->SetCompositingQuality(Gdiplus::CompositingQualityHighSpeed);
  g->SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
  g->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
}
struct ShapeGraphics {
  Gdiplus::Graphics* g = nullptr;
  std::unique_ptr<Gdiplus::Graphics> owned;
  explicit ShapeGraphics(HDC dc) {
    if (g_paintGraphics && g_paintGraphicsDc == dc) {
      g = g_paintGraphics;
    } else if (EnsureGdiplus()) {
      owned.reset(new Gdiplus::Graphics(dc));
      ConfigureGraphics(owned.get());
      g = owned.get();
    }
  }
  explicit operator bool() const { return g != nullptr; }
};
Gdiplus::Color GpColor(COLORREF c, int alpha = 255) {
  return Gdiplus::Color((BYTE)std::max(0, std::min(255, alpha)),
                        GetRValue(c), GetGValue(c), GetBValue(c));
}
int HoverAlphaFor(const RECT& r, COLORREF fill) {
  if (fill == g_pal.hover && g_hoverAnim < 0.999 &&
      g_hoverRect.right > g_hoverRect.left &&
      RectsIntersect(r, g_hoverRect))
    return (int)std::lround(40 + 215 * EaseOut(g_hoverAnim));
  return 255;
}
void AddRoundedPath(Gdiplus::GraphicsPath& path, Gdiplus::RectF r,
                    float radius) {
  float maxR = std::min(r.Width, r.Height) / 2.0f;
  radius = std::max(0.0f, std::min(radius, maxR));
  if (radius <= 0.5f) {
    path.AddRectangle(r);
    return;
  }
  float d = radius * 2.0f;
  path.AddArc(r.X, r.Y, d, d, 180, 90);
  path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
  path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
  path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
  path.CloseFigure();
}

// --- Alpha mask vero Liquid Glass (4.1.0) ---
// Il paint colore resta GDI/GDI+; una mask DIB parallela registra
// alpha reale: superfici glass ~130-228, testo/icone/bordi 255,
// fuori pannelli overlay 0. Painter compone BGRA premultiplied e
// presenta via DirectComposition sopra DWM acrylic. Fallback opaco:
// mask ignorata, BitBlt classico.
HDC g_maskDc = nullptr;
HDC g_maskColorDc = nullptr;
Gdiplus::Graphics* g_maskGraphics = nullptr;
bool MaskActive(HDC dc) { return g_trueGlass && g_maskDc && dc == g_maskColorDc; }
void MaskFillRect(HDC dc, RECT r, int alpha, int radius = -1) {
  if (!MaskActive(dc) || alpha <= 0 || r.right <= r.left || r.bottom <= r.top) return;
  alpha = std::max(0, std::min(255, alpha));
  if (g_maskGraphics) {
    Gdiplus::SolidBrush brush(Gdiplus::Color((BYTE)alpha, 255, 255, 255));
    if (radius >= 0) {
      Gdiplus::GraphicsPath path;
      AddRoundedPath(path, Gdiplus::RectF((float)r.left, (float)r.top,
          (float)(r.right-r.left), (float)(r.bottom-r.top)), (float)radius);
      g_maskGraphics->FillPath(&brush, &path);
    } else {
      g_maskGraphics->FillRectangle(&brush, (float)r.left, (float)r.top,
          (float)(r.right-r.left), (float)(r.bottom-r.top));
    }
  }
}
void MaskStrokeRoundRect(HDC dc, RECT r, int radius, int width, int alpha) {
  if (!MaskActive(dc) || alpha <= 0) return;
  if (g_maskGraphics) {
    float bw = std::max(1.0f, (float)width);
    Gdiplus::RectF rf((float)r.left, (float)r.top,
        (float)(r.right-r.left), (float)(r.bottom-r.top));
    rf.Inflate(-bw/2.0f, -bw/2.0f);
    Gdiplus::GraphicsPath path;
    AddRoundedPath(path, rf, std::max(0.0f, (float)radius - bw/2.0f));
    Gdiplus::Pen pen(Gdiplus::Color((BYTE)std::min(255,alpha),255,255,255), bw);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g_maskGraphics->DrawPath(&pen, &path);
  }
}
void MaskEllipse(HDC dc, RECT r, int alpha, int borderW = 0) {
  if (!MaskActive(dc) || alpha <= 0) return;
  if (g_maskGraphics) {
    Gdiplus::RectF rf((float)r.left,(float)r.top,(float)(r.right-r.left),(float)(r.bottom-r.top));
    if (borderW > 0) {
      float bw = std::max(1.0f,(float)borderW);
      rf.Inflate(-bw/2.0f,-bw/2.0f);
      Gdiplus::Pen pen(Gdiplus::Color(255,255,255,255), bw);
      g_maskGraphics->DrawEllipse(&pen, rf);
    } else {
      Gdiplus::SolidBrush brush(Gdiplus::Color((BYTE)std::min(255,alpha),255,255,255));
      g_maskGraphics->FillEllipse(&brush, rf);
    }
  }
}
void MaskLine(HDC dc, int x1,int y1,int x2,int y2,int width) {
  if (!MaskActive(dc) || !g_maskGraphics) return;
  Gdiplus::Pen pen(Gdiplus::Color(255,255,255,255), (float)std::max(1,width));
  pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  g_maskGraphics->DrawLine(&pen,(float)x1,(float)y1,(float)x2,(float)y2);
}
void MaskArc(HDC dc, RECT r, float start,float sweep,int width) {
  if (!MaskActive(dc) || !g_maskGraphics) return;
  Gdiplus::Pen pen(Gdiplus::Color(255,255,255,255), (float)std::max(1,width));
  pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
  g_maskGraphics->DrawArc(&pen,(float)r.left,(float)r.top,
      (float)(r.right-r.left),(float)(r.bottom-r.top),start,sweep);
}
void MaskPolygon(HDC dc, const POINT* pts,int n) {
  if (!MaskActive(dc) || !g_maskGraphics || n<2) return;
  std::vector<Gdiplus::PointF> gp; gp.reserve((size_t)n);
  for(int i=0;i<n;++i) gp.push_back(Gdiplus::PointF((float)pts[i].x,(float)pts[i].y));
  Gdiplus::GraphicsPath path; path.AddPolygon(gp.data(),n);
  Gdiplus::SolidBrush brush(Gdiplus::Color(255,255,255,255));
  g_maskGraphics->FillPath(&brush,&path);
  Gdiplus::Pen pen(Gdiplus::Color(255,255,255,255),1.0f);
  g_maskGraphics->DrawPath(&pen,&path);
}
struct Painter {
  HWND hwnd = nullptr;
  HDC dc = nullptr;
  HDC mem = nullptr;
  RECT client{};
  RECT dirty{};
  BackBuffer* bb = nullptr;
  std::unique_ptr<Gdiplus::Graphics> graphics;
  std::unique_ptr<Gdiplus::Graphics> maskGraphics;
  Painter(HWND hwndIn, HDC paintDc, const RECT& clientIn, const RECT& dirtyIn,
          const RECT* clipIn = nullptr) {
    hwnd = hwndIn;
    dc = paintDc;
    client = clientIn;
    dirty = clipIn ? *clipIn : dirtyIn;
    if (dirty.right <= dirty.left || dirty.bottom <= dirty.top)
      dirty = client;
    bb = GetBackBuffer(hwnd, paintDc, (int)client.right,
                       (int)client.bottom);
    mem = bb->mem;
    SelectClipRgn(mem, nullptr);
    IntersectClipRect(mem, dirty.left, dirty.top, dirty.right, dirty.bottom);
    SetBkMode(mem, TRANSPARENT);
    if (g_trueGlass && bb->bits && bb->maskBits) {
      // Pulisci solo dirty: colore tinta neutra, alpha 0. Le forme
      // glass/testo rialzano alpha via mask; fuori pannelli resta
      // trasparente vero (desktop/acrylic o pagina sotto).
      RECT in{};
      if (IntersectRect(&in, &dirty, &client)) {
        for (int y = in.top; y < in.bottom; ++y) {
          uint8_t* c = bb->bits + ((size_t)y * bb->w + in.left) * 4;
          uint8_t* m = bb->maskBits + ((size_t)y * bb->w + in.left) * 4;
          for (int x = in.left; x < in.right; ++x, c += 4, m += 4) {
            c[0] = GetBValue(g_pal.strip); c[1] = GetGValue(g_pal.strip);
            c[2] = GetRValue(g_pal.strip); c[3] = 255;
            m[0] = m[1] = m[2] = 0; m[3] = 255;
          }
        }
      }
      SelectClipRgn(bb->maskMem, nullptr);
      IntersectClipRect(bb->maskMem, dirty.left, dirty.top, dirty.right, dirty.bottom);
      SetBkMode(bb->maskMem, TRANSPARENT);
      g_maskDc = bb->maskMem;
      g_maskColorDc = mem;
    }
    if (EnsureGdiplus()) {
      graphics.reset(new Gdiplus::Graphics(mem));
      ConfigureGraphics(graphics.get());
      graphics->SetClip(Gdiplus::RectF((float)dirty.left, (float)dirty.top,
                                       (float)(dirty.right - dirty.left),
                                       (float)(dirty.bottom - dirty.top)));
      g_paintGraphics = graphics.get();
      g_paintGraphicsDc = mem;
      if (g_trueGlass && bb->maskMem) {
        maskGraphics.reset(new Gdiplus::Graphics(bb->maskMem));
        ConfigureGraphics(maskGraphics.get());
        maskGraphics->SetClip(Gdiplus::RectF((float)dirty.left, (float)dirty.top,
            (float)(dirty.right-dirty.left), (float)(dirty.bottom-dirty.top)));
        g_maskGraphics = maskGraphics.get();
      }
    }
  }
  ~Painter() {
    if (g_paintGraphics == graphics.get()) {
      g_paintGraphics = nullptr;
      g_paintGraphicsDc = nullptr;
    }
    if (graphics) graphics->Flush(Gdiplus::FlushIntentionSync);
    graphics.reset();
    if (maskGraphics) maskGraphics->Flush(Gdiplus::FlushIntentionSync);
    maskGraphics.reset();
    g_maskGraphics = nullptr;
    g_maskDc = nullptr;
    g_maskColorDc = nullptr;
    bool presented = false;
    if (g_trueGlass && bb && bb->bits && bb->maskBits &&
        client.right > 0 && client.bottom > 0) {
      int w = (int)client.right, h = (int)client.bottom;
      GdiFlush();  // prima di leggere i bit DIB (testo/linee GDI)
      // Alpha holes (4.1.2): visual tree topmost sopra i figli HWND;
      // pagina WebView2 ed EDIT/combo nativi devono restare visibili
      // attraverso fori alpha 0, mai coperti dal vetro.
      std::vector<RECT> holes;
      if (hwnd == g_hwnd) {
        RECT content = ContentRectClient();
        InflateRect(&content, -2, -2);
        holes.push_back(content);
        if (g_addressEdit && IsWindowVisible(g_addressEdit)) {
          RECT r{}; GetWindowRect(g_addressEdit, &r);
          POINT tl{r.left, r.top}, br{r.right, r.bottom};
          ScreenToClient(g_hwnd, &tl); ScreenToClient(g_hwnd, &br);
          holes.push_back(RECT{tl.x, tl.y, br.x, br.y});
        }
      } else if (hwnd == g_overlay) {
        for (HWND c : g_allControls) {
          if (!c || GetParent(c) != g_overlay || !IsWindowVisible(c)) continue;
          RECT r{}; GetWindowRect(c, &r);
          POINT tl{r.left, r.top}, br{r.right, r.bottom};
          ScreenToClient(g_overlay, &tl); ScreenToClient(g_overlay, &br);
          holes.push_back(RECT{tl.x, tl.y, br.x, br.y});
        }
      }
      std::vector<uint8_t> bgra((size_t)w * h * 4);
      int maxAlpha = 0;
      long long nonzero = 0;
      for (int y = 0; y < h; ++y) {
        const uint8_t* c = bb->bits + (size_t)y * bb->w * 4;
        const uint8_t* m = bb->maskBits + (size_t)y * bb->w * 4;
        uint8_t* o = bgra.data() + (size_t)y * w * 4;
        for (int x = 0; x < w; ++x, c += 4, m += 4, o += 4) {
          int a = std::max((int)m[0], std::max((int)m[1], (int)m[2]));
          if (a < 4) a = 0;
          for (const RECT& hole : holes)
            if (x >= hole.left && x < hole.right && y >= hole.top &&
                y < hole.bottom) { a = 0; break; }
          if (a > maxAlpha) maxAlpha = a;
          if (a > 0) ++nonzero;
          o[0] = (uint8_t)(c[0] * a / 255);
          o[1] = (uint8_t)(c[1] * a / 255);
          o[2] = (uint8_t)(c[2] * a / 255);
          o[3] = (uint8_t)a;
        }
      }
      presented = (hwnd == g_hwnd)
          ? g_glassPresenter.PresentMain(bgra.data(), w, h, w * 4)
          : g_glassPresenter.PresentOverlay(bgra.data(), w, h, w * 4);
      if (presented) {
        if (hwnd == g_hwnd) {
          if (++g_glassMainFrames <= 2)
            LogLine("LiquidGlass frame main #" +
                    std::to_string(g_glassMainFrames) + " maxAlpha=" +
                    std::to_string(maxAlpha) + " nonzero=" +
                    std::to_string(nonzero) + "/" +
                    std::to_string((long long)w * h));
          g_glassMainMaxAlpha = std::max(g_glassMainMaxAlpha, maxAlpha);
        } else {
          if (++g_glassOverlayFrames <= 2)
            LogLine("LiquidGlass frame overlay #" +
                    std::to_string(g_glassOverlayFrames) + " maxAlpha=" +
                    std::to_string(maxAlpha) + " nonzero=" +
                    std::to_string(nonzero) + "/" +
                    std::to_string((long long)w * h));
          g_glassOverlayMaxAlpha =
              std::max(g_glassOverlayMaxAlpha, maxAlpha);
        }
      } else {
        ++g_glassPresentFailures;
        LogLine("LiquidGlass: present fallita " + g_glassPresenter.lastError);
      }
    }
    if (!presented) {
      // Fallback opaco (o DComp assente): mai finestra invisibile se
      // la finestra e' stata creata con redirection bitmap.
      BitBlt(dc, dirty.left, dirty.top, dirty.right - dirty.left,
             dirty.bottom - dirty.top, mem, dirty.left, dirty.top, SRCCOPY);
    }
    SelectClipRgn(mem, nullptr);
    if (bb && bb->maskMem) SelectClipRgn(bb->maskMem, nullptr);
  }
};
// Cache brush/pen (3.0.3): prima ogni primitiva creava e distruggeva
// oggetti GDI (centinaia per paint, migliaia al secondo in animazione
// su CPU debole + GPU software). Ora riuso per colore/spessore.
std::map<COLORREF, HBRUSH> g_brushCache;
std::map<std::pair<COLORREF, int>, HPEN> g_penCache;
HBRUSH BrushC(COLORREF c) {
  auto it = g_brushCache.find(c);
  if (it != g_brushCache.end()) return it->second;
  HBRUSH b = CreateSolidBrush(c);
  g_brushCache[c] = b;
  return b;
}
HPEN PenC(COLORREF c, int w) {
  auto key = std::make_pair(c, w);
  auto it = g_penCache.find(key);
  if (it != g_penCache.end()) return it->second;
  HPEN pen = CreatePen(PS_SOLID, w, c);
  g_penCache[key] = pen;
  return pen;
}
void ClearGdiCaches() {
  for (auto& kv : g_brushCache) DeleteObject(kv.second);
  for (auto& kv : g_penCache) DeleteObject(kv.second);
  g_brushCache.clear();
  g_penCache.clear();
}
void FillRectC(HDC dc, const RECT& r, COLORREF c) {
  MaskFillRect(dc, r, 255);
  FillRect(dc, &r, BrushC(c));
}
void FillRectAlphaC(HDC dc, RECT r, COLORREF c, int alpha) {
  MaskFillRect(dc, r, alpha);
  ShapeGraphics sg(dc);
  // Fallback senza GDI+: mai riempimento pieno al posto di un alpha
  // (velo modale/ombre diventerebbero nero solido). Meglio niente.
  if (!sg) { if (alpha >= 250) FillRectC(dc, r, c); return; }
  Gdiplus::SolidBrush brush(GpColor(c, alpha));
  sg.g->FillRectangle(&brush, (float)r.left, (float)r.top,
                      (float)(r.right - r.left),
                      (float)(r.bottom - r.top));
}
// radius = raggio d'angolo (non diametro ellisse GDI): S(12) su una
// card significa angoli da 12px, come Chrome moderno.
void RoundRectAlphaC(HDC dc, RECT r, int radius, COLORREF fill, int alpha,
                     COLORREF border = CLR_INVALID, int borderW = 1,
                     int borderAlpha = 255) {
  if (r.right <= r.left || r.bottom <= r.top) return;
  MaskFillRect(dc, r, alpha, radius);
  if (border != CLR_INVALID) MaskStrokeRoundRect(dc, r, radius, borderW, borderAlpha);
  ShapeGraphics sg(dc);
  if (!sg) {
    // Alpha ignorata dal GDI classico: con alpha bassa salta il
    // riempimento (ombre/anelli/hover), disegna solo il bordo.
    HGDIOBJ oldB = SelectObject(
        dc, alpha >= 250 ? (HGDIOBJ)BrushC(fill)
                         : GetStockObject(NULL_BRUSH));
    HGDIOBJ oldP = SelectObject(
        dc, border == CLR_INVALID ? GetStockObject(NULL_PEN)
                                  : PenC(border, borderW));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    return;
  }
  Gdiplus::RectF rf((float)r.left, (float)r.top,
                    (float)(r.right - r.left),
                    (float)(r.bottom - r.top));
  Gdiplus::GraphicsPath path;
  AddRoundedPath(path, rf, (float)radius);
  Gdiplus::SolidBrush brush(GpColor(fill, alpha));
  sg.g->FillPath(&brush, &path);
  if (border != CLR_INVALID) {
    float bw = std::max(1.0f, (float)borderW);
    Gdiplus::RectF inner = rf;
    inner.Inflate(-bw / 2.0f, -bw / 2.0f);
    Gdiplus::GraphicsPath borderPath;
    AddRoundedPath(borderPath, inner,
                   std::max(0.0f, (float)radius - bw / 2.0f));
    Gdiplus::Pen pen(GpColor(border, borderAlpha), bw);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    sg.g->DrawPath(&pen, &borderPath);
  }
}
void RoundRectC(HDC dc, RECT r, int radius, COLORREF fill,
                COLORREF border = CLR_INVALID, int borderW = 1) {
  RoundRectAlphaC(dc, r, radius, fill, HoverAlphaFor(r, fill), border,
                  borderW);
}

// --- Forme Material 3 Expressive 4.3.2 ---
// Squircle/superellisse, archi, scallop e wavy discreti. Sono
// primitive paint-only: hit/geometria/controlli restano rettangoli
// deterministici, nessuna nuova finestra e nessuna ricorsione.
void AddSquirclePath(Gdiplus::GraphicsPath& path, Gdiplus::RectF r,
                     float radius) {
  float maxR = std::min(r.Width, r.Height) / 2.0f;
  radius = std::max(0.0f, std::min(radius, maxR));
  if (radius <= 0.5f) { path.AddRectangle(r); return; }
  float x = r.X, y = r.Y, w = r.Width, h = r.Height;
  float k = radius * 0.82f;  // curva piu' piena del cerchio: squircle
  path.StartFigure();
  path.AddBezier(x + radius, y, x + radius - k, y, x, y + radius - k,
                 x, y + radius);
  path.AddLine(x, y + radius, x, y + h - radius);
  path.AddBezier(x, y + h - radius, x, y + h - radius + k,
                 x + radius - k, y + h, x + radius, y + h);
  path.AddLine(x + radius, y + h, x + w - radius, y + h);
  path.AddBezier(x + w - radius, y + h, x + w - radius + k, y + h,
                 x + w, y + h - radius + k, x + w, y + h - radius);
  path.AddLine(x + w, y + h - radius, x + w, y + radius);
  path.AddBezier(x + w, y + radius, x + w, y + radius - k,
                 x + w - radius + k, y, x + w - radius, y);
  path.CloseFigure();
}
void SquircleAlphaC(HDC dc, RECT r, int radius, COLORREF fill, int alpha,
                    COLORREF border = CLR_INVALID, int borderW = 1,
                    int borderAlpha = 255) {
  if (r.right <= r.left || r.bottom <= r.top) return;
  MaskFillRect(dc, r, alpha, radius);
  if (border != CLR_INVALID)
    MaskStrokeRoundRect(dc, r, radius, borderW, borderAlpha);
  ShapeGraphics sg(dc);
  if (!sg) {
    RoundRectAlphaC(dc, r, radius, fill, alpha, border, borderW, borderAlpha);
    return;
  }
  Gdiplus::RectF rf((float)r.left, (float)r.top,
                    (float)(r.right - r.left), (float)(r.bottom - r.top));
  Gdiplus::GraphicsPath path;
  AddSquirclePath(path, rf, (float)radius);
  Gdiplus::SolidBrush brush(GpColor(fill, alpha));
  sg.g->FillPath(&brush, &path);
  if (border != CLR_INVALID) {
    float bw = std::max(1.0f, (float)borderW);
    Gdiplus::RectF inner = rf;
    inner.Inflate(-bw / 2.0f, -bw / 2.0f);
    Gdiplus::GraphicsPath bp;
    AddSquirclePath(bp, inner, std::max(0.0f, (float)radius - bw / 2.0f));
    Gdiplus::Pen pen(GpColor(border, borderAlpha), bw);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    sg.g->DrawPath(&pen, &bp);
  }
}
void PaintWavyLine(HDC dc, RECT r, COLORREF c, int alpha = 150) {
  if (r.right - r.left < S(24)) return;
  ShapeGraphics sg(dc);
  if (!sg) return;
  int cy = (r.top + r.bottom) / 2;
  int amp = std::max(S(2), (int)(r.bottom - r.top) / 4);
  int step = std::max(S(14), (int)(r.right - r.left) / 8);
  Gdiplus::GraphicsPath path;
  path.StartFigure();
  int x = r.left;
  bool up = true;
  while (x < r.right) {
    int nx = std::min((long)r.right, (long)x + step);
    int mid = (x + nx) / 2;
    path.AddBezier((float)x, (float)cy, (float)mid,
                   (float)(cy + (up ? -amp : amp)), (float)mid,
                   (float)(cy + (up ? -amp : amp)), (float)nx, (float)cy);
    x = nx; up = !up;
  }
  Gdiplus::Pen pen(GpColor(c, alpha), (float)std::max(1, S(2)));
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  sg.g->DrawPath(&pen, &path);
  if (MaskActive(dc) && g_maskGraphics) {
    Gdiplus::Pen mp(Gdiplus::Color(255,255,255,255),
                    (float)std::max(1, S(2)));
    mp.SetStartCap(Gdiplus::LineCapRound);
    mp.SetEndCap(Gdiplus::LineCapRound);
    g_maskGraphics->DrawPath(&mp, &path);
  }
}
void PaintScallopBadge(HDC dc, RECT r, COLORREF fill, int alpha = 255) {
  if (r.right <= r.left || r.bottom <= r.top) return;
  ShapeGraphics sg(dc);
  if (!sg) { SquircleAlphaC(dc, r, S(14), fill, alpha); return; }
  float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f;
  float rx = (r.right - r.left) / 2.0f, ry = (r.bottom - r.top) / 2.0f;
  const int lobes = 12;
  std::vector<Gdiplus::PointF> pts;
  for (int i = 0; i < lobes * 4; ++i) {
    double a = i * 3.141592653589793 / (lobes * 2);
    double wave = 0.94 + 0.06 * std::cos(a * lobes);
    pts.push_back(Gdiplus::PointF(cx + (float)(std::cos(a) * rx * wave),
                                  cy + (float)(std::sin(a) * ry * wave)));
  }
  Gdiplus::GraphicsPath path;
  path.AddClosedCurve(pts.data(), (INT)pts.size(), 0.35f);
  Gdiplus::SolidBrush brush(GpColor(fill, alpha));
  sg.g->FillPath(&brush, &path);
  MaskFillRect(dc, r, alpha, std::min(r.right-r.left, r.bottom-r.top)/2);
}
void PaintOrganicBlob(HDC dc, RECT r, COLORREF fill, int alpha) {
  ShapeGraphics sg(dc);
  if (!sg) return;
  float x=(float)r.left,y=(float)r.top,w=(float)(r.right-r.left),h=(float)(r.bottom-r.top);
  Gdiplus::GraphicsPath path;
  path.StartFigure();
  path.AddBezier(x+w*0.28f,y, x+w*0.62f,y-h*0.08f, x+w*1.02f,y+h*0.18f, x+w*0.94f,y+h*0.52f);
  path.AddBezier(x+w*0.94f,y+h*0.52f, x+w*0.88f,y+h*0.88f, x+w*0.58f,y+h*1.04f, x+w*0.30f,y+h*0.94f);
  path.AddBezier(x+w*0.30f,y+h*0.94f, x+w*0.02f,y+h*0.84f, x-w*0.06f,y+h*0.48f, x+w*0.06f,y+h*0.24f);
  path.AddBezier(x+w*0.06f,y+h*0.24f, x+w*0.12f,y+h*0.04f, x+w*0.18f,y, x+w*0.28f,y);
  path.CloseFigure();
  Gdiplus::SolidBrush brush(GpColor(fill, alpha));
  sg.g->FillPath(&brush, &path);
  MaskFillRect(dc, r, alpha, std::min(r.right-r.left, r.bottom-r.top)/2);
}
// Ombra morbida a strati alpha (niente blur costoso / niente rettangolo
// duro offset come prima): pochi strati, solo su menu/pannelli/card.
void SoftShadow(HDC dc, RECT r, int radius, int blur = -1,
                int offsetY = -1, int alpha = -1) {
  // Impostazioni (3.4.0): card/pulsanti/interruttori senza ombre a
  // strati. Erano decine di path GDI+ alpha a ogni repaint/scroll e
  // rendevano la pagina lentissima su GPU software; bordo+superficie
  // bastano e restano moderni.
  if (g_settingsFastPaint || g_fastSurfacePaint) return;
  // 3.3.1: ombra sottile stile Chrome, mai blob. Blur/offset/alpha
  // richiesti dai call-site vengono clampati: max ~10px di alone,
  // max 3px di caduta, alpha totale bassa. Senza GDI+ niente ombra
  // (il fallback alpha-ignorata era il blob nero della 3.3.0).
  if (!EnsureGdiplus()) return;
  if (blur < 0) blur = S(8);
  if (offsetY < 0) offsetY = S(2);
  if (alpha < 0) alpha = g_pal.light ? 30 : 42;
  blur = std::min(blur, S(10));
  offsetY = std::min(offsetY, S(3));
  alpha = std::min(alpha, g_pal.light ? 34 : 48);
  int steps = 2;  // 4.1.3: due strati bastano, meno path alpha
  for (int i = steps; i >= 1; --i) {
    int grow = std::max(1, blur * i / steps);
    RECT sr = r;
    InflateRect(&sr, grow, grow);
    OffsetRect(&sr, 0, offsetY);
    // Strati esterni quasi invisibili, interni appena percettibili:
    // cumulativo al bordo ~alpha/3, non nero pieno.
    double t = 1.0 - (double)(i - 1) / steps;  // 1 .. 0.25
    int a = std::max(1, (int)std::lround(alpha * 0.16 * t));
    RoundRectAlphaC(dc, sr, radius + grow, RGB(0, 0, 0), a);
  }
}
void CircleAlphaC(HDC dc, RECT r, COLORREF fill, int alpha,
                  COLORREF border = CLR_INVALID, int borderW = 1) {
  if (r.right <= r.left || r.bottom <= r.top) return;
  MaskEllipse(dc, r, alpha);
  if (border != CLR_INVALID) MaskEllipse(dc, r, 255, borderW);
  ShapeGraphics sg(dc);
  if (!sg) {
    HGDIOBJ oldB = SelectObject(
        dc, alpha >= 250 ? (HGDIOBJ)BrushC(fill)
                         : GetStockObject(NULL_BRUSH));
    HGDIOBJ oldP = SelectObject(
        dc, border == CLR_INVALID ? GetStockObject(NULL_PEN)
                                  : PenC(border, borderW));
    Ellipse(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    return;
  }
  Gdiplus::RectF rf((float)r.left, (float)r.top,
                    (float)(r.right - r.left),
                    (float)(r.bottom - r.top));
  Gdiplus::SolidBrush brush(GpColor(fill, alpha));
  sg.g->FillEllipse(&brush, rf);
  if (border != CLR_INVALID) {
    float bw = std::max(1.0f, (float)borderW);
    Gdiplus::RectF inner = rf;
    inner.Inflate(-bw / 2.0f, -bw / 2.0f);
    Gdiplus::Pen pen(GpColor(border), bw);
    sg.g->DrawEllipse(&pen, inner);
  }
}
void CircleC(HDC dc, RECT r, COLORREF fill, COLORREF border = CLR_INVALID,
             int borderW = 1) {
  CircleAlphaC(dc, r, fill, HoverAlphaFor(r, fill), border, borderW);
}
void LineC(HDC dc, int x1, int y1, int x2, int y2, COLORREF c, int w = 2) {
  MaskLine(dc, x1, y1, x2, y2, std::max(1, S(w)));
  ShapeGraphics sg(dc);
  float width = (float)std::max(1, S(w));
  if (!sg) {
    HGDIOBJ old = SelectObject(dc, PenC(c, (int)width));
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
    SelectObject(dc, old);
    return;
  }
  // Cap tondi: le icone vettoriali smettono di sembrare incise a pixel.
  Gdiplus::Pen pen(GpColor(c), width);
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  sg.g->DrawLine(&pen, (float)x1, (float)y1, (float)x2, (float)y2);
}
void ArcC(HDC dc, RECT r, float startDeg, float sweepDeg, COLORREF c,
          int w = 2) {
  MaskArc(dc, r, startDeg, sweepDeg, std::max(1, S(w)));
  ShapeGraphics sg(dc);
  float width = (float)std::max(1, S(w));
  if (!sg) {
    // Fallback GDI: arco vero, icona mai vuota.
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    int rx = std::max(1, (int)(r.right - r.left) / 2);
    int ry = std::max(1, (int)(r.bottom - r.top) / 2);
    auto pt = [&](float deg) {
      double a = deg * 3.14159265 / 180.0;
      return POINT{cx + (int)std::lround(std::cos(a) * rx),
                   cy + (int)std::lround(std::sin(a) * ry)};
    };
    POINT p1 = pt(startDeg), p2 = pt(startDeg + sweepDeg);
    HGDIOBJ oldP = SelectObject(dc, PenC(c, (int)width));
    HGDIOBJ oldB = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Arc(dc, r.left, r.top, r.right, r.bottom, p1.x, p1.y, p2.x, p2.y);
    SelectObject(dc, oldP);
    SelectObject(dc, oldB);
    return;
  }
  Gdiplus::Pen pen(GpColor(c), width);
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  sg.g->DrawArc(&pen, (float)r.left, (float)r.top,
                (float)(r.right - r.left), (float)(r.bottom - r.top),
                startDeg, sweepDeg);
}
void EllipseOutlineC(HDC dc, RECT r, COLORREF c, int w = 1) {
  MaskEllipse(dc, r, 255, std::max(1, S(w)));
  ShapeGraphics sg(dc);
  float width = (float)std::max(1, S(w));
  if (!sg) {
    HGDIOBJ oldP = SelectObject(dc, PenC(c, (int)width));
    HGDIOBJ oldB = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, oldP);
    SelectObject(dc, oldB);
    return;
  }
  Gdiplus::Pen pen(GpColor(c), width);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  Gdiplus::RectF rf((float)r.left, (float)r.top,
                    (float)(r.right - r.left),
                    (float)(r.bottom - r.top));
  rf.Inflate(-width / 2.0f, -width / 2.0f);
  sg.g->DrawEllipse(&pen, rf);
}
// Allineamento ottico testo (4.1.0). Causa radice del feedback
// "testo tutto messo male": Poppins ha metriche verticali enormi
// (ascender 1.05em, descender 0.35em, winAscent/Descent 1.135/0.627em),
// quindi la line-box GDI e' ~1.5-1.76em. DrawText DT_VCENTER centra
// quella line-box, non il corpo visibile: in rect bassi (24-38px)
// il testo veniva tagliato o sembrava spostato, e DT_TOP lasciava
// troppo vuoto sopra le maiuscole (internal leading). Qui correggiamo
// una volta sola per TUTTI i call-site: rect espanso alla line-box
// reale se troppo basso + shift ottico proporzionale all'em.
TEXTMETRICW FontMetricsFor(HDC dc, int px, int weight) {
  auto& cache = g_fontMetricsCache;
  auto key = std::make_pair(S(px), weight);
  auto it = cache.find(key);
  if (it != cache.end()) return it->second;
  HGDIOBJ old = SelectObject(dc, Font(px, weight));
  TEXTMETRICW tm{};
  GetTextMetricsW(dc, &tm);
  SelectObject(dc, old);
  cache[key] = tm;
  return tm;
}
RECT OpticalTextRect(HDC dc, RECT r, int px, int weight, UINT flags) {
  TEXTMETRICW tm = FontMetricsFor(dc, px, weight);
  int em = std::max(1, S(px));
  if ((flags & DT_SINGLELINE) && (flags & DT_VCENTER)) {
    int h = r.bottom - r.top;
    if (h < tm.tmHeight) {
      int grow = tm.tmHeight - h;
      r.top -= grow / 2;
      r.bottom += grow - grow / 2;
    }
    // 4.1.0 feedback reale: testo troppo appiccicato sopra. La
    // correzione 4.1.0 alzava ancora di 0.05em; ora baseline ottica
    // piu' bassa di 0.09em (delta visibile ~0.14em) in ogni rect.
    int shift = std::max(1, (int)std::lround(em * 0.09));
    r.top += shift; r.bottom += shift;
  } else if (flags & DT_WORDBREAK) {
    // DT_TOP: compensa internal leading cosi' il padding dichiarato
    // dai call-site e' quello visibile sopra le maiuscole.
    int shift = std::min((int)tm.tmInternalLeading / 2,
                         (int)std::lround(em * 0.08));
    r.top -= shift; r.bottom -= shift;
  }
  return r;
}
void DrawTextOptical(HDC dc, const std::wstring& text, RECT r, COLORREF c,
                     int px, int weight, UINT flags) {
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, c);
  HGDIOBJ old = SelectObject(dc, Font(px, weight));
  RECT rr = OpticalTextRect(dc, r, px, weight, flags);
  DrawTextW(dc, text.c_str(), -1, &rr, flags);
  SelectObject(dc, old);
  if (MaskActive(dc)) {
    // Copertura glifi opaca nella mask (stesso rect ottico/font):
    // testo mai traslucido/ghost sopra acrylic.
    SetBkMode(g_maskDc, TRANSPARENT);
    SetTextColor(g_maskDc, RGB(255,255,255));
    HGDIOBJ mold = SelectObject(g_maskDc, Font(px, weight));
    RECT mr = rr;
    DrawTextW(g_maskDc, text.c_str(), -1, &mr, flags);
    SelectObject(g_maskDc, mold);
  }
}
void TextC(HDC dc, const std::wstring& text, RECT r, COLORREF c, int px,
           int weight = FW_NORMAL, UINT flags = DT_LEFT | DT_VCENTER |
                                                 DT_SINGLELINE |
                                                 DT_END_ELLIPSIS) {
  DrawTextOptical(dc, TrW(text), r, c, px, weight, flags);
}
void TextC(HDC dc, const wchar_t* text, RECT r, COLORREF c, int px,
           int weight = FW_NORMAL, UINT flags = DT_LEFT | DT_VCENTER |
                                                 DT_SINGLELINE |
                                                 DT_END_ELLIPSIS) {
  DrawTextOptical(dc, TrW(std::wstring(text)), r, c, px, weight, flags);
}
// Testo NON tradotto: nomi/descrizioni risultati Web Store (3.2.1).
void TextRaw(HDC dc, const std::wstring& text, RECT r, COLORREF c, int px,
             int weight = FW_NORMAL,
             UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                          DT_END_ELLIPSIS) {
  DrawTextOptical(dc, text, r, c, px, weight, flags);
}
int TextWidth(HDC dc, const std::wstring& text, int px, int weight) {
  const std::wstring& shown = TrW(text);
  HGDIOBJ old = SelectObject(dc, Font(px, weight));
  SIZE sz{};
  GetTextExtentPoint32W(dc, shown.c_str(), (int)shown.size(), &sz);
  SelectObject(dc, old);
  return sz.cx;
}
void PolygonC(HDC dc, const POINT* pts, int n, COLORREF fill) {
  if (n < 2) return;
  MaskPolygon(dc, pts, n);
  ShapeGraphics sg(dc);
  if (!sg) {
    HGDIOBJ oldB = SelectObject(dc, BrushC(fill));
    HGDIOBJ oldP = SelectObject(dc, PenC(fill, 1));
    Polygon(dc, pts, n);
    SelectObject(dc, oldB);
    SelectObject(dc, oldP);
    return;
  }
  std::vector<Gdiplus::PointF> gp;
  gp.reserve((size_t)n);
  for (int i = 0; i < n; ++i)
    gp.push_back(Gdiplus::PointF((float)pts[i].x, (float)pts[i].y));
  Gdiplus::GraphicsPath path;
  path.AddPolygon(gp.data(), n);
  Gdiplus::SolidBrush brush(GpColor(fill));
  sg.g->FillPath(&brush, &path);
  Gdiplus::Pen pen(GpColor(fill), 1.0f);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  sg.g->DrawPath(&pen, &path);
}
// Icone vettoriali semplici (niente emoji, niente font icone).
void IconBack(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, a = S(8);
  LineC(dc, cx + a, cy, cx - a, cy, c, 2);
  LineC(dc, cx - a, cy, cx - a + S(6), cy - S(6), c, 2);
  LineC(dc, cx - a, cy, cx - a + S(6), cy + S(6), c, 2);
}
void IconForward(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, a = S(8);
  LineC(dc, cx - a, cy, cx + a, cy, c, 2);
  LineC(dc, cx + a, cy, cx + a - S(6), cy - S(6), c, 2);
  LineC(dc, cx + a, cy, cx + a - S(6), cy + S(6), c, 2);
}
void IconReload(HDC dc, RECT r, COLORREF c, double angleDeg = 0) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, rad = S(8);
  double a0 = (45 + angleDeg) * 3.14159265 / 180.0;
  ArcC(dc, RECT{cx - rad, cy - rad, cx + rad, cy + rad},
       (float)(-45 - angleDeg), -285.0f, c, 2);
  int ex = cx + (int)(std::cos(a0) * rad);
  int ey = cy - (int)(std::sin(a0) * rad);
  POINT pts[] = {{ex, ey - S(5)}, {ex + S(5), ey + S(2)}, {ex - S(4), ey + S(2)}};
  PolygonC(dc, pts, 3, c);
}
void IconHome(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  POINT roof[] = {{cx - S(8), cy}, {cx, cy - S(8)}, {cx + S(8), cy}};
  LineC(dc, roof[0].x, roof[0].y, roof[1].x, roof[1].y, c, 2);
  LineC(dc, roof[1].x, roof[1].y, roof[2].x, roof[2].y, c, 2);
  RECT body{cx - S(6), cy, cx + S(6), cy + S(8)};
  RoundRectC(dc, body, S(2), c);
}
void IconLock(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  ArcC(dc, RECT{cx - S(4), cy - S(8), cx + S(4), cy + S(2)}, 180, 180, c, 2);
  RoundRectC(dc, RECT{cx - S(6), cy - S(3), cx + S(6), cy + S(7)}, S(3), c);
}
void IconTune(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  const int ys[3] = {cy - S(6), cy, cy + S(6)};
  const int knob[3] = {cx + S(3), cx - S(4), cx + S(2)};
  for (int i = 0; i < 3; ++i) {
    LineC(dc, cx - S(8), ys[i], cx + S(8), ys[i], c, 2);
    CircleC(dc, RECT{knob[i] - S(3), ys[i] - S(3), knob[i] + S(3),
                     ys[i] + S(3)}, c);
  }
}
void IconStar(HDC dc, RECT r, COLORREF c, bool filled, double scale = 1) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  double rad = S(9) * scale;
  POINT pts[10];
  for (int i = 0; i < 10; ++i) {
    double ang = -3.14159265 / 2 + i * 3.14159265 / 5;
    double rr = (i % 2 == 0) ? rad : rad * 0.45;
    pts[i] = {cx + (int)(std::cos(ang) * rr),
              cy + (int)(std::sin(ang) * rr)};
  }
  if (filled) {
    PolygonC(dc, pts, 10, c);
  } else {
    for (int i = 0; i < 10; ++i)
      LineC(dc, pts[i].x, pts[i].y, pts[(i + 1) % 10].x,
            pts[(i + 1) % 10].y, c, 2);
  }
}
void IconShield(HDC dc, RECT r, COLORREF c, double scale = 1) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  int w = (int)(S(9) * scale), h = (int)(S(10) * scale);
  POINT pts[] = {{cx, cy - h}, {cx + w, cy - h + S(3)}, {cx + w, cy + S(1)},
                 {cx, cy + h}, {cx - w, cy + S(1)}, {cx - w, cy - h + S(3)}};
  PolygonC(dc, pts, 6, c);
  // Segno di spunta ritagliato col colore toolbar/pannello a cura chiamante:
  // qui disegnato in bianco/nero secondo luminanza approssimata.
  COLORREF check = RGB(255, 255, 255);
  LineC(dc, cx - S(4), cy, cx - S(1), cy + S(3), check, 2);
  LineC(dc, cx - S(1), cy + S(3), cx + S(4), cy - S(3), check, 2);
}
void IconHistory(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, rad = S(9);
  EllipseOutlineC(dc, RECT{cx - rad, cy - rad, cx + rad, cy + rad}, c, 2);
  LineC(dc, cx, cy, cx, cy - S(6), c, 2);
  LineC(dc, cx, cy, cx + S(4), cy + S(2), c, 2);
}
void IconBookmark(HDC dc, RECT r, COLORREF c, bool filled) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  POINT pts[] = {{cx - S(5), cy - S(8)}, {cx + S(5), cy - S(8)},
                 {cx + S(5), cy + S(8)}, {cx, cy + S(4)},
                 {cx - S(5), cy + S(8)}};
  if (filled) PolygonC(dc, pts, 5, c);
  else
    for (int i = 0; i < 5; ++i)
      LineC(dc, pts[i].x, pts[i].y, pts[(i + 1) % 5].x,
            pts[(i + 1) % 5].y, c, 2);
}
void IconMenu(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  for (int i = -1; i <= 1; ++i)
    CircleC(dc, RECT{cx - S(2), cy + i * S(6) - S(2), cx + S(2),
                     cy + i * S(6) + S(2)}, c);
}
void IconSearch(HDC dc, RECT r, COLORREF c) {
  // Proporzionata al rettangolo (3.3.0: raggio fisso 6px = minuscola
  // nella barra Nuova scheda). Cerchio ~2/3 del box + manico.
  int box = std::min(r.right - r.left, r.bottom - r.top);
  int rad = std::min(S(10), std::max(S(5), box * 34 / 100));
  int cx = (r.left + r.right) / 2 - rad / 4;
  int cy = (r.top + r.bottom) / 2 - rad / 4;
  EllipseOutlineC(dc, RECT{cx - rad, cy - rad, cx + rad, cy + rad}, c, 2);
  int d = (int)std::lround(rad * 0.72);
  LineC(dc, cx + d, cy + d, cx + rad + S(4), cy + rad + S(4), c, 2);
}
void IconGlobe(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  int box = std::min(r.right - r.left, r.bottom - r.top);
  int rad = std::min(S(11), std::max(S(6), box / 2 - S(2)));
  int w = rad >= S(14) ? 2 : 1;
  EllipseOutlineC(dc, RECT{cx - rad, cy - rad, cx + rad, cy + rad}, c, w + 1);
  EllipseOutlineC(dc, RECT{cx - rad / 2, cy - rad, cx + rad / 2, cy + rad}, c, w);
  int chord = (int)std::lround(rad * 0.87);
  LineC(dc, cx - chord, cy - rad / 2, cx + chord, cy - rad / 2, c, w);
  LineC(dc, cx - rad, cy, cx + rad, cy, c, w);
  LineC(dc, cx - chord, cy + rad / 2, cx + chord, cy + rad / 2, c, w);
}
void IconGear(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  for (int i = 0; i < 8; ++i) {
    double a = i * 3.14159265 / 4;
    LineC(dc, cx + (int)(std::cos(a) * S(5)), cy + (int)(std::sin(a) * S(5)),
          cx + (int)(std::cos(a) * S(8)), cy + (int)(std::sin(a) * S(8)), c,
          2);
  }
  CircleC(dc, RECT{cx - S(5), cy - S(5), cx + S(5), cy + S(5)}, c);
  CircleC(dc, RECT{cx - S(2), cy - S(2), cx + S(2), cy + S(2)},
          g_pal.tabActive);
}
void IconPencil(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  LineC(dc, cx - S(6), cy + S(6), cx + S(4), cy - S(4), c, 2);
  LineC(dc, cx + S(4), cy - S(4), cx + S(7), cy - S(1), c, 2);
  LineC(dc, cx - S(6), cy + S(6), cx - S(7), cy + S(3), c, 2);
}
void IconBug(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  // Corpo + testa + zampe/antenna: icona vettoriale, niente emoji.
  CircleC(dc, RECT{cx - S(6), cy - S(4), cx + S(6), cy + S(8)}, c);
  CircleC(dc, RECT{cx - S(4), cy - S(9), cx + S(4), cy - S(3)}, c);
  LineC(dc, cx - S(6), cy - S(2), cx - S(10), cy - S(5), c, 2);
  LineC(dc, cx + S(6), cy - S(2), cx + S(10), cy - S(5), c, 2);
  LineC(dc, cx - S(6), cy + S(3), cx - S(10), cy + S(3), c, 2);
  LineC(dc, cx + S(6), cy + S(3), cx + S(10), cy + S(3), c, 2);
  LineC(dc, cx - S(5), cy + S(7), cx - S(9), cy + S(10), c, 2);
  LineC(dc, cx + S(5), cy + S(7), cx + S(9), cy + S(10), c, 2);
  LineC(dc, cx, cy - S(3), cx, cy + S(8), g_pal.panel, 1);
}
void DrawSwitch(HDC dc, RECT r, bool on, bool enabled = true) {
  COLORREF track = on ? AccentColor() : g_pal.surfaceContainerHighest;
  if (!enabled) track = g_pal.hover;
  SquircleAlphaC(dc, r, (r.bottom - r.top) / 2, track, 255,
                 on ? track : g_pal.outlineVariant, 1);
  int d = (r.bottom - r.top) - (on ? S(4) : S(10));
  int x = on ? r.right - d - S(2) : r.left + S(5);
  RECT knob{x, r.top + ((r.bottom-r.top)-d)/2, x + d,
            r.top + ((r.bottom-r.top)+d)/2};
  CircleC(dc, knob, on ? ContrastText(AccentColor()) : g_pal.muted);
  if (on) {
    int cx=(knob.left+knob.right)/2, cy=(knob.top+knob.bottom)/2;
    LineC(dc,cx-S(4),cy,cx-S(1),cy+S(3),AccentColor(),2);
    LineC(dc,cx-S(1),cy+S(3),cx+S(5),cy-S(4),AccentColor(),2);
  }
}
void DrawCheckbox(HDC dc, RECT r, bool on) {
  SquircleAlphaC(dc, r, S(7), on ? AccentColor() : g_pal.surfaceContainerHighest, 255, on ? AccentColor() : g_pal.outlineVariant, 1);
  if (on) {
    COLORREF c = g_pal.light ? RGB(255, 255, 255) : RGB(0x20, 0x21, 0x24);
    LineC(dc, r.left + S(3), (r.top + r.bottom) / 2,
          r.left + S(6), r.bottom - S(4), c, 2);
    LineC(dc, r.left + S(6), r.bottom - S(4), r.right - S(3),
          r.top + S(3), c, 2);
  }
}
void DrawRadio(HDC dc, RECT r, bool on) {
  CircleC(dc, r, g_pal.input, on ? g_pal.accent : g_pal.border, S(2));
  if (on) {
    int inset = S(4);
    CircleC(dc, RECT{r.left + inset, r.top + inset, r.right - inset,
                     r.bottom - inset}, g_pal.accent);
  }
}
bool HitHovered(const std::string& id, int64_t data = 0) {
  return g_hoverId == id && g_hoverData == data;
}
bool g_buildHits = true;
RECT g_paintDirty{0, 0, 100000, 100000};
void AddHit(std::vector<Hit>& hits, RECT r, const std::string& id,
            int64_t data = 0, const wchar_t* tip = nullptr) {
  // Paint parziale (hover/menu): gli hit restano quelli dell'ultimo
  // paint completo, niente ricostruzione/allocazioni a ogni frame.
  if (!g_buildHits) return;
  hits.push_back({r, id, data, tip});
}
const Hit* FindHit(const std::vector<Hit>& hits, POINT p) {
  for (int i = (int)hits.size() - 1; i >= 0; --i)
    if (RectContains(hits[(size_t)i].r, p)) return &hits[(size_t)i];
  return nullptr;
}
// Hit deterministici menu/pannelli (3.0.5): calcolati dalla geometria
// corrente, indipendenti da paint parziali/resize/DPI. Prima le voci
// erano aggiunte solo in paint quasi completo: menu visibile, voci morte.
struct MenuEntry { const char* id; const wchar_t* label; const wchar_t* sc; };
const MenuEntry kMenuLeft[] = {
    {"menu-newtab", L"Nuova scheda", L"Ctrl+T"},
    {"menu-incognito", L"Nuova scheda incognito", L"Ctrl+Shift+N"},
    {"menu-reopen", L"Riapri scheda chiusa", L"Ctrl+Shift+T"},
    {"menu-duplicate", L"Duplica scheda", L""},
    {"menu-profile", L"Profili e account", L"Ctrl+Shift+M"},
    {"", L"", L""},
    {"menu-find", L"Trova in pagina", L"Ctrl+F"},
    {"menu-print", L"Stampa", L"Ctrl+P"},
    {"menu-savepdf", L"Salva come PDF", L"Ctrl+S"},
    {"menu-savepage", L"Salva pagina (HTML)", L""},
    {"menu-screenshot", L"Screenshot pagina", L""},
    {"menu-reader", L"Modalità lettura", L""},
    {"menu-translate", L"Traduci pagina", L""},
    {"menu-pip", L"Video in miniatura (PiP)", L""},
};
const MenuEntry kMenuRight[] = {
    {"menu-downloads", L"Download", L"Ctrl+J"},
    {"menu-history", L"Cronologia", L"Ctrl+H"},
    {"menu-bookmarks", L"Preferiti", L"Ctrl+Shift+O"},
    {"menu-bookmarksbar", L"Barra dei preferiti", L"Ctrl+Shift+B"},
    {"", L"", L""},
    {"menu-split", L"Dividi schermo", L""},
    {"menu-fullscreen", L"Schermo intero", L"F11"},
    {"menu-devtools", L"Strumenti sviluppatore", L"F12"},
    {"menu-copyurl", L"Copia indirizzo", L""},
    {"menu-viewsource", L"Visualizza sorgente", L""},
    {"", L"", L""},
    {"menu-shields", L"Shields (adblocker)", L""},
    {"menu-extensions", L"Estensioni", L""},
    {"menu-settings", L"Impostazioni", L""},
    {"menu-about", L"Informazioni su FraBrowser", L""},
};
RECT MenuEntryRect(RECT mr, int col, int index, const MenuEntry* entries) {
  int y = mr.top + S(52);
  for (int i = 0; i < index; ++i)
    y += entries[i].id[0] ? DensityPx(38) : S(12);
  int colW = (mr.right - mr.left) / 2;
  int left = mr.left + col * colW + S(4);
  int h = entries[index].id[0] ? DensityPx(38) : S(12);
  return RECT{left, y, left + colW - S(8), y + h};
}
const MenuEntry kTabMenu[] = {
    {"tabmenu-duplicate", L"Duplica scheda", L""},
    {"tabmenu-pin", L"Fissa / sblocca scheda", L""},
    {"tabmenu-mute", L"Silenzia / riattiva audio", L""},
    {"tabmenu-group", L"Cambia colore gruppo", L""},
    {"tabmenu-split", L"Dividi con scheda attiva", L""},
    {"", L"", L""},
    {"tabmenu-close-others", L"Chiudi le altre schede", L""},
    {"tabmenu-close-right", L"Chiudi schede a destra", L""},
    {"tabmenu-close", L"Chiudi scheda", L"Ctrl+W"},
};
bool ResolveOverlayHit(POINT p, Hit& out) {
  if (g_modalOpen) {
    RECT mr = ModalRect();
    if (!RectContains(mr, p)) return false;
    if (RectContains(CloseButtonRect(mr), p)) {
      out = {CloseButtonRect(mr), "modal-close", 0, L"Chiudi"};
      return true;
    }
    RECT primary = ModalPrimaryRect();
    if (RectContains(primary, p)) {
      out = {primary, "modal-primary", 0, nullptr};
      return true;
    }
    if (g_modalKind != ModalKind::RecoveryCode) {
      RECT cancel = ModalCancelRect();
      if (RectContains(cancel, p)) {
        out = {cancel, "modal-cancel", 0, nullptr};
        return true;
      }
    }
    if ((g_modalKind == ModalKind::EditProfile ||
         g_modalKind == ModalKind::ChangePassword) &&
        RectContains(ModalExtraRect(), p)) {
      out = {ModalExtraRect(),
             g_modalKind == ModalKind::EditProfile
                 ? "modal-delete-profile"
                 : "modal-remove-account",
             0, nullptr};
      return true;
    }
    if (g_modalKind == ModalKind::UnlockProfile ||
        g_modalKind == ModalKind::ChangePassword) {
      int top = g_modalKind == ModalKind::UnlockProfile ? 218 : 378;
      RECT toggle{mr.left + S(24), mr.top + S(top), mr.right - S(24),
                  mr.top + S(top + 36)};
      if (RectContains(toggle, p)) {
        out = {toggle, "modal-toggle-recovery", 0, nullptr};
        return true;
      }
    }
    if (g_modalKind == ModalKind::RecoveryCode) {
      RECT copy{mr.left + S(24), mr.top + S(216), mr.right - S(24),
                mr.top + S(256)};
      if (RectContains(copy, p)) {
        out = {copy, "modal-copy-recovery", 0, nullptr};
        return true;
      }
    }
    if (g_modalKind == ModalKind::CreateProfile ||
        g_modalKind == ModalKind::EditProfile) {
      for (int i = 0; i < 8; ++i) {
        RECT sw{mr.left + S(24) + i * S(48), mr.top + S(248),
                mr.left + S(24) + i * S(48) + S(38), mr.top + S(286)};
        if (RectContains(sw, p)) {
          out = {sw, "modal-color", i, nullptr};
          return true;
        }
      }
    }
    if (g_modalKind == ModalKind::BugReport) {
      ReportLayout rl = GetReportLayout();
      if (RectContains(rl.copyButton, p)) {
        out = {rl.copyButton, "report-copy", 0, nullptr};
        return true;
      }
      if (RectContains(rl.saveButton, p)) {
        out = {rl.saveButton, "report-save", 0, nullptr};
        return true;
      }
      if (RectContains(rl.logRow, p)) {
        out = {rl.logRow, "report-log", 0, nullptr};
        return true;
      }
      if (RectContains(rl.typeField, p)) {
        out = {rl.typeField, "report-type", 0, nullptr};
        return true;
      }
      if (RectContains(rl.titleField, p)) {
        out = {rl.titleField, "report-field", 0, nullptr};
        return true;
      }
      if (RectContains(rl.descField, p)) {
        out = {rl.descField, "report-field", 1, nullptr};
        return true;
      }
      return false;
    }
    for (int i = 0; i < 4; ++i) {
      RECT field = ModalFieldRect(i);
      if ((g_modalKind == ModalKind::CreateProfile ||
           g_modalKind == ModalKind::EditProfile) && i == 1)
        field.right = field.left + S(180);
      if (RectContains(field, p)) {
        out = {field, "modal-field", i, nullptr};
        return true;
      }
    }
    return false;
  }
  // Toast sopra pannelli/menu/Personalizza, sotto solo la modale
  // (stesso ordine del paint). Hit deterministico: prima OK esisteva
  // solo negli hit da paint completo, su pagina web/Nuova scheda il
  // click cadeva su Personalizza sotto e lo apriva/chiudeva.
  if (g_toastAnim > 0.001) {
    p.x -= (int)std::lround((1 - EaseSpring(g_toastAnim)) * S(42));
    RECT tr = ToastRect();
    if (RectContains(tr, p)) {
      if (RectContains(CloseButtonRect(tr), p)) {
        out = {CloseButtonRect(tr), "toast-close", 0, L"Chiudi"};
        return true;
      }
      if (RectContains(ToastPrimaryRect(), p)) {
        out = {ToastPrimaryRect(),
               g_toastIsUpdate ? "toast-open" : "toast-later", 0, nullptr};
        return true;
      }
      if (g_toastIsUpdate && RectContains(ToastSecondaryRect(), p)) {
        out = {ToastSecondaryRect(), "toast-later", 0, nullptr};
        return true;
      }
      // Corpo toast: ingoia il click, niente elementi dietro. Per i
      // toast informativi chiude come OK.
      out = {tr, g_toastIsUpdate ? "toast-body" : "toast-later", 0,
             nullptr};
      return true;
    }
  }
  if (g_customizeAnim > 0.001) {
    p.y -= (int)std::lround((1 - EaseSpring(g_customizeAnim)) * S(28));
    RECT cr = CustomizeRect();
    if (RectContains(cr, p)) {
      if (RectContains(CloseButtonRect(cr), p)) {
        out = {CloseButtonRect(cr), "customize-close", 0, L"Chiudi"};
        return true;
      }
      RECT greeting{cr.left, cr.top + S(48), cr.right, cr.top + S(92)};
      RECT shortcuts{cr.left, cr.top + S(92), cr.right, cr.top + S(136)};
      if (RectContains(greeting, p)) {
        out = {greeting, "nt-pref-greeting", 0, nullptr};
        return true;
      }
      if (RectContains(shortcuts, p)) {
        out = {shortcuts, "nt-pref-shortcuts", 0, nullptr};
        return true;
      }
      out = {cr, "customize-body", 0, nullptr};
      return true;
    }
  }
  if (g_tabMenuOpen) {
    p.y += fbperf::SlideOffset(g_tabMenuAnim, S(16));
    RECT mr = TabMenuRect();
    if (RectContains(mr, p)) {
      if (RectContains(CloseButtonRect(mr), p)) {
        out = {CloseButtonRect(mr), "tabmenu-close-menu", 0, L"Chiudi"};
        return true;
      }
      int y = mr.top + S(52);
      for (auto& e : kTabMenu) {
        int h = e.id[0] ? DensityPx(42) : S(12);
        RECT r{mr.left + S(4), y, mr.right - S(4), y + h};
        if (e.id[0] && RectContains(r, p)) {
          out = {r, e.id, g_tabMenuTabId, nullptr};
          return true;
        }
        y += h;
      }
      return false;
    }
  }
  if (g_findOpen) {
    p.y += fbperf::SlideOffset(g_findAnim, S(18));
    RECT fr = FindRect();
    if (RectContains(fr, p)) {
      RECT prev{fr.right - S(132), fr.top + S(6), fr.right - S(100), fr.bottom - S(6)};
      RECT next{fr.right - S(96), fr.top + S(6), fr.right - S(64), fr.bottom - S(6)};
      RECT close{fr.right - S(52), fr.top + S(6), fr.right - S(16), fr.bottom - S(6)};
      if (RectContains(prev, p)) { out = {prev, "find-prev", 0, L"Precedente"}; return true; }
      if (RectContains(next, p)) { out = {next, "find-next", 0, L"Successivo"}; return true; }
      if (RectContains(close, p)) { out = {close, "find-close", 0, L"Chiudi"}; return true; }
      out = {fr, "focus-find", 0, nullptr};
      return true;
    }
  }
  if (g_menuOpen) {
    // Paint menu spostato in alto durante slide: hit sulla voce
    // VISIBILE, non sul rect a riposo (voci morte a inizio anim).
    p.y += fbperf::SlideOffset(g_menuAnim, S(22));
    RECT mr = MenuRect();
    if (RectContains(mr, p)) {
      if (RectContains(CloseButtonRect(mr), p)) {
        out = {CloseButtonRect(mr), "menu-close", 0, L"Chiudi"};
        return true;
      }
      for (int i = 0; i < (int)(sizeof(kMenuLeft) / sizeof(kMenuLeft[0])); ++i) {
        if (!kMenuLeft[i].id[0]) continue;
        RECT r = MenuEntryRect(mr, 0, i, kMenuLeft);
        if (RectContains(r, p)) { out = {r, kMenuLeft[i].id, 0, nullptr}; return true; }
      }
      for (int i = 0; i < (int)(sizeof(kMenuRight) / sizeof(kMenuRight[0])); ++i) {
        if (!kMenuRight[i].id[0]) continue;
        RECT r = MenuEntryRect(mr, 1, i, kMenuRight);
        if (RectContains(r, p)) { out = {r, kMenuRight[i].id, 0, nullptr}; return true; }
      }
      RECT minus{mr.right - S(132), mr.bottom - S(44), mr.right - S(104), mr.bottom - S(16)};
      RECT plus{mr.right - S(52), mr.bottom - S(44), mr.right - S(24), mr.bottom - S(16)};
      if (RectContains(minus, p)) { out = {minus, "zoom-out", 0, L"Riduci"}; return true; }
      if (RectContains(plus, p)) { out = {plus, "zoom-in", 0, L"Aumenta"}; return true; }
      return false;
    }
  }
  if (g_panel != PanelKind::None) {
    p.x -= fbperf::SlideOffset(g_panelAnim, S(34));
    RECT pr = PanelRect();
    if (RectContains(pr, p)) {
      if (RectContains(CloseButtonRect(pr), p)) {
        out = {CloseButtonRect(pr), "panel-close", 0, L"Chiudi"};
        return true;
      }
      if (g_panel == PanelKind::History) {
        RECT clear{pr.right - S(162), pr.top + S(12), pr.right - S(62), pr.top + S(48)};
        if (RectContains(clear, p)) { out = {clear, "clear-history-panel", 0, nullptr}; return true; }
      }
      if (g_panel == PanelKind::History || g_panel == PanelKind::Bookmarks) {
        bool history = g_panel == PanelKind::History;
        const auto& items = history ? g_history : g_bookmarks;
        int top = pr.top + S(72), itemH = DensityPx(58);
        if (p.y >= top && !items.empty()) {
          int idx = (p.y - top + g_panelScroll) / itemH;
          if (idx >= 0 && idx < (int)items.size()) {
            int y = top + idx * itemH - g_panelScroll;
            RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
            if (!history) {
              RECT del{r.right - S(38), r.top + S(16), r.right - S(10), r.bottom - S(16)};
              if (RectContains(del, p)) { out = {del, "bookmark-delete", idx, L"Rimuovi"}; return true; }
            }
            out = {r, history ? "history-open" : "bookmark-open", idx, nullptr};
            return true;
          }
        }
        return false;
      }
      if (g_panel == PanelKind::Downloads) {
        RECT openDir{pr.right - S(186), pr.top + S(12), pr.right - S(62), pr.top + S(48)};
        if (RectContains(openDir, p)) { out = {openDir, "open-downloads", 0, nullptr}; return true; }
        int top = pr.top + S(72), itemH = DensityPx(76);
        std::vector<int> visible;
        for (size_t i = 0; i < g_downloads.size(); ++i)
          if (g_downloads[i].profile == ActiveWebProfileName())
            visible.push_back((int)i);
        if (p.y >= top && !visible.empty()) {
          int visibleIdx = (p.y - top + g_panelScroll) / itemH;
          if (visibleIdx >= 0 && visibleIdx < (int)visible.size()) {
            int idx = visible[(size_t)visibleIdx];
            int y = top + visibleIdx * itemH - g_panelScroll;
            RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
            struct Btn { int right; const char* id; };
            const Btn btns[] = {{16, "download-open"}, {76, "download-folder"},
                                {136, "download-toggle"}, {196, "download-cancel"}};
            for (auto& b : btns) {
              RECT br{r.right - S(b.right + 54), r.bottom - S(34),
                      r.right - S(b.right), r.bottom - S(6)};
              if (RectContains(br, p)) { out = {br, b.id, idx, nullptr}; return true; }
            }
            out = {r, "download-open", idx, nullptr};
            return true;
          }
        }
        return false;
      }
      if (g_panel == PanelKind::Profiles) {
        RECT create{pr.right - S(162), pr.top + S(12), pr.right - S(62),
                    pr.top + S(48)};
        if (RectContains(create, p)) {
          out = {create, "profile-create", 0, nullptr};
          return true;
        }
        int top = pr.top + S(146);
        int footerH = S(112);
        int itemH = DensityPx(64);
        int viewH = std::max(S(80), (int)(pr.bottom - footerH - top));
        if (p.y >= top && p.y < top + viewH && !g_profiles.empty()) {
          int idx = (p.y - top + g_panelScroll) / itemH;
          if (idx >= 0 && idx < (int)g_profiles.size()) {
            int y = top + idx * itemH - g_panelScroll;
            RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
            RECT edit{r.right - S(96), r.top + S(14), r.right - S(52),
                      r.bottom - S(14)};
            if (RectContains(edit, p)) {
              out = {edit, "profile-edit", idx, nullptr};
              return true;
            }
            const UserProfile& profile = g_profiles[(size_t)idx];
            if (!profile.webProfile.empty() &&
                profile.id != g_activeProfileId) {
              RECT del{r.right - S(46), r.top + S(14), r.right - S(8),
                       r.bottom - S(14)};
              if (RectContains(del, p)) {
                out = {del, "profile-delete", idx, nullptr};
                return true;
              }
            }
            out = {r, "profile-switch", idx, nullptr};
            return true;
          }
        }
        int fy = pr.bottom - footerH + S(10);
        RECT lock{pr.left + S(14), fy, pr.right - S(14), fy + S(40)};
        if (RectContains(lock, p)) {
          out = {lock, "profile-lock-or-account", 0, nullptr};
          return true;
        }
        RECT settings{pr.left + S(14), fy + S(48),
                      (pr.left + pr.right) / 2 - S(4), fy + S(88)};
        if (RectContains(settings, p)) {
          out = {settings, "profile-settings", 0, nullptr};
          return true;
        }
        RECT theme{(pr.left + pr.right) / 2 + S(4), fy + S(48),
                   pr.right - S(14), fy + S(88)};
        if (RectContains(theme, p)) {
          out = {theme, "profile-theme-settings", 0, nullptr};
          return true;
        }
        return false;
      }
      if (g_panel == PanelKind::Extensions) {
        ExtPanelGeom g = ExtPanelGeometry(pr);
        if (RectContains(g.searchEdit, p)) {
          out = {g.searchEdit, "focus-extsearch", 0, nullptr};
          return true;
        }
        if (RectContains(g.storeEdit, p)) {
          out = {g.storeEdit, "focus-extstore", 0, nullptr};
          return true;
        }
        if (RectContains(g.addFolder, p)) { out = {g.addFolder, "extension-add", 0, nullptr}; return true; }
        if (RectContains(g.searchBtn, p)) { out = {g.searchBtn, "extension-search", 0, nullptr}; return true; }
        if (RectContains(g.install, p)) { out = {g.install, "extension-install-store", 0, nullptr}; return true; }
        if (!g.storeId.empty() && RectContains(g.installPage, p)) {
          out = {g.installPage, "extension-install-page", 0, nullptr};
          return true;
        }
        if (g_extSearchFailed && g_extShowResults &&
            RectContains(g.openSearch, p)) {
          out = {g.openSearch, "extension-open-search", 0, nullptr};
          return true;
        }
        if (RectContains(g.tabResults, p)) { out = {g.tabResults, "extension-tab-results", 0, nullptr}; return true; }
        if (RectContains(g.tabInstalled, p)) { out = {g.tabInstalled, "extension-tab-installed", 0, nullptr}; return true; }
        if (RectContains(g.diagLog, p)) { out = {g.diagLog, "extension-diag-log", 0, nullptr}; return true; }
        if (RectContains(g.diagCopy, p)) { out = {g.diagCopy, "extension-diag-copy", 0, nullptr}; return true; }
        int top = g.listTop, itemH = g.itemH;
        if (p.y >= top && g_extShowResults && !g_extSearchResults.empty()) {
          int idx = (p.y - top + g_panelScroll) / itemH;
          if (idx >= 0 && idx < (int)g_extSearchResults.size()) {
            int y = top + idx * itemH - g_panelScroll;
            RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
            RECT page{r.right - S(86), r.bottom - S(34), r.right - S(10),
                      r.bottom - S(6)};
            if (RectContains(page, p)) { out = {page, "extension-result-page", idx, nullptr}; return true; }
            RECT inst{r.left + S(54), r.bottom - S(34), r.left + S(150),
                      r.bottom - S(6)};
            if (RectContains(inst, p)) { out = {inst, "extension-result-install", idx, nullptr}; return true; }
            out = {r, "extension-result-install", idx, nullptr};
            return true;
          }
        }
        if (p.y >= top && !g_extShowResults && !g_extensions.empty()) {
          int idx = (p.y - top + g_panelScroll) / itemH;
          if (idx >= 0 && idx < (int)g_extensions.size()) {
            int y = top + idx * itemH - g_panelScroll;
            RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
            RECT toggle{r.left + S(10), r.bottom - S(34), r.left + S(86), r.bottom - S(6)};
            RECT update{r.left + S(92), r.bottom - S(34), r.left + S(168), r.bottom - S(6)};
            RECT pin{r.left + S(174), r.bottom - S(34), r.left + S(230), r.bottom - S(6)};
            RECT remove{r.right - S(80), r.bottom - S(34), r.right - S(10), r.bottom - S(6)};
            if (RectContains(toggle, p)) { out = {toggle, "extension-toggle", idx, nullptr}; return true; }
            if (g_extensions[(size_t)idx].source == "webstore" &&
                RectContains(update, p)) {
              out = {update, "extension-update", idx, nullptr};
              return true;
            }
            if (RectContains(pin, p)) { out = {pin, "extension-pin", idx, nullptr}; return true; }
            if (RectContains(remove, p)) { out = {remove, "extension-remove", idx, nullptr}; return true; }
            if (RectContains(r, p)) { out = {r, "extension-action", idx, nullptr}; return true; }
          }
        }
        return false;
      }
      if (g_panel == PanelKind::Site) {
        SitePanelGeom g = SitePanelGeometry(pr);
        if (RectContains(g.deleteCookies, p)) {
          out = {g.deleteCookies, "site-delete-cookies", 0, nullptr};
          return true;
        }
        for (int i = 0; i < 4; ++i) {
          RECT row = g.permissions[i];
          int segW = S(56);
          int segLeft = row.right - S(16) - segW * 3;
          for (int state = 0; state < 3; ++state) {
            RECT seg{segLeft + state * segW, row.top + S(9),
                     segLeft + (state + 1) * segW, row.bottom - S(9)};
            if (RectContains(seg, p)) {
              out = {seg, "site-perm", i * 10 + state, nullptr};
              return true;
            }
          }
        }
        if (RectContains(g.shields, p)) {
          out = {g.shields, "site-shields", 0, nullptr};
          return true;
        }
        if (RectContains(g.settings, p)) {
          out = {g.settings, "site-settings", 0, nullptr};
          return true;
        }
        return false;
      }
      if (g_panel == PanelKind::Shields) {
        struct Row { int top; const char* id; };
        const Row rows[] = {{262,"sh-site"},{386,"sh-fingerprint"},
          {448,"sh-https"},{510,"sh-cookies"}};
        for (auto& row : rows) {
          RECT r{pr.left, pr.top + S(row.top), pr.right, pr.top + S(row.top + 62)};
          if (RectContains(r, p)) { out = {r, row.id, 0, nullptr}; return true; }
        }
        return false;
      }
    }
  }
  // Ricerca Nuova scheda deterministica dalla geometria (3.4.4):
  // prima esisteva solo negli hit ricostruiti da un paint completo.
  // Un paint parziale (menu/toast/hover) poteva lasciarla senza hit,
  // quindi il click sulla pillola non dava focus al campo centrale.
  UiTab* active = ActiveTab();
  if (!g_profileLocked && !g_fullscreen && !g_modalOpen &&
      g_panel == PanelKind::None && !g_menuOpen && !g_tabMenuOpen &&
      !g_findOpen && active && active->kind == TabKind::NewTab) {
    RECT search = NewTabSearchRect();
    if (RectContains(search, p)) {
      out = {search, "focus-ntsearch", 0, nullptr};
      return true;
    }
  }
  const Hit* hit = FindHit(g_overlayHits, p);
  if (hit) { out = *hit; return true; }
  return false;
}

// ------------------------------------------------------------ favicon
struct FaviconDone {
  std::string url;
  HBITMAP bmp = nullptr;
};
std::string Base64Decode(const std::string& in) {
  static const std::string chars =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  int val = 0, bits = -8;
  for (char ch : in) {
    size_t p = chars.find(ch);
    if (p == std::string::npos) continue;
    val = (val << 6) | (int)p;
    bits += 6;
    if (bits >= 0) {
      out += (char)((val >> bits) & 0xff);
      bits -= 8;
    }
  }
  return out;
}
HBITMAP BitmapFromBytes(const std::string& bytes) {
  if (bytes.empty()) return nullptr;
  if (!EnsureGdiplus()) return nullptr;
  IStream* stream = SHCreateMemStream((const BYTE*)bytes.data(),
                                      (UINT)bytes.size());
  if (!stream) return nullptr;
  Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromStream(stream);
  stream->Release();
  if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) {
    delete bmp;
    return nullptr;
  }
  HBITMAP hb = nullptr;
  bmp->GetHBITMAP(Gdiplus::Color(0, 0, 0, 0), &hb);
  delete bmp;
  return hb;
}
bool DownloadFaviconBytes(const std::string& url, std::string& out) {
  if (StartsWith(url, "data:")) {
    size_t comma = url.find(',');
    if (comma == std::string::npos) return false;
    if (url.find(";base64") != std::string::npos)
      out = Base64Decode(url.substr(comma + 1));
    else
      out = url.substr(comma + 1);
    return !out.empty();
  }
  bool https = StartsWith(url, "https://");
  if (!https && !StartsWith(url, "http://")) return false;
  std::string rest = url.substr(https ? 8 : 7);
  size_t slash = rest.find('/');
  std::string host = slash == std::string::npos ? rest : rest.substr(0, slash);
  std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
  std::string hostOnly = host.substr(0, host.find(':'));
  INTERNET_PORT port = https ? INTERNET_DEFAULT_HTTPS_PORT
                             : INTERNET_DEFAULT_HTTP_PORT;
  size_t colon = host.rfind(':');
  if (colon != std::string::npos) port = (INTERNET_PORT)atoi(host.c_str() + colon + 1);
  HINTERNET session = WinHttpOpen(L"FraBrowser/3.4.8",
                                  WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                  WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) return false;
  WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
  HINTERNET conn = WinHttpConnect(session, W(hostOnly).c_str(), port, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(
                             conn, L"GET", W(path).c_str(), nullptr,
                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             https ? WINHTTP_FLAG_SECURE : 0)
                       : nullptr;
  bool ok = false;
  if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD status = 0, sz = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                        WINHTTP_NO_HEADER_INDEX);
    if (status == 200) {
      char buf[16384];
      DWORD got = 0;
      ok = true;
      while (WinHttpReadData(req, buf, sizeof(buf), &got) && got > 0) {
        out.append(buf, got);
        if (out.size() > 256 * 1024) { ok = false; break; }
      }
    }
  }
  if (req) WinHttpCloseHandle(req);
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(session);
  return ok && !out.empty();
}
void RequestFavicon(const std::string& url) {
  if (url.empty() || g_faviconCache.count(url) || g_faviconPending.count(url))
    return;
  if (g_faviconCache.size() >= 48) return;
  g_faviconPending.insert(url);
  std::thread([url]() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::string bytes;
    HBITMAP bmp = nullptr;
    if (DownloadFaviconBytes(url, bytes)) bmp = BitmapFromBytes(bytes);
    CoUninitialize();
    FaviconDone* done = new FaviconDone{url, bmp};
    if (!g_hwnd || !PostMessageW(g_hwnd, WM_APP_FAVICON, 0, (LPARAM)done)) {
      if (bmp) DeleteObject(bmp);
      delete done;
    }
  }).detach();
}
// Icona estensione da file locale (manifest icons/action): cache
// HBITMAP per percorso, fallback iniziale su cerchio accentato.
std::map<std::wstring, HBITMAP> g_extIconCache;
void DrawExtIcon(HDC dc, const ExtensionItem& e, RECT r) {
  HBITMAP bmp = nullptr;
  if (!e.folderAbs.empty() && !e.iconPath.empty()) {
    std::wstring rel = W(e.iconPath);
    for (wchar_t& c : rel)
      if (c == L'/') c = L'\\';
    std::wstring path = e.folderAbs + L"\\" + rel;
    auto it = g_extIconCache.find(path);
    if (it != g_extIconCache.end()) {
      bmp = it->second;
    } else if (g_extIconCache.size() < 64) {
      std::string bytes;
      if (ReadFileBytes(path, bytes) && bytes.size() <= 2 * 1024 * 1024)
        bmp = BitmapFromBytes(bytes);
      g_extIconCache[path] = bmp;  // anche nullptr: niente retry a paint
    }
  }
  if (bmp) {
    MaskFillRect(dc, r, 255, S(4));
    BITMAP bm{};
    GetObject(bmp, sizeof(bm), &bm);
    if (bm.bmWidth > 0 && bm.bmHeight > 0) {
      ShapeGraphics sg(dc);
      if (sg) {
        Gdiplus::Bitmap gb(bmp, nullptr);
        if (gb.GetLastStatus() == Gdiplus::Ok) {
          sg.g->DrawImage(&gb, (float)r.left, (float)r.top,
                          (float)(r.right - r.left),
                          (float)(r.bottom - r.top));
          return;
        }
      }
    }
  }
  CircleC(dc, r, AccentColor());
  std::wstring initial = W(InitialAvatar(e.name.empty() ? e.id : e.name));
  TextRaw(dc, initial, r, ContrastText(AccentColor()), 12, FW_SEMIBOLD,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}
void IconPuzzle(HDC dc, RECT r, COLORREF c) {
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  int a = S(7);
  RoundRectC(dc, RECT{cx - a, cy - a, cx, cy}, S(3), c);
  RoundRectC(dc, RECT{cx + S(1), cy - a, cx + a + S(1), cy}, S(3),
             g_pal.muted);
  RoundRectC(dc, RECT{cx - a, cy + S(1), cx, cy + a + S(1)}, S(3),
             g_pal.muted);
  RoundRectC(dc, RECT{cx + S(1), cy + S(1), cx + a + S(1), cy + a + S(1)},
             S(3), c);
  CircleC(dc, RECT{cx - S(3), cy - a - S(3), cx + S(3), cy - a + S(3)}, c);
}
void DrawFavicon(HDC dc, const std::string& url, RECT r) {
  auto it = g_faviconCache.find(url);
  if (it != g_faviconCache.end() && it->second) {
    MaskFillRect(dc, r, 255, S(4));
    static std::map<HBITMAP, SIZE> dims;
    auto dit = dims.find(it->second);
    SIZE sz{};
    if (dit == dims.end()) {
      BITMAP bm{};
      GetObject(it->second, sizeof(bm), &bm);
      sz = SIZE{bm.bmWidth, bm.bmHeight};
      dims[it->second] = sz;
    } else sz = dit->second;
    ShapeGraphics sg(dc);
    if (sg && sz.cx > 0 && sz.cy > 0) {
      // Scaling bicubico AA: favicon 16px su DPI alti non "a blocchi".
      Gdiplus::Bitmap bmp(it->second, nullptr);
      if (bmp.GetLastStatus() == Gdiplus::Ok) {
        sg.g->DrawImage(&bmp, (float)r.left, (float)r.top,
                        (float)(r.right - r.left),
                        (float)(r.bottom - r.top));
        return;
      }
    }
    static HDC mem = nullptr;
    if (!mem) mem = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(mem, it->second);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, mem, 0,
               0, sz.cx, sz.cy, bf);
    SelectObject(mem, old);
  } else {
    IconGlobe(dc, r, g_pal.muted);
  }
}

// ------------------------------------------------------------ geometria
int CaptionWidth() { return g_fullscreen ? 0 : CaptionButtonW() * 3; }
RECT TabStripRect() { return ToRect(ZenLayout().caption); }
RECT ToolbarRect() { return ToRect(ZenLayout().sidebar); }
// Schede verticali: animW/targetW sono altezze animate (38px o 0 in
// chiusura), stessa animazione di prima ruotata di 90 gradi.
void LayoutTabRects() {
  fbzen::Layout z = ZenLayout();
  int count = 0;
  for (auto& t : g_uiTabs) if (!t.closing) ++count;
  g_tabScroll = fbzen::ClampTabScroll((int)std::lround(g_tabScroll),
                                      count, z, Dpi());
  // Scheda attiva sempre visibile quando cambia (non mentre l'utente
  // scrolla a mano: si aggiusta solo al cambio di attiva).
  static int64_t lastActiveForScroll = 0;
  if (g_activeUiId != lastActiveForScroll) {
    lastActiveForScroll = g_activeUiId;
    double y = 0;
    for (auto& t : g_uiTabs) {
      if (t.closing) continue;
      if (t.id == g_activeUiId) {
        int viewH = z.tabsViewport.Height();
        if (y < g_tabScroll) g_tabScroll = y;
        else if (y + fbzen::TabHeight(Dpi()) > g_tabScroll + viewH)
          g_tabScroll = y + fbzen::TabHeight(Dpi()) - viewH;
        g_tabScroll = fbzen::ClampTabScroll(
            (int)std::lround(g_tabScroll), count, z, Dpi());
        break;
      }
      y += fbzen::TabHeight(Dpi()) + fbzen::TabGap(Dpi());
    }
  }
  double y = z.tabsViewport.top - g_tabScroll;
  for (auto& t : g_uiTabs) {
    t.targetW = t.closing ? 0 : fbzen::TabHeight(Dpi());
    if (ReducedMotion()) t.animW = t.targetW;
    int h = (int)std::lround(t.animW);
    t.rect = RECT{z.tabsViewport.left, (int)std::lround(y),
                  z.tabsViewport.right, (int)std::lround(y) + h};
    int cs = S(18);
    t.closeRect = RECT{t.rect.right - cs - S(7),
                       t.rect.top + (h - cs) / 2, t.rect.right - S(7),
                       t.rect.top + (h - cs) / 2 + cs};
    if (h > 0) y += t.animW + fbzen::TabGap(Dpi());
  }
}
RECT NewTabButtonRect() { return ToRect(ZenLayout().newTab); }
// Indici estensioni da mostrare in sidebar (pin o prime attive).
// Badge numerici: WebView2 non li espone, niente conteggi finti.
std::vector<size_t> ToolbarExtIndices() {
  std::vector<size_t> out;
  if (g_profileLocked) return out;
  size_t cap = SidebarCompact() ? 0 : 4;
  if (g_settings.extPinsSet) {
    for (const std::string& pin : g_settings.pinnedExtensions) {
      for (size_t i = 0; i < g_extensions.size(); ++i)
        if (ToLower(g_extensions[i].id) == pin) out.push_back(i);
      if (out.size() >= cap) break;
    }
  } else {
    for (size_t i = 0; i < g_extensions.size() && out.size() < cap; ++i)
      if (g_extensions[i].enabled) out.push_back(i);
  }
  if (out.size() > cap) out.resize(cap);
  return out;
}
bool ExtIsPinned(const std::string& id) {
  std::vector<size_t> shown = ToolbarExtIndices();
  for (size_t i : shown)
    if (ToLower(g_extensions[i].id) == ToLower(id)) return true;
  return false;
}
struct ToolbarGeom {
  RECT back, fwd, reload, home, omni, lock, star, shield, history, bookmarks,
      downloads, profile, menu, extPuzzle, sidebarToggle;
  std::vector<RECT> extIcons;
  std::vector<size_t> extIndices;
  bool compact = false;
};
ToolbarGeom GetToolbarGeom() {
  fbzen::Layout z = ZenLayout();
  ToolbarGeom g;
  g.compact = z.compact;
  RECT header = ToRect(z.header);
  RECT nav = ToRect(z.nav);
  RECT bottom = ToRect(z.bottom);
  g.omni = ToRect(z.address);
  g.extIndices = ToolbarExtIndices();
  if (z.compact) {
    int cx = (header.left + header.right) / 2;
    auto centered = [&](RECT area, int top, int w, int h) {
      int c = (area.left + area.right) / 2;
      return RECT{c - S(w) / 2, top, c + S(w) / 2, top + S(h)};
    };
    g.sidebarToggle = centered(header, header.top, 48, 48);
    g.omni = centered(g.omni, g.omni.top, 48, 52);
    RECT* navBtns[] = {&g.back, &g.fwd, &g.reload, &g.home};
    for (int i = 0; i < 4; ++i) {
      int top = nav.top + i * S(52);
      *navBtns[i] = centered(nav, top, 48, 48);
    }
    g.lock = g.star = RECT{};
    // Fondo compatto: Shields, puzzle estensioni, download, menu.
    // Cronologia/preferiti/profilo restano nel menu (voci esistenti).
    RECT* util[] = {&g.shield, &g.extPuzzle, &g.downloads, &g.menu};
    for (int i = 0; i < 4; ++i) {
      int top = bottom.top + i * S(56);
      *util[i] = centered(bottom, top, 48, 48);
      util[i]->bottom = std::min((long)bottom.bottom, (long)util[i]->bottom);
    }
    g.history = g.bookmarks = g.profile = RECT{};
    return g;
  }
  g.profile = RECT{header.left, header.top, header.left + S(48),
                   header.top + S(48)};
  g.sidebarToggle = RECT{header.right - S(48), header.top, header.right,
                         header.top + S(48)};
  {
    int gap = S(12);
    int w = (nav.right - nav.left - gap * 3) / 4;
    RECT* navBtns[] = {&g.back, &g.fwd, &g.reload, &g.home};
    for (int i = 0; i < 4; ++i) {
      int left = nav.left + i * (w + gap);
      *navBtns[i] = RECT{left, nav.top, left + w, nav.bottom};
    }
  }
  g.lock = RECT{g.omni.left + S(7), g.omni.top + S(7),
                g.omni.left + S(49), g.omni.bottom - S(7)};
  g.star = RECT{g.omni.right - S(49), g.omni.top + S(7),
                g.omni.right - S(7), g.omni.bottom - S(7)};
  // Fondo sidebar: riga estensioni + riga utility.
  {
    int x = bottom.left;
    int size = S(52), gap = S(12);
    for (size_t i = 0; i < g.extIndices.size(); ++i) {
      g.extIcons.push_back(RECT{x, bottom.top, x + size, bottom.top + size});
      x += size + gap;
    }
    if (!g_extensions.empty() && !g_profileLocked)
      g.extPuzzle = RECT{x, bottom.top, x + size, bottom.top + size};
    int y = bottom.top + S(68);
    int w = (bottom.right - bottom.left - gap * 4) / 5;
    RECT* util[] = {&g.shield, &g.history, &g.bookmarks, &g.downloads,
                    &g.menu};
    for (int i = 0; i < 5; ++i) {
      int left = bottom.left + i * (w + gap);
      *util[i] = RECT{left, y, left + w,
                      std::min((long)bottom.bottom, (long)(y + S(56)))};
    }
  }
  return g;
}

// Hit chrome deterministici (3.0.5): prima erano ricostruiti solo
// durante un paint quasi completo. Dopo massimizzazione/resize/DPI
// Windows puo' ridisegnare solo l'area appena esposta (dirty parziale):
// gli hit restavano alle vecchie coordinate e stella/Shields/
// cronologia/preferiti/menu visibili a destra non ricevevano click.
// Ora la geometria corrente e' la fonte di verita', indipendente dal
// rettangolo ridisegnato; signature numerica evita lavoro a ogni move.
void EnsureMainHits() {
  if (!g_hwnd) return;
  LayoutTabRects();
  RECT c = ClientRect(g_hwnd);
  ToolbarGeom tg = GetToolbarGeom();
  RECT ntb = NewTabButtonRect();
  uint64_t sig = 1469598103934665603ULL;
  auto mix = [&](int64_t v) {
    sig ^= (uint64_t)(v + 0x9e3779b97f4a7c15ULL + (sig << 6) + (sig >> 2));
    sig *= 1099511628211ULL;
  };
  mix(c.right); mix(c.bottom); mix(S(100)); mix(g_fullscreen ? 1 : 0);
  mix((int64_t)std::lround(g_tabScroll));
  for (auto& t : g_uiTabs) {
    mix(t.id); mix(t.rect.left); mix(t.rect.right);
    mix(t.closeRect.left); mix(t.closeRect.right); mix(t.closing ? 1 : 0);
  }
  mix(ntb.left); mix(ntb.top); mix(g_activeUiId);
  mix(tg.compact ? 1 : 0); mix(g_settings.sidebarCompact ? 1 : 0);
  mix(tg.sidebarToggle.left); mix(tg.omni.top); mix(tg.omni.bottom);
  mix((int64_t)g_bookmarks.size());
  mix(tg.lock.left); mix(tg.star.left); mix(tg.shield.left); mix(tg.history.left);
  mix(tg.bookmarks.left); mix(tg.downloads.left); mix(tg.profile.left);
  mix(tg.menu.left);
  mix(tg.menu.right); mix(g_settings.bookmarksBar ? 1 : 0);
  mix((int64_t)g_extensions.size());
  mix(g_settings.extPinsSet ? 1 : 0);
  for (size_t i : tg.extIndices) mix((int64_t)i + 1);
  for (const auto& e : g_extensions) mix(e.enabled ? 1 : 0);
  mix((int64_t)g_downloads.size()); mix((int64_t)g_bookmarks.size());
  static uint64_t lastSig = 0;
  static bool lastSet = false;
  if (lastSet && sig == lastSig && !g_mainHits.empty()) return;
  lastSig = sig;
  lastSet = true;
  g_mainHits.clear();
  g_mainHits.reserve(32);
  if (g_fullscreen) return;
  {
    RECT viewport = ToRect(ZenLayout().tabsViewport);
    for (auto& t : g_uiTabs) {
      if (t.animW < 4) continue;
      RECT clipped{};
      if (!IntersectRect(&clipped, &t.rect, &viewport)) continue;
      // Scheda prima, X dopo: FindHit scansiona al contrario.
      {
        Hit hit{clipped, "tab", t.id, nullptr};
        if (tg.compact) hit.tipOwned = W(t.title);
        g_mainHits.push_back(std::move(hit));
      }
      if (!tg.compact && t.animW > S(24) &&
          RectContains(viewport, POINT{(t.closeRect.left + t.closeRect.right) / 2,
                                       (t.closeRect.top + t.closeRect.bottom) / 2})) {
        RECT closeHit = t.closeRect;
        InflateRect(&closeHit, S(4), S(4));
        g_mainHits.push_back({closeHit, "tab-close", t.id, L"Chiudi scheda"});
      }
    }
  }
  g_mainHits.push_back({tg.sidebarToggle, "sidebar-toggle", 0,
                        tg.compact ? L"Espandi sidebar" : L"Sidebar compatta"});
  g_mainHits.push_back({ntb, "new-tab", 0, L"Nuova scheda (Ctrl+T)"});
  g_mainHits.push_back({tg.back, "back", 0, L"Indietro"});
  g_mainHits.push_back({tg.fwd, "fwd", 0, L"Avanti"});
  g_mainHits.push_back({tg.reload, "reload", 0, L"Ricarica (Ctrl+R)"});
  g_mainHits.push_back({tg.home, "home", 0, L"Pagina iniziale"});
  UiTab* active = ActiveTab();
  bool isBm = false;
  if (active)
    for (auto& b : g_bookmarks)
      if (b.url == active->url) isBm = true;
  if (tg.compact) {
    g_mainHits.push_back({tg.omni, "address-compact", 0,
                          L"Barra indirizzi (espande la sidebar)"});
  } else {
    g_mainHits.push_back({tg.omni, "focus-address", 0, nullptr});
    g_mainHits.push_back({tg.lock, "site-options", 0,
                          L"Opzioni sito: connessione, cookie e permessi"});
    g_mainHits.push_back({tg.star, "star", 0,
                          isBm ? L"Rimuovi dai preferiti (Ctrl+D)"
                               : L"Aggiungi ai preferiti (Ctrl+D)"});
  }
  for (size_t k = 0; k < tg.extIcons.size(); ++k) {
    size_t idx = tg.extIndices[k];
    Hit hit{tg.extIcons[k], "ext-icon", (int64_t)idx, nullptr};
    const auto& e = g_extensions[idx];
    hit.tipOwned = W(e.name.empty() ? e.id : e.name);
    if (!e.enabled || !e.inProfile) hit.tipOwned += L" (non attiva)";
    g_mainHits.push_back(std::move(hit));
  }
  if (!g_extensions.empty() && !g_profileLocked &&
      tg.extPuzzle.right > tg.extPuzzle.left)
    g_mainHits.push_back({tg.extPuzzle, "ext-puzzle", 0,
                          L"Estensioni (overflow e pin)"});
  auto addUtil = [&](RECT r, const char* id, const wchar_t* tip) {
    if (r.right > r.left && r.bottom > r.top)
      g_mainHits.push_back({r, id, 0, tip});
  };
  addUtil(tg.shield, "shield", L"Shields: annunci e tracker bloccati");
  addUtil(tg.history, "history", L"Cronologia");
  addUtil(tg.bookmarks, "bookmarks", L"Preferiti");
  addUtil(tg.downloads, "downloads", L"Download (Ctrl+J)");
  addUtil(tg.profile, "profile", L"Profili e account");
  addUtil(tg.menu, "menu", L"Menu");
  if (g_settings.bookmarksBar && !tg.compact) {
    fbzen::Layout z = ZenLayout();
    for (int i = 0; i < z.bookmarkRows; ++i) {
      RECT r = ToRect(fbzen::BookmarkRow(z, Dpi(), i));
      Hit hit{r, "bookmark-bar", (int64_t)i, nullptr};
      hit.tipOwned = W(g_bookmarks[(size_t)i].title);
      g_mainHits.push_back(std::move(hit));
    }
  }
}
RECT CloseButtonRect(RECT surface) {
  int size = S(40);
  return RECT{surface.right - S(10) - size, surface.top + S(10),
              surface.right - S(10), surface.top + S(10) + size};
}
RECT PanelRect() {
  RECT content = ContentRectClient();
  if (g_panelShown == PanelKind::Site || g_panel == PanelKind::Site) {
    // Dropdown stile Chrome sotto l'omnibox, non pannello laterale.
    ToolbarGeom tg = GetToolbarGeom();
    int w = std::min(S(404), (int)(content.right - content.left - S(16)));
    int h = std::min(S(548), (int)(content.bottom - content.top - S(12)));
    int left = std::max((int)content.left + S(8),
                        std::min((int)tg.omni.left,
                                 (int)content.right - w - S(8)));
    int top = content.top + S(4);
    return RECT{left, top, left + w, top + h};
  }
  int w = std::min(S(420), (int)(content.right - content.left));
  // Pannello glass flottante dentro la card, margine Zen.
  return RECT{content.right - w - S(16), content.top + S(16),
              content.right - S(16), content.bottom - S(16)};
}
SitePanelGeom SitePanelGeometry(RECT pr) {
  SitePanelGeom g;
  int y = pr.top + S(64);
  g.connection = RECT{pr.left, y, pr.right, y + S(54)}; y += S(54);
  g.cookies = RECT{pr.left, y, pr.right, y + S(54)};
  g.deleteCookies = RECT{pr.right - S(112), y + S(10), pr.right - S(16),
                         y + S(44)};
  y += S(54) + S(28);
  for (int i = 0; i < 4; ++i) {
    g.permissions[i] = RECT{pr.left, y, pr.right, y + S(48)};
    y += S(48);
  }
  g.shields = RECT{pr.left, y, pr.right, y + S(54)}; y += S(54);
  g.settings = RECT{pr.left, y, pr.right, y + S(48)};
  return g;
}
RECT MenuRect() {
  RECT c = ContentRectClient();
  int w = std::min(S(640), (int)(c.right - c.left) - S(24));
  auto columnH = [](const MenuEntry* entries, size_t count) {
    int h = S(52);
    for (size_t i = 0; i < count; ++i)
      h += entries[i].id[0] ? DensityPx(38) : S(12);
    return h;
  };
  int wanted = std::max(
                   columnH(kMenuLeft, sizeof(kMenuLeft) / sizeof(kMenuLeft[0])),
                   columnH(kMenuRight,
                           sizeof(kMenuRight) / sizeof(kMenuRight[0]))) +
               S(60);
  int h = std::min(wanted, (int)(c.bottom - c.top) - S(16));
  int top = c.top + S(8);
  return RECT{c.right - w - S(8), top, c.right - S(8), top + h};
}
RECT TabMenuRect() {
  RECT c = ClientRect(g_hwnd);
  int w = S(340), h = S(72);
  for (auto& e : kTabMenu) h += e.id[0] ? DensityPx(42) : S(12);
  int left = std::max(S(4), std::min((int)g_tabMenuPos.x, (int)c.right - w - S(4)));
  int top = std::max(S(4), std::min((int)g_tabMenuPos.y, (int)c.bottom - h - S(4)));
  return RECT{left, top, left + w, top + h};
}
RECT FindRect() {
  RECT c = ContentRectClient();
  int w = std::min(S(456), (int)(c.right - c.left) - S(24));
  int top = c.top + S(12);
  return RECT{c.right - w - S(16), top, c.right - S(16), top + S(56)};
}
RECT ToastRect() {
  RECT content = ContentRectClient();
  int w = std::min(S(372), (int)(content.right - content.left - S(36)));
  int h = S(132);
  int bottom = content.bottom - S(18);
  return RECT{content.right - S(18) - w, bottom - h, content.right - S(18),
              bottom};
}
RECT ToastPrimaryRect() {
  RECT tr = ToastRect();
  return RECT{tr.right - S(88), tr.bottom - S(48), tr.right - S(16),
              tr.bottom - S(12)};
}
RECT ToastSecondaryRect() {
  RECT tr = ToastRect();
  return RECT{tr.right - S(176), tr.bottom - S(48), tr.right - S(96),
              tr.bottom - S(12)};
}
RECT CustomizeRect() {
  RECT content = ContentRectClient();
  int w = S(308), h = S(168);
  int bottom = content.bottom - S(72);
  return RECT{content.right - S(20) - w, bottom - h, content.right - S(20),
              bottom};
}
RECT ModalRect() {
  RECT content = ContentRectClient();
  int wantedW = g_modalKind == ModalKind::Shortcut ? 408
                : g_modalKind == ModalKind::BugReport ? 588 : 472;
  int wantedH = g_modalKind == ModalKind::BugReport ? 660
                : g_modalKind == ModalKind::Shortcut ? 300
                : g_modalKind == ModalKind::CreateProfile ||
                          g_modalKind == ModalKind::EditProfile
                      ? 430
                : g_modalKind == ModalKind::UnlockProfile ? 390
                : g_modalKind == ModalKind::CreateAccount ? 470
                : g_modalKind == ModalKind::ChangePassword ? 510
                                                           : 390;
  int w = std::min(S(wantedW), (int)(content.right - content.left - S(32)));
  int h = std::min(S(wantedH), (int)(content.bottom - content.top - S(32)));
  int cx = (content.left + content.right) / 2;
  int cy = (content.top + content.bottom) / 2;
  return RECT{cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
}
RECT ModalFieldRect(int index) {
  RECT mr = ModalRect();
  int top = mr.top + S(82) + index * S(80);
  return RECT{mr.left + S(24), top, mr.right - S(24), top + S(44)};
}
RECT ModalPrimaryRect() {
  RECT mr = ModalRect();
  if (g_modalKind == ModalKind::BugReport) {
    int w = std::min(S(168), (int)(mr.right - mr.left - S(48)) / 2);
    bool mini = mr.bottom - mr.top < S(460);
    return RECT{mr.right - S(24) - w,
                mr.bottom - (mini ? S(52) : S(64)), mr.right - S(24),
                mr.bottom - (mini ? S(16) : S(24))};
  }
  return RECT{mr.right - S(176), mr.bottom - S(64), mr.right - S(24),
              mr.bottom - S(24)};
}
RECT ModalCancelRect() {
  RECT mr = ModalRect();
  if (g_modalKind == ModalKind::BugReport) {
    RECT primary = ModalPrimaryRect();
    int w = std::min(S(120), (int)(mr.right - mr.left - S(48)) / 2);
    return RECT{primary.left - S(10) - w, primary.top,
                primary.left - S(10), primary.bottom};
  }
  return RECT{mr.right - S(316), mr.bottom - S(64), mr.right - S(186),
              mr.bottom - S(24)};
}
// Report bug (3.5.5): geometria unica per paint/controlli/hit, con
// descrizione elastica: finestra bassa = descrizione più corta, mai
// testi o pulsanti sovrapposti.
ReportLayout GetReportLayout() {
  RECT mr = ModalRect();
  ReportLayout l;
  int h = mr.bottom - mr.top;
  l.compact = h < S(600);
  bool mini = h < S(460);
  int left = mr.left + S(24), right = mr.right - S(24);
  RECT footer = ModalPrimaryRect();
  int secondaryTop = footer.top - (mini ? S(42) : S(52));
  int half = (right - left - S(10)) / 2;
  int secondaryH = mini ? S(32) : S(36);
  l.copyButton = RECT{left, secondaryTop, left + half,
                      secondaryTop + secondaryH};
  l.saveButton = RECT{left + half + S(10), secondaryTop, right,
                      secondaryTop + secondaryH};
  l.status = RECT{left, secondaryTop - (mini ? S(22) : S(28)), right,
                  secondaryTop - S(6)};
  l.logRow = RECT{left, l.status.top - (mini ? S(32) : S(40)), right,
                  l.status.top - S(6)};
  // Finestra bassissima: privacy compressa/nascosta, campi e pulsanti
  // restano tutti visibili senza sovrapporsi.
  int privacyH = h < S(400) ? 0 : mini ? S(32) : S(44);
  l.privacy = RECT{left, l.logRow.top - S(6) - privacyH, right,
                   l.logRow.top - S(6)};
  int descBottom = l.privacy.top - S(10);
  if (mini && h < S(380)) {
    // Altezza estrema: etichette nascoste (restano placeholder/combo),
    // tutti i campi e pulsanti visibili senza sovrapposizioni.
    l.subtitle = RECT{left, mr.top + S(42), right, mr.top + S(42)};
    l.typeLabel = RECT{left, mr.top + S(44), right, mr.top + S(44)};
    l.typeField = RECT{left, mr.top + S(46), right, mr.top + S(76)};
    l.titleLabel = RECT{left, mr.top + S(80), right, mr.top + S(80)};
    l.titleField = RECT{left, mr.top + S(82), right, mr.top + S(112)};
    l.descLabel = RECT{left, mr.top + S(116), right, mr.top + S(116)};
    l.descField = RECT{left, mr.top + S(118), right, descBottom};
  } else if (mini) {
    l.subtitle = RECT{left, mr.top + S(42), right, mr.top + S(42)};
    l.typeLabel = RECT{left, mr.top + S(44), right, mr.top + S(60)};
    l.typeField = RECT{left, mr.top + S(62), right, mr.top + S(92)};
    l.titleLabel = RECT{left, mr.top + S(96), right, mr.top + S(112)};
    l.titleField = RECT{left, mr.top + S(114), right, mr.top + S(144)};
    l.descLabel = RECT{left, mr.top + S(148), right, mr.top + S(164)};
    l.descField = RECT{left, mr.top + S(166), right,
                       std::max((int)mr.top + S(186), descBottom)};
  } else if (l.compact) {
    l.subtitle = RECT{left, mr.top + S(46), right, mr.top + S(46)};
    l.typeLabel = RECT{left, mr.top + S(48), right, mr.top + S(66)};
    l.typeField = RECT{left, mr.top + S(68), right, mr.top + S(102)};
    l.titleLabel = RECT{left, mr.top + S(108), right, mr.top + S(126)};
    l.titleField = RECT{left, mr.top + S(128), right, mr.top + S(164)};
    l.descLabel = RECT{left, mr.top + S(170), right, mr.top + S(188)};
    l.descField = RECT{left, mr.top + S(190), right,
                       std::max((int)mr.top + S(214), descBottom)};
  } else {
    l.subtitle = RECT{left, mr.top + S(54), right, mr.top + S(80)};
    l.typeLabel = RECT{left, mr.top + S(88), right, mr.top + S(108)};
    l.typeField = RECT{left, mr.top + S(112), right, mr.top + S(150)};
    l.titleLabel = RECT{left, mr.top + S(162), right, mr.top + S(182)};
    l.titleField = RECT{left, mr.top + S(186), right, mr.top + S(228)};
    l.descLabel = RECT{left, mr.top + S(240), right, mr.top + S(260)};
    l.descField = RECT{left, mr.top + S(264), right,
                       std::max((int)mr.top + S(320), descBottom)};
  }
  return l;
}
RECT ReportButtonRect() {
  RECT content = ContentRectClient();
  int w = S(176), h = S(48);
  return RECT{content.left + S(20), content.bottom - S(20) - h,
              content.left + S(20) + w, content.bottom - S(20)};
}
RECT ModalExtraRect() {
  RECT mr = ModalRect();
  return RECT{mr.left + S(24), mr.bottom - S(64), mr.left + S(164),
              mr.bottom - S(24)};
}
RECT CustomizeButtonRect() {
  RECT content = ContentRectClient();
  int w = S(160), h = S(48);
  return RECT{content.right - S(20) - w, content.bottom - S(20) - h,
              content.right - S(20), content.bottom - S(20)};
}
RECT NewTabSearchRect() {
  RECT content = ContentRectClient();
  int w = std::min(S(720), (int)(content.right - content.left - S(64)));
  int cx = (content.left + content.right) / 2;
  int cy = content.top + (content.bottom - content.top) / 2 + S(10);
  return RECT{cx - w / 2, cy - S(32), cx + w / 2, cy + S(32)};
}

// Impostazioni: layout deterministico condiviso da paint/controlli/hit.
struct SetItem {
  std::string id;
  int y = 0;
  int h = 0;
  int cardTop = -1;     // y assoluta card (cache layout, 3.4.0)
  int cardBottom = -1;
  bool cardStart = false;
  bool cardEnd = false;
};
// Stato browser predefinito (3.5.3): letto da UserChoice Windows con
// cache breve, cosi' tornando da Impostazioni Windows si aggiorna da
// solo senza letture registro a ogni paint/scroll.
fblogic::DefaultBrowserStatus DefaultBrowserStatusCached(bool force = false) {
  static fblogic::DefaultBrowserStatus cached =
      fblogic::DefaultBrowserStatus::NotDefault;
  static int64_t lastCheck = -100000;
  int64_t now = TickMs();
  if (force || now - lastCheck >= 1000) {
    lastCheck = now;
    cached = fbdefault::QueryDefaultStatus();
  }
  return cached;
}
std::vector<SetItem> BuildSettingsLayoutFresh(int& totalH) {
  std::vector<SetItem> items;
  int y = S(28);
  auto add = [&](const char* id, int h, bool cs = false, bool ce = false) {
    int scaled = std::string(id) == "title" || cs ? S(h) : DensityPx(h);
    items.push_back({id, y, scaled, cs, ce});
    y += scaled + (cs ? S(4) : S(6)); // 4.3.2 respiro tra righe
  };
  add("title", 52);
  add("card-profiles", 44, true);
  add("profile-current", 76);
  add("profile-actions", 68);
  add("profile-account", 80);
  add("profile-export", 68);
  add("profile-note", 76, false, true);
  y += S(16);
  add("card-appearance", 44, true);
  add("language", 64);
  add("theme", 64);
  add("accent", 64);
  add("bookmarksbar", 64);
  add("sidebarcompact", 64);
  add("forcedark", 64);
  add("zoom", 64, false, true);
  y += S(16);
  add("card-theme", 44, true);
  add("theme-custom", 76);
  add("theme-presets", 80);
  add("theme-colors", 108);
  add("theme-ntcolors", 80);
  add("newtabbg", 64);
  add("themeradius", 64);
  add("themedensity", 64);
  add("theme-preview", 196);
  add("theme-reset", 64, false, true);
  y += S(16);
  add("card-search", 44, true);
  add("engine", 76);
  add("customsearch", 76, false, true);
  y += S(16);
  add("card-startup", 44, true);
  add("startup", 128);
  add("homepage", 76, false, true);
  y += S(16);
  add("card-download", 44, true);
  add("downloads", 76, false, true);
  y += S(16);
  add("card-performance", 44, true);
  add("memory", 84);
  add("prewarm", 88);
  add("light", 88);
  add("hwaccel", 76);
  if (g_restartNeeded) add("restart", 64);
  items.back().cardEnd = true;
  y += S(16);
  add("card-privacy", 44, true);
  add("dns", 64);
  add("tracking", 76);
  add("autofill", 64);
  add("passwordsave", 64);
  add("extensions", 80);
  add("exportdata", 76);
  add("importdata", 76);
  add("clear", 128);
  if (!g_clearMsg.empty()) add("clearmsg", 32);
  items.back().cardEnd = true;
  y += S(16);
  add("card-shields", 44, true);
  add("adblock", 76);
  add("shieldsmode", 76);
  add("cosmetic", 76);
  add("fingerprint", 76);
  add("https", 64);
  add("cookies", 76);
  add("lists", 80);
  if (!g_listMsg.empty()) add("listmsg", 32);
  add("whitelist-title", 84);
  for (size_t i = 0; i < g_settings.whitelist.size(); ++i)
    add(("whitelist-" + std::to_string(i)).c_str(), 48);
  add("whitelist-add", 64, false, true);
  y += S(16);
  add("card-about", 44, true);
  add("about", 64);
  add("update", 80);
  if (g_updateUi.state == "downloading" ||
      g_updateUi.state == "installing")
    add("updateprogress", 20);
  add("autoupdate", 88);
  add("defaultbrowser", 88);
  add("startshortcut", 80);
  add("desktopshortcut", 80, false, true);
  y += S(48);
  totalH = y;
  // Precalcola l'intervallo di ogni card: il paint puo' partire dalla
  // prima riga visibile senza riscansionare tutte le Impostazioni.
  int cardTop = -1;
  size_t cardFirst = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i].cardStart) {
      cardTop = items[i].y;
      cardFirst = i;
    }
    if (cardTop >= 0 && items[i].cardEnd) {
      int cardBottom = items[i].y + items[i].h;
      for (size_t j = cardFirst; j <= i; ++j) {
        items[j].cardTop = cardTop;
        items[j].cardBottom = cardBottom;
      }
      cardTop = -1;
    }
  }
  return items;
}
// Cache layout Impostazioni (3.0.3): prima ricostruito (allocazioni
// stringhe) a ogni paint, LayoutControls, tick animazione e click.
std::vector<SetItem> g_settingsLayoutCache;
int g_settingsLayoutTotal = 0;
uint64_t g_settingsLayoutKey = 0;
bool g_settingsLayoutKeySet = false;
std::unordered_map<std::string, int> g_settingsLayoutIndex;
const std::vector<SetItem>& BuildSettingsLayout(int& totalH) {
  // Chiave numerica senza allocazioni (3.4.0): prima una stringa
  // concatenata a ogni paint/layout/click. Solo cio' che cambia le
  // altezze entra nella chiave; profilo/raggi/tema non ricostruiscono.
  uint64_t key = 1469598103934665603ULL;
  key = HashMix64(key, (uint64_t)S(100));
  key = HashMix64(key, (uint64_t)g_settings.whitelist.size());
  key = HashMix64(key, g_restartNeeded ? 1 : 0);
  key = HashMix64(key, g_clearMsg.empty() ? 0 : 1);
  key = HashMix64(key, g_listMsg.empty() ? 0 : 1);
  key = HashStr64(key, g_updateUi.state);
  key = HashStr64(key, g_settings.density);
  if (!g_settingsLayoutKeySet || key != g_settingsLayoutKey) {
    g_settingsLayoutKey = key;
    g_settingsLayoutKeySet = true;
    g_settingsLayoutCache = BuildSettingsLayoutFresh(g_settingsLayoutTotal);
    g_settingsLayoutIndex.clear();
    g_settingsLayoutIndex.reserve(g_settingsLayoutCache.size() * 2);
    for (size_t i = 0; i < g_settingsLayoutCache.size(); ++i)
      g_settingsLayoutIndex[g_settingsLayoutCache[i].id] = (int)i;
  }
  totalH = g_settingsLayoutTotal;
  return g_settingsLayoutCache;
}
bool SettingsHasSidebar() {
  RECT c = ContentRectClient();
  return c.right - c.left >= S(1080);
}
RECT SettingsSidebarRect() {
  RECT c = ContentRectClient();
  return RECT{c.left, c.top, c.left + S(248), c.bottom};
}
RECT SettingsColumn() {
  // Chrome Settings 3.5.2: sidebar 248px + colonna contenuto 760px.
  // Sotto 1080px la sidebar sparisce: niente colonna schiacciata con
  // testi e controlli sovrapposti.
  RECT content = ContentRectClient();
  int availLeft = SettingsHasSidebar() ? content.left + S(248) : content.left;
  int availW = content.right - availLeft;
  int w = std::min(S(760), std::max(S(280), availW - S(48)));
  int cx = availLeft + availW / 2;
  return RECT{cx - w / 2, content.top, cx + w / 2, content.bottom};
}
const SetItem* FindSetItem(const std::vector<SetItem>& items,
                           const std::string& id) {
  if (&items == &g_settingsLayoutCache) {
    auto it = g_settingsLayoutIndex.find(id);
    return it == g_settingsLayoutIndex.end()
               ? nullptr
               : &g_settingsLayoutCache[(size_t)it->second];
  }
  for (auto& it : items)
    if (it.id == id) return &it;
  return nullptr;
}
RECT SettingsDirtyRect() {
  // Larghezza contenuto intera per far ricostruire gli hit dopo lo
  // scroll (niente click stantii); PaintOverlay clippa/BitBlt solo
  // colonna+scrollbar, quindi il costo resta quello della colonna.
  return ContentRectClient();
}
RECT SettingsPaintRect() {
  RECT content = ContentRectClient();
  RECT col = SettingsColumn();
  return RECT{std::max(content.left, col.left - S(24)), content.top,
              content.right, content.bottom};
}
void InvalidateSettings() { InvalidateOverlayRect(SettingsDirtyRect()); }
RECT SetItemRect(const SetItem& item) {
  RECT col = SettingsColumn();
  RECT content = ContentRectClient();
  int top = content.top + item.y - g_settingsScroll +
            (int)std::lround((1 - EaseOut(g_contentAnim)) * S(22));
  return RECT{col.left, top, col.right, top + item.h};
}

struct ControlPlacement {
  RECT r{};
  bool visible = false;
  bool set = false;
};
std::map<HWND, ControlPlacement> g_controlPlacements;
int EditLineHeightPx() {
  // Altezza reale della riga Font(14) al DPI corrente. Un EDIT
  // single-line Win32 allinea testo/caret/placeholder in alto dentro
  // il controllo: se il controllo e' alto quanto la pillola (Nuova
  // scheda 52px), il testo sembra troppo in alto. La correzione
  // 3.4.0 riduce l'EDIT a una riga e lo centra nella pillola, che
  // continua a essere disegnata dal genitore a tutta altezza.
  static int cachedDpi = -1;
  static int cachedHeight = 0;
  int dpiKey = S(100);
  if (cachedDpi == dpiKey && cachedHeight > 0) return cachedHeight;
  HDC dc = GetDC(nullptr);
  HGDIOBJ old = SelectObject(dc, EditBarFont());
  TEXTMETRICW tm{};
  GetTextMetricsW(dc, &tm);
  SelectObject(dc, old);
  ReleaseDC(nullptr, dc);
  // Striscia generosa (minimo 22px logici): il testo 14px non deve
  // mai essere schiacciato/tagliato dentro la pillola (3.4.5).
  cachedHeight = std::max(S(24), (int)tm.tmHeight + S(2));
  cachedDpi = dpiKey;
  return cachedHeight;
}
RECT CenteredEditRect(RECT r) {
  // (La descrizione report multilinea non passa da qui: vedi
  // PositionControl/ApplyEditFormattingRect.)
  // 3.4.4: EM_SETRECTNP non centra verticalmente un EDIT single-line
  // su Windows reale (3.4.4: testo talmente in alto da non vedersi
  // in omnibox e ricerca Nuova scheda). Centratura vera: EDIT alto
  // una riga, centrato nella pillola; il click su tutta la pillola
  // arriva al genitore (hit focus-address/focus-ntsearch a tutta
  // pillola, deterministici) che da' focus al campo.
  int height = std::max(1L, r.bottom - r.top);
  int line = std::min(height, EditLineHeightPx());
  // 4.1.0: testo EDIT troppo alto nella pillola: striscia abbassata
  // di 2px logici (prima -1), stessa baseline ottica del testo paint.
  int top = r.top + (height - line) / 2 + S(2);
  return RECT{r.left, top, r.right, top + line};
}
void ApplyEditFormattingRect(HWND h, RECT r) {
  if (!h || !IsEditControl(h)) return;
  if (h == g_reportDescEdit) {
    RECT actual{};
    GetWindowRect(h, &actual);
    if (HWND parent = GetParent(h))
      MapWindowPoints(nullptr, parent, (POINT*)&actual, 2);
    if (!EqualRect(&actual, &r)) {
      SetWindowPos(h, HWND_TOP, r.left, r.top,
                   std::max(1L, r.right - r.left),
                   std::max(1L, r.bottom - r.top),
                   SWP_SHOWWINDOW | SWP_NOACTIVATE);
      InvalidateRect(h, nullptr, TRUE);
    }
    return;
  }
  // 3.4.5: niente EM_SETRECTNP. Su Windows reale quel rettangolo ha
  // prodotto testo invisibile in alto (3.4.3) e poi microscopico in
  // alto a sinistra (3.4.4). L'EDIT resta semplice: finestra a
  // striscia centrata nella pillola, font normale, margini standard.
  // Qui verifichiamo invece la posizione REALE della finestra: se
  // cache/batch l'hanno lasciata altrove (es. 10x10 in alto a
  // sinistra dalla creazione), la rimettiamo subito al suo posto.
  if (h == g_addressEdit || h == g_ntSearchEdit) ApplyBarFont(h);
  RECT want = CenteredEditRect(r);
  RECT actual{};
  GetWindowRect(h, &actual);
  if (HWND parent = GetParent(h))
    MapWindowPoints(nullptr, parent, (POINT*)&actual, 2);
  if (!EqualRect(&actual, &want)) {
    SetWindowPos(h, HWND_TOP, want.left, want.top,
                 std::max(1L, want.right - want.left),
                 std::max(1L, want.bottom - want.top),
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
    InvalidateRect(h, nullptr, TRUE);
  }
}
void PositionControl(HWND h, RECT r, bool visible) {
  if (!h) return;
  // Niente SetWindowPos se nulla e' cambiato: prima ogni tick di
  // animazione riposizionava (e ridisegnava) tutti i controlli,
  // edit di ricerca Nuova scheda inclusa = lampeggio continuo.
  ControlPlacement& last = g_controlPlacements[h];
  if (IsComboControl(h) &&
      SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0)) {
    // La finestra combo e' temporaneamente alta quanto campo+lista
    // (vedi ExpandComboForDropdown): LayoutControls non deve
    // riportarla a 34px mentre la lista e' aperta, altrimenti la
    // lista si chiude/nasce alta zero. Ricorda solo il rect campo.
    last.r = r;
    last.visible = visible;
    last.set = true;
    if (!visible) {
      SendMessageW(h, CB_SHOWDROPDOWN, FALSE, 0);
      ShowWindow(h, SW_HIDE);
    }
    return;
  }
  // Cache + stato reale: se un controllo e' visibile ma dovrebbe
  // essere nascosto (o viceversa), riposiziona comunque (3.4.1).
  bool actuallyVisible = IsWindowVisible(h) != FALSE;
  if (last.set && last.visible == visible && actuallyVisible == visible &&
      (!visible || EqualRect(&last.r, &r))) {
    if (visible) ApplyEditFormattingRect(h, r);
    return;
  }
  last.r = r;
  last.visible = visible;
  last.set = true;
  if (visible) {
    // EDIT: striscia una riga centrata nella pillola (3.4.4).
    RECT actual = h == g_reportDescEdit ? r
                  : IsEditControl(h) ? CenteredEditRect(r) : r;
    // Batch DeferWindowPos (3.4.0) e niente SWP_NOCOPYBITS: durante
    // lo scroll Impostazioni i combo/edit si spostano insieme e
    // Windows puo' riusare i pixel gia' disegnati invece di
    // ridipingere ogni controllo da zero a ogni tacca di rotella.
    UINT flags = SWP_SHOWWINDOW | SWP_NOACTIVATE;
    if (g_deferPos) {
      HDWP next = DeferWindowPos(
          g_deferPos, h, HWND_TOP, actual.left, actual.top,
          std::max(1L, actual.right - actual.left),
          std::max(1L, actual.bottom - actual.top), flags);
      if (next) { g_deferPos = next; return; }
      // Batch fallito: applica subito quelli gia' accodati, mai
      // abbandonarli (un EDIT poteva restare 10x10 in alto a
      // sinistra mentre la cache lo credeva posizionato, 3.4.5).
      EndDeferWindowPos(g_deferPos);
      g_deferPos = nullptr;
    }
    SetWindowPos(h, HWND_TOP, actual.left, actual.top,
                 std::max(1L, actual.right - actual.left),
                 std::max(1L, actual.bottom - actual.top), flags);
    ApplyEditFormattingRect(h, actual);
    InvalidateRect(h, nullptr, TRUE);
  } else if (g_deferPos) {
    HDWP next = DeferWindowPos(g_deferPos, h, nullptr, 0, 0, 0, 0,
                               SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE |
                                   SWP_NOZORDER | SWP_NOACTIVATE);
    if (next) g_deferPos = next;
    else {
      EndDeferWindowPos(g_deferPos);
      g_deferPos = nullptr;
      ShowWindow(h, SW_HIDE);
    }
  } else {
    ShowWindow(h, SW_HIDE);
  }
}
void LayoutControlsImpl() {
  if (!g_hwnd) return;
  // Signature guard (3.0.3): chiamato da tick/click/layout overlay in
  // cascata; se nulla di rilevante e' cambiato, esci subito.
  {
    UiTab* a0 = ActiveTab();
    RECT c0 = ClientRect(g_hwnd);
    static uint64_t lastSig = 0;
    static bool lastSigSet = false;
    uint64_t sig = 1469598103934665603ULL;
    auto mix = [&sig](uint64_t v) { sig = HashMix64(sig, v); };
    auto mixStr = [&sig](const std::string& v) { sig = HashStr64(sig, v); };
    mix((uint64_t)c0.right); mix((uint64_t)c0.bottom);
    mix((uint64_t)(a0 ? (int)a0->kind + 2 : 0));
    mix((uint64_t)(g_settingsScroll + 100000));
    mix((uint64_t)(int)(g_contentAnim * 20));
    mix((uint64_t)g_panelShown); mix((uint64_t)g_panel);
    if (a0) mixStr(a0->url);
    mix((uint64_t)(int)(g_panelAnim * 20));
    mix(g_modalOpen ? 1 : 0); mix((uint64_t)(int)(g_modalAnim * 20));
    mix(g_menuOpen ? 1 : 0); mix(g_tabMenuOpen ? 1 : 0);
    // 4.3.2: geometria sidebar/content e superfici overlay nella
    // signature. Senza, durante slide compatta l'EDIT indirizzo
    // restava visibile alla vecchia posizione ("Sear" tagliato) e
    // sotto menu copriva voci/intercettava click.
    {
      fbzen::Layout zsig = ZenLayout();
      mix((uint64_t)zsig.sidebar.right); mix(zsig.compact ? 1 : 0);
      mix((uint64_t)zsig.content.left); mix((uint64_t)zsig.content.top);
      mix((uint64_t)zsig.content.right); mix((uint64_t)zsig.content.bottom);
      mix((uint64_t)(int)(g_menuAnim * 20));
      mix((uint64_t)(int)(g_customizeAnim * 20));
      mix((uint64_t)(int)(g_toastAnim * 20));
      mix((uint64_t)(int)(g_tabMenuAnim * 20));
      mix((uint64_t)(int)(g_findAnim * 20));
      mix(g_customizeOpen ? 1 : 0); mix(g_toastOpen ? 1 : 0);
      mix(g_findOpen ? 1 : 0);
    }
    mix(g_fullscreen ? 1 : 0); mix((uint64_t)S(100));
    mix(g_findOpen ? 1 : 0); mix(g_extShowResults ? 1 : 0);
    mix(g_extSearchFailed ? 1 : 0); mix(g_settings.bookmarksBar ? 1 : 0);
    mix(g_settings.sidebarCompact ? 1 : 0);
    mix((uint64_t)g_bookmarks.size());
    mixStr(g_settings.language); mixStr(g_settings.theme);
    mixStr(g_settings.accent); mix((uint64_t)g_settings.zoom);
    mixStr(g_settings.searchEngine); mixStr(g_settings.secureDns);
    mix(g_settings.aggressive ? 1 : 0); mixStr(g_activeProfileId);
    mix(g_profileLocked ? 1 : 0); mix((uint64_t)g_modalKind);
    mix(g_reportIncludeLog ? 1 : 0); mix((uint64_t)g_reportTypeIndex);
    mix(g_modalUseRecovery ? 1 : 0);
    mixStr(g_settings.customBg); mixStr(g_settings.customSurface);
    mixStr(g_settings.customText); mixStr(g_settings.customAccent);
    mixStr(g_settings.newTabBg);
    mix((uint64_t)g_settings.cornerRadius); mixStr(g_settings.density);
    mix(g_settings.customTheme ? 1 : 0);
    mix((uint64_t)g_settings.whitelist.size());
    mix(g_restartNeeded ? 1 : 0);
    if (!g_forceControlLayout && lastSigSet && sig == lastSig) return;
    g_forceControlLayout = false;
    lastSig = sig;
    lastSigSet = true;
  }
  g_deferPos = BeginDeferWindowPos(40);
  RECT client = ClientRect(g_hwnd);
  ToolbarGeom tg = GetToolbarGeom();
  // Qualunque superficie overlay aperta/in animazione sta sopra i
  // controlli nativi di sfondo: nascondili, altrimenti EDIT ricerca
  // Nuova scheda copre menu (Save page) e ruba i click alle voci.
  bool overlaySurface = g_menuOpen || g_menuAnim > 0.001 ||
      g_panel != PanelKind::None || g_panelAnim > 0.001 ||
      g_customizeOpen || g_customizeAnim > 0.001 ||
      g_tabMenuOpen || g_tabMenuAnim > 0.001 ||
      g_toastOpen || g_toastAnim > 0.001 || g_modalOpen;
  RECT addrRect{tg.lock.right + S(4), tg.omni.top + S(1),
                 tg.star.left - S(4), tg.omni.bottom - S(1)};
  PositionControl(g_addressEdit, addrRect,
                  !g_fullscreen && !g_profileLocked && !tg.compact &&
                      !overlaySurface);
  UiTab* active = ActiveTab();
  bool settings = active && active->kind == TabKind::Settings &&
                  !g_fullscreen && !g_profileLocked && !overlaySurface;
  bool newtab = active && active->kind == TabKind::NewTab && !g_fullscreen;
  // Controlli overlay: coordinate relative alla finestra principale,
  // l'overlay copre tutta la client area (con regione).
  RECT search = NewTabSearchRect();
  PositionControl(g_ntSearchEdit,
                  RECT{search.left + S(60), search.top + S(1),
                       search.right - S(112), search.bottom - S(1)},
                  newtab && !g_modalOpen && !g_profileLocked &&
                      !overlaySurface);
  int totalH = 0;
  // Layout Impostazioni solo se serve davvero (scheda Impostazioni).
  static const std::vector<SetItem> kNoItems;
  const std::vector<SetItem>& items =
      settings ? BuildSettingsLayout(totalH) : kNoItems;
  if (settings) g_settingsContentH = totalH;
  auto controlFor = [&](HWND h, const char* id, int w, int hgt) {
    const SetItem* item = FindSetItem(items, id);
    if (!item || !settings) {
      PositionControl(h, RECT{}, false);
      return;
    }
    RECT r = SetItemRect(*item);
    RECT cr{r.right - S(20) - S(w), r.top + (r.bottom - r.top - S(hgt)) / 2,
            r.right - S(20), r.top + (r.bottom - r.top + S(hgt)) / 2};
    bool vis = cr.bottom > ContentRectClient().top &&
               cr.top < ContentRectClient().bottom;
    PositionControl(h, cr, vis);
  };
  controlFor(g_comboLanguage, "language", 184, 32);
  controlFor(g_comboTheme, "theme", 184, 32);
  controlFor(g_comboZoom, "zoom", 184, 32);
  controlFor(g_comboEngine, "engine", 184, 32);
  controlFor(g_homepageEdit, "homepage", 224, 32);
  controlFor(g_comboShieldsMode, "shieldsmode", 184, 32);
  controlFor(g_comboAccent, "accent", 184, 32);
  controlFor(g_comboDns, "dns", 184, 32);
  controlFor(g_customSearchEdit, "customsearch", 224, 32);
  controlFor(g_comboNewTabBg, "newtabbg", 184, 32);
  controlFor(g_comboDensity, "themedensity", 184, 32);
  if (g_findEdit) {
    RECT fr = FindRect();
    PositionControl(g_findEdit,
                    RECT{fr.left + S(12), fr.top + S(11), fr.right - S(196),
                         fr.bottom - S(11)},
                    g_findOpen && !g_profileLocked);
  }
  // Whitelist: input a sinistra, pulsante Aggiungi a destra (hit).
  if (settings) {
    const SetItem* item = FindSetItem(items, "whitelist-add");
    if (item) {
      RECT r = SetItemRect(*item);
      RECT cr{r.left + S(20), r.top + S(14), r.right - S(150), r.bottom - S(14)};
      bool vis = cr.bottom > ContentRectClient().top &&
                 cr.top < ContentRectClient().bottom;
      PositionControl(g_whitelistEdit, cr, vis);
    }
  } else PositionControl(g_whitelistEdit, RECT{}, false);
  // Pannello Shields: combo modalità.
  bool shieldPanel = g_panel == PanelKind::Shields &&
                     g_panelShown == PanelKind::Shields && g_panelAnim > 0.85;
  if (shieldPanel) {
    RECT pr = PanelRect();
    int y = pr.top + S(338);
    PositionControl(g_comboPanelMode,
                    RECT{pr.right - S(18) - S(130), y, pr.right - S(18),
                         y + S(34)},
                    true);
  } else PositionControl(g_comboPanelMode, RECT{}, false);
  // Pannello Estensioni: campo URL/ID Web Store.
  bool extPanel = g_panel == PanelKind::Extensions &&
                  g_panelShown == PanelKind::Extensions && g_panelAnim > 0.85 &&
                  !g_menuOpen && !g_tabMenuOpen && !g_modalOpen &&
                  !g_profileLocked;
  if (extPanel) {
    ExtPanelGeom g = ExtPanelGeometry(PanelRect());
    RECT er = g.storeEdit;
    PositionControl(g_extStoreEdit,
                    RECT{er.left + S(10), er.top + S(8), er.right - S(10),
                         er.bottom - S(8)},
                    true);
    RECT sr = g.searchEdit;
    PositionControl(g_extSearchEdit,
                    RECT{sr.left + S(10), sr.top + S(8), sr.right - S(10),
                         sr.bottom - S(8)},
                    true);
  } else {
    PositionControl(g_extStoreEdit, RECT{}, false);
    PositionControl(g_extSearchEdit, RECT{}, false);
  }
  // Modali: scorciatoia, profili, account locale, sblocco, recupero.
  // Il rect passato e' la pillola visiva; l'EDIT e' una striscia
  // centrata, click sulla pillola = hit modal-field (3.4.4).
  auto modalEdit = [&](HWND h, int index, bool visible, int width = 0) {
    if (!g_modalOpen || !visible) {
      PositionControl(h, RECT{}, false);
      return;
    }
    RECT r = ModalFieldRect(index);
    if (width > 0) r.right = r.left + S(width);
    RECT edit{r.left + S(12), r.top, r.right - S(12), r.bottom};
    PositionControl(h, edit, true);
  };
  bool shortcut = g_modalKind == ModalKind::Shortcut;
  bool profileForm = g_modalKind == ModalKind::CreateProfile ||
                     g_modalKind == ModalKind::EditProfile;
  bool unlock = g_modalKind == ModalKind::UnlockProfile;
  bool createAccount = g_modalKind == ModalKind::CreateAccount;
  bool changePassword = g_modalKind == ModalKind::ChangePassword;
  modalEdit(g_modalNameEdit, 0, shortcut || profileForm || createAccount);
  modalEdit(g_modalUrlEdit, 1, shortcut);
  modalEdit(g_modalExtraEdit, unlock || changePassword ? 1 : 1,
            profileForm || ((unlock || changePassword) && g_modalUseRecovery),
            profileForm ? 180 : 0);
  modalEdit(g_modalPasswordEdit, unlock || changePassword ? 1 : 1,
            createAccount || ((unlock || changePassword) &&
                              !g_modalUseRecovery));
  modalEdit(g_modalConfirmEdit, 2, createAccount || changePassword);
  modalEdit(g_modalNewPasswordEdit, 3, changePassword);
  // Report bug: combo tipo + titolo + descrizione multilinea.
  bool report = g_modalKind == ModalKind::BugReport;
  if (g_modalOpen && report) {
    ReportLayout rl = GetReportLayout();
    PositionControl(g_comboReportType, rl.typeField, true);
    PositionControl(g_reportTitleEdit,
                    RECT{rl.titleField.left + S(12), rl.titleField.top,
                         rl.titleField.right - S(12), rl.titleField.bottom},
                    true);
    PositionControl(g_reportDescEdit,
                    RECT{rl.descField.left + S(10), rl.descField.top + S(8),
                         rl.descField.right - S(10),
                         rl.descField.bottom - S(8)},
                    true);
  } else {
    PositionControl(g_comboReportType, RECT{}, false);
    PositionControl(g_reportTitleEdit, RECT{}, false);
    PositionControl(g_reportDescEdit, RECT{}, false);
  }
  if (g_deferPos) {
    EndDeferWindowPos(g_deferPos);
    g_deferPos = nullptr;
  }
  // Dopo il resize batch Windows puo' ricalcolare il rettangolo di
  // formattazione: riapplica la centratura a ogni EDIT visibile.
  for (HWND h : g_editControls) {
    auto it = g_controlPlacements.find(h);
    if (it != g_controlPlacements.end() && it->second.set &&
        it->second.visible)
      ApplyEditFormattingRect(h, it->second.r);
  }
  (void)client;
}

void LayoutControls() {
  if (!g_hwnd) return;
  if (!g_layoutControlsGuard.Enter()) {
    LogLayoutGuardOnce("LayoutControls");
    return;
  }
  for (int iter = 0; iter < fblayout::kMaxLayoutIterations; ++iter) {
    g_layoutControlsGuard.ConsumePending();
    LayoutControlsImpl();
    if (!g_layoutControlsGuard.pending) break;
    if (iter == fblayout::kMaxLayoutIterations - 1 && g_hwnd)
      PostMessageW(g_hwnd, WM_APP_LAYOUT, 0, 0);
  }
  g_layoutControlsGuard.Exit();
}
void HidePanelNativeControls() {
  // Nasconde subito (fuori dal batch DeferWindowPos e dalla cache
  // placement) i controlli nativi che non appartengono al pannello
  // corrente. LayoutControls mostra poi quelli giusti.
  auto hide = [](HWND h, bool belongs) {
    if (!h || belongs) return;
    if (IsComboControl(h))
      SendMessageW(h, CB_SHOWDROPDOWN, FALSE, 0);
    ShowWindow(h, SW_HIDE);
    ControlPlacement& placement = g_controlPlacements[h];
    placement.visible = false;
    placement.set = true;
  };
  hide(g_comboPanelMode, g_panel == PanelKind::Shields);
  hide(g_extStoreEdit, g_panel == PanelKind::Extensions);
  hide(g_extSearchEdit, g_panel == PanelKind::Extensions);
}
void InvalidatePanelArea() {
  if (!g_overlay) return;
  RECT pr = PanelRect();
  pr.left -= S(24);  // ombra a sinistra inclusa
  InvalidateOverlayRect(pr);
}
void SyncToolbar() {
  UiTab* t = ActiveTab();
  if (!t) return;
  if (GetFocus() != g_addressEdit) {
    static std::wstring lastText;
    static int64_t lastTab = -1;
    std::wstring text;
    if (t->kind == TabKind::Settings) text = L"frabrowser://settings";
    else if (t->kind == TabKind::Web) text = W(t->url);
    if (text != lastText || lastTab != t->id) {
      lastText = text;
      lastTab = t->id;
      SetControlText(g_addressEdit, text);
    }
  }
  InvalidateMain();
}

void PaintChromeTabShape(HDC dc, RECT r, COLORREF bg) {
  // Forma scheda Chrome: spalle concave alla base, angoli superiori
  // 10px, base fusa nella toolbar. Path GDI+ AA, fallback roundrect.
  ShapeGraphics sg(dc);
  if (!sg) {
    RoundRectC(dc, RECT{r.left, r.top, r.right, r.bottom + S(12)},
               S(10), bg);
    return;
  }
  float x=(float)r.left,y=(float)r.top,w=(float)(r.right-r.left),h=(float)(r.bottom-r.top);
  float rad=std::min((float)S(10),w/3), foot=(float)S(8);
  Gdiplus::GraphicsPath path;
  path.StartFigure();
  path.AddArc(x+foot,y,rad*2,rad*2,180,90);
  path.AddLine(x+foot+rad,y,x+w-foot-rad,y);
  path.AddArc(x+w-foot-rad*2,y,rad*2,rad*2,270,90);
  path.AddBezier(x+w-foot,y+rad,x+w-foot,y+h-foot,x+w-foot,y+h,x+w,y+h);
  path.AddLine(x+w,y+h,x,y+h);
  path.AddBezier(x,y+h,x+foot,y+h,x+foot,y+h-foot,x+foot,y+rad);
  path.CloseFigure();
  Gdiplus::SolidBrush brush(GpColor(bg,HoverAlphaFor(r,bg)));
  sg.g->FillPath(&brush,&path);
}
// ------------------------------------------------------------ paint main
void PaintLiquidGlass(HDC dc, RECT r, int radius, COLORREF base,
                      int alpha = 225, bool strong = false);
void PaintCaptionButtons(HDC dc) {
  if (g_fullscreen) return;
  RECT c = ClientRect(g_hwnd);
  const wchar_t* tips[] = {L"Riduci a icona", L"Ingrandisci", L"Chiudi"};
  for (int i = 0; i < 3; ++i) {
    RECT r{c.right - CaptionButtonW() * (3 - i), 0, c.right - CaptionButtonW() * (2 - i), TabStripH()};
    bool hover = g_captionHover == i + 1 &&
                 (!g_captionPressed ||
                  (g_captionPressed == i + 1 && g_captionPressInside));
    if (hover && i == 2)
      FillRectC(dc, r, RGB(0xe8, 0x11, 0x23));
    else if (hover) {
      RECT pill = r;
      InflateRect(&pill, -S(5), -S(6));
      PaintLiquidGlass(dc, pill, S(12), g_pal.hover, 225);
    }
    COLORREF col = hover && i == 2 ? RGB(255, 255, 255) : g_pal.text;
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    if (i == 0) {
      LineC(dc, cx - S(5), cy, cx + S(5), cy, col, 1);
    } else if (i == 1) {
      if (IsZoomed(g_hwnd)) {
        RECT back{cx - S(3), cy - S(6), cx + S(6), cy + S(3)};
        RoundRectC(dc, back, S(2), hover ? g_pal.hover : g_pal.strip, col, 1);
        RECT front{cx - S(6), cy - S(3), cx + S(3), cy + S(6)};
        RoundRectC(dc, front, S(2), hover ? g_pal.hover : g_pal.strip, col, 1);
      } else {
        RECT box{cx - S(5), cy - S(5), cx + S(5), cy + S(5)};
        RoundRectC(dc, box, S(2), hover ? g_pal.hover : g_pal.strip, col, 1);
      }
    } else {
      LineC(dc, cx - S(5), cy - S(5), cx + S(5), cy + S(5), col, 1);
      LineC(dc, cx + S(5), cy - S(5), cx - S(5), cy + S(5), col, 1);
    }
    (void)tips;
  }
}
// Liquid Glass simulato (4.1.0): DWM acrylic e' richiesto, ma il
// backbuffer GDI e' opaco, quindi niente vera trasparenza desktop.
// Simulazione dichiarata: aurora colorata morbida dietro superfici
// traslucide, gradiente, highlight speculare superiore, bordo
// luminoso, rifrazione offset in basso, ombre morbide dei caller.
COLORREF AuroraColor(int i) {
  const COLORREF hues[] = {AccentColor(), RGB(0x7c,0x5c,0xff),
                           RGB(0x40,0xc4,0xff), RGB(0xff,0x5c,0xa8),
                           RGB(0x40,0xe0,0xb0)};
  COLORREF h = hues[std::max(0, std::min(4, i))];
  return MixColor(h, g_pal.strip, g_pal.light ? 0.45 : 0.25);
}
struct AuroraCacheEntry { HBITMAP bmp=nullptr; int w=0,h=0; uint64_t key=0; };
std::vector<AuroraCacheEntry> g_auroraCache;
void PaintAuroraBackdropRaw(HDC dc, RECT r, const RECT& dirty);
void PaintAuroraBackdrop(HDC dc, RECT r, const RECT& dirty) {
  RECT in{};
  if (!IntersectRect(&in, &r, &dirty)) return;
  MaskFillRect(dc, in, g_pal.light ? 132 : 150);
  int w = std::max(1L, r.right - r.left), h = std::max(1L, r.bottom - r.top);
  uint64_t key = HashMix64((uint64_t)w, (uint64_t)h);
  key = HashMix64(key, (uint64_t)g_pal.strip);
  key = HashMix64(key, (uint64_t)g_pal.toolbar);
  key = HashMix64(key, (uint64_t)AccentColor());
  key = HashMix64(key, g_pal.light ? 1 : 0);
  for (auto& e : g_auroraCache) {
    if (e.bmp && e.w == w && e.h == h && e.key == key) {
      HDC mem = CreateCompatibleDC(dc);
      HGDIOBJ old = SelectObject(mem, e.bmp);
      BitBlt(dc, in.left, in.top, in.right - in.left, in.bottom - in.top,
             mem, in.left - r.left, in.top - r.top, SRCCOPY);
      SelectObject(mem, old); DeleteDC(mem);
      return;
    }
  }
  HDC mem = CreateCompatibleDC(dc);
  HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
  HGDIOBJ old = SelectObject(mem, bmp);
  RECT local{0, 0, w, h};
  HDC savedMask = g_maskDc; HDC savedColor = g_maskColorDc;
  Gdiplus::Graphics* savedMaskG = g_maskGraphics;
  g_maskDc = nullptr; g_maskColorDc = nullptr; g_maskGraphics = nullptr;
  Gdiplus::Graphics* savedPaintG = g_paintGraphics; HDC savedPaintDc = g_paintGraphicsDc;
  g_paintGraphics = nullptr; g_paintGraphicsDc = nullptr;
  PaintAuroraBackdropRaw(mem, local, local);
  g_maskDc = savedMask; g_maskColorDc = savedColor; g_maskGraphics = savedMaskG;
  g_paintGraphics = savedPaintG; g_paintGraphicsDc = savedPaintDc;
  if (g_auroraCache.size() >= 4) {
    DeleteObject(g_auroraCache.front().bmp);
    g_auroraCache.erase(g_auroraCache.begin());
  }
  g_auroraCache.push_back(AuroraCacheEntry{bmp, w, h, key});
  BitBlt(dc, in.left, in.top, in.right - in.left, in.bottom - in.top,
         mem, in.left - r.left, in.top - r.top, SRCCOPY);
  SelectObject(mem, old); DeleteDC(mem);
}
void PaintAuroraBackdropRaw(HDC dc, RECT r, const RECT& dirty) {
  RECT in{};
  if (!IntersectRect(&in, &r, &dirty)) return;
  // Alpha reale shell: DWM acrylic/desktop dietro (4.1.0).
  MaskFillRect(dc, in, g_pal.light ? 132 : 150);
  ShapeGraphics sg(dc);
  if (!sg) { FillRectC(dc, in, g_pal.strip); return; }
  Gdiplus::LinearGradientBrush grad(
      Gdiplus::PointF((float)r.left, (float)r.top),
      Gdiplus::PointF((float)r.right, (float)r.bottom),
      GpColor(MixColor(g_pal.strip, AuroraColor(1), g_pal.light ? 0.18 : 0.22)),
      GpColor(MixColor(g_pal.toolbar, AuroraColor(2), g_pal.light ? 0.14 : 0.18)));
  sg.g->FillRectangle(&grad, (float)in.left, (float)in.top,
                      (float)(in.right-in.left), (float)(in.bottom-in.top));
  int w = std::max(1L, r.right-r.left), h = std::max(1L, r.bottom-r.top);
  struct Blob { double x,y,rx,ry; int hue, a; };
  const Blob blobs[] = {{0.08,0.02,0.55,0.42,0,52},{0.92,0.08,0.50,0.38,1,48},
                        {0.15,0.95,0.55,0.42,2,44},{0.88,0.92,0.52,0.40,3,42},
                        {0.52,0.48,0.42,0.34,4,30}};
  for (auto& b : blobs) {
    RECT e{(LONG)(r.left + (b.x-b.rx)*w), (LONG)(r.top + (b.y-b.ry)*h),
           (LONG)(r.left + (b.x+b.rx)*w), (LONG)(r.top + (b.y+b.ry)*h)};
    if (RectsIntersect(e, dirty))
      CircleAlphaC(dc, e, AuroraColor(b.hue),
                   g_pal.light ? (int)(b.a*0.62) : (int)(b.a*0.55));
  }
  // Velo neutro per contrasto testo sopra l'aurora.
  FillRectAlphaC(dc, in, g_pal.light ? RGB(255,255,255) : RGB(0,0,0),
                 g_pal.light ? 96 : 72);
}
void PaintLiquidGlass(HDC dc, RECT r, int radius, COLORREF base,
                      int alpha, bool strong) {
  // 4.3.2 VERA Material 3 Expressive: squircle/pill tonali, arco
  // interno secondary/tertiary, state layer evidente. Nome storico
  // mantenuto per hit/animazioni; niente speculare/striscia bianca.
  if (r.right <= r.left || r.bottom <= r.top) return;
  int w = (int)(r.right - r.left), h = (int)(r.bottom - r.top);
  int expressive = h >= S(72) || w >= S(220)
      ? std::max(radius, S(32))
      : h >= S(44) ? std::max(radius, std::min(h / 2, S(28)))
                   : std::max(radius, std::min(h / 2, S(18)));
  radius = std::max(S(8), std::min(expressive, std::min(w, h) / 2));
  COLORREF fill = MixColor(base, g_pal.surfaceContainerHigh,
                           strong ? 0.14 : 0.07);
  if (strong) fill = MixColor(fill, AccentColor(), g_pal.light ? 0.04 : 0.07);
  SquircleAlphaC(dc, r, radius, fill, alpha,
                 strong ? MixColor(g_pal.outlineVariant, AccentColor(), 0.42)
                        : g_pal.outlineVariant,
                 strong ? std::max(1, S(1)) : 1, strong ? 205 : 155);
  // Arco tonale interno: firma espressiva visibile su card/pannelli,
  // discreto sui controlli piccoli. Mai sotto EDIT (input ridipinge
  // banda opaca esatta dopo questa superficie).
  if (!g_fastSurfacePaint && w >= S(96) && h >= S(44)) {
    RECT arch = r;
    InflateRect(&arch, -S(3), -S(3));
    arch.bottom = r.top + std::max(S(14), h * 42 / 100);
    SquircleAlphaC(dc, arch, std::max(S(8), radius - S(3)),
                   strong ? g_pal.secondaryContainer
                          : g_pal.tertiaryContainer,
                   g_pal.light ? 42 : 34);
  }
}
void PaintGlassRect(HDC dc, RECT r, int radius, COLORREF base,
                    int alpha = 235) {
  PaintLiquidGlass(dc, r, radius, base, alpha, alpha >= 240);
}
// Input M3 filled/search: pillola espressiva, banda EDIT opaca
// identica al controllo nativo. Leading/trailing disegnati dai
// caller in cerchi tonali; qui niente placeholder duplicato.
void PaintGlassInput(HDC dc, RECT r, int radius, COLORREF base,
                     bool focused) {
  COLORREF editBg = LiquidEditColor(base);
  radius = (int)(r.bottom - r.top) / 2;
  PaintLiquidGlass(dc, r, radius, focused ? g_pal.surfaceContainerHighest : base,
                   252, focused);
  RECT edit = CenteredEditRect(r);
  RECT band{r.left+S(4), edit.top-S(2), r.right-S(4), edit.bottom+S(2)};
  SquircleAlphaC(dc, band, std::max(0, radius-S(4)), editBg, 255);
  SquircleAlphaC(dc, r, radius, base, 0,
                 focused ? AccentColor() : g_pal.outlineVariant,
                 focused ? std::max(2, S(2)) : 1, focused ? 255 : 170);
  if (focused) {
    RECT wave{r.left + S(18), r.bottom - S(9), r.right - S(18), r.bottom - S(3)};
    PaintWavyLine(dc, wave, AccentColor(), 170);
  }
}
void PaintMain(HDC paintDc, const RECT& dirty) {
  PerfScope perf("paint chrome");
  RECT client = ClientRect(g_hwnd);
  Painter p(g_hwnd, paintDc, client, dirty);
  HDC dc = p.mem;
  EnsureMainHits();
  g_buildHits = false;
  int64_t now = TickMs();
  if (g_fullscreen) { g_buildHits = true; return; }
  fbzen::Layout z = ZenLayout();
  RECT sidebar = ToRect(z.sidebar);
  RECT caption = ToRect(z.caption);
  RECT content = ToRect(z.content);
  ToolbarGeom tg = GetToolbarGeom();
  UiTab* active = ActiveTab();
  auto fillDirty = [&](RECT r, COLORREF c) {
    RECT in{};
    if (IntersectRect(&in, &r, &dirty)) FillRectC(dc, in, c);
  };
  // Sfondo shell Liquid Glass: aurora a tutta altezza (niente sheen
  // a meta' sidebar che creava una banda orizzontale) + velo sidebar.
  PaintAuroraBackdrop(dc, client, dirty);
  if (RectsIntersect(dirty, sidebar)) {
    RECT rail = sidebar;
    InflateRect(&rail, -S(8), -S(8));
    SquircleAlphaC(dc, rail, S(36), g_pal.surfaceContainerLow,
                   g_pal.light ? 218 : 205, g_pal.outlineVariant, 1, 130);
    RECT blob{rail.left - S(54), rail.top - S(34), rail.left + S(118),
              rail.top + S(112)};
    PaintOrganicBlob(dc, blob, g_pal.secondaryContainer,
                     g_pal.light ? 92 : 70);
    RECT blob2{rail.right - S(92), rail.bottom - S(126),
               rail.right + S(44), rail.bottom + S(28)};
    PaintOrganicBlob(dc, blob2, g_pal.tertiaryContainer,
                     g_pal.light ? 78 : 58);
  }
  if (RectsIntersect(dirty, sidebar)) {
    RECT in{};
    if (IntersectRect(&in, &sidebar, &dirty)) {
      FillRectAlphaC(dc, in, g_pal.light ? RGB(255,255,255) : g_pal.toolbar,
                     g_pal.light ? 96 : 118);
      FillRectAlphaC(dc, RECT{in.left, in.top, in.left+1, in.bottom},
                     RGB(255,255,255), g_pal.light ? 34 : 28);
    }
    LineC(dc, sidebar.right - 1, 0, sidebar.right - 1, sidebar.bottom,
          MixColor(g_pal.border, RGB(255,255,255), 0.30), 1);
  }
  // Card flottante: ombra a strati + bordo attorno al contenuto.
  {
    RECT frame = content;
    InflateRect(&frame, S(12), S(12));
    if (RectsIntersect(dirty, frame)) {
      for (int i = 2; i >= 1; --i) {
        RECT sh = content;
        InflateRect(&sh, S(3) * i, S(3) * i);
        OffsetRect(&sh, 0, S(2));
        RoundRectAlphaC(dc, sh, z.radius + S(3) * i, RGB(0, 0, 0),
                        g_pal.light ? 12 : 22);
      }
      RECT border = content;
      InflateRect(&border, 1, 1);
      RoundRectAlphaC(dc, border, z.radius + 1, g_pal.panel, 0,
                      g_pal.border, 1);
    }
  }
  // Titolo scheda nella striscia caption (area drag).
  if (active && RectsIntersect(dirty, caption)) {
    std::string label = active->title.empty() ? "FraBrowser" : active->title;
    RECT chip{caption.left + S(14), caption.top + S(7),
              std::min((long)client.right - CaptionWidth() - S(12),
                       (long)caption.left + S(360)),
              caption.bottom - S(7)};
    if (chip.right > chip.left + S(72))
      SquircleAlphaC(dc, chip, (chip.bottom-chip.top)/2,
                     g_pal.surfaceContainer, 205, g_pal.outlineVariant, 1, 120);
    TextC(dc, W(label),
          RECT{chip.left + S(16), caption.top,
               std::max((long)chip.left + S(16), (long)chip.right - S(12)),
               caption.bottom},
          g_pal.text, 13, FW_SEMIBOLD);
  }
  if (RectsIntersect(dirty, RECT{client.right - CaptionWidth(), 0,
                                   client.right, TabStripH()}))
    PaintCaptionButtons(dc);
  // Barra caricamento Material: interamente sopra la card, nella
  // fascia caption, con track tonale. Mai sul bordo/angolo della
  // pagina (4.3.2: niente strisciolina blu sporgente) e dipinta
  // anche quando il dirty non tocca la sidebar.
  {
    RECT track{content.left + S(24), content.top - S(10),
               content.right - S(24), content.top - S(6)};
    if (track.right > track.left && RectsIntersect(dirty, track)) {
      RoundRectAlphaC(dc, track, S(2), g_pal.surfaceContainerHighest, 170);
      if (active && active->loading) {
        double phase = (now % 1150) / 1150.0;
        int tw = (int)(track.right - track.left);
        int w = tw * 2 / 5;
        int x = track.left - w + (int)((tw + w) * phase);
        RECT bar{std::max((long)track.left, (long)x), track.top,
                 std::min((long)track.right, (long)(x + w)), track.bottom};
        if (bar.right > bar.left) RoundRectC(dc, bar, S(2), AccentColor());
      }
    }
  }
  if (!RectsIntersect(dirty, sidebar)) { g_buildHits = true; return; }

  auto glassButton = [&](RECT r, const char* id, bool enabled = true) {
    if (r.right <= r.left || !RectsIntersect(r, dirty)) return;
    bool hover = enabled && HitHovered(id);
    bool pressed = enabled && g_pressedId == id;
    RECT draw = r;
    if (hover && !pressed) {
      int grow = (int)std::lround(EaseSpring(g_hoverAnim) * S(2));
      InflateRect(&draw, grow, grow);
    }
    if (pressed) InflateRect(&draw, -S(2), -S(2));
    unsigned hash = 0;
    for (const char* q = id; *q; ++q) hash = hash * 33 + (unsigned char)*q;
    COLORREF base = pressed ? g_pal.primaryContainer
                    : hover ? g_pal.secondaryContainer
                    : hash % 3 == 0 ? g_pal.surfaceContainerHigh
                    : hash % 3 == 1 ? g_pal.tertiaryContainer
                                    : g_pal.surfaceContainer;
    PaintLiquidGlass(dc, draw, S(18), base,
                     hover || pressed ? 252 : 224, hover || pressed);
  };
  // Header: profilo + nome (estesa), toggle sidebar.
  if (!tg.compact && tg.profile.right > tg.profile.left &&
      RectsIntersect(tg.profile, dirty)) {
    UserProfile* profile = ActiveProfilePtr();
    if (HitHovered("profile"))
      SquircleAlphaC(dc, tg.profile, S(18), g_pal.secondaryContainer, 245);
    RECT avatar = tg.profile;
    InflateRect(&avatar, -S(3), -S(3));
    COLORREF color = profile ? ProfileColor(*profile) : AccentColor();
    PaintScallopBadge(dc, avatar, color, 255);
    TextC(dc, profile ? W(profile->avatar) : L"F", avatar,
          ContrastText(color), 12, FW_SEMIBOLD,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (profile && ProfileHasAccount(*profile)) {
      RECT dot{avatar.right - S(7), avatar.bottom - S(7), avatar.right,
               avatar.bottom};
      CircleC(dc, dot, g_profileLocked ? RGB(0xd9, 0x30, 0x25)
                                       : RGB(0x1e, 0x8e, 0x3e),
              g_pal.toolbar, 1);
    }
    TextC(dc, L"FraBrowser",
          RECT{tg.profile.right + S(12), tg.profile.top - S(2),
               tg.sidebarToggle.left - S(6), tg.profile.top + S(28)},
          g_pal.text, 18, FW_SEMIBOLD);
    TextC(dc, L"Material Expressive",
          RECT{tg.profile.right + S(12), tg.profile.top + S(25),
               tg.sidebarToggle.left - S(6), tg.profile.bottom + S(2)},
          g_pal.muted, 10, FW_SEMIBOLD);
  }
  glassButton(tg.sidebarToggle, "sidebar-toggle");
  {
    RECT r = tg.sidebarToggle;
    int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    RoundRectAlphaC(dc, RECT{cx - S(9), cy - S(8), cx + S(9), cy + S(8)},
                    S(3), g_pal.text, 0, g_pal.text, 1);
    LineC(dc, cx - S(3), cy - S(8), cx - S(3), cy + S(8), g_pal.text, 1);
  }
  // Navigazione.
  auto navButton = [&](RECT r, const char* id, bool enabled, int icon) {
    if (!RectsIntersect(r, dirty)) return;
    glassButton(r, id, enabled);
    COLORREF c = enabled ? g_pal.text : g_pal.border;
    switch (icon) {
      case 0: IconBack(dc, r, c); break;
      case 1: IconForward(dc, r, c); break;
      case 2: {
        double ang = active && active->loading
                         ? (now % 800) * 360.0 / 800.0 : 0;
        IconReload(dc, r, c, ang);
        break;
      }
      case 3: IconHome(dc, r, c); break;
    }
  };
  navButton(tg.back, "back", active && active->canBack, 0);
  navButton(tg.fwd, "fwd", active && active->canForward, 1);
  navButton(tg.reload, "reload", active && active->kind == TabKind::Web, 2);
  navButton(tg.home, "home", true, 3);
  // Barra indirizzi glass (compatta: pulsante ricerca che espande).
  if (RectsIntersect(tg.omni, dirty)) {
    if (tg.compact) {
      glassButton(tg.omni, "address-compact");
      IconSearch(dc, tg.omni, g_pal.text);
    } else {
      PaintGlassInput(dc, tg.omni, S(14), g_pal.pill, g_addressFocused);
      SquircleAlphaC(dc, tg.lock, S(16),
                     HitHovered("site-options") || g_panel == PanelKind::Site
                         ? g_pal.secondaryContainer
                         : g_pal.tertiaryContainer,
                     248, g_pal.outlineVariant, 1, 110);
      if (active && active->kind == TabKind::Web &&
          StartsWith(active->url, "http://"))
        IconLock(dc, tg.lock, RGB(0xd9, 0x30, 0x25));
      else
        IconTune(dc, tg.lock, g_pal.muted);
      bool isBm = false;
      if (active)
        for (auto& b : g_bookmarks)
          if (b.url == active->url) isBm = true;
      SquircleAlphaC(dc, tg.star, S(16),
                     HitHovered("star") ? g_pal.secondaryContainer
                                        : g_pal.surfaceContainerHigh,
                     248, g_pal.outlineVariant, 1, 110);
      double starScale = now < g_starPopUntil
                             ? 1 + 0.35 * std::sin((g_starPopUntil - now) /
                                                   380.0 * 3.14159265)
                             : 1;
      IconStar(dc, tg.star, isBm ? RGB(0xf9, 0xab, 0x00) : g_pal.text,
               isBm, starScale);
    }
  }
  // Preferiti verticali (barra preferiti adattata alla sidebar).
  if (g_settings.bookmarksBar && !tg.compact) {
    if (z.bookmarkRows == 0) {
      TextC(dc, L"Nessun preferito",
            RECT{z.bookmarks.left + S(8), z.bookmarks.top,
                 z.bookmarks.right - S(8), z.bookmarks.bottom},
            g_pal.muted, 12);
    }
    for (int i = 0; i < z.bookmarkRows; ++i) {
      RECT r = ToRect(fbzen::BookmarkRow(z, Dpi(), i));
      if (!RectsIntersect(r, dirty)) continue;
      PaintLiquidGlass(dc, r, S(18),
                       HitHovered("bookmark-bar", (int64_t)i)
                           ? g_pal.secondaryContainer
                           : g_pal.surfaceContainer,
                       HitHovered("bookmark-bar", (int64_t)i) ? 248 : 205,
                       HitHovered("bookmark-bar", (int64_t)i));
      IconStar(dc, RECT{r.left + S(7), r.top + S(7), r.left + S(23),
                        r.bottom - S(7)},
               RGB(0xf9, 0xab, 0x00), true);
      TextC(dc, W(g_bookmarks[(size_t)i].title),
            RECT{r.left + S(29), r.top, r.right - S(6), r.bottom},
            g_pal.text, 12);
    }
  }
  // FAB Nuova scheda: primario, grande, squircle/pill morphing.
  {
    RECT ntb = NewTabButtonRect();
    if (RectsIntersect(ntb, dirty)) {
      bool hover = HitHovered("new-tab");
      bool pressed = g_pressedId == "new-tab";
      RECT draw = ntb;
      if (hover && !pressed) {
        int grow = (int)std::lround(EaseSpring(g_hoverAnim) * S(3));
        InflateRect(&draw, grow, std::max(0, grow - 1));
      }
      if (pressed) InflateRect(&draw, -S(2), -S(2));
      SoftShadow(dc, draw, S(24), S(10), S(3), g_pal.light ? 44 : 72);
      PaintLiquidGlass(dc, draw, tg.compact ? S(24) : (draw.bottom-draw.top)/2,
                       hover ? g_pal.secondaryContainer : AccentColor(),
                       255, true);
      COLORREF fg = hover ? g_pal.onSecondaryContainer
                          : ContrastText(AccentColor());
      int cx = tg.compact ? (draw.left + draw.right) / 2 : draw.left + S(30);
      int cy = (draw.top + draw.bottom) / 2;
      RECT plusBadge{cx - S(17), cy - S(17), cx + S(17), cy + S(17)};
      PaintScallopBadge(dc, plusBadge,
                        hover ? g_pal.primaryContainer
                              : MixColor(AccentColor(), RGB(255,255,255), 0.22),
                        255);
      LineC(dc, cx - S(8), cy, cx + S(8), cy, fg, 2);
      LineC(dc, cx, cy - S(8), cx, cy + S(8), fg, 2);
      if (!tg.compact) {
        TextC(dc, L"Nuova scheda",
              RECT{draw.left + S(56), draw.top, draw.right - S(44), draw.bottom},
              fg, 15, FW_SEMIBOLD);
        RECT kbd{draw.right - S(42), cy - S(13), draw.right - S(12), cy + S(13)};
        SquircleAlphaC(dc, kbd, S(10),
                       hover ? g_pal.surfaceContainerHigh
                             : MixColor(AccentColor(), RGB(255,255,255), 0.20),
                       235);
        TextC(dc, L"+", kbd, fg, 15, FW_SEMIBOLD,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      }
    }
  }
  if (!tg.compact && RectsIntersect(RECT{z.tabsViewport.left, z.newTab.bottom, z.tabsViewport.right, z.tabsViewport.top}, dirty))
    TextC(dc, L"SCHEDE", RECT{z.tabsViewport.left + S(12), z.newTab.bottom + S(2), z.tabsViewport.right - S(12), z.tabsViewport.top - S(8)},
          g_pal.muted, 11, FW_SEMIBOLD);
    PaintWavyLine(dc, RECT{z.tabsViewport.left + S(12), z.tabsViewport.top - S(10),
                           z.tabsViewport.right - S(12), z.tabsViewport.top - S(4)},
                  g_pal.tertiaryContainer, 190);
  // Schede verticali con clip al viewport e scrollbar sottile.
  {
    RECT viewport = ToRect(z.tabsViewport);
    LayoutTabRects();
    int saved = SaveDC(dc);
    IntersectClipRect(dc, viewport.left, viewport.top, viewport.right,
                      viewport.bottom);
    if (g_paintGraphics)
      g_paintGraphics->SetClip(
          Gdiplus::RectF((float)viewport.left, (float)viewport.top,
                         (float)(viewport.right - viewport.left),
                         (float)(viewport.bottom - viewport.top)),
          Gdiplus::CombineModeIntersect);
    for (auto& t : g_uiTabs) {
      if (t.animW < 4 || !RectsIntersect(t.rect, viewport) ||
          !RectsIntersect(t.rect, dirty))
        continue;
      bool isActive = t.id == g_activeUiId;
      bool hover = HitHovered("tab", t.id);
      RECT r = t.rect;
      if (hover && g_hoverAnim < 0.999) {
        int grow = (int)std::lround(EaseSpring(g_hoverAnim) * S(3));
        InflateRect(&r, grow, std::max(0, grow - 1));
      }
      if (g_pressedId == "tab" && hover) InflateRect(&r, -S(2), -S(2));
      PaintLiquidGlass(dc, r, S(24),
                       isActive ? g_pal.primaryContainer
                                : hover ? g_pal.secondaryContainer
                                        : g_pal.surfaceContainer,
                       isActive ? 255 : hover ? 248 : 205, isActive || hover);
      if (isActive) {
        double morph = EaseSpring(g_contentAnim);
        int barH = (int)std::lround((r.bottom - r.top - S(14)) *
                                    (0.30 + 0.70 * morph));
        int barW = S(6) + (int)std::lround(morph * S(4));
        SquircleAlphaC(dc, RECT{r.left + S(5), (r.top + r.bottom - barH) / 2,
                                r.left + S(5) + barW,
                                (r.top + r.bottom + barH) / 2},
                       barW / 2, AccentColor(), 255);
      }

      if (t.group > 0) {
        const COLORREF kGroup[] = {0, RGB(0xfb,0x54,0x2b), RGB(0x1e,0x8e,0x3e),
                                   RGB(0x7b,0x1f,0xa2), RGB(0xf9,0xab,0x00),
                                   RGB(0x5f,0x63,0x68)};
        RoundRectC(dc, RECT{r.left + S(3), r.top + S(8), r.left + S(6),
                            r.bottom - S(8)},
                   S(2), kGroup[std::min(5, t.group)]);
      }
      int favSize = S(22);
      int favX = tg.compact ? (r.left + r.right - favSize) / 2
                            : r.left + S(18);
      if (!tg.compact) {
        RECT favBox{favX - S(7), r.top + S(10), favX + favSize + S(7),
                    r.bottom - S(10)};
        SquircleAlphaC(dc, favBox, S(14),
                       isActive ? g_pal.surfaceContainerHighest
                                : g_pal.tertiaryContainer,
                       isActive ? 245 : 205, g_pal.outlineVariant, 1, 100);
      }
      RECT fav{favX, r.top + (r.bottom - r.top - favSize) / 2,
               favX + favSize,
               r.top + (r.bottom - r.top - favSize) / 2 + favSize};
      if (t.loading) {
        double ang = (now % 700) * 360.0 / 700.0;
        IconReload(dc, RECT{fav.left - S(2), fav.top - S(2),
                            fav.right + S(2), fav.bottom + S(2)},
                   g_pal.muted, ang);
      } else if (t.kind == TabKind::Settings) {
        IconGear(dc, fav, isActive ? g_pal.text : g_pal.muted);
      } else if (!t.favicon.empty()) {
        DrawFavicon(dc, t.favicon, fav);
      } else {
        IconGlobe(dc, fav, g_pal.muted);
      }
      if (t.pinned)
        CircleC(dc, RECT{fav.right - S(4), fav.top - S(2), fav.right + S(2),
                         fav.top + S(4)}, AccentColor());
      if (!tg.compact) {
        std::string label = t.title.empty() ? "Nuova scheda" : t.title;
        if (t.incognito) label = "Incognito · " + label;
        if (!t.profile.empty() && t.profile != ActiveWebProfileName()) {
          std::string profileName = t.profile;
          for (const auto& profile : g_profiles)
            if (profile.webProfile == t.profile) profileName = profile.name;
          label = profileName + " · " + label;
        }
        if (t.muted) label += " (muto)";
        TextC(dc, W(label),
              RECT{fav.right + S(15), r.top, t.closeRect.left - S(4),
                   r.bottom},
              isActive ? g_pal.onPrimaryContainer : g_pal.text, 14,
              isActive ? FW_SEMIBOLD : FW_MEDIUM);
        if (t.animW > S(24)) {
          bool closeHover = HitHovered("tab-close", t.id);
          if (closeHover)
            SquircleAlphaC(dc, t.closeRect, S(10), g_pal.secondaryContainer, 248);
          int cx = (t.closeRect.left + t.closeRect.right) / 2;
          int cy = (t.closeRect.top + t.closeRect.bottom) / 2;
          LineC(dc, cx - S(4), cy - S(4), cx + S(4), cy + S(4),
                closeHover ? g_pal.text : g_pal.muted, 1);
          LineC(dc, cx + S(4), cy - S(4), cx - S(4), cy + S(4),
                closeHover ? g_pal.text : g_pal.muted, 1);
        }
      }
    }
    if (g_paintGraphics) {
      g_paintGraphics->ResetClip();
      g_paintGraphics->SetClip(Gdiplus::RectF(
          (float)dirty.left, (float)dirty.top,
          (float)(dirty.right - dirty.left),
          (float)(dirty.bottom - dirty.top)));
    }
    RestoreDC(dc, saved);
    int count = 0;
    for (auto& t : g_uiTabs) if (!t.closing) ++count;
    int contentH = count * fbzen::TabHeight(Dpi()) + std::max(0, count - 1) * fbzen::TabGap(Dpi());
    int viewH = viewport.bottom - viewport.top;
    if (contentH > viewH && viewH > 0) {
      int thumbH = std::max(S(32), viewH * viewH / contentH);
      int maxScroll = std::max(1, contentH - viewH);
      int thumbY = viewport.top + (viewH - thumbH) *
                                      (int)std::lround(g_tabScroll) /
                                      maxScroll;
      RoundRectAlphaC(dc,
                      RECT{viewport.right - S(5), thumbY,
                           viewport.right - S(2), thumbY + thumbH},
                      S(2), g_pal.muted, 110);
    }
  }
  // Fondo sidebar: estensioni + utility.
  for (size_t k = 0; k < tg.extIcons.size(); ++k) {
    size_t idx = tg.extIndices[k];
    const auto& e = g_extensions[idx];
    RECT btn = tg.extIcons[k];
    if (!RectsIntersect(btn, dirty)) continue;
    glassButton(btn, "ext-icon");
    RECT icon = btn;
    InflateRect(&icon, -S(7), -S(7));
    DrawExtIcon(dc, e, icon);
    CircleC(dc, RECT{btn.right - S(10), btn.bottom - S(10),
                     btn.right - S(3), btn.bottom - S(3)},
            e.enabled && e.inProfile ? RGB(0x1e, 0x8e, 0x3e) : g_pal.muted,
            g_pal.toolbar, 1);
  }
  if (!g_extensions.empty() && !g_profileLocked &&
      tg.extPuzzle.right > tg.extPuzzle.left &&
      RectsIntersect(tg.extPuzzle, dirty)) {
    glassButton(tg.extPuzzle, "ext-puzzle");
    IconPuzzle(dc, tg.extPuzzle, g_pal.text);
  }
  std::string host = active && active->kind == TabKind::Web
                         ? HostOfUrl(active->url) : "";
  bool siteOn = g_settings.adblock &&
                !(host.size() && IsWhitelistedUi(host));
  if (tg.shield.right > tg.shield.left && RectsIntersect(tg.shield, dirty)) {
    glassButton(tg.shield, "shield");
    double shieldScale = now < g_shieldPopUntil
                             ? 1 + 0.25 * std::sin((g_shieldPopUntil - now) /
                                                   400.0 * 3.14159265)
                             : 1;
    IconShield(dc, tg.shield, siteOn ? AccentColor() : g_pal.muted,
               shieldScale);
    int64_t blocked = active ? active->blocked : 0;
    if (blocked > 0) {
      std::string label = blocked > 99 ? "99+" : std::to_string(blocked);
      int bw = std::max(S(16), TextWidth(dc, W(label), 10, FW_BOLD) + S(8));
      RECT badge{tg.shield.right - bw + S(4), tg.shield.top - S(2),
                 tg.shield.right + S(4), tg.shield.top + S(14)};
      RoundRectC(dc, badge, S(8), AccentColor());
      TextC(dc, W(label), badge, ContrastText(AccentColor()), 10, FW_BOLD,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
  }
  auto utilButton = [&](RECT r, const char* id, int icon) {
    if (r.right <= r.left || !RectsIntersect(r, dirty)) return;
    glassButton(r, id);
    switch (icon) {
      case 0: IconHistory(dc, r, g_pal.text); break;
      case 1: IconBookmark(dc, r, g_pal.text, false); break;
      case 2: IconMenu(dc, r, g_pal.text); break;
      case 3: {
        int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        LineC(dc, cx, cy - S(8), cx, cy + S(4), g_pal.text, 2);
        LineC(dc, cx - S(5), cy - S(1), cx, cy + S(5), g_pal.text, 2);
        LineC(dc, cx + S(5), cy - S(1), cx, cy + S(5), g_pal.text, 2);
        LineC(dc, cx - S(7), cy + S(8), cx + S(7), cy + S(8), g_pal.text, 2);
        bool anyActive = false;
        for (auto& d : g_downloads)
          if (d.state == 0 && d.profile == ActiveWebProfileName())
            anyActive = true;
        if (anyActive)
          CircleC(dc, RECT{r.right - S(11), r.top + S(1), r.right - S(3),
                           r.top + S(9)}, AccentColor());
        break;
      }
    }
  };
  utilButton(tg.history, "history", 0);
  utilButton(tg.bookmarks, "bookmarks", 1);
  utilButton(tg.downloads, "downloads", 3);
  utilButton(tg.menu, "menu", 2);
  if (g_updateUi.state == "available" && tg.menu.right > tg.menu.left)
    CircleC(dc, RECT{tg.menu.right - S(11), tg.menu.top + S(1),
                     tg.menu.right - S(2), tg.menu.top + S(10)},
            AccentColor());
  g_buildHits = true;
}

// ------------------------------------------------------------ paint overlay
void PaintButton(HDC dc, RECT r, const std::wstring& label,
                 const std::string& id, bool primary = false,
                 bool danger = false, bool enabled = true,
                 int64_t data = 0) {
  bool hover = enabled && HitHovered(id, data);
  COLORREF bg = primary ? AccentColor()
                        : hover ? g_pal.secondaryContainer
                                : g_pal.surfaceContainerHigh;
  COLORREF fg = primary ? ContrastText(bg)
                        : danger ? (g_pal.light ? RGB(0xd9, 0x30, 0x25)
                                                : RGB(0xf2, 0x8b, 0x82))
                                 : g_pal.accent;
  if (!enabled) fg = g_pal.muted;
  bool pressed = enabled && g_pressedId == id;
  if (hover && !pressed && g_hoverAnim < 0.999) {
    int grow = (int)std::lround(EaseSpring(g_hoverAnim) * S(2));
    InflateRect(&r, grow, std::max(0, grow - 1));
  }
  if (pressed) InflateRect(&r, -S(2), -S(2));
  int buttonRadius = (r.bottom - r.top) / 2;
  // Liquid Glass anche in Impostazioni: il backdrop aurora e' gia'
  // ridipinto nel dirty, alpha alta evita ghost del testo vecchio.
  PaintLiquidGlass(dc, r, buttonRadius, pressed ? g_pal.primaryContainer : bg,
                   primary || pressed ? 255 : hover ? 248 : 232,
                   primary || hover || pressed);
  TextC(dc, label, r, pressed && !primary ? g_pal.onPrimaryContainer : fg,
        13, FW_SEMIBOLD,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  AddHit(g_overlayHits, r, id, data);
}
void PaintSwitchRow(HDC dc, RECT r, const std::wstring& label,
                    const std::wstring& desc, bool on,
                    const std::string& id, bool enabled = true) {
  int textRight = r.right - S(20) - S(56);
  TextC(dc, label, RECT{r.left + S(20), r.top + S(8), textRight, r.top + S(32)},
        enabled ? g_pal.text : g_pal.muted, 13);
  if (!desc.empty())
    TextC(dc, desc,
          RECT{r.left + S(20), r.top + S(34), textRight, r.bottom - S(8)},
          g_pal.muted, 12, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
  RECT sw{r.right - S(20) - S(52), r.top + (r.bottom - r.top - S(32)) / 2,
          r.right - S(20), r.top + (r.bottom - r.top + S(32)) / 2};
  DrawSwitch(dc, sw, on, enabled);
  AddHit(g_overlayHits,
         RECT{r.left, r.top, r.right, r.bottom}, id);
}
void PaintScrollbar(HDC dc, RECT track, int scroll, int contentH,
                    int viewH, const std::string& id) {
  if (contentH <= viewH) return;
  int thumbH = std::max(S(36), track.bottom - track.top > 0
                                   ? (int)((track.bottom - track.top) * viewH /
                                           std::max(1, contentH))
                                   : S(36));
  int maxScroll = std::max(1, contentH - viewH);
  int y = track.top + (track.bottom - track.top - thumbH) *
                          std::max(0, std::min(scroll, maxScroll)) / maxScroll;
  RECT thumb{track.right - S(9), y, track.right - S(3), y + thumbH};
  RoundRectAlphaC(dc, thumb, S(3), g_pal.muted, g_pal.light ? 120 : 105);
  AddHit(g_overlayHits, RECT{track.right - S(12), track.top, track.right,
                             track.bottom}, id);
}

HBITMAP g_ntBgBmp = nullptr;
int g_ntBgW = 0, g_ntBgH = 0;
bool g_ntBgLight = false;
COLORREF g_ntBgAccent = 0;
std::string g_ntBgKey;
void PaintNewTab(HDC dc, RECT content) {
  // Sfondo gradiente+punti in cache bitmap (chiave: dimensione+tema):
  // prima 48 bande + migliaia di punti ridisegnati a ogni paint.
  int bw = std::max(1L, content.right - content.left);
  int bh = std::max(1L, content.bottom - content.top);
  MaskFillRect(dc, content, 232);
  std::string bgKey = "material430" + g_settings.newTabBg + ColorHex(g_pal.ntBg1) +
                      ColorHex(g_pal.ntBg2) + ColorHex(AccentColor()) +
                      (g_pal.light ? "light" : "dark");
  if (g_ntBgBmp && g_ntBgW == bw && g_ntBgH == bh &&
      g_ntBgLight == g_pal.light && g_ntBgAccent == AccentColor() &&
      g_ntBgKey == bgKey) {
    // Solo il dirty rect (3.5.12): menu sopra Nuova scheda non deve
    // ricopiare ~914k px di sfondo a ogni frame di animazione.
    RECT in{};
    if (IntersectRect(&in, &content, &g_paintDirty)) {
      HDC mem = CreateCompatibleDC(dc);
      HGDIOBJ old = SelectObject(mem, g_ntBgBmp);
      BitBlt(dc, in.left, in.top, in.right - in.left, in.bottom - in.top,
             mem, in.left - content.left, in.top - content.top, SRCCOPY);
      SelectObject(mem, old);
      DeleteDC(mem);
    }
  } else {
  {
    ShapeGraphics sg(dc);
    if (sg) {
      if (g_settings.newTabBg == "solid") {
        FillRectC(dc, content, g_pal.ntBg1);
      } else if (g_settings.newTabBg == "minimal" ||
                 g_settings.newTabBg == "glow" ||
                 g_settings.newTabBg == "dots") {
        FillRectC(dc, content, g_pal.ntBg2);
      } else {
        Gdiplus::LinearGradientBrush grad(
            Gdiplus::PointF((float)content.left, (float)content.top),
            Gdiplus::PointF((float)content.left, (float)content.bottom),
            GpColor(g_pal.ntBg1), GpColor(g_pal.ntBg2));
        sg.g->FillRectangle(&grad, (float)content.left,
                            (float)content.top, (float)bw, (float)bh);
      }
      // Bagliori neutri/accent appena visibili (cache bitmap: costo
      // solo a resize/cambio tema, mai per frame).
      // Aurora Liquid Glass azzurra/bianca (cache bitmap).
      if (g_settings.newTabBg != "solid" && g_settings.newTabBg != "minimal")
        PaintAuroraBackdrop(dc, content, content);
      int glowR = std::max(bw, bh) / 2;
      RECT glow1{content.left - glowR / 2, content.top - glowR,
                 content.left + glowR, content.top + glowR / 2};
      if (g_settings.newTabBg != "solid" &&
          g_settings.newTabBg != "minimal" &&
          g_settings.newTabBg != "dots")
        CircleAlphaC(dc, glow1, AccentColor(),
                     g_settings.newTabBg == "glow"
                         ? (g_pal.light ? 34 : 48)
                         : (g_pal.light ? 14 : 20));
      RECT glow2{content.right - glowR, content.bottom - glowR / 2,
                 content.right + glowR / 2, content.bottom + glowR};
      if (g_settings.newTabBg != "solid" &&
          g_settings.newTabBg != "minimal" &&
          g_settings.newTabBg != "dots")
        CircleAlphaC(dc, glow2, g_pal.muted,
                     g_settings.newTabBg == "glow"
                         ? (g_pal.light ? 28 : 38)
                         : (g_pal.light ? 12 : 16));
      // Forme organiche M3 Expressive nella cache sfondo: costo solo
      // a resize/cambio tema, mai per frame.
      if (g_settings.newTabBg != "solid" && g_settings.newTabBg != "minimal") {
        PaintOrganicBlob(dc, RECT{content.left - S(90), content.top - S(70),
                                  content.left + S(300), content.top + S(260)},
                         g_pal.secondaryContainer, g_pal.light ? 105 : 78);
        PaintOrganicBlob(dc, RECT{content.right - S(320), content.top + S(30),
                                  content.right + S(80), content.top + S(330)},
                         g_pal.tertiaryContainer, g_pal.light ? 96 : 72);
        PaintOrganicBlob(dc, RECT{content.left + S(70), content.bottom - S(250),
                                  content.left + S(390), content.bottom + S(70)},
                         g_pal.primaryContainer, g_pal.light ? 82 : 64);
        PaintScallopBadge(dc, RECT{content.right - S(190), content.bottom - S(210),
                                   content.right - S(70), content.bottom - S(90)},
                          g_pal.secondaryContainer, g_pal.light ? 88 : 66);
      }
      int spacing = S(28);
      COLORREF dot = g_pal.light ? RGB(0xc9, 0xce, 0xd4)
                                 : RGB(0x3a, 0x3c, 0x41);
      if (g_settings.newTabBg == "gradient" ||
          g_settings.newTabBg == "dots")
        for (int y = content.top + S(14); y < content.bottom; y += spacing)
          for (int x = content.left + S(14); x < content.right; x += spacing)
            CircleAlphaC(dc, RECT{x - S(1), y - S(1), x + S(1), y + S(1)},
                         dot, 90);
    } else {
      FillRectC(dc, content, g_pal.ntBg2);
    }
  }
  // Salva in cache solo se il paint copre tutto il contenuto:
  // con dirty parziale il backbuffer fuori area puo' essere stale.
  if (g_paintDirty.left <= content.left && g_paintDirty.top <= content.top &&
      g_paintDirty.right >= content.right &&
      g_paintDirty.bottom >= content.bottom) {
    if (g_ntBgBmp) DeleteObject(g_ntBgBmp);
    HDC mem = CreateCompatibleDC(dc);
    g_ntBgBmp = CreateCompatibleBitmap(dc, bw, bh);
    HGDIOBJ old = SelectObject(mem, g_ntBgBmp);
    BitBlt(mem, 0, 0, bw, bh, dc, content.left, content.top, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
    g_ntBgW = bw; g_ntBgH = bh; g_ntBgLight = g_pal.light;
    g_ntBgAccent = AccentColor();
    g_ntBgKey = bgKey;
  }
  }
  int cx = (content.left + content.right) / 2;
  int cy = content.top + (content.bottom - content.top) / 2;
  int rise = (int)std::lround((1 - EaseSpring(g_contentAnim)) * S(24));
  // Riferimento Valerio: ora grande minimale, niente logo enorme.
  {
    SYSTEMTIME st{}; GetLocalTime(&st);
    wchar_t timeBuf[32] = {};
    GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr,
                   timeBuf, 32);
    RECT clock{cx - S(280), cy - S(212) + rise, cx + S(280),
               cy - S(118) + rise};
    if (RectsIntersect(clock, g_paintDirty)) {
      RECT arch{clock.left + S(70), clock.top - S(8), clock.right - S(70),
                clock.bottom + S(18)};
      SquircleAlphaC(dc, arch, S(46), g_pal.primaryContainer,
                     g_pal.light ? 150 : 128, g_pal.outlineVariant, 1, 100);
      PaintScallopBadge(dc, RECT{arch.right - S(54), arch.top - S(18),
                                 arch.right + S(8), arch.top + S(44)},
                        g_pal.tertiaryContainer, 220);
      PaintWavyLine(dc, RECT{arch.left + S(34), arch.bottom - S(18),
                             arch.right - S(34), arch.bottom - S(8)},
                    AccentColor(), 190);
      TextC(dc, std::wstring(timeBuf), clock, g_pal.onPrimaryContainer, 64,
            FW_SEMIBOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
  }
  RECT greetArea{cx - S(300), cy - S(92) + rise, cx + S(300),
                 cy - S(46) + rise};
  if (g_prefGreeting && RectsIntersect(greetArea, g_paintDirty)) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const wchar_t* hello = st.wHour < 6    ? L"Buonanotte"
                           : st.wHour < 13 ? L"Buongiorno"
                           : st.wHour < 18 ? L"Buon pomeriggio"
                                           : L"Buonasera";
    UserProfile* profile = ActiveProfilePtr();
    std::wstring greetName = profile ? W(profile->name) : L"Valerio";
    if (greetName == L"Main") greetName.clear();
    TextC(dc,
          TrW(std::wstring(hello)) +
              (greetName.empty() ? L"" : L", " + greetName),
          RECT{cx - S(300), cy - S(118) + rise, cx + S(300), cy - S(92) + rise},
          g_pal.text, 20, FW_SEMIBOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    static std::wstring whenCache;
    static int whenMinute = -1;
    static std::string whenLang;
    int minuteKey = st.wDay * 1440 + st.wHour * 60 + st.wMinute;
    if (minuteKey != whenMinute || whenLang != g_settings.language) {
      whenMinute = minuteKey;
      whenLang = g_settings.language;
      LCID lcid = LocaleNameToLCID(Utf8ToWide(LangLocale()).c_str(), 0);
      if (!lcid) lcid = LOCALE_USER_DEFAULT;
      wchar_t dateBuf[128] = {};
      GetDateFormatW(lcid, DATE_LONGDATE, &st, nullptr, dateBuf, 128);
      wchar_t timeBuf[32] = {};
      GetTimeFormatW(lcid, TIME_NOSECONDS, &st, nullptr, timeBuf, 32);
      whenCache = std::wstring(dateBuf) + L" · " + timeBuf;
      if (!whenCache.empty()) whenCache[0] = (wchar_t)towupper(whenCache[0]);
    }
    const std::wstring& when = whenCache;
    TextC(dc, when,
          RECT{cx - S(320), cy - S(92) + rise, cx + S(320), cy - S(68) + rise},
          g_pal.muted, 13, FW_NORMAL, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }
  RECT search = NewTabSearchRect();
  search.top += rise;
  search.bottom += rise;
  if (RectsIntersect(search, g_paintDirty)) {
    SoftShadow(dc, search, S(22), S(10), S(3), g_pal.light ? 42 : 70);
    PaintGlassInput(dc, search, (int)(search.bottom-search.top)/2, g_pal.pill,
                    g_focusedEdit == g_ntSearchEdit);
    RECT leading{search.left + S(7), search.top + S(7),
                 search.left + S(53), search.bottom - S(7)};
    SquircleAlphaC(dc, leading, S(18), g_pal.tertiaryContainer, 250,
                   g_pal.outlineVariant, 1, 110);
    IconSearch(dc, RECT{leading.left + S(8), leading.top + S(8),
                        leading.right - S(8), leading.bottom - S(8)},
               g_pal.onTertiaryContainer);
    RECT engine{search.right - S(104), search.top + S(7),
                search.right - S(7), search.bottom - S(7)};
    PaintLiquidGlass(dc, engine, (int)(engine.bottom-engine.top)/2, g_pal.secondaryContainer, 252, true);
    std::wstring engineName = g_settings.searchEngine == "bing" ? L"Bing"
        : g_settings.searchEngine == "duckduckgo" ? L"DuckDuckGo"
        : g_settings.searchEngine == "brave" ? L"Brave" : L"Google";
    TextC(dc, engineName, engine, g_pal.onSecondaryContainer, 12, FW_SEMIBOLD,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
  AddHit(g_overlayHits, search, "focus-ntsearch");
  if (g_prefShortcuts) {
    static std::vector<ShortcutItem> allCache;
    static std::string allCacheKey;
    std::string shortcutsKey = g_activeProfileId;
    for (const auto& c : g_customShortcuts)
      shortcutsKey += "|" + c.name + "=" + c.url;
    if (allCacheKey != shortcutsKey) {
      allCacheKey = shortcutsKey;
      allCache.clear();
      for (auto& d : kDefaultShortcuts) allCache.push_back(d);
      for (auto& c : g_customShortcuts) allCache.push_back(c);
    }
    const std::vector<ShortcutItem>& all = allCache;
    int tileW = S(132), tileH = S(132); // cella con gap: tile inset 8
    int perRow = std::max(1, std::min((int)all.size() + 1,
                                      (int)((content.right - content.left - S(32)) /
                                            tileW)));
    int rows = (int)((all.size() + 1 + perRow - 1) / perRow);
    int startY = search.bottom + S(42);
    for (size_t i = 0; i <= all.size(); ++i) {
      int row = (int)i / perRow, col = (int)i % perRow;
      int rowCount = std::min(perRow, (int)all.size() + 1 - row * perRow);
      int rowW = rowCount * tileW;
      int x = cx - rowW / 2 + col * tileW;
      int y = startY + row * tileH + (int)std::lround(rise * (1.0 + std::min<size_t>(i, 8) * 0.12));
      RECT tile{x + S(8), y + S(8), x + tileW - S(8), y + tileH - S(8)};
      if (!RectsIntersect(tile, g_paintDirty)) continue;
      bool isAdd = i == all.size();
      bool hover = HitHovered(isAdd ? "nt-add" : "nt-shortcut", (int64_t)i);
      int lift = hover ? -(int)std::lround(EaseSpring(g_hoverAnim) * S(5)) : 0;
      RECT tileDraw = tile;
      OffsetRect(&tileDraw, 0, lift);
      COLORREF tileBase = hover ? g_pal.secondaryContainer
                          : i % 3 == 0 ? g_pal.primaryContainer
                          : i % 3 == 1 ? g_pal.tertiaryContainer
                                       : g_pal.surfaceContainerHigh;
      PaintLiquidGlass(dc, tileDraw, S(34), tileBase, hover ? 252 : 224, hover);
      RECT circle{cx, 0, cx, 0};
      circle = RECT{tile.left + (tile.right-tile.left-S(60))/2, tile.top + S(12) + lift,
                    tile.left + (tile.right-tile.left+S(60))/2,
                    tile.top + S(72) + lift};
      SoftShadow(dc, circle, S(16), S(8), S(2), g_pal.light ? 34 : 56);
      PaintScallopBadge(dc, circle, hover ? g_pal.primaryContainer : g_pal.card, 255);
      if (isAdd) {
        int ccx = (circle.left + circle.right) / 2;
        int ccy = (circle.top + circle.bottom) / 2;
        LineC(dc, ccx - S(9), ccy, ccx + S(9), ccy, g_pal.muted, 2);
        LineC(dc, ccx, ccy - S(9), ccx, ccy + S(9), g_pal.muted, 2);
        TextC(dc, L"Aggiungi",
              RECT{tile.left + S(6), tile.top + S(82) + lift, tile.right - S(6),
                   tile.bottom + lift},
              g_pal.text, 13, FW_NORMAL,
              DT_CENTER | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        AddHit(g_overlayHits, tile, "nt-add");
      } else {
        std::wstring initial = W(all[i].name.substr(0, 1));
        if (!initial.empty()) initial[0] = (wchar_t)towupper(initial[0]);
        TextC(dc, initial, circle, g_pal.text, 20, FW_SEMIBOLD,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        TextC(dc, W(all[i].name),
              RECT{tile.left + S(8), tile.top + S(82) + lift,
                   tile.right - S(8), tile.bottom + lift},
              g_pal.text, 13, FW_NORMAL,
              DT_CENTER | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        AddHit(g_overlayHits, tile, "nt-shortcut", (int64_t)i);
        if (i >= 4 && hover) {
          RECT rm{tile.right - S(28), tile.top + S(4), tile.right - S(8),
                  tile.top + S(24)};
          CircleC(dc, rm, g_pal.toolbar);
          int rcx = (rm.left + rm.right) / 2, rcy = (rm.top + rm.bottom) / 2;
          LineC(dc, rcx - S(4), rcy - S(4), rcx + S(4), rcy + S(4),
                g_pal.muted, 1);
          LineC(dc, rcx + S(4), rcy - S(4), rcx - S(4), rcy + S(4),
                g_pal.muted, 1);
          AddHit(g_overlayHits, rm, "nt-remove",
                 (int64_t)(i - 4), L"Rimuovi scorciatoia");
        }
      }
    }
    // Widget reali riferimento: calendario mese corrente + timer focus.
    {
      int wy = startY + rows * tileH + S(28) + (int)std::lround(rise * 1.6);
      int ww = std::min(S(300), (int)(content.right-content.left-S(72))/2);
      int wh = S(220);
      if (ww >= S(230) && wy + wh <= content.bottom - S(64)) {
        RECT cal{cx - ww - S(12), wy, cx - S(12), wy + wh};
        RECT tim{cx + S(12), wy, cx + ww + S(12), wy + wh};
        SoftShadow(dc, cal, S(30), S(12), S(4), g_pal.light ? 40 : 66);
        PaintLiquidGlass(dc, cal, S(32), g_pal.secondaryContainer, 238, true);
        SoftShadow(dc, tim, S(30), S(12), S(4), g_pal.light ? 40 : 66);
        PaintLiquidGlass(dc, tim, S(32), g_pal.tertiaryContainer, 238, true);
        PaintWavyLine(dc, RECT{cal.left + S(22), cal.top + S(38),
                               cal.right - S(22), cal.top + S(46)},
                      AccentColor(), 150);
        PaintWavyLine(dc, RECT{tim.left + S(22), tim.top + S(38),
                               tim.right - S(22), tim.top + S(46)},
                      AccentColor(), 150);
        SYSTEMTIME st{}; GetLocalTime(&st);
        wchar_t monthBuf[64] = {};
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &st, L"MMMM yyyy",
                       monthBuf, 64);
        std::wstring month = monthBuf;
        for (auto& ch : month) ch = (wchar_t)towupper(ch);
        TextC(dc, month, RECT{cal.left+S(20), cal.top+S(12), cal.right-S(20), cal.top+S(38)},
              g_pal.muted, 11, FW_SEMIBOLD);
        const wchar_t* dowIt[] = {L"L",L"M",L"M",L"G",L"V",L"S",L"D"};
        const wchar_t* dowEn[] = {L"M",L"T",L"W",L"T",L"F",L"S",L"S"};
        int cellW = (cal.right-cal.left-S(32))/7;
        for (int i=0;i<7;++i)
          TextC(dc, g_settings.language=="it" ? dowIt[i] : dowEn[i],
                RECT{cal.left+S(16)+i*cellW, cal.top+S(42),
                     cal.left+S(16)+(i+1)*cellW, cal.top+S(64)},
                g_pal.muted, 11, FW_MEDIUM,
                DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        std::tm tmv{}; tmv.tm_year=st.wYear-1900; tmv.tm_mon=st.wMonth-1;
        tmv.tm_mday=1; tmv.tm_hour=12; std::mktime(&tmv);
        int firstDow = (tmv.tm_wday + 6) % 7;  // lunedi=0
        static const int mdays[]={31,28,31,30,31,30,31,31,30,31,30,31};
        int dim = mdays[st.wMonth-1] +
            (st.wMonth==2 && ((st.wYear%4==0 && st.wYear%100!=0)||st.wYear%400==0) ? 1:0);
        for (int d=1; d<=dim; ++d) {
          int idx=firstDow+d-1, row=idx/7, col=idx%7;
          RECT cell{cal.left+S(16)+col*cellW, cal.top+S(66)+row*S(21),
                    cal.left+S(16)+(col+1)*cellW, cal.top+S(66)+(row+1)*S(21)};
          if (d==st.wDay) {
            RECT pill=cell; InflateRect(&pill,-S(3),-S(1));
            PaintLiquidGlass(dc,pill,S(10),AccentColor(),248,true);
          }
          TextC(dc, std::to_wstring(d), cell,
                d==st.wDay ? ContrastText(AccentColor()) : g_pal.text,
                12, d==st.wDay?FW_SEMIBOLD:FW_NORMAL,
                DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        }
        TextC(dc, L"FOCUS TIMER", RECT{tim.left+S(20),tim.top+S(12),tim.right-S(70),tim.top+S(38)},
              g_pal.muted, 11, FW_SEMIBOLD);
        TextC(dc, L"25M", RECT{tim.right-S(64),tim.top+S(12),tim.right-S(20),tim.top+S(38)},
              g_pal.muted, 11, FW_MEDIUM, DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
        int remain = g_focusRemainingSec;
        if (g_focusRunning)
          remain = std::max(0, (int)((g_focusEndTick-TickMs()+999)/1000));
        wchar_t tb[16]; swprintf(tb,16,L"%02d:%02d",remain/60,remain%60);
        TextC(dc, std::wstring(tb), RECT{tim.left+S(16),tim.top+S(62),tim.right-S(16),tim.top+S(132)},
              g_pal.text, 42, FW_MEDIUM, DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        RECT start{tim.left+S(58),tim.bottom-S(52),tim.left+S(138),tim.bottom-S(16)};
        RECT reset{tim.right-S(138),tim.bottom-S(52),tim.right-S(58),tim.bottom-S(16)};
        PaintButton(dc,start,g_focusRunning?L"Pausa":L"Start","nt-timer-toggle",true);
        PaintButton(dc,reset,L"Reset","nt-timer-reset");
      }
    }
  }
  RECT cust = CustomizeButtonRect();
  PaintLiquidGlass(dc, cust, S(24), HitHovered("nt-customize") ? g_pal.secondaryContainer : g_pal.surfaceContainerHigh, 248, HitHovered("nt-customize"));
  IconPencil(dc, RECT{cust.left + S(12), cust.top + S(8), cust.left + S(32),
                      cust.bottom - S(8)}, g_pal.text);
  TextC(dc, L"Personalizza",
        RECT{cust.left + S(36), cust.top, cust.right - S(10), cust.bottom},
        g_pal.text, 13);
  AddHit(g_overlayHits, cust, "nt-customize");
  // Report bug (3.5.5): pulsante visibile in homepage, in basso a
  // sinistra (Personalizza resta a destra).
  RECT report = ReportButtonRect();
  bool reportHover = HitHovered("nt-report");
PaintLiquidGlass(dc, report, S(24), reportHover ? g_pal.tertiaryContainer : g_pal.surfaceContainerHigh, 248, reportHover);
  IconBug(dc, RECT{report.left + S(10), report.top + S(7),
                   report.left + S(32), report.bottom - S(7)}, AccentColor());
  TextC(dc, L"Segnala bug",
        RECT{report.left + S(36), report.top, report.right - S(8),
             report.bottom},
        g_pal.text, 13);
  AddHit(g_overlayHits, report, "nt-report", 0,
         L"Segnala un bug o un'idea (email privata)");
}

void PaintProfileAvatar(HDC dc, RECT r, const UserProfile& profile,
                        int fontPx = 15) {
  COLORREF color = ProfileColor(profile);
  PaintScallopBadge(dc, r, color, 255);
  TextC(dc, W(profile.avatar), r, ContrastText(color), fontPx,
        FW_SEMIBOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}
void PaintInputBackground(HDC dc, RECT r, HWND edit) {
  bool focused = g_focusedEdit == edit;
  PaintGlassInput(dc, r, S(13), g_pal.input, focused);
}

void PaintSettingsSidebar(HDC dc, RECT content,
                          const std::vector<SetItem>& items) {
  if (!SettingsHasSidebar()) return;
  RECT side = SettingsSidebarRect();
  PaintLiquidGlass(dc, side, S(32), g_pal.surfaceContainerLow, 238, true);
  LineC(dc, side.right - 1, side.top, side.right - 1, side.bottom,
        g_pal.border, 1);
  PaintScallopBadge(dc, RECT{side.left + S(18), side.top + S(16),
                             side.left + S(58), side.top + S(56)},
                    g_pal.primaryContainer, 255);
  IconGear(dc, RECT{side.left + S(26), side.top + S(24),
                    side.left + S(50), side.top + S(48)},
           g_pal.onPrimaryContainer);
  TextC(dc, TrW(L"Impostazioni"),
        RECT{side.left + S(68), side.top + S(14), side.right - S(16),
             side.top + S(46)},
        g_pal.text, 21, FW_SEMIBOLD);
  PaintWavyLine(dc, RECT{side.left + S(68), side.top + S(46),
                         side.right - S(24), side.top + S(54)},
                g_pal.tertiaryContainer, 210);
  struct Nav { const wchar_t* label; const char* target; int icon; };
  const Nav nav[] = {
      {L"Tu e FraBrowser", "card-profiles", 0},
      {L"Aspetto", "card-appearance", 1},
      {L"Tema personalizzato", "card-theme", 2},
      {L"Ricerca", "card-search", 3},
      {L"All'avvio e download", "card-startup", 4},
      {L"Prestazioni", "card-performance", 5},
      {L"Privacy", "card-privacy", 6},
      {L"Shields", "card-shields", 7},
      {L"Informazioni", "card-about", 8},
  };
  int active = 0;
  for (int i = 0; i < 9; ++i) {
    const SetItem* item = FindSetItem(items, nav[i].target);
    if (item && item->y - S(24) <= g_settingsScroll) active = i;
  }
  int y = side.top + S(72);
  for (int i = 0; i < 9; ++i) {
    RECT r{side.left + S(12), y, side.right - S(12), y + S(44)};
    bool selected = i == active;
    bool hover = HitHovered("settings-nav", i);
    if (selected || hover)
      PaintLiquidGlass(dc, r, S(22),
                       selected ? g_pal.primaryContainer
                                : g_pal.secondaryContainer,
                       selected ? 255 : 238, true);
    if (selected)
      SquircleAlphaC(dc, RECT{r.left + S(5), r.top + S(9),
                              r.left + S(11), r.bottom - S(9)},
                     S(3), AccentColor(), 255);
    COLORREF c = selected ? g_pal.text : g_pal.muted;
    RECT icon{r.left + S(14), r.top + S(10), r.left + S(34), r.bottom - S(10)};
    switch (nav[i].icon) {
      case 0: IconGlobe(dc, icon, c); break;
      case 1: IconBookmark(dc, icon, c, false); break;
      case 2: IconStar(dc, icon, c, false, 1); break;
      case 3: IconSearch(dc, icon, c); break;
      case 4: IconHome(dc, icon, c); break;
      case 5: IconHistory(dc, icon, c); break;
      case 6: IconLock(dc, icon, c); break;
      case 7: IconShield(dc, icon, c); break;
      default: IconGear(dc, icon, c); break;
    }
    TextC(dc, TrW(nav[i].label),
          RECT{r.left + S(48), r.top, r.right - S(12), r.bottom}, c, 13,
          selected ? FW_MEDIUM : FW_NORMAL);
    AddHit(g_overlayHits, r, "settings-nav", i);
    y += S(48);
  }
}
void PaintSettings(HDC dc, RECT content) {
  struct FastPaintGuard {
    bool previous;
    FastPaintGuard() : previous(g_settingsFastPaint) {
      g_settingsFastPaint = true;
    }
    ~FastPaintGuard() { g_settingsFastPaint = previous; }
  } fastGuard;
  PaintAuroraBackdrop(dc, content, g_paintDirty);
  int totalH = 0;
  const std::vector<SetItem>& items = BuildSettingsLayout(totalH);
  g_settingsContentH = totalH;
  int viewH = content.bottom - content.top;
  g_settingsScroll =
      std::max(0, std::min(g_settingsScroll, std::max(0, totalH - viewH)));
  RECT col = SettingsColumn();
  PaintSettingsSidebar(dc, content, items);
  // Solo righe visibili nel dirty rect (3.4.0). Prima: tutte le card
  // (con RoundRect anche fuori schermo per un if senza graffe) e
  // ombre a 4 strati a ogni repaint/scroll/hover.
  int rise = (int)std::lround((1 - EaseSpring(g_contentAnim)) * S(28));
  int offsetY = content.top - g_settingsScroll + rise;
  int visibleTop = std::max((int)content.top, (int)g_paintDirty.top) - offsetY - S(8);
  int visibleBottom =
      std::min((int)content.bottom, (int)g_paintDirty.bottom) - offsetY + S(8);
  size_t first = 0;
  {
    size_t lo = 0, hi = items.size();
    while (lo < hi) {
      size_t mid = lo + (hi - lo) / 2;
      if (items[mid].y + items[mid].h <= visibleTop) lo = mid + 1;
      else hi = mid;
    }
    first = lo;
  }
  size_t last = first;
  while (last < items.size() && items[last].y < visibleBottom) ++last;
  int drawnCardTop = -2;
  for (size_t i = first; i < last; ++i) {
    const SetItem& item = items[i];
    if (item.cardTop < 0 || item.cardTop == drawnCardTop) continue;
    drawnCardTop = item.cardTop;
    RECT cardRect{col.left, offsetY + item.cardTop, col.right,
                  offsetY + item.cardBottom};
    if (RectsIntersect(cardRect, g_paintDirty)) {
      int tone = std::abs(item.cardTop / std::max(1, S(120))) % 3;
      COLORREF base = tone == 0 ? g_pal.surfaceContainerLow
                      : tone == 1 ? g_pal.secondaryContainer
                                  : g_pal.tertiaryContainer;
      PaintLiquidGlass(dc, cardRect, S(32), base, 238, true);
    }
  }
  auto rowText = [&](RECT r, const std::wstring& label,
                     const std::wstring& desc, int rightPad = 230) {
    int right = std::max((int)r.left + S(140), (int)r.right - S(rightPad));
    TextC(dc, label, RECT{r.left + S(20), r.top + S(8), right, r.top + S(32)},
          g_pal.text, 13);
    if (!desc.empty())
      TextC(dc, desc,
            RECT{r.left + S(20), r.top + S(34), right, r.bottom - S(8)},
            g_pal.muted, 12, FW_NORMAL,
            DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
  };
  auto section = [&](RECT r, const std::wstring& title) {
    PaintScallopBadge(dc, RECT{r.left + S(18), r.top + S(8),
                               r.left + S(46), r.bottom - S(8)},
                      g_pal.primaryContainer, 235);
    TextC(dc, TrW(title), RECT{r.left + S(56), r.top, r.right - S(20),
                       r.bottom},
          g_pal.text, 17, FW_SEMIBOLD);
    PaintWavyLine(dc, RECT{r.left + S(56), r.bottom - S(10),
                           std::min((long)r.right - S(20),
                                    (long)r.left + S(260)),
                           r.bottom - S(4)},
                  g_pal.tertiaryContainer, 190);
  };
  auto sep = [&](RECT r) {
    LineC(dc, r.left + S(1), r.top, r.right - S(1), r.top,
          g_pal.border, 1);
  };
  for (size_t itemIndex = first; itemIndex < last; ++itemIndex) {
    const SetItem& item = items[itemIndex];
    RECT r = SetItemRect(item);
    if (r.bottom < content.top || r.top > content.bottom) continue;
    if (!RectsIntersect(r, g_paintDirty)) continue;
    const std::string& id = item.id;
    if (id == "title") {
      if (!SettingsHasSidebar())
        TextC(dc, TrW(L"Impostazioni"),
              RECT{col.left, r.top, col.right, r.bottom}, g_pal.text, 20,
              FW_MEDIUM);
    } else if (id.rfind("card-", 0) == 0) {
      std::wstring title = id == "card-profiles" ? L"Profili e account"
                           : id == "card-theme" ? L"Tema personalizzato"
                           : id == "card-appearance" ? L"Aspetto"
                           : id == "card-search" ? L"Ricerca"
                           : id == "card-startup" ? L"All'avvio"
                           : id == "card-download" ? L"Download"
                           : id == "card-performance" ? L"Prestazioni"
                           : id == "card-privacy" ? L"Privacy"
                           : id == "card-shields" ? L"Privacy e Shields"
                                                   : L"Informazioni e aggiornamenti";
      section(r, title);
    } else if (id == "profile-current") {
      sep(r);
      UserProfile* profile = ActiveProfilePtr();
      if (profile) {
        RECT avatar{r.left + S(20), r.top + S(14), r.left + S(62),
                    r.bottom - S(14)};
        PaintProfileAvatar(dc, avatar, *profile, 17);
        TextC(dc, W(profile->name),
              RECT{r.left + S(76), r.top + S(10), r.right - S(300),
                   r.top + S(36)},
              g_pal.text, 16, FW_SEMIBOLD);
        std::wstring status =
            ProfileHasAccount(*profile)
                ? L"Account locale: " + W(profile->accountUser)
                : L"Nessun account locale";
        TextC(dc, status,
              RECT{r.left + S(76), r.top + S(36), r.right - S(300),
                   r.bottom - S(8)},
              g_pal.muted, 12);
      }
      PaintButton(dc, RECT{r.right - S(288), r.top + S(16),
                           r.right - S(166), r.bottom - S(16)},
                  L"Cambia profilo", "profile-panel");
      PaintButton(dc, RECT{r.right - S(156), r.top + S(16),
                           r.right - S(20), r.bottom - S(16)},
                  L"Modifica", "profile-edit-active");
    } else if (id == "profile-actions") {
      sep(r);
      rowText(r, L"Nuovo profilo",
              L"Cookie, login, cronologia e impostazioni separati", 330);
      PaintButton(dc, RECT{r.right - S(318), r.top + S(14),
                           r.right - S(176), r.bottom - S(14)},
                  L"Crea profilo", "profile-create", true);
      UserProfile* profile = ActiveProfilePtr();
      PaintButton(dc, RECT{r.right - S(166), r.top + S(14),
                           r.right - S(20), r.bottom - S(14)},
                  profile && ProfileHasAccount(*profile)
                      ? L"Blocca profilo"
                      : L"Crea account",
                  "profile-lock-or-account");
    } else if (id == "profile-account") {
      sep(r);
      UserProfile* profile = ActiveProfilePtr();
      bool hasAccount = profile && ProfileHasAccount(*profile);
      rowText(r, L"Account FraBrowser locale",
              hasAccount
                  ? L"Nome utente e password solo su questo PC. Nessun server cloud."
                  : L"Crea nome utente e password per bloccare questo profilo su questo PC.",
              330);
      PaintButton(dc, RECT{r.right - S(318), r.top + S(18),
                           r.right - S(176), r.bottom - S(18)},
                  hasAccount ? L"Cambia password" : L"Crea account",
                  hasAccount ? "account-change-password"
                             : "account-create");
      PaintButton(dc, RECT{r.right - S(166), r.top + S(18),
                           r.right - S(20), r.bottom - S(18)},
                  L"Come funziona", "account-info");
    } else if (id == "profile-export") {
      sep(r);
      rowText(r, L"Esporta / importa profilo",
              L"Dati e tema in JSON. Cookie/login e password esclusi", 330);
      PaintButton(dc, RECT{r.right - S(318), r.top + S(14),
                           r.right - S(176), r.bottom - S(14)},
                  L"Esporta profilo", "profile-export");
      PaintButton(dc, RECT{r.right - S(166), r.top + S(14),
                           r.right - S(20), r.bottom - S(14)},
                  L"Importa profilo", "profile-import");
    } else if (id == "profile-note") {
      TextC(dc,
            L"Onesto: senza server cloud non esiste recupero via email. "
            L"Conserva il codice di recupero. Il blocco e' locale e non "
            L"cifra i file WebView2 sul disco.",
            RECT{r.left + S(20), r.top + S(8), r.right - S(20),
                 r.bottom - S(6)},
            g_pal.muted, 12, FW_NORMAL,
            DT_LEFT | DT_TOP | DT_WORDBREAK);
    } else if (id == "theme-custom") {
      sep(r);
      PaintSwitchRow(dc, r, L"Usa tema personalizzato",
                     L"Colori, sfondo Nuova scheda, raggi e densita' di questo profilo",
                     g_settings.customTheme, "set-customtheme");
    } else if (id == "theme-presets") {
      sep(r);
      rowText(r, L"Preset", L"Un tocco e anteprima immediata", 430);
      const COLORREF colors[] = {RGB(0xf4,0x5d,0x22), RGB(0x9b,0x5c,0xff),
                                 RGB(0x22,0xa7,0xf0), RGB(0x35,0xb5,0x58),
                                 RGB(0xff,0x7a,0x45), RGB(0xd9,0x5d,0x26)};
      const wchar_t* names[] = {L"Fra", L"Viola", L"Oceano",
                                L"Foresta", L"Tramonto", L"Crema"};
      for (int i = 0; i < 6; ++i) {
        RECT sw{r.right - S(420) + i * S(68), r.top + S(12),
                r.right - S(420) + i * S(68) + S(56), r.bottom - S(12)};
        RoundRectC(dc, sw, UiRadius(14), colors[i], g_pal.border, 1);
        TextC(dc, names[i], sw, ContrastText(colors[i]), 11, FW_MEDIUM,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        AddHit(g_overlayHits, sw, "theme-preset", i);
      }
    } else if (id == "theme-colors") {
      sep(r);
      rowText(r, L"Colori", L"Tocca un colore per scegliere il tuo", 20);
      struct ColorBtn { const wchar_t* label; const char* id; std::string value; };
      ColorBtn btns[] = {
          {L"Sfondo", "theme-color-bg", g_settings.customBg},
          {L"Superficie", "theme-color-surface", g_settings.customSurface},
          {L"Testo", "theme-color-text", g_settings.customText},
          {L"Accento", "theme-color-accent", g_settings.customAccent},
      };
      int bw = (r.right - r.left - S(64)) / 4;
      for (int i = 0; i < 4; ++i) {
        RECT b{r.left + S(20) + i * (bw + S(8)), r.top + S(42),
               r.left + S(20) + i * (bw + S(8)) + bw, r.bottom - S(12)};
        COLORREF c = HexColorOr(btns[i].value, AccentColor());
        RoundRectC(dc, b, UiRadius(12), c, g_pal.border, 1);
        TextC(dc, btns[i].label,
              RECT{b.left + S(8), b.top + S(3), b.right - S(8),
                   b.top + S(23)},
              ContrastText(c), 12, FW_MEDIUM,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        TextC(dc, W(btns[i].value),
              RECT{b.left + S(8), b.bottom - S(23), b.right - S(8),
                   b.bottom - S(3)},
              ContrastText(c), 11, FW_NORMAL,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        AddHit(g_overlayHits, b, btns[i].id);
      }
    } else if (id == "theme-ntcolors") {
      sep(r);
      rowText(r, L"Colori Nuova scheda", L"Inizio e fine gradiente", 330);
      struct ColorBtn { const wchar_t* label; const char* id; std::string value; };
      ColorBtn btns[] = {
          {L"Inizio", "theme-color-nt1", g_settings.customNtBg1},
          {L"Fine", "theme-color-nt2", g_settings.customNtBg2},
      };
      for (int i = 0; i < 2; ++i) {
        RECT b{r.right - S(318) + i * S(152), r.top + S(14),
                r.right - S(318) + i * S(152) + S(142), r.bottom - S(14)};
        COLORREF c = HexColorOr(btns[i].value, g_pal.ntBg1);
        RoundRectC(dc, b, UiRadius(12), c, g_pal.border, 1);
        TextC(dc, btns[i].label, b, ContrastText(c), 12, FW_MEDIUM,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        AddHit(g_overlayHits, b, btns[i].id);
      }
    } else if (id == "newtabbg") {
      sep(r);
      rowText(r, L"Sfondo Nuova scheda",
              L"Gradiente, tinta unita, bagliori, punti o minimo");
    } else if (id == "themeradius") {
      sep(r);
      rowText(r, L"Angoli arrotondati",
              L"Raggi di schede, barra, menu, card e pulsanti", 250);
      RECT minus{r.right - S(238), r.top + S(14), r.right - S(190),
                 r.bottom - S(14)};
      RECT plus{r.right - S(68), r.top + S(14), r.right - S(20),
                r.bottom - S(14)};
      PaintButton(dc, minus, L"−", "theme-radius-minus");
      RECT track{minus.right + S(12), (r.top+r.bottom)/2 - S(3),
                 plus.left - S(12), (r.top+r.bottom)/2 + S(3)};
      SquircleAlphaC(dc, track, S(3), g_pal.surfaceContainerHighest, 255);
      double frac = std::max(0, std::min(28, g_settings.cornerRadius)) / 28.0;
      RECT fill = track;
      fill.right = track.left + (int)std::lround((track.right-track.left)*frac);
      if (fill.right > fill.left) SquircleAlphaC(dc, fill, S(3), AccentColor(), 255);
      int thumbX = fill.right;
      PaintScallopBadge(dc, RECT{thumbX-S(11), (r.top+r.bottom)/2-S(11),
                                 thumbX+S(11), (r.top+r.bottom)/2+S(11)},
                        g_pal.primaryContainer, 255);
      TextC(dc, W(std::to_string(g_settings.cornerRadius) + " px"),
            RECT{minus.right, r.top, plus.left, r.top + S(24)}, g_pal.text, 12,
            FW_SEMIBOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      PaintButton(dc, plus, L"+", "theme-radius-plus");
    } else if (id == "themedensity") {
      sep(r);
      rowText(r, L"Densita'", L"Compatta, comoda o spaziosa");
    } else if (id == "theme-preview") {
      sep(r);
      rowText(r, L"Anteprima", L"Si aggiorna subito mentre cambi tema", 20);
      RECT preview{r.left + S(20), r.top + S(64), r.right - S(20),
                   r.bottom - S(14)};
      SoftShadow(dc, preview, UiRadius(18), S(8), S(2),
                 g_pal.light ? 24 : 38);
      RoundRectC(dc, preview, UiRadius(18), g_pal.ntBg2, g_pal.border, 1);
      {
        ShapeGraphics sg(dc);
        if (sg && g_settings.newTabBg != "solid" &&
            g_settings.newTabBg != "minimal") {
          Gdiplus::LinearGradientBrush grad(
              Gdiplus::PointF((float)preview.left, (float)preview.top),
              Gdiplus::PointF((float)preview.left, (float)preview.bottom),
              GpColor(g_pal.ntBg1), GpColor(g_pal.ntBg2));
          Gdiplus::GraphicsPath path;
          Gdiplus::RectF rf((float)preview.left, (float)preview.top,
                            (float)(preview.right - preview.left),
                            (float)(preview.bottom - preview.top));
          AddRoundedPath(path, rf, (float)UiRadius(18));
          sg.g->FillPath(&grad, &path);
        }
      }
      RECT bar{preview.left + S(12), preview.top + S(10),
               preview.right - S(12), preview.top + S(42)};
      RoundRectC(dc, bar, UiRadius(14), g_pal.toolbar, g_pal.border, 1);
      RECT tab{bar.left + S(8), bar.top + S(7), bar.left + S(132),
               bar.bottom - S(7)};
      RoundRectC(dc, tab, UiRadius(10), g_pal.tabActive, g_pal.border, 1);
      TextC(dc, L"Nuova scheda",
            RECT{tab.left + S(10), tab.top, tab.right - S(6), tab.bottom},
            g_pal.text, 12);
      RECT omni{bar.left + S(142), bar.top + S(7), bar.right - S(92),
                bar.bottom - S(7)};
      RoundRectC(dc, omni, UiRadius(12), g_pal.pill, AccentColor(), 1);
      TextC(dc, L"Cerca o scrivi un indirizzo",
            RECT{omni.left + S(12), omni.top, omni.right - S(8),
                 omni.bottom},
            g_pal.muted, 12);
      if (UserProfile* profile = ActiveProfilePtr()) {
        RECT avatar{bar.right - S(82), bar.top + S(5), bar.right - S(52),
                    bar.bottom - S(5)};
        PaintProfileAvatar(dc, avatar, *profile, 12);
      }
      RECT accentBtn{bar.right - S(44), bar.top + S(7), bar.right - S(8),
                     bar.bottom - S(7)};
      RoundRectC(dc, accentBtn, UiRadius(10), AccentColor());
      TextC(dc, L"FraBrowser",
            RECT{preview.left + S(24), preview.top + S(48),
                 preview.right - S(24), preview.top + S(76)},
            g_pal.text, 24, FW_MEDIUM,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      RECT search{preview.left + S(120), preview.top + S(80),
                  preview.right - S(120), preview.top + S(108)};
      if (search.right > search.left + S(80)) {
        RoundRectC(dc, search, UiRadius(17), g_pal.pill, g_pal.border, 1);
        TextC(dc, L"Cerca",
              RECT{search.left + S(16), search.top, search.right - S(10),
                   search.bottom},
              g_pal.muted, 13);
      }
    } else if (id == "theme-reset") {
      sep(r);
      rowText(r, L"Ripristina tema FraBrowser",
              L"Torna a scuro neutro, accento arancione e raggi standard",
              220);
      PaintButton(dc, RECT{r.right - S(208), r.top + S(14),
                           r.right - S(20), r.bottom - S(14)},
                  L"Ripristina", "theme-reset");
    } else if (id == "language") {
      sep(r); rowText(r, L"Lingua", L"Lingua dell'interfaccia");
    } else if (id == "theme") {
      sep(r); rowText(r, L"Tema", L"Scuro, chiaro oppure uguale a Windows");
    } else if (id == "accent") {
      sep(r); rowText(r, L"Colore accento", L"Interruttori, caricamento e badge");
    } else if (id == "bookmarksbar") {
      sep(r);
      PaintSwitchRow(dc, r, L"Preferiti in sidebar",
                     L"Elenco verticale nella sidebar (Ctrl+Shift+B)",
                     g_settings.bookmarksBar, "set-bookmarksbar");
    } else if (id == "sidebarcompact") {
      sep(r);
      PaintSwitchRow(dc, r, L"Sidebar compatta",
                     L"Solo icone, schede verticali strette",
                     g_settings.sidebarCompact, "set-sidebarcompact");
    } else if (id == "forcedark") {
      sep(r);
      PaintSwitchRow(dc, r, L"Forza tema scuro sui siti",
                     L"Scurisce le pagine chiare",
                     g_settings.forceDark, "set-forcedark");
    } else if (id == "zoom") {
      sep(r);
      rowText(r, L"Dimensione carattere",
              L"Zoom predefinito per le pagine web");
    } else if (id == "engine") {
      sep(r);
      rowText(r, L"Motore di ricerca predefinito",
              L"Usato quando scrivi parole nella barra degli indirizzi");
    } else if (id == "customsearch") {
      sep(r);
      rowText(r, L"Motore personalizzato",
              L"URL con %s al posto della ricerca, poi scegli Personalizzato",
              270);
      RECT input{r.right - S(20) - S(230),
                 r.top + (r.bottom - r.top - S(34)) / 2, r.right - S(20),
                 r.top + (r.bottom - r.top + S(34)) / 2};
      PaintInputBackground(dc, input, g_customSearchEdit);
      AddHit(g_overlayHits, input, "focus-customsearch");
    } else if (id == "startup") {
      sep(r);
      const char* vals[] = {"newtab", "session", "homepage"};
      const wchar_t* labels[] = {L"Apri la pagina Nuova scheda",
                                 L"Continua da dove avevi lasciato",
                                 L"Apri la pagina iniziale"};
      for (int i = 0; i < 3; ++i) {
        RECT row{r.left + S(20), r.top + S(12) + i * S(34), r.right - S(20),
                 r.top + S(42) + i * S(34)};
        DrawRadio(dc, RECT{row.left, row.top + S(4), row.left + S(18),
                           row.top + S(22)},
                  g_settings.startup == vals[i]);
        TextC(dc, labels[i],
              RECT{row.left + S(30), row.top, row.right, row.bottom},
              g_pal.text, 14);
        AddHit(g_overlayHits, row, "startup", i);
      }
    } else if (id == "homepage") {
      sep(r);
      rowText(r, L"Pagina iniziale",
              L"Indirizzo aperto col pulsante Home (vuoto = Nuova scheda)",
              270);
      RECT input{r.right - S(20) - S(230),
                 r.top + (r.bottom - r.top - S(34)) / 2, r.right - S(20),
                 r.top + (r.bottom - r.top + S(34)) / 2};
      PaintInputBackground(dc, input, g_homepageEdit);
      AddHit(g_overlayHits, input, "focus-homepage");
    } else if (id == "downloads") {
      sep(r);
      rowText(r, L"Cartella di download", W(WideToUtf8(g_downloadDir)), 190);
      PaintButton(dc,
                  RECT{r.right - S(20) - S(150), r.top + S(14),
                       r.right - S(20), r.bottom - S(14)},
                  L"Apri cartella", "open-downloads");
    } else if (id == "memory") {
      sep(r);
      PaintSwitchRow(dc, r, L"Risparmio memoria",
                     L"Target memoria basso anche sulla scheda attiva; inattive sospese e scartate dopo 5 minuti",
                     g_settings.memorySaver, "set-memory");
    } else if (id == "prewarm") {
      sep(r);
      PaintSwitchRow(dc, r, L"Precarica motore",
                     L"Avvia WebView2 in background poco dopo l'apertura (e quando tocchi la ricerca): prima pagina molto piu rapida, ma a Nuova scheda ferma usa decine di MB di RAM in piu",
                     g_settings.prewarmEngine, "set-prewarm");
    } else if (id == "light") {
      sep(r);
      PaintSwitchRow(dc, r, L"Modalità leggera",
                     L"Meno RAM: grafica software, massimo 2 renderer, cache/heap ridotti e target memoria basso. Richiede riavvio; disattivala se i video vanno a scatti",
                     g_settings.lightMode, "set-light");
    } else if (id == "hwaccel") {
      sep(r);
      PaintSwitchRow(dc, r, L"Accelerazione hardware",
                     L"Usa la scheda video quando la modalità leggera è spenta. Richiede riavvio",
                     g_settings.hardwareAcceleration, "set-hwaccel");
    } else if (id == "restart") {
      sep(r);
      rowText(r, L"Riavvio necessario",
              L"La modifica vale dal prossimo avvio", 190);
      PaintButton(dc,
                  RECT{r.right - S(20) - S(130), r.top + S(14),
                       r.right - S(20), r.bottom - S(14)},
                  L"Riavvia ora", "restart");
    } else if (id == "dns") {
      sep(r);
      rowText(r, L"DNS sicuro",
              L"Cifra le richieste DNS. Richiede riavvio");
    } else if (id == "tracking") {
      sep(r);
      PaintSwitchRow(dc, r, L"Prevenzione tracciamento avanzata",
                     L"Del motore WebView2, oltre a Shields. Richiede riavvio",
                     g_settings.trackingPrevention, "set-tracking");
    } else if (id == "autofill") {
      sep(r);
      PaintSwitchRow(dc, r, L"Compilazione automatica",
                     L"Moduli e indirizzi salvati dal motore",
                     g_settings.autofill, "set-autofill");
    } else if (id == "passwordsave") {
      sep(r);
      PaintSwitchRow(dc, r, L"Salva password",
                     L"Il motore propone di salvare le password dei siti",
                     g_settings.passwordSave, "set-passwordsave");
    } else if (id == "extensions") {
      sep(r);
      PaintSwitchRow(dc, r, L"Estensioni",
                     L"Chrome Web Store o cartelle con manifest.json dal menu Estensioni. Richiede riavvio",
                     g_settings.extensions, "set-extensions");
    } else if (id == "exportdata") {
      sep(r);
      rowText(r, L"Esporta dati (sync senza account)",
              L"Preferiti, cronologia e impostazioni in un file", 190);
      PaintButton(dc, RECT{r.right - S(20) - S(150), r.top + S(14),
                           r.right - S(20), r.bottom - S(14)},
                  L"Esporta", "set-export");
    } else if (id == "importdata") {
      sep(r);
      rowText(r, L"Importa dati",
              L"Sostituisce i dati locali e riavvia (backup automatico)", 190);
      PaintButton(dc, RECT{r.right - S(20) - S(150), r.top + S(14),
                           r.right - S(20), r.bottom - S(14)},
                  L"Importa", "set-import");
    } else if (id == "clear") {
      sep(r);
      struct Opt { const wchar_t* label; bool* value; const char* id; };
      Opt opts[] = {{L"Cronologia di navigazione", &g_clearHistory, "clear-history"},
                    {L"Preferiti", &g_clearBookmarks, "clear-bookmarks"},
                    {L"Cookie e cache", &g_clearCookies, "clear-cookies"}};
      for (int i = 0; i < 3; ++i) {
        RECT row{r.left + S(20), r.top + S(12) + i * S(34),
                 r.right - S(210), r.top + S(42) + i * S(34)};
        DrawCheckbox(dc, RECT{row.left, row.top + S(4), row.left + S(18),
                              row.top + S(22)}, *opts[i].value);
        TextC(dc, opts[i].label,
              RECT{row.left + S(30), row.top, row.right, row.bottom},
              g_pal.text, 14);
        AddHit(g_overlayHits, row, opts[i].id);
      }
      PaintButton(dc,
                  RECT{r.right - S(20) - S(150), r.top + S(38),
                       r.right - S(20), r.top + S(80)},
                  L"Cancella dati", "clear-data", false, true);
    } else if (id == "clearmsg") {
      TextC(dc, W(g_clearMsg),
            RECT{r.left + S(20), r.top, r.right - S(20), r.bottom},
            g_pal.muted, 13);
    } else if (id == "adblock") {
      sep(r);
      PaintSwitchRow(dc, r, L"Adblocker (Shields)",
                     L"Blocca annunci e tracker con liste EasyList ed EasyPrivacy",
                     g_settings.adblock, "set-adblock");
    } else if (id == "shieldsmode") {
      sep(r);
      rowText(r, L"Blocco annunci e tracker",
              L"Aggressivo blocca anche percorsi sospetti di terze parti");
    } else if (id == "cosmetic") {
      sep(r);
      PaintSwitchRow(dc, r, L"Nascondi contenitori annunci",
                     L"Rimuove gli spazi vuoti lasciati dagli annunci bloccati",
                     g_settings.cosmetic, "set-cosmetic");
    } else if (id == "fingerprint") {
      sep(r);
      PaintSwitchRow(dc, r, L"Blocco fingerprinting",
                     L"Rende meno precisi canvas e audio usati per tracciarti",
                     g_settings.fingerprint, "set-fingerprint");
    } else if (id == "https") {
      sep(r);
      PaintSwitchRow(dc, r, L"Upgrade a HTTPS",
                     L"Passa automaticamente alle connessioni sicure",
                     g_settings.httpsUpgrade, "set-https");
    } else if (id == "cookies") {
      sep(r);
      PaintSwitchRow(dc, r, L"Blocca cookie di terze parti",
                     L"Impedisce ai siti esterni di salvarti cookie",
                     g_settings.blockThirdPartyCookies, "set-cookies");
    } else if (id == "lists") {
      sep(r);
      std::string info = ListInfoText() + " · " +
                         FormatInt(g_adblockTotal) +
                         " bloccati in totale · " +
                         FmtTimeSaved(g_adblockTotal) + " risparmiati stimati";
      rowText(r, L"Liste filtri", W(info), 190);
      PaintButton(dc,
                  RECT{r.right - S(20) - S(150), r.top + S(18),
                       r.right - S(20), r.bottom - S(18)},
                  g_listBusy ? L"Aggiornamento…" : L"Aggiorna ora",
                  "update-lists", false, false, !g_listBusy);
    } else if (id == "listmsg") {
      TextC(dc, W(g_listMsg),
            RECT{r.left + S(20), r.top, r.right - S(20), r.bottom},
            g_pal.muted, 13);
    } else if (id == "whitelist-title") {
      sep(r);
      rowText(r, L"Siti con Shields giù (whitelist)",
              L"Su questi siti annunci e tracker non vengono bloccati", 20);
      if (g_settings.whitelist.empty())
        TextC(dc, L"Nessun sito in whitelist",
              RECT{r.left + S(20), r.bottom - S(28), r.right - S(20),
                   r.bottom - S(6)},
              g_pal.muted, 13);
    } else if (id.rfind("whitelist-", 0) == 0 && id != "whitelist-add") {
      int idx = atoi(id.c_str() + 10);
      if (idx >= 0 && idx < (int)g_settings.whitelist.size()) {
        TextC(dc, W(g_settings.whitelist[(size_t)idx]),
              RECT{r.left + S(20), r.top, r.right - S(60), r.bottom},
              g_pal.text, 14);
        RECT del{r.right - S(48), r.top + S(10), r.right - S(20),
                 r.bottom - S(10)};
        if (HitHovered("whitelist-remove", idx)) CircleC(dc, del, g_pal.hover);
        int cx = (del.left + del.right) / 2, cy = (del.top + del.bottom) / 2;
        LineC(dc, cx - S(4), cy - S(4), cx + S(4), cy + S(4), g_pal.muted, 1);
        LineC(dc, cx + S(4), cy - S(4), cx - S(4), cy + S(4), g_pal.muted, 1);
        AddHit(g_overlayHits, del, "whitelist-remove", idx,
               L"Rimuovi dalla whitelist");
      }
    } else if (id == "whitelist-add") {
      sep(r);
      RECT input{r.left + S(20), r.top + S(14), r.right - S(150),
                 r.bottom - S(14)};
      PaintInputBackground(dc, input, g_whitelistEdit);
      AddHit(g_overlayHits, input, "focus-whitelist");
      PaintButton(dc,
                  RECT{r.right - S(20) - S(110), r.top + S(14),
                       r.right - S(20), r.bottom - S(14)},
                  L"Aggiungi", "whitelist-add");
    } else if (id == "about") {
      sep(r);
      std::string about = "Versione " + std::string(kAppVersion) +
                          " · UI nativa · WebView2 " + g_webview2Version +
                          " — Il browser di Valerio";
      rowText(r, L"FraBrowser", W(about), 20);
    } else if (id == "update") {
      sep(r);
      std::string status = g_updateUi.message.empty()
                               ? "Versione attuale: " +
                                     std::string(kAppVersion)
                               : g_updateUi.message;
      rowText(r, L"Aggiornamenti", W(status),
              g_updateUi.state == "available" ? 430 : 250);
      bool busy = g_updateUi.state == "checking" ||
                  g_updateUi.state == "downloading" ||
                  g_updateUi.state == "installing" ||
                  g_updateUi.state == "ready";
      int bx = r.right - S(20);
      if (g_updateUi.state == "available") {
        PaintButton(dc, RECT{bx - S(170), r.top + S(18), bx, r.bottom - S(18)},
                    L"Scarica e installa", "update-install", true);
        bx -= S(182);
      }
      PaintButton(dc, RECT{bx - S(210), r.top + S(18), bx, r.bottom - S(18)},
                  g_updateUi.state == "checking"
                      ? L"Controllo…"
                      : L"Controlla aggiornamenti",
                  "update-check", false, false, !busy);
    } else if (id == "updateprogress") {
      RECT bar{r.left + S(20), r.top + S(6), r.right - S(20), r.top + S(12)};
      RoundRectC(dc, bar, S(3), g_pal.hover);
      RECT fill = bar;
      fill.right = bar.left + (bar.right - bar.left) *
                                  std::max(0, std::min(100, g_updateUi.progress)) /
                                  100;
      if (fill.right > fill.left)
        RoundRectC(dc, fill, S(3), RGB(0xf4, 0x5d, 0x22));
    } else if (id == "autoupdate") {
      sep(r);
      PaintSwitchRow(dc, r, L"Controllo automatico",
                     L"Controlla all'avvio se c'è una nuova versione su GitHub. Non installa mai senza la tua conferma",
                     g_settings.autoUpdateCheck, "set-autoupdate");
    } else if (id == "defaultbrowser") {
      sep(r);
      auto status = DefaultBrowserStatusCached();
      bool isDefault = status == fblogic::DefaultBrowserStatus::Default;
      bool partial = status == fblogic::DefaultBrowserStatus::Partial;
      rowText(r, L"Browser predefinito",
              isDefault
                  ? L"FraBrowser \u00e8 il browser predefinito di Windows"
                  : partial
                        ? L"FraBrowser \u00e8 predefinito solo per alcuni link/file: completa la scelta in Windows"
                        : L"Apri link e file HTML con FraBrowser: Windows chiede la conferma finale",
              270);
      PaintButton(dc,
                  RECT{r.right - S(20) - S(230), r.top + S(20),
                       r.right - S(20), r.bottom - S(20)},
                  isDefault ? L"Gestisci in Windows"
                            : L"Imposta predefinito",
                  "set-default-browser", !isDefault);
    } else if (id == "startshortcut") {
      sep(r);
      PaintSwitchRow(dc, r, L"Collegamento nel menu Start",
                     L"Crea o aggiorna FraBrowser nel menu Start, senza .exe nel nome",
                     ShortcutEnabled(false), "set-startshortcut");
    } else if (id == "desktopshortcut") {
      sep(r);
      PaintSwitchRow(dc, r, L"Collegamento sul Desktop",
                     L"Crea o aggiorna FraBrowser sul Desktop, senza .exe nel nome",
                     ShortcutEnabled(true), "set-desktopshortcut");
    }
  }
  RECT scrollbarArea{content.right - S(16), content.top, content.right,
                     content.bottom};
  if (RectsIntersect(scrollbarArea, g_paintDirty) || g_buildHits)
    PaintScrollbar(dc, content, g_settingsScroll, totalH, viewH,
                   "scroll-settings");
}

void PaintPanelList(HDC dc, RECT pr, const std::vector<LinkItem>& items,
                    const std::wstring& emptyText, bool deletable,
                    const char* openId, const char* deleteId) {
  int top = pr.top + S(72);
  int viewH = pr.bottom - top - S(12);
  int itemH = DensityPx(58);
  g_panelContentH = (int)items.size() * itemH + S(12);
  g_panelScroll = std::max(
      0, std::min(g_panelScroll, std::max(0, g_panelContentH - viewH)));
  if (items.empty()) {
    TextC(dc, emptyText,
          RECT{pr.left + S(24), top + S(24), pr.right - S(24), top + S(90)},
          g_pal.muted, 14, FW_NORMAL,
          DT_CENTER | DT_TOP | DT_WORDBREAK);
    return;
  }
  int savedDc = SaveDC(dc);
  IntersectClipRect(dc, pr.left, top, pr.right, pr.bottom - S(8));
  size_t first = g_panelScroll > 0 ? (size_t)(g_panelScroll / itemH) : 0;
  size_t last = std::min(items.size(),
                         first + (size_t)(viewH / itemH) + 2);
  for (size_t i = first; i < last; ++i) {
    int y = top + (int)i * itemH - g_panelScroll;
    RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
    if (r.bottom < top || r.top > pr.bottom) continue;
    if (HitHovered(openId, (int64_t)i))
      RoundRectC(dc, r, S(11), g_pal.hover);
    TextC(dc, W(items[i].title.empty() ? items[i].url : items[i].title),
          RECT{r.left + S(10), r.top + S(7), r.right - S(42), r.top + S(30)},
          g_pal.text, 14);
    TextC(dc, W(items[i].url),
          RECT{r.left + S(10), r.top + S(30), r.right - S(42), r.bottom - S(5)},
          g_pal.muted, 12);
    AddHit(g_overlayHits, r, openId, (int64_t)i);
    if (deletable) {
      RECT del{r.right - S(38), r.top + S(16), r.right - S(10),
               r.bottom - S(16)};
      if (HitHovered(deleteId, (int64_t)i)) CircleC(dc, del, g_pal.hover);
      int cx = (del.left + del.right) / 2, cy = (del.top + del.bottom) / 2;
      LineC(dc, cx - S(4), cy - S(4), cx + S(4), cy + S(4), g_pal.muted, 1);
      LineC(dc, cx + S(4), cy - S(4), cx - S(4), cy + S(4), g_pal.muted, 1);
      AddHit(g_overlayHits, del, deleteId, (int64_t)i, L"Rimuovi");
    }
  }
  RestoreDC(dc, savedDc);
  PaintScrollbar(dc, RECT{pr.left, top, pr.right, pr.bottom}, g_panelScroll,
                 g_panelContentH, viewH, "scroll-panel");
}
void PaintProfilesPanel(HDC dc, RECT pr) {
  TextC(dc, L"Profili e account",
        RECT{pr.left + S(16), pr.top + S(10), pr.right - S(176),
             pr.top + S(52)},
        g_pal.text, 16, FW_SEMIBOLD);
  PaintButton(dc, RECT{pr.right - S(116), pr.top + S(12),
                       pr.right - S(16), pr.top + S(48)},
              L"Nuovo", "profile-create", true);
  UserProfile* active = ActiveProfilePtr();
  if (active) {
    RECT card{pr.left + S(14), pr.top + S(60), pr.right - S(14),
              pr.top + S(132)};
    RoundRectC(dc, card, UiRadius(16), g_pal.card, g_pal.border, 1);
    RECT avatar{card.left + S(14), card.top + S(14), card.left + S(58),
                card.bottom - S(14)};
    PaintProfileAvatar(dc, avatar, *active, 17);
    TextC(dc, W(active->name),
          RECT{card.left + S(70), card.top + S(10), card.right - S(12),
               card.top + S(36)},
          g_pal.text, 16, FW_SEMIBOLD);
    std::wstring status = ProfileHasAccount(*active)
                              ? L"Account locale: " + W(active->accountUser)
                              : L"Nessun account locale";
    TextC(dc, status,
          RECT{card.left + S(70), card.top + S(36), card.right - S(12),
               card.top + S(58)},
          g_pal.muted, 12);
    TextC(dc, L"Cookie e dati separati per profilo",
          RECT{card.left + S(70), card.top + S(54), card.right - S(12),
               card.bottom - S(6)},
          g_pal.muted, 11);
  }
  int top = pr.top + S(146);
  int footerH = S(112);
  int itemH = DensityPx(64);
  int viewH = std::max(S(80), (int)(pr.bottom - footerH - top));
  g_panelContentH = (int)g_profiles.size() * itemH + S(8);
  g_panelScroll = std::max(
      0, std::min(g_panelScroll, std::max(0, g_panelContentH - viewH)));
  int savedDc = SaveDC(dc);
  IntersectClipRect(dc, pr.left, top, pr.right, top + viewH);
  for (size_t i = 0; i < g_profiles.size(); ++i) {
    const UserProfile& profile = g_profiles[i];
    int y = top + (int)i * itemH - g_panelScroll;
    RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
    if (r.bottom < top || r.top > top + viewH) continue;
    bool isActive = profile.id == g_activeProfileId;
    if (isActive || HitHovered("profile-switch", (int64_t)i))
      RoundRectC(dc, r, UiRadius(14),
                 isActive ? g_pal.hover : g_pal.card,
                 isActive ? AccentColor() : g_pal.border, 1);
    RECT avatar{r.left + S(10), r.top + S(10), r.left + S(54),
                r.bottom - S(10)};
    PaintProfileAvatar(dc, avatar, profile, 15);
    TextC(dc, W(profile.name),
          RECT{r.left + S(64), r.top + S(7), r.right - S(104),
               r.top + S(31)},
          g_pal.text, 14, isActive ? FW_MEDIUM : FW_NORMAL);
    std::wstring status = isActive ? L"Attivo"
                          : ProfileHasAccount(profile)
                              ? L"Account: " + W(profile.accountUser)
                              : L"Profilo locale";
    if (isActive && ProfileHasAccount(profile))
      status += L" · " + W(profile.accountUser);
    TextC(dc, status,
          RECT{r.left + S(64), r.top + S(31), r.right - S(104),
               r.bottom - S(6)},
          g_pal.muted, 11);
    RECT edit{r.right - S(96), r.top + S(14), r.right - S(52),
              r.bottom - S(14)};
    PaintButton(dc, edit, L"Modifica", "profile-edit", false, false,
                true, (int64_t)i);
    if (!profile.webProfile.empty() && !isActive) {
      RECT del{r.right - S(46), r.top + S(14), r.right - S(8),
               r.bottom - S(14)};
      PaintButton(dc, del, L"✕", "profile-delete", false, true, true,
                  (int64_t)i);
    }
    AddHit(g_overlayHits, r, "profile-switch", (int64_t)i);
  }
  RestoreDC(dc, savedDc);
  PaintScrollbar(dc, RECT{pr.left, top, pr.right, top + viewH},
                 g_panelScroll, g_panelContentH, viewH, "scroll-panel");
  int fy = pr.bottom - footerH + S(10);
  PaintButton(dc, RECT{pr.left + S(14), fy, pr.right - S(14), fy + S(40)},
              active && ProfileHasAccount(*active)
                  ? L"Blocca profilo attivo"
                  : L"Crea account locale",
              "profile-lock-or-account", true);
  PaintButton(dc, RECT{pr.left + S(14), fy + S(48),
                       (pr.left + pr.right) / 2 - S(4), fy + S(88)},
              L"Impostazioni", "profile-settings");
  PaintButton(dc, RECT{(pr.left + pr.right) / 2 + S(4), fy + S(48),
                       pr.right - S(14), fy + S(88)},
              L"Tema", "profile-theme-settings");
}

void PaintSitePanel(HDC dc, RECT pr) {
  UiTab* active = ActiveTab();
  bool web = active && active->kind == TabKind::Web;
  std::string url = web ? active->url : std::string();
  std::string host = web ? HostOfUrl(url) : std::string();
  bool https = StartsWith(url, "https://");
  bool http = StartsWith(url, "http://");
  SitePanelGeom g = SitePanelGeometry(pr);
  SoftShadow(dc, pr, S(12), S(10), S(3), g_pal.light ? 42 : 80);
  PaintGlassRect(dc, pr, S(14), g_pal.panel, 242);
  // Header: host + origine.
  RECT icon{pr.left + S(16), pr.top + S(14), pr.left + S(52),
            pr.top + S(50)};
  PaintLiquidGlass(dc, icon, S(12), g_pal.hover, 235);
  if (http) IconLock(dc, icon, RGB(0xd9, 0x30, 0x25));
  else IconTune(dc, icon, g_pal.text);
  TextC(dc, host.empty() ? L"Pagina interna" : W(host),
        RECT{icon.right + S(12), pr.top + S(12), pr.right - S(62),
             pr.top + S(38)}, g_pal.text, 15, FW_SEMIBOLD);
  std::wstring sub = !web ? L"Opzioni sito non disponibili qui"
                     : g_siteInfo.loaded && !g_siteInfo.origin.empty()
                         ? W(g_siteInfo.origin)
                         : L"Caricamento opzioni sito...";
  TextC(dc, sub,
        RECT{icon.right + S(12), pr.top + S(38), pr.right - S(62),
             pr.top + S(60)}, g_pal.muted, 12);
  auto divider = [&](RECT r) {
    LineC(dc, pr.left + S(16), r.top, pr.right - S(16), r.top,
          g_pal.border, 1);
  };
  auto rowText = [&](RECT r, const std::wstring& label,
                     const std::wstring& desc, int rightPad = 16) {
    TextC(dc, label,
          RECT{r.left + S(16), r.top + S(7), r.right - S(rightPad),
               r.top + S(30)}, g_pal.text, 13, FW_MEDIUM);
    TextC(dc, desc,
          RECT{r.left + S(16), r.top + S(30), r.right - S(rightPad),
               r.bottom - S(4)}, g_pal.muted, 12, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
  };
  divider(g.connection);
  rowText(g.connection,
          https ? L"Connessione sicura" : http ? L"Connessione non sicura"
                                               : L"Connessione",
          https ? L"HTTPS attivo per questo sito"
                : http ? L"HTTP: i dati non sono cifrati"
                       : L"Nessuna connessione web");
  divider(g.cookies);
  std::wstring cookieDesc = !web ? L"Nessun cookie di sito"
      : !g_siteInfo.loaded ? L"Conteggio in corso..."
      : g_siteInfo.cookieCount < 0 ? L"Conteggio non disponibile"
      : std::to_wstring(g_siteInfo.cookieCount) +
            L" cookie per questo sito";
  rowText(g.cookies, L"Cookie", cookieDesc, 124);
  PaintButton(dc, g.deleteCookies,
              g_siteCookieConfirm ? L"Conferma" : L"Elimina",
              "site-delete-cookies", false, g_siteCookieConfirm,
              web && g_siteInfo.loaded && g_siteInfo.cookieCount > 0);
  int permTitleY = g.cookies.bottom;
  TextC(dc, L"Permessi",
        RECT{pr.left + S(16), permTitleY + S(4), pr.right - S(16),
             permTitleY + S(28)}, g_pal.muted, 12, FW_SEMIBOLD);
  const wchar_t* labels[4] = {L"Fotocamera", L"Microfono",
                              L"Notifiche", L"Posizione"};
  const char* names[4] = {"camera", "microphone", "notifications",
                          "geolocation"};
  const wchar_t* states[3] = {L"Chiedi", L"Consenti", L"Blocca"};
  for (int i = 0; i < 4; ++i) {
    RECT row = g.permissions[i];
    if (i) divider(row);
    TextC(dc, labels[i],
          RECT{row.left + S(16), row.top, row.right - S(192), row.bottom},
          g_pal.text, 13);
    int current = 0;
    auto it = g_siteInfo.permissions.find(names[i]);
    if (it != g_siteInfo.permissions.end()) current = it->second;
    int segW = S(56);
    int segLeft = row.right - S(16) - segW * 3;
    RECT segBox{segLeft, row.top + S(9), row.right - S(16),
                row.bottom - S(9)};
    PaintLiquidGlass(dc, segBox, S(12), g_pal.hover, 230);
    for (int state = 0; state < 3; ++state) {
      RECT seg{segLeft + state * segW, segBox.top,
               segLeft + (state + 1) * segW, segBox.bottom};
      bool selected = current == state;
      bool enabled = web && g_siteInfo.loaded &&
                     g_siteInfo.permissionsSupported;
      if (selected)
        PaintLiquidGlass(dc, seg, S(12), AccentColor(), 248, true);
      else if (enabled && HitHovered("site-perm", i * 10 + state))
        RoundRectC(dc, seg, S(8), g_pal.border);
      TextC(dc, states[state], seg,
            selected ? ContrastText(AccentColor())
                     : enabled ? g_pal.text : g_pal.muted,
            11, selected ? FW_SEMIBOLD : FW_NORMAL,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      AddHit(g_overlayHits, seg, "site-perm", i * 10 + state);
    }
  }
  divider(g.shields);
  bool siteOn = g_settings.adblock &&
                !(host.size() && IsWhitelistedUi(host));
  if (HitHovered("site-shields"))
    PaintLiquidGlass(dc, g.shields, S(14), g_pal.hover, 228);
  rowText(g.shields, L"Shields",
          !g_settings.adblock ? L"Disattivato globalmente"
          : siteOn ? L"Attivo per questo sito"
                   : L"Disattivato per questo sito", 64);
  IconShield(dc, RECT{g.shields.right - S(48), g.shields.top + S(14),
                      g.shields.right - S(20), g.shields.bottom - S(14)},
             siteOn ? AccentColor() : g_pal.muted);
  AddHit(g_overlayHits, g.shields, "site-shields");
  divider(g.settings);
  if (HitHovered("site-settings"))
    PaintLiquidGlass(dc, g.settings, S(14), g_pal.hover, 228);
  TextC(dc, L"Impostazioni sito e privacy",
        RECT{g.settings.left + S(16), g.settings.top,
             g.settings.right - S(48), g.settings.bottom},
        g_pal.text, 13);
  TextC(dc, L"›",
        RECT{g.settings.right - S(44), g.settings.top,
             g.settings.right - S(16), g.settings.bottom},
        g_pal.muted, 18, FW_NORMAL,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  AddHit(g_overlayHits, g.settings, "site-settings");
  if (web && g_siteInfo.loaded && !g_siteInfo.permissionsSupported)
    TextC(dc, L"Runtime WebView2 senza API permessi: usa il prompt del sito.",
          RECT{pr.left + S(16), g.settings.bottom + S(6),
               pr.right - S(16), pr.bottom - S(8)},
          g_pal.muted, 11, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
}

// 4.1.4: trasformazione reale nel paint. Prima menu/pannelli
// cambiavano solo regione clip overlay: sulle card native
// (Nuova scheda/Impostazioni) comparivano istantanei.
struct AnimShift {
  HDC dc; int saved; RECT veil; int veilAlpha;
  AnimShift(HDC d, int dx, int dy, RECT r, double progress)
      : dc(d), saved(SaveDC(d)), veil(r),
        veilAlpha(fbperf::FadeVeilAlpha(progress, 44)) {
    OffsetRect(&veil, dx, dy);
    SetViewportOrgEx(dc, dx, dy, nullptr);
  }
  ~AnimShift() {
    RestoreDC(dc, saved);
    if (veilAlpha > 2)
      FillRectAlphaC(dc, veil, g_pal.strip, veilAlpha);
  }
};
void PaintCloseButton(HDC dc, RECT surface, const char* id) {
  RECT r = CloseButtonRect(surface);
  bool hover = HitHovered(id);
  PaintScallopBadge(dc, r, hover ? g_pal.secondaryContainer
                                 : g_pal.surfaceContainerHigh,
                    hover ? 255 : 242);
  int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
  int d = S(6);
  LineC(dc, cx - d, cy - d, cx + d, cy + d, g_pal.text, 2);
  LineC(dc, cx + d, cy - d, cx - d, cy + d, g_pal.text, 2);
  AddHit(g_overlayHits, r, id, 0, L"Chiudi");
}
void PaintPanel(HDC dc) {
  if (g_panelShown == PanelKind::None || g_panelAnim <= 0.001) return;
  g_fastSurfacePaint = g_panelAnim < 0.999;
  RECT pr = PanelRect();
  AnimShift shift(dc, fbperf::SlideOffset(g_panelAnim, S(34)), 0, pr, g_panelAnim);
  if (g_panelShown == PanelKind::Site) {
    PaintSitePanel(dc, pr);
    PaintCloseButton(dc, pr, "panel-close");
    return;
  }
  // Ombra morbida a sinistra + pannello sollevato.
  for (int i = S(18); i >= S(3); i -= std::max(1, S(3))) {
    int a = (int)std::lround((g_pal.light ? 34 : 72) *
                             (1.0 - (double)i / (S(20))));
    FillRectAlphaC(dc, RECT{pr.left - i, pr.top, pr.left, pr.bottom},
                   RGB(0, 0, 0), std::max(2, a / 3));
  }
  PaintGlassRect(dc, pr, S(32), g_pal.surfaceContainerLow, 248);
  if (g_panelShown == PanelKind::Downloads) {
    PaintDownloadsPanel(dc, pr);
    PaintCloseButton(dc, pr, "panel-close");
    return;
  }
  if (g_panelShown == PanelKind::Extensions) {
    PaintExtensionsPanel(dc, pr);
    PaintCloseButton(dc, pr, "panel-close");
    return;
  }
  if (g_panelShown == PanelKind::Profiles) {
    PaintProfilesPanel(dc, pr);
    PaintCloseButton(dc, pr, "panel-close");
    return;
  }
  if (g_panelShown == PanelKind::History ||
      g_panelShown == PanelKind::Bookmarks) {
    bool history = g_panelShown == PanelKind::History;
    TextC(dc, history ? L"Cronologia" : L"Preferiti",
          RECT{pr.left + S(16), pr.top + S(10), pr.right - S(130),
               pr.top + S(52)},
          g_pal.text, 16, FW_SEMIBOLD);
    if (history)
      PaintButton(dc,
                  RECT{pr.right - S(162), pr.top + S(12), pr.right - S(62),
                       pr.top + S(48)},
                  L"Svuota", "clear-history-panel");
    PaintPanelList(dc, pr, history ? g_history : g_bookmarks,
                   history ? L"Cronologia vuota."
                           : L"Nessun preferito. Premi la stella per aggiungerne uno.",
                   !history, history ? "history-open" : "bookmark-open",
                   "bookmark-delete");
    PaintCloseButton(dc, pr, "panel-close");
    return;
  }
  // Shields.
  UiTab* active = ActiveTab();
  std::string host = active && active->kind == TabKind::Web
                         ? HostOfUrl(active->url)
                         : "";
  bool globalOn = g_settings.adblock;
  bool siteOn = globalOn && !(host.size() && IsWhitelistedUi(host));
  RECT logo{pr.left + S(18), pr.top + S(18), pr.left + S(62), pr.top + S(62)};
  SoftShadow(dc, logo, S(14), S(10), S(3), g_pal.light ? 36 : 72);
  PaintLiquidGlass(dc, logo, S(14), AccentColor(), 248, true);
  IconShield(dc, RECT{logo.left + S(8), logo.top + S(8), logo.right - S(8),
                      logo.bottom - S(8)}, ContrastText(AccentColor()));
  std::wstring title = !globalOn ? L"Shields giù (globale)"
                       : siteOn  ? L"Shields su"
                                 : L"Shields giù per questo sito";
  TextC(dc, title,
        RECT{logo.right + S(12), pr.top + S(20), pr.right - S(62),
             pr.top + S(44)},
        g_pal.text, 16, FW_SEMIBOLD);
  TextC(dc, host.empty() ? L"Pagina interna" : W(host),
        RECT{logo.right + S(12), pr.top + S(44), pr.right - S(62),
             pr.top + S(64)},
        g_pal.muted, 13);
  RECT countBox{pr.left + S(18), pr.top + S(76), pr.right - S(18),
                pr.top + S(166)};
  PaintLiquidGlass(dc, countBox, S(18), g_pal.hover, 235, true);
  int64_t blocked = active ? active->blocked : 0;
  TextC(dc, W(std::to_string(blocked)),
        RECT{countBox.left, countBox.top + S(10), countBox.right,
             countBox.top + S(56)},
        AccentColor(), 34, FW_MEDIUM,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  TextC(dc, L"annunci e tracker bloccati su questo sito",
        RECT{countBox.left + S(10), countBox.top + S(56), countBox.right - S(10),
             countBox.bottom - S(8)},
        g_pal.muted, 13, FW_NORMAL, DT_CENTER | DT_TOP | DT_WORDBREAK);
  int statY = pr.top + S(176);
  int statW = (pr.right - pr.left - S(46)) / 2;
  RECT stat1{pr.left + S(18), statY, pr.left + S(18) + statW, statY + S(74)};
  RECT stat2{stat1.right + S(10), statY, pr.right - S(18), statY + S(74)};
  for (int i = 0; i < 2; ++i) {
    RECT st = i == 0 ? stat1 : stat2;
    PaintLiquidGlass(dc, st, S(18), g_pal.hover, 235, true);
    TextC(dc, i == 0 ? W(FormatInt(g_adblockTotal))
                     : W(FmtTimeSaved(g_adblockTotal)),
          RECT{st.left, st.top + S(10), st.right, st.top + S(40)},
          g_pal.text, 17, FW_SEMIBOLD, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    TextC(dc, i == 0 ? L"bloccati in totale" : L"tempo risparmiato stimato",
          RECT{st.left + S(4), st.top + S(40), st.right - S(4), st.bottom - S(6)},
          g_pal.muted, 12, FW_NORMAL, DT_CENTER | DT_TOP | DT_WORDBREAK);
  }
  int y = statY + S(86);
  auto shRow = [&](const std::wstring& label, const std::wstring& desc,
                   bool on, const std::string& id, bool enabled = true) {
    RECT r{pr.left, y, pr.right, y + S(62)};
    LineC(dc, pr.left + S(1), r.top, pr.right - S(1), r.top,
          g_pal.border, 1);
    PaintSwitchRow(dc, r, label, desc, on, id, enabled);
    y += S(62);
  };
  shRow(L"Shields per questo sito", L"Disattiva se il sito si rompe", siteOn,
        "sh-site", globalOn && !host.empty());
  {
    RECT r{pr.left, y, pr.right, y + S(62)};
    LineC(dc, pr.left + S(1), r.top, pr.right - S(1), r.top,
          g_pal.border, 1);
    TextC(dc, L"Blocco annunci e tracker",
          RECT{r.left + S(18), r.top + S(9), r.right - S(160), r.top + S(32)},
          g_pal.text, 14);
    TextC(dc, L"Aggressivo blocca anche pattern sospetti",
          RECT{r.left + S(18), r.top + S(33), r.right - S(160), r.bottom - S(4)},
          g_pal.muted, 12, FW_NORMAL, DT_LEFT | DT_TOP | DT_WORDBREAK);
    y += S(62);
  }
  shRow(L"Blocco fingerprinting", L"Canvas e audio meno precisi",
        g_settings.fingerprint, "sh-fingerprint");
  shRow(L"Upgrade a HTTPS", L"Connessioni sicure dove possibile",
        g_settings.httpsUpgrade, "sh-https");
  shRow(L"Cookie di terze parti", L"Bloccati cross-site",
        g_settings.blockThirdPartyCookies, "sh-cookies");
  TextC(dc, W("Liste: " + ListInfoText()),
        RECT{pr.left + S(18), y + S(12), pr.right - S(18), pr.bottom - S(12)},
        g_pal.muted, 12, FW_NORMAL, DT_LEFT | DT_TOP | DT_WORDBREAK);
  PaintCloseButton(dc, pr, "panel-close");
}
void PaintMenu(HDC dc) {
  if (g_menuAnim <= 0.001) return;
  g_fastSurfacePaint = g_menuAnim < 0.999;
  RECT mr = MenuRect();
  AnimShift shift(dc, 0, -fbperf::SlideOffset(g_menuAnim, S(22)), mr, g_menuAnim);
  SoftShadow(dc, mr, S(8), S(10), S(3), g_pal.light ? 42 : 80);
  PaintGlassRect(dc, mr, S(28), g_pal.surfaceContainerLow, 248);
  TextC(dc, L"Menu", RECT{mr.left + S(16), mr.top + S(10),
                          mr.right - S(58), mr.top + S(46)},
        g_pal.text, 16, FW_SEMIBOLD);
  PaintCloseButton(dc, mr, "menu-close");
  auto paintCol = [&](const MenuEntry* entries, int count, int col) {
    for (int i = 0; i < count; ++i) {
      RECT r = MenuEntryRect(mr, col, i, entries);
      if (!entries[i].id[0]) {
        LineC(dc, r.left + S(8), (r.top + r.bottom) / 2, r.right - S(8),
              (r.top + r.bottom) / 2, g_pal.border, 1);
        continue;
      }
      if (HitHovered(entries[i].id)) PaintLiquidGlass(dc, RECT{r.left-S(4),r.top,r.right+S(4),r.bottom}, S(18), g_pal.secondaryContainer, 248, true);
      std::wstring label = entries[i].label;
      if (std::string(entries[i].id) == "menu-bookmarksbar" &&
          g_settings.bookmarksBar)
        label = L"✓ " + label;
      if (std::string(entries[i].id) == "menu-split" && g_splitTabId)
        label = L"✓ " + label;
      TextC(dc, label, RECT{r.left + S(12), r.top, r.right - S(86), r.bottom},
            g_pal.text, 13);
      if (entries[i].sc && *entries[i].sc)
        TextC(dc, entries[i].sc,
              RECT{r.right - S(86), r.top, r.right - S(10), r.bottom},
              g_pal.muted, 11, FW_NORMAL,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
      AddHit(g_overlayHits, r, entries[i].id);
    }
  };
  paintCol(kMenuLeft, (int)(sizeof(kMenuLeft) / sizeof(kMenuLeft[0])), 0);
  paintCol(kMenuRight, (int)(sizeof(kMenuRight) / sizeof(kMenuRight[0])), 1);
  int midX = (mr.left + mr.right) / 2;
  LineC(dc, midX, mr.top + S(54), midX, mr.bottom - S(56), g_pal.border, 1);
  RECT zr{mr.left + S(4), mr.bottom - S(52), mr.right - S(4), mr.bottom - S(8)};
  LineC(dc, zr.left + S(8), zr.top, zr.right - S(8), zr.top, g_pal.border, 1);
  TextC(dc, L"Zoom", RECT{zr.left + S(12), zr.top, zr.left + S(90), zr.bottom},
        g_pal.text, 13);
  RECT minus{mr.right - S(132), mr.bottom - S(44), mr.right - S(104), mr.bottom - S(16)};
  RECT plus{mr.right - S(52), mr.bottom - S(44), mr.right - S(24), mr.bottom - S(16)};
  CircleC(dc, minus, HitHovered("zoom-out") ? g_pal.hover : g_pal.panel,
          g_pal.border, 1);
  CircleC(dc, plus, HitHovered("zoom-in") ? g_pal.hover : g_pal.panel,
          g_pal.border, 1);
  TextC(dc, L"−", minus, g_pal.text, 16, FW_NORMAL,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  TextC(dc, L"+", plus, g_pal.text, 16, FW_NORMAL,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  TextC(dc, W(std::to_string(g_settings.zoom) + "%"),
        RECT{minus.right, zr.top, plus.left, zr.bottom}, g_pal.muted, 13,
        FW_NORMAL, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  AddHit(g_overlayHits, minus, "zoom-out", 0, L"Riduci");
  AddHit(g_overlayHits, plus, "zoom-in", 0, L"Aumenta");
  g_fastSurfacePaint = false;
}
void PaintTabMenu(HDC dc) {
  if (g_tabMenuAnim <= 0.001) return;
  RECT mr = TabMenuRect();
  AnimShift shift(dc, 0, -fbperf::SlideOffset(g_tabMenuAnim, S(16)), mr, g_tabMenuAnim);
  SoftShadow(dc, mr, S(8), S(10), S(3), g_pal.light ? 42 : 80);
  PaintGlassRect(dc, mr, S(28), g_pal.surfaceContainerLow, 248);
  UiTab* tab = FindUiTab(g_tabMenuTabId);
  TextC(dc, L"Scheda", RECT{mr.left + S(16), mr.top + S(10),
                            mr.right - S(58), mr.top + S(46)},
        g_pal.text, 16, FW_SEMIBOLD);
  PaintCloseButton(dc, mr, "tabmenu-close-menu");
  int y = mr.top + S(52);
  for (auto& e : kTabMenu) {
    int h = e.id[0] ? DensityPx(42) : S(12);
    RECT r{mr.left + S(4), y, mr.right - S(4), y + h};
    if (!e.id[0]) {
      LineC(dc, r.left + S(8), (r.top + r.bottom) / 2, r.right - S(8),
            (r.top + r.bottom) / 2, g_pal.border, 1);
    } else {
      if (HitHovered(e.id, g_tabMenuTabId)) PaintLiquidGlass(dc, RECT{r.left-S(4),r.top,r.right+S(4),r.bottom}, S(18), g_pal.secondaryContainer, 248, true);
      std::wstring label = e.label;
      if (tab && std::string(e.id) == "tabmenu-pin" && tab->pinned)
        label = L"✓ " + label;
      if (tab && std::string(e.id) == "tabmenu-mute" && tab->muted)
        label = L"✓ " + label;
      TextC(dc, label, RECT{r.left + S(12), r.top, r.right - S(70), r.bottom},
            g_pal.text, 13);
      if (e.sc && *e.sc)
        TextC(dc, e.sc, RECT{r.right - S(70), r.top, r.right - S(10), r.bottom},
              g_pal.muted, 11, FW_NORMAL, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
      AddHit(g_overlayHits, r, e.id, g_tabMenuTabId);
    }
    y += h;
  }
}
void PaintFindBar(HDC dc) {
  if (g_findAnim <= 0.001) return;
  RECT fr = FindRect();
  AnimShift shift(dc, 0, -fbperf::SlideOffset(g_findAnim, S(18)), fr, g_findAnim);
  SoftShadow(dc, fr, S(14), S(12), S(4), g_pal.light ? 46 : 96);
  PaintGlassRect(dc, fr, S(28), g_pal.surfaceContainerLow, 248);
  PaintInputBackground(
      dc, RECT{fr.left + S(8), fr.top + S(7), fr.right - S(192),
               fr.bottom - S(7)},
      g_findEdit);
  if (!g_findCountText.empty())
    TextC(dc, W(g_findCountText),
          RECT{fr.right - S(190), fr.top, fr.right - S(128), fr.bottom},
          g_pal.muted, 12, FW_NORMAL, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
  struct B { RECT r; const wchar_t* label; const char* id; };
  B btns[] = {
      {{fr.right - S(132), fr.top + S(6), fr.right - S(100), fr.bottom - S(6)}, L"↑", "find-prev"},
      {{fr.right - S(96), fr.top + S(6), fr.right - S(64), fr.bottom - S(6)}, L"↓", "find-next"},
      {{fr.right - S(52), fr.top + S(6), fr.right - S(16), fr.bottom - S(6)}, L"✕", "find-close"},
  };
  for (auto& b : btns) {
    PaintLiquidGlass(dc, b.r, S(20),
                     HitHovered(b.id) ? g_pal.hover : g_pal.panel,
                     HitHovered(b.id) ? 244 : 232, HitHovered(b.id));
    if (std::string(b.id) == "find-close") {
      int cx = (b.r.left + b.r.right) / 2, cy = (b.r.top + b.r.bottom) / 2;
      LineC(dc, cx - S(6), cy - S(6), cx + S(6), cy + S(6), g_pal.text, 2);
      LineC(dc, cx + S(6), cy - S(6), cx - S(6), cy + S(6), g_pal.text, 2);
    } else {
      TextC(dc, b.label, b.r, g_pal.text, 14, FW_NORMAL,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    AddHit(g_overlayHits, b.r, b.id, 0, L"Chiudi");
  }
}
std::string FmtBytes(int64_t v) {
  if (v < 1024) return std::to_string(v) + " B";
  if (v < 1024 * 1024) return std::to_string(v / 1024) + " KB";
  char buf[32];
  snprintf(buf, sizeof(buf), "%.1f MB", v / 1048576.0);
  return buf;
}
void PaintDownloadsPanel(HDC dc, RECT pr) {
  TextC(dc, L"Download", RECT{pr.left + S(16), pr.top + S(10),
                              pr.right - S(196), pr.top + S(52)},
        g_pal.text, 16, FW_SEMIBOLD);
  PaintButton(dc, RECT{pr.right - S(186), pr.top + S(12), pr.right - S(62),
                       pr.top + S(48)}, L"Apri cartella", "open-downloads");
  int top = pr.top + S(72), itemH = DensityPx(76);
  int viewH = pr.bottom - top - S(12);
  std::vector<int> visible;
  for (size_t i = 0; i < g_downloads.size(); ++i)
    if (g_downloads[i].profile == ActiveWebProfileName())
      visible.push_back((int)i);
  g_panelContentH = (int)visible.size() * itemH + S(12);
  g_panelScroll = std::max(0, std::min(g_panelScroll,
                                       std::max(0, g_panelContentH - viewH)));
  if (visible.empty()) {
    TextC(dc, L"Nessun download in questa sessione.",
          RECT{pr.left + S(24), top + S(24), pr.right - S(24), top + S(90)},
          g_pal.muted, 14, FW_NORMAL, DT_CENTER | DT_TOP | DT_WORDBREAK);
    return;
  }
  int savedDc = SaveDC(dc);
  IntersectClipRect(dc, pr.left, top, pr.right, pr.bottom - S(8));
  size_t first = g_panelScroll > 0 ? (size_t)(g_panelScroll / itemH) : 0;
  size_t last = std::min(visible.size(), first + (size_t)(viewH / itemH) + 2);
  for (size_t visibleIndex = first; visibleIndex < last; ++visibleIndex) {
    size_t i = (size_t)visible[visibleIndex];
    auto& d = g_downloads[i];
    int y = top + (int)visibleIndex * itemH - g_panelScroll;
    RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
    if (HitHovered("download-open", (int64_t)i)) PaintLiquidGlass(dc, r, S(22), g_pal.secondaryContainer, 246, true);
    TextC(dc, W(d.name), RECT{r.left + S(10), r.top + S(5), r.right - S(10), r.top + S(27)},
          g_pal.text, 13);
    std::string info = d.state == 1 ? "Completato · " + FmtBytes(d.received)
                       : d.state == 2 ? "Interrotto · " + FmtBytes(d.received)
                       : FmtBytes(d.received) + (d.total > 0 ? " / " + FmtBytes(d.total) : "");
    TextC(dc, W(info), RECT{r.left + S(10), r.top + S(27), r.right - S(170), r.top + S(47)},
          g_pal.muted, 12);
    if (d.state == 0 && d.total > 0) {
      RECT bar{r.left + S(10), r.top + S(48), r.right - S(180), r.top + S(53)};
      RoundRectC(dc, bar, S(2), g_pal.hover);
      RECT fill = bar;
      fill.right = bar.left + (int)((bar.right - bar.left) *
                                    std::min(1.0, (double)d.received / d.total));
      if (fill.right > fill.left) RoundRectC(dc, fill, S(2), AccentColor());
    }
    struct Btn { int right; const wchar_t* label; const char* id; };
    Btn btns[] = {{16, L"Apri", "download-open"}, {76, L"Cartella", "download-folder"},
                  {136, d.canResume ? L"Riprendi" : L"Pausa", "download-toggle"},
                  {196, L"Annulla", "download-cancel"}};
    for (auto& b : btns) {
      RECT br{r.right - S(b.right + 54), r.bottom - S(34), r.right - S(b.right),
              r.bottom - S(6)};
      if (HitHovered(b.id, (int64_t)i)) RoundRectC(dc, br, S(6), g_pal.hover);
      TextC(dc, b.label, br, g_pal.text, 11, FW_NORMAL,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      AddHit(g_overlayHits, br, b.id, (int64_t)i);
    }
    AddHit(g_overlayHits, r, "download-open", (int64_t)i);
  }
  RestoreDC(dc, savedDc);
  PaintScrollbar(dc, RECT{pr.left, top, pr.right, pr.bottom}, g_panelScroll,
                 g_panelContentH, viewH, "scroll-panel");
}
void PaintExtensionsPanel(HDC dc, RECT pr) {
  ExtPanelGeom g = ExtPanelGeometry(pr);
  TextC(dc, L"Estensioni", RECT{pr.left + S(16), pr.top + S(10),
                                pr.right - S(206), pr.top + S(52)},
        g_pal.text, 16, FW_SEMIBOLD);
  PaintButton(dc, g.addFolder, L"Aggiungi cartella", "extension-add");
  TextC(dc, L"Cerca nel Chrome Web Store",
        RECT{pr.left + S(16), pr.top + S(54), pr.right - S(16),
             pr.top + S(80)},
        g_pal.text, 13, FW_SEMIBOLD);
  PaintInputBackground(dc, g.searchEdit, g_extSearchEdit);
  PaintButton(dc, g.searchBtn,
              g_extSearchBusy ? L"Attendi…" : L"Cerca",
              "extension-search", true, false, !g_extSearchBusy);
  TextC(dc, L"Oppure incolla link o ID",
        RECT{pr.left + S(16), pr.top + S(120), pr.right - S(16),
             pr.top + S(144)},
        g_pal.muted, 12);
  PaintInputBackground(dc, g.storeEdit, g_extStoreEdit);
  PaintButton(dc, g.install,
              g_extensionBusy ? L"Attendi…" : L"Installa",
              "extension-install-store", true, false, !g_extensionBusy);
  if (!g.storeId.empty())
    PaintButton(dc, g.installPage, L"Installa da questa pagina",
                "extension-install-page", false, false, !g_extensionBusy);
  if (g_extSearchFailed && g_extShowResults)
    PaintButton(dc, g.openSearch, L"Apri ricerca nel Web Store",
                "extension-open-search");
  std::string info;
  // Stato installazione SEMPRE visibile: prima restava nascosto dietro
  // il messaggio dei risultati di ricerca (fail silenzioso).
  if (!g_extensionMsg.empty())
    info = g_extensionMsg;
  else if (g_extShowResults && !g_extSearchMsg.empty())
    info = g_extSearchMsg;
  else
    info = ExtDiagnosticsText();
  TextC(dc, W(info), g.info, g_pal.muted, 12, FW_NORMAL,
        DT_LEFT | DT_TOP | DT_WORDBREAK);
  PaintButton(dc, g.tabResults, L"Risultati", "extension-tab-results",
              g_extShowResults);
  PaintButton(dc, g.tabInstalled, L"Installate", "extension-tab-installed",
              !g_extShowResults);
  PaintButton(dc, g.diagLog, L"Apri log", "extension-diag-log");
  PaintButton(dc, g.diagCopy, L"Copia diagnostica", "extension-diag-copy");
  int top = g.listTop, itemH = g.itemH;
  int viewH = pr.bottom - top - S(12);
  size_t count = g_extShowResults ? g_extSearchResults.size()
                                  : g_extensions.size();
  g_panelContentH = (int)std::min<size_t>(count, 10000) * std::max(1, itemH) + S(12);
  g_panelScroll = std::max(0, std::min(g_panelScroll,
                                       std::max(0, g_panelContentH - viewH)));
  if (count == 0) {
    TextC(dc, g_extShowResults
                  ? (g_extSearchBusy
                         ? L"Ricerca in corso…"
                         : L"Nessun risultato. Cerca qualcosa qui sopra.")
                  : L"Nessuna estensione installata.",
          RECT{pr.left + S(24), top + S(16), pr.right - S(24), top + S(70)},
          g_pal.muted, 14, FW_NORMAL, DT_CENTER | DT_TOP | DT_WORDBREAK);
    return;
  }
  int savedDc = SaveDC(dc);
  IntersectClipRect(dc, pr.left, top, pr.right, pr.bottom - S(8));
  if (g_extShowResults) {
    for (size_t i = 0; i < g_extSearchResults.size(); ++i) {
      const auto& e = g_extSearchResults[i];
      int y = top + (int)i * itemH - g_panelScroll;
      RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
      if (r.bottom < top || r.top > pr.bottom) continue;
      if (HitHovered("extension-result-install", (int64_t)i))
        PaintLiquidGlass(dc, r, S(22), g_pal.secondaryContainer, 246, true);
      RECT icon{r.left + S(10), r.top + S(10), r.left + S(46),
                r.top + S(46)};
      if (!e.iconUrl.empty()) DrawFavicon(dc, e.iconUrl, icon);
      else IconGlobe(dc, icon, g_pal.muted);
      TextRaw(dc, W(e.name),
              RECT{r.left + S(54), r.top + S(6), r.right - S(10),
                   r.top + S(28)},
              g_pal.text, 13, FW_MEDIUM);
      if (!e.description.empty())
        TextRaw(dc, W(e.description),
                RECT{r.left + S(54), r.top + S(28), r.right - S(10),
                     r.top + S(62)},
                g_pal.muted, 12, FW_NORMAL,
                DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
      std::string meta;
      if (e.rating >= 0) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.1f", e.rating);
        meta = std::string("\xE2\x98\x85 ") + buf;
        if (e.ratingCount >= 0)
          meta += " (" + FormatInt(e.ratingCount) + ")";
      }
      if (e.users >= 0) {
        if (!meta.empty()) meta += " · ";
        meta += FormatInt(e.users) + " utenti";
      }
      if (!meta.empty())
        TextC(dc, W(meta),
              RECT{r.left + S(54), r.bottom - S(58), r.right - S(10),
                   r.bottom - S(38)},
              g_pal.muted, 12);
      bool installed = false;
      for (const auto& item : g_extensions)
        if (ToLower(item.id) == e.id) installed = true;
      RECT inst{r.left + S(54), r.bottom - S(34), r.left + S(150),
                r.bottom - S(6)};
      PaintButton(dc, inst, installed ? L"Aggiorna" : L"Installa",
                  "extension-result-install", true, false,
                  !g_extensionBusy, (int64_t)i);
      RECT page{r.right - S(86), r.bottom - S(34), r.right - S(10),
                r.bottom - S(6)};
      PaintButton(dc, page, L"Pagina", "extension-result-page", false,
                  false, true, (int64_t)i);
      AddHit(g_overlayHits, r, "extension-result-install", (int64_t)i);
    }
  } else {
    for (size_t i = 0; i < g_extensions.size(); ++i) {
      auto& e = g_extensions[i];
      int y = top + (int)i * itemH - g_panelScroll;
      RECT r{pr.left + S(14), y + S(3), pr.right - S(14), y + itemH - S(3)};
      if (r.bottom < top || r.top > pr.bottom) continue;
      if (HitHovered("extension-action", (int64_t)i))
        PaintLiquidGlass(dc, r, S(22), g_pal.secondaryContainer, 246, true);
      RECT eicon{r.left + S(10), r.top + S(8), r.left + S(42),
                 r.top + S(40)};
      DrawExtIcon(dc, e, eicon);
      TextRaw(dc, W(e.name.empty() ? e.id : e.name),
              RECT{r.left + S(50), r.top + S(5), r.right - S(10),
                   r.top + S(27)},
              g_pal.text, 13);
      std::string sub = e.inProfile
          ? WideToUtf8(TrW(e.enabled ? L"Attiva" : L"Disattivata"))
          : "Non nel profilo";
      if (e.source == "webstore") sub += " · Web Store";
      else if (e.source == "folder") sub += " · Cartella";
      if (!e.version.empty()) sub += " · v" + e.version;
      else sub += " · " + e.id;
      if (e.hasPopup) sub += " · popup";
      if (!e.popupPath.empty()) sub += " · click: popup";
      else if (!e.optionsPath.empty()) sub += " · click: opzioni";
      TextC(dc, W(sub),
            RECT{r.left + S(50), r.top + S(27), r.right - S(10),
                 r.top + S(47)},
            g_pal.muted, 12);
      RECT toggle{r.left + S(10), r.bottom - S(34), r.left + S(86),
                  r.bottom - S(6)};
      PaintButton(dc, toggle, e.enabled ? L"Disattiva" : L"Attiva",
                  "extension-toggle", false, false, e.inProfile,
                  (int64_t)i);
      if (e.source == "webstore") {
        RECT update{r.left + S(92), r.bottom - S(34), r.left + S(168),
                    r.bottom - S(6)};
        PaintButton(dc, update, L"Aggiorna", "extension-update", false,
                    false, !g_extensionBusy, (int64_t)i);
      }
      RECT pin{r.left + S(174), r.bottom - S(34), r.left + S(230),
               r.bottom - S(6)};
      PaintButton(dc, pin, ExtIsPinned(e.id) ? L"Stacca" : L"Fissa",
                  "extension-pin", ExtIsPinned(e.id), false, true,
                  (int64_t)i);
      RECT remove{r.right - S(80), r.bottom - S(34), r.right - S(10),
                  r.bottom - S(6)};
      PaintButton(dc, remove, L"Rimuovi", "extension-remove", false, true,
                  true, (int64_t)i);
    }
  }
  RestoreDC(dc, savedDc);
  PaintScrollbar(dc, RECT{pr.left, top, pr.right, pr.bottom}, g_panelScroll,
                 g_panelContentH, viewH, "scroll-panel");
}
void PaintToast(HDC dc) {
  if (g_toastAnim <= 0.001) return;
  RECT tr = ToastRect();
  AnimShift shift(dc, (int)std::lround((1-EaseSpring(g_toastAnim))*S(42)),
                  fbperf::SlideOffset(g_toastAnim, S(10)), tr, g_toastAnim);
  SoftShadow(dc, tr, UiRadius(16), S(14), S(5), g_pal.light ? 52 : 110);
  PaintGlassRect(dc, tr, S(30), g_pal.tertiaryContainer, 248);
  PaintScallopBadge(dc, RECT{tr.left + S(16), tr.top + S(14),
                             tr.left + S(56), tr.top + S(54)},
                    g_pal.primaryContainer, 255);
  TextC(dc, g_toastTitle.empty() ? L"Aggiornamento disponibile" : W(g_toastTitle),
        RECT{tr.left + S(68), tr.top + S(12), tr.right - S(58), tr.top + S(42)},
        g_pal.text, 15, FW_SEMIBOLD);
  std::string desc = g_toastBody.empty()
      ? "FraBrowser v" + g_updateUi.latest + " è disponibile. Hai v" +
            kAppVersion + "."
      : g_toastBody;
  TextC(dc, W(desc),
        RECT{tr.left + S(68), tr.top + S(42), tr.right - S(58), tr.top + S(78)},
        g_pal.muted, 13, FW_NORMAL, DT_LEFT | DT_TOP | DT_WORDBREAK);
  if (g_toastIsUpdate) {
    PaintButton(dc, ToastSecondaryRect(), L"Dopo", "toast-later");
    PaintButton(dc, ToastPrimaryRect(), L"Vedi", "toast-open", true);
  } else {
    PaintButton(dc, ToastPrimaryRect(), L"OK", "toast-later", true);
  }
  PaintCloseButton(dc, tr, "toast-close");
}
void PaintCustomize(HDC dc) {
  if (g_customizeAnim <= 0.001) return;
  RECT cr = CustomizeRect();
  AnimShift shift(dc, 0, (int)std::lround((1-EaseSpring(g_customizeAnim))*S(28)), cr, g_customizeAnim);
  SoftShadow(dc, cr, UiRadius(18), S(14), S(5), g_pal.light ? 52 : 110);
  PaintGlassRect(dc, cr, S(30), g_pal.secondaryContainer, 248);
  PaintScallopBadge(dc, RECT{cr.left + S(16), cr.top + S(10),
                             cr.left + S(50), cr.top + S(44)},
                    g_pal.primaryContainer, 255);
  TextC(dc, L"Personalizza Nuova scheda",
        RECT{cr.left + S(60), cr.top + S(12), cr.right - S(58), cr.top + S(44)},
        g_pal.text, 16, FW_SEMIBOLD);
  PaintSwitchRow(dc, RECT{cr.left, cr.top + S(48), cr.right, cr.top + S(92)},
                 L"Saluto e data", L"", g_prefGreeting, "nt-pref-greeting");
  PaintSwitchRow(dc, RECT{cr.left, cr.top + S(92), cr.right, cr.top + S(136)},
                 L"Scorciatoie", L"", g_prefShortcuts, "nt-pref-shortcuts");
  PaintCloseButton(dc, cr, "customize-close");
}
void PaintModal(HDC dc, RECT content) {
  if (g_modalAnim <= 0.001) return;
  FillRectAlphaC(dc, content, RGB(0, 0, 0), g_pal.light ? 72 : 118);
  RECT mr = ModalRect();
  AnimShift shift(dc, 0, (int)std::lround((1-EaseSpring(g_modalAnim))*S(20)), mr, g_modalAnim);
  SoftShadow(dc, mr, UiRadius(20), S(10), S(3), g_pal.light ? 34 : 48);
  PaintGlassRect(dc, mr, S(34), g_pal.surfaceContainerLow, 250);
  UserProfile* profile = ProfileById(g_modalProfileId);
  std::wstring title = L"Aggiungi scorciatoia";
  std::wstring primary = L"Aggiungi";
  if (g_modalKind == ModalKind::CreateProfile) {
    title = L"Nuovo profilo";
    primary = L"Crea e usa";
  } else if (g_modalKind == ModalKind::EditProfile) {
    title = L"Modifica profilo";
    primary = L"Salva";
  } else if (g_modalKind == ModalKind::UnlockProfile) {
    title = L"Sblocca profilo";
    primary = L"Sblocca";
  } else if (g_modalKind == ModalKind::CreateAccount) {
    title = L"Crea account locale";
    primary = L"Crea account";
  } else if (g_modalKind == ModalKind::ChangePassword) {
    title = L"Cambia password";
    primary = L"Salva password";
  } else if (g_modalKind == ModalKind::RecoveryCode) {
    title = L"Codice di recupero";
    primary = L"Ho salvato il codice";
  } else if (g_modalKind == ModalKind::BugReport) {
    title = L"Segnala bug o idea";
    primary = L"Invia via email";
  }
  PaintScallopBadge(dc, RECT{mr.left + S(20), mr.top + S(16),
                             mr.left + S(62), mr.top + S(58)},
                    g_pal.primaryContainer, 255);
  TextC(dc, title,
        RECT{mr.left + S(74), mr.top + S(20), mr.right - S(64),
             mr.top + S(52)},
        g_pal.text, 19, FW_SEMIBOLD);
  PaintWavyLine(dc, RECT{mr.left + S(74), mr.top + S(54),
                         mr.right - S(76), mr.top + S(62)},
                g_pal.tertiaryContainer, 200);
  PaintCloseButton(dc, mr, "modal-close");
  auto field = [&](int index, const wchar_t* label, HWND edit,
                   int width = 0) {
    RECT r = ModalFieldRect(index);
    if (width > 0) r.right = r.left + S(width);
    TextC(dc, label,
          RECT{r.left, r.top - S(24), r.right, r.top - S(2)},
          g_pal.muted, 13);
    PaintInputBackground(dc, r, edit);
    AddHit(g_overlayHits, r, "modal-field", index);
  };
  if (g_modalKind == ModalKind::Shortcut) {
    field(0, L"Nome", g_modalNameEdit);
    field(1, L"Indirizzo", g_modalUrlEdit);
  } else if (g_modalKind == ModalKind::CreateProfile ||
             g_modalKind == ModalKind::EditProfile) {
    field(0, L"Nome profilo", g_modalNameEdit);
    field(1, L"Avatar", g_modalExtraEdit, 180);
    std::string previewName = TrimCopy(U(ControlText(g_modalNameEdit)));
    std::string previewAvatar = TrimCopy(U(ControlText(g_modalExtraEdit)));
    UserProfile preview;
    preview.name = previewName.empty() ? "Profilo" : previewName;
    preview.avatar = previewAvatar.empty()
                         ? InitialAvatar(preview.name)
                         : previewAvatar;
    preview.color = g_modalColor;
    RECT avatar{mr.right - S(104), ModalFieldRect(1).top,
                mr.right - S(60), ModalFieldRect(1).bottom};
    PaintProfileAvatar(dc, avatar, preview, 17);
    TextC(dc, L"Colore avatar",
          RECT{mr.left + S(24), mr.top + S(218), mr.right - S(24),
               mr.top + S(242)},
          g_pal.muted, 13);
    const char* colors[] = {"#f45d22", "#1e8e3e", "#7b1fa2", "#d93025",
                            "#22a7f0", "#f9ab00", "#5f6368", "#111216"};
    for (int i = 0; i < 8; ++i) {
      RECT sw{mr.left + S(24) + i * S(48), mr.top + S(248),
              mr.left + S(24) + i * S(48) + S(38), mr.top + S(286)};
      COLORREF c = HexColorOr(colors[i], AccentColor());
      CircleC(dc, sw, c,
              g_modalColor == colors[i] ? g_pal.text : g_pal.border,
              g_modalColor == colors[i] ? 3 : 1);
      AddHit(g_overlayHits, sw, "modal-color", i);
    }
    TextC(dc,
          L"Cookie, login, cronologia, preferiti, impostazioni e tema "
          L"saranno separati dagli altri profili.",
          RECT{mr.left + S(24), mr.top + S(300), mr.right - S(24),
               mr.bottom - S(76)},
          g_pal.muted, 12, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK);
    if (g_modalKind == ModalKind::EditProfile && profile &&
        !profile->webProfile.empty() &&
        profile->id != g_activeProfileId)
      PaintButton(dc, ModalExtraRect(), L"Elimina", "modal-delete-profile",
                  false, true);
  } else if (g_modalKind == ModalKind::UnlockProfile) {
    if (profile) {
      RECT avatar{mr.left + S(24), mr.top + S(66), mr.left + S(72),
                  mr.top + S(114)};
      PaintProfileAvatar(dc, avatar, *profile, 17);
      TextC(dc, W(profile->name),
            RECT{mr.left + S(84), mr.top + S(68), mr.right - S(24),
                 mr.top + S(94)},
            g_pal.text, 16, FW_SEMIBOLD);
      TextC(dc, L"Account locale: " + W(profile->accountUser),
            RECT{mr.left + S(84), mr.top + S(94), mr.right - S(24),
                 mr.top + S(116)},
            g_pal.muted, 12);
    }
    if (g_modalUseRecovery)
      field(1, L"Codice di recupero", g_modalExtraEdit);
    else
      field(1, L"Password", g_modalPasswordEdit);
    RECT toggle{mr.left + S(24), mr.top + S(218), mr.right - S(24),
                mr.top + S(254)};
    PaintButton(dc, toggle,
                g_modalUseRecovery ? L"Usa password"
                                   : L"Password dimenticata? Usa codice",
                "modal-toggle-recovery");
    TextC(dc,
          L"Senza server cloud non esiste recupero via email: serve "
          L"password o codice di recupero.",
          RECT{mr.left + S(24), mr.top + S(264), mr.right - S(24),
               mr.bottom - S(76)},
          g_pal.muted, 12, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK);
  } else if (g_modalKind == ModalKind::CreateAccount) {
    field(0, L"Nome utente locale", g_modalNameEdit);
    field(1, L"Password", g_modalPasswordEdit);
    field(2, L"Ripeti password", g_modalConfirmEdit);
    TextC(dc,
          L"Account solo su questo PC, senza server cloud. La password "
          L"viene salvata come hash PBKDF2 con sale, mai in chiaro. "
          L"Alla fine ricevi un codice di recupero da conservare.",
          RECT{mr.left + S(24), mr.top + S(316), mr.right - S(24),
               mr.bottom - S(76)},
          g_pal.muted, 12, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK);
  } else if (g_modalKind == ModalKind::ChangePassword) {
    if (profile)
      TextC(dc, L"Account locale: " + W(profile->accountUser),
            RECT{mr.left + S(24), mr.top + S(58), mr.right - S(24),
                 mr.top + S(82)},
            g_pal.muted, 13);
    if (g_modalUseRecovery)
      field(1, L"Codice di recupero", g_modalExtraEdit);
    else
      field(1, L"Password attuale", g_modalPasswordEdit);
    field(2, L"Nuova password", g_modalConfirmEdit);
    field(3, L"Ripeti nuova password", g_modalNewPasswordEdit);
    RECT toggle{mr.left + S(24), mr.top + S(378), mr.right - S(24),
                mr.top + S(414)};
    PaintButton(dc, toggle,
                g_modalUseRecovery ? L"Usa password attuale"
                                   : L"Usa codice di recupero",
                "modal-toggle-recovery");
    PaintButton(dc, ModalExtraRect(), L"Rimuovi account",
                "modal-remove-account", false, true);
  } else if (g_modalKind == ModalKind::RecoveryCode) {
    TextC(dc,
          L"Salvalo fuori da FraBrowser. Serve se dimentichi la "
          L"password. Senza password e senza codice, l'account locale "
          L"non puo' essere recuperato da FraBrowser.",
          RECT{mr.left + S(24), mr.top + S(66), mr.right - S(24),
               mr.top + S(132)},
          g_pal.muted, 13, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK);
    RECT code{mr.left + S(24), mr.top + S(142), mr.right - S(24),
              mr.top + S(202)};
    PaintLiquidGlass(dc, code, S(18), g_pal.input, 245, true);
    TextC(dc, W(g_modalRecoveryCode), code, g_pal.text, 22, FW_SEMIBOLD,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    PaintButton(dc, RECT{mr.left + S(24), mr.top + S(216),
                         mr.right - S(24), mr.top + S(256)},
                L"Copia codice", "modal-copy-recovery");
  } else if (g_modalKind == ModalKind::BugReport) {
    ReportLayout rl = GetReportLayout();
    if (!rl.compact)
      TextC(dc,
            L"Report privato via email: niente viene pubblicato su GitHub.",
            rl.subtitle, g_pal.muted, 12, FW_NORMAL,
            DT_LEFT | DT_TOP | DT_WORDBREAK);
    auto label = [&](RECT r, const wchar_t* text) {
      TextC(dc, text, r, g_pal.muted, 13);
    };
    label(rl.typeLabel, L"Tipo");
    PaintInputBackground(dc, rl.typeField, g_comboReportType);
    AddHit(g_overlayHits, rl.typeField, "report-type");
    label(rl.titleLabel, L"Titolo");
    PaintInputBackground(dc, rl.titleField, g_reportTitleEdit);
    AddHit(g_overlayHits, rl.titleField, "report-field", 0);
    label(rl.descLabel, L"Descrizione");
    PaintInputBackground(dc, rl.descField, g_reportDescEdit);
    AddHit(g_overlayHits, rl.descField, "report-field", 1);
    TextC(dc,
          L"FraBrowser non invia nulla da solo: si apre la tua email "
          L"verso musefra@muse.ai e premi tu Invia. Inclusi: versione, "
          L"Windows e WebView2. Log escluso salvo spunta qui sotto.",
          rl.privacy, g_pal.muted, 11, FW_NORMAL,
          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
    bool logHover = HitHovered("report-log");
    if (logHover) RoundRectC(dc, rl.logRow, S(8), g_pal.hover);
    DrawCheckbox(dc,
                 RECT{rl.logRow.left + S(2), rl.logRow.top + S(6),
                      rl.logRow.left + S(24), rl.logRow.top + S(28)},
                 g_reportIncludeLog);
    TextC(dc, L"Includi log tecnico (può contenere percorsi e URL)",
          RECT{rl.logRow.left + S(34), rl.logRow.top, rl.logRow.right,
               rl.logRow.bottom},
          g_pal.text, 12);
    AddHit(g_overlayHits, rl.logRow, "report-log");
    if (!g_reportStatus.empty())
      TextC(dc, W(g_reportStatus), rl.status,
            g_reportStatusError
                ? (g_pal.light ? RGB(0xd9, 0x30, 0x25)
                               : RGB(0xf2, 0x8b, 0x82))
                : g_pal.muted,
            12, FW_MEDIUM,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    PaintButton(dc, rl.copyButton, L"Copia report", "report-copy");
    PaintButton(dc, rl.saveButton, L"Salva locale", "report-save");
  }
  if (!g_modalError.empty() && g_modalKind != ModalKind::BugReport)
    TextC(dc, W(g_modalError),
          RECT{mr.left + S(24), mr.bottom - S(104), mr.right - S(24),
               mr.bottom - S(68)},
          g_pal.light ? RGB(0xd9, 0x30, 0x25) : RGB(0xf2, 0x8b, 0x82),
          12, FW_MEDIUM, DT_LEFT | DT_TOP | DT_WORDBREAK);
  if (g_modalKind != ModalKind::RecoveryCode)
    PaintButton(dc, ModalCancelRect(), L"Annulla", "modal-cancel");
  PaintButton(dc, ModalPrimaryRect(), primary, "modal-primary", true);
}
void PaintLockScreen(HDC dc, RECT content) {
  PaintAuroraBackdrop(dc, content, g_paintDirty);
  UserProfile* profile = ActiveProfilePtr();
  int cx = (content.left + content.right) / 2;
  int cy = content.top + (content.bottom - content.top) / 2;
  RECT card{cx - S(230), cy - S(210), cx + S(230), cy + S(210)};
  card.left = std::max(card.left, content.left + S(16));
  card.right = std::min(card.right, content.right - S(16));
  PaintLiquidGlass(dc, card, S(26), g_pal.card, 246, true);
  if (profile) {
    RECT avatar{cx - S(42), card.top + S(34), cx + S(42),
                card.top + S(118)};
    PaintProfileAvatar(dc, avatar, *profile, 30);
    TextC(dc, W(profile->name),
          RECT{card.left + S(24), card.top + S(132), card.right - S(24),
               card.top + S(166)},
          g_pal.text, 24, FW_MEDIUM,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    TextC(dc, L"Account locale: " + W(profile->accountUser),
          RECT{card.left + S(24), card.top + S(166), card.right - S(24),
               card.top + S(194)},
          g_pal.muted, 14, FW_NORMAL,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }
  TextC(dc, L"Profilo bloccato",
        RECT{card.left + S(24), card.top + S(202), card.right - S(24),
             card.top + S(232)},
        g_pal.text, 17, FW_SEMIBOLD,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  TextC(dc,
        L"Inserisci la password o il codice di recupero. "
        L"Account solo locale: nessun server cloud.",
        RECT{card.left + S(34), card.top + S(234), card.right - S(34),
             card.top + S(282)},
        g_pal.muted, 13, FW_NORMAL,
        DT_CENTER | DT_TOP | DT_WORDBREAK);
  PaintButton(dc, RECT{card.left + S(34), card.bottom - S(126),
                       card.right - S(34), card.bottom - S(82)},
              L"Sblocca", "lock-unlock", true);
  PaintButton(dc, RECT{card.left + S(34), card.bottom - S(70),
                       card.right - S(34), card.bottom - S(26)},
              L"Cambia profilo", "profile-panel");
}
void PaintAuroraBackdrop(HDC dc, RECT r, const RECT& dirty);
void PaintOverlay(HDC paintDc, const RECT& dirty) {
  PerfScope perf("paint overlay");
  RECT client = ClientRect(g_overlay);
  RECT content = ContentRectClient();
  UiTab* active = ActiveTab();
  RECT settingsClip{};
  const RECT* clip = nullptr;
  bool noOverlayElements =
      g_panelAnim <= 0.001 && g_menuAnim <= 0.001 && !g_tabMenuOpen &&
      g_tabMenuAnim <= 0.001 && !g_findOpen && g_findAnim <= 0.001 &&
      g_customizeAnim <= 0.001 && g_modalAnim <= 0.001 &&
      g_toastAnim <= 0.001;
  if (active && active->kind == TabKind::Settings && noOverlayElements &&
      dirty.left <= content.left + S(4) &&
      dirty.right >= content.right - S(4)) {
    settingsClip = SettingsPaintRect();
    settingsClip.top = std::max(settingsClip.top, dirty.top);
    settingsClip.bottom = std::min(settingsClip.bottom, dirty.bottom);
    clip = &settingsClip;
  }
  Painter p(g_overlay, paintDc, client, dirty, clip);
  HDC dc = p.mem;
  // Paint parziale (3.0.3): menu/pannello/hover ridisegnano solo la
  // loro area, non Nuova scheda/Impostazioni intere sotto. Hit
  // ricostruiti solo a paint (quasi) completo del contenuto.
  bool rebuildHits = dirty.left <= content.left + S(4) &&
                     dirty.top <= content.top + S(4) &&
                     dirty.right >= content.right - S(4) &&
                     dirty.bottom >= content.bottom - S(4);
  g_buildHits = rebuildHits;
  if (rebuildHits) {
    g_overlayHits.clear();
    g_overlayHits.reserve(64);
  }
  // Nuova scheda/Impostazioni ridipingono il loro fondo nel dirty:
  // niente fill pieno prima (3.5.12). Sopra pagina web serve invece
  // per ombre/angoli dei pannelli flottanti.
  bool underlyingPaints = active && active->kind != TabKind::Web &&
                          !g_fullscreen;
  // 4.3.2 ghost: il backbuffer conserva pixel menu fuori dal nuovo
  // content (slide sidebar/chiusura). Pulisci sempre il dirty con
  // aurora shell prima del contenuto nativo, che ridipinge sopra.
  if (!g_trueGlass) PaintAuroraBackdrop(dc, ClientRect(g_hwnd), dirty);
  if (!underlyingPaints && !g_trueGlass) {
    // 4.3.2: sopra pagina web l'overlay esiste anche solo per i
    // ritagli angolari: sfondo shell aurora (come PaintMain), mai
    // tinta piatta/strip che tradirebbe la maschera.
    if (active && active->kind == TabKind::Web && !g_fullscreen)
      PaintAuroraBackdrop(dc, ClientRect(g_hwnd), dirty);
    else
      FillRectC(dc, dirty, g_pal.strip);
  }
  // Bordo curvo completo di ogni card web (4 angoli, anche split):
  // la regione overlay lascia passare solo i ritagli fuori dal
  // rounded-rect piu' le aree pannelli/menu, quindi qui si vede
  // solo l'arco d'angolo sopra la pagina squadrata.
  if (active && active->kind == TabKind::Web && !g_fullscreen) {
    for (RECT card : WebCardRects()) {
      if (!RectsIntersect(dirty, card)) continue;
      RECT border = card;
      InflateRect(&border, 1, 1);
      RoundRectAlphaC(dc, border, ZenLayout().radius + 1, g_pal.panel, 0,
                      g_pal.border, 1);
    }
  }
  g_paintDirty = dirty;
  bool underlying = active && active->kind != TabKind::Web &&
                    RectsIntersect(dirty, content);
  if (g_profileLocked && !g_fullscreen &&
      RectsIntersect(dirty, content))
    PaintLockScreen(dc, content);
  else if (underlying && !g_fullscreen && active &&
           active->kind == TabKind::Settings)
    PaintSettings(dc, content);
  else if (underlying && !g_fullscreen && active &&
           active->kind == TabKind::NewTab)
    PaintNewTab(dc, content);
  // Mai pannello e menu nello stesso paint (3.4.1).
  if (!g_menuOpen && g_panelAnim > 0.001 &&
      RectsIntersect(dirty, PanelRect()))
    PaintPanel(dc); g_fastSurfacePaint = false;
  if (!g_profileLocked && g_panel == PanelKind::None &&
      g_menuAnim > 0.001 && RectsIntersect(dirty, MenuRect()))
    PaintMenu(dc); g_fastSurfacePaint = false;
  if (g_tabMenuAnim > 0.001 && RectsIntersect(dirty, TabMenuRect())) PaintTabMenu(dc);
  if (g_findAnim > 0.001 && RectsIntersect(dirty, FindRect())) PaintFindBar(dc);
  if (g_panel == PanelKind::None && !g_menuOpen &&
      g_customizeAnim > 0.001 && RectsIntersect(dirty, CustomizeRect()))
    PaintCustomize(dc);
  if (g_toastAnim > 0.001 && RectsIntersect(dirty, ToastRect()))
    PaintToast(dc);
  if (g_modalAnim > 0.001) PaintModal(dc, content);
  g_buildHits = true;
}

// ------------------------------------------------------------ overlay
bool OverlayNeeded() {
  UiTab* active = ActiveTab();
  if (g_fullscreen) return false;
  if (g_profileLocked) return true;
  if (active && active->kind != TabKind::Web) return true;
  if (active && active->kind == TabKind::Web) return true;  // maschere angoli 4.3.2
  return g_panelAnim > 0.001 || g_menuAnim > 0.001 || g_tabMenuOpen ||
         g_tabMenuAnim > 0.001 || g_findOpen || g_findAnim > 0.001 ||
         g_customizeAnim > 0.001 || g_modalAnim > 0.001 ||
         g_toastAnim > 0.001;
}
}  // namespace nativeui

void NativeLayoutOverlayImpl() {
  using namespace nativeui;
  if (!g_overlay || !g_hwnd) return;
  // Signature-cache (3.0.2): SetWindowPos/SetWindowRgn(redraw)/
  // ShowWindow/Invalidate solo se geometria o visibilita' cambiano
  // davvero. Prima ogni chiamata (ogni tick animazione, ogni
  // LayoutTabs) resettava regione e ridisegnava tutto l'overlay.
  static std::vector<RECT> lastRects;
  // 4.3.3: la signature include il TIPO di ogni rettangolo, non
  // solo la geometria. Nuova scheda (card nativa piena) e card web
  // (soli ritagli angolari) hanno lo stesso RECT: confrontando solo
  // i rettangoli il cambio NewTab->Web risultava "uguale" e la
  // regione piena restava sopra la pagina caricata.
  static std::vector<int> lastKinds;
  static int lastRadius = -1;
  static int lastW = -1, lastH = -1;
  static bool lastVisible = false;
  static bool lastSet = false;
  RECT client = ClientRect(g_hwnd);
  bool needed = OverlayNeeded();
  std::vector<RECT> rects;
  std::vector<int> kinds;  // 0 nativa, 1 card web, 2 pannello,
                           // 3 menu, 4 menu scheda, 5 find,
                           // 6 personalizza, 7 toast, 8 modale
  auto pushRect = [&](RECT r, int kind) {
    rects.push_back(r);
    kinds.push_back(kind);
  };
  if (needed) {
    UiTab* active = ActiveTab();
    if (active && active->kind != TabKind::Web) {
      pushRect(ContentRectClient(), 0);
    } else {
      // 4.3.2: ritagli angolari card web (regione = card meno
      // rounded-rect, costruita sotto): overlay sempre presente
      // sopra pagina, ma solo ai 4 angoli di ogni card.
      for (RECT card : WebCardRects()) pushRect(card, 1);
      if (g_panelAnim > 0.001) {
        RECT pr = PanelRect();
        if (g_panelShown == PanelKind::Site) {
          InflateRect(&pr, S(16), S(16));
          int h = pr.bottom - pr.top;
          pr.bottom = pr.top + (int)std::lround(EaseOut(g_panelAnim) * h);
        } else {
          pr.left -= S(16);  // ombra pannello glass
          // Reveal da destra: regione clip, niente banda strip sulla
          // pagina web e niente ghosting (overlay opaco).
          int w = pr.right - pr.left;
          pr.left = pr.right - (int)std::lround(EaseOut(g_panelAnim) * w);
        }
        pushRect(pr, 2);
      }
      if (g_menuAnim > 0.001) {
        RECT mr = MenuRect();
        InflateRect(&mr, S(16), S(16));  // ombra: blur 10 + offset 3 + bordo
        int h = mr.bottom - mr.top;
        mr.bottom = mr.top + (int)std::lround(EaseOut(g_menuAnim) * h);
        pushRect(mr, 3);
      }
      if (g_tabMenuAnim > 0.001) {
        RECT tr = TabMenuRect();
        InflateRect(&tr, S(16), S(16));
        pushRect(tr, 4);
      }
      if (g_findAnim > 0.001) {
        RECT fr = FindRect();
        InflateRect(&fr, S(16), S(16));
        pushRect(fr, 5);
      }
      if (g_customizeAnim > 0.001) {
        RECT cr = CustomizeRect();
        InflateRect(&cr, S(16), S(16));
        int h = cr.bottom - cr.top;
        cr.top = cr.bottom - (int)std::lround(EaseOut(g_customizeAnim) * h);
        pushRect(cr, 6);
      }
      if (g_toastAnim > 0.001) {
        RECT tr = ToastRect();
        InflateRect(&tr, S(16), S(16));
        int h = tr.bottom - tr.top;
        tr.top = tr.bottom - (int)std::lround(EaseOut(g_toastAnim) * h);
        pushRect(tr, 7);
      }
      if (g_modalAnim > 0.001) pushRect(ContentRectClient(), 8);
    }
  }
  int radiusNow = ZenLayout().radius;
  bool sameRects = lastSet && rects.size() == lastRects.size() &&
                   kinds == lastKinds && radiusNow == lastRadius;
  if (sameRects)
    for (size_t i = 0; i < rects.size(); ++i)
      if (!EqualRect(&rects[i], &lastRects[i])) sameRects = false;
  bool sizeChanged = !lastSet || lastW != client.right || lastH != client.bottom;
  // 4.2.1: registra lo stato PRIMA delle chiamate sincrone
  // (SetWindowPos/ShowWindow/SetWindowRgn possono rientrare via
  // WM_SIZE/WM_SHOWWINDOW): un rientro vede gia' la geometria nuova
  // e non ripete la stessa operazione all'infinito.
  int prevW = lastW, prevH = lastH;
  bool prevVisible = lastVisible, prevSet = lastSet;
  lastW = client.right; lastH = client.bottom; lastSet = true;
  if (sizeChanged)
    SetWindowPos(g_overlay, HWND_TOP, 0, 0, client.right, client.bottom,
                 SWP_NOACTIVATE | SWP_NOCOPYBITS);
  (void)prevW; (void)prevH;
  if (!needed) {
    lastRects.clear();
    lastKinds.clear();
    lastRadius = -1;
    lastVisible = false;
    if (!prevSet || prevVisible) ShowWindow(g_overlay, SW_HIDE);
    LayoutControls();
    return;
  }
  if (!sameRects) {
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    for (size_t i = 0; i < rects.size(); ++i) {
      RECT r = rects[i];
      HRGN part;
      // Tipo esplicito: mai dedurlo dall'uguaglianza dei RECT
      // (card nativa, card web, modale e pannelli possono
      // coincidere geometricamente, anche in split).
      if (kinds[i] == 1) {
        // Solo fuori dal rounded-rect: i 4 ritagli d'angolo.
        int radius = ZenLayout().radius;
        part = CreateRectRgn(r.left, r.top, r.right, r.bottom);
        HRGN rounded = CreateRoundRectRgn(r.left, r.top, r.right + 1,
                                          r.bottom + 1, radius * 2,
                                          radius * 2);
        if (part && rounded) CombineRgn(part, part, rounded, RGN_DIFF);
        if (rounded) DeleteObject(rounded);
      } else if (kinds[i] == 0) {
        int radius = ZenLayout().radius;
        part = CreateRoundRectRgn(r.left, r.top, r.right + 1, r.bottom + 1,
                                  radius * 2, radius * 2);
      } else {
        part = CreateRectRgn(r.left, r.top, r.right, r.bottom);
      }
      if (part) {
        CombineRgn(region, region, part, RGN_OR);
        DeleteObject(part);
      }
    }
    lastRects = rects;
    lastKinds = kinds;
    lastRadius = radiusNow;
    SetWindowRgn(g_overlay, region, FALSE);
    // 3.4.2: invalidare subito le aree appena esposte dalla nuova
    // regione. Un'invalidazione fatta mentre l'area era fuori dalla
    // regione (reveal menu in corso) viene scartata da Windows: senza
    // questo, la fascia esposta dopo mostrava i pixel vecchi
    // dell'overlay (rettangolo fantasma sotto il menu) finche'
    // qualcos'altro non la invalidava per caso.
    for (RECT r : rects) InvalidateOverlayRect(r);
  }
  lastVisible = true;
  if (!prevSet || !prevVisible) ShowWindow(g_overlay, SW_SHOWNOACTIVATE);
  LayoutControls();
  if (!sameRects || sizeChanged) {
    UiTab* a = ActiveTab();
    if (a && a->kind != TabKind::Web) InvalidateOverlay();
    else InvalidateOverlayAnimAreas();
  }
}
void NativeLayoutOverlay() {
  using namespace nativeui;
  if (!g_overlay || !g_hwnd) return;
  if (!g_layoutOverlayGuard.Enter()) {
    LogLayoutGuardOnce("NativeLayoutOverlay");
    return;
  }
  for (int iter = 0; iter < fblayout::kMaxLayoutIterations; ++iter) {
    g_layoutOverlayGuard.ConsumePending();
    NativeLayoutOverlayImpl();
    if (!g_layoutOverlayGuard.pending) break;
    if (iter == fblayout::kMaxLayoutIterations - 1 && g_hwnd)
      PostMessageW(g_hwnd, WM_APP_LAYOUT, 0, 0);
  }
  g_layoutOverlayGuard.Exit();
}
bool NativeIsFullscreen() { return nativeui::g_fullscreen; }
void NativeSetFullscreenFlag(bool fs) { nativeui::g_fullscreen = fs; }
RECT NativeContentRectPx(int cw, int ch, bool fullscreen) {
  using namespace nativeui;
  fbzen::Layout z = fbzen::Compute(
      cw, ch, Dpi(), g_settings.sidebarCompact, g_settings.bookmarksBar,
      (int)g_bookmarks.size(), fullscreen || g_fullscreen);
  return ToRect(z.content);
}
int NativeContentRadiusPx() {
  return nativeui::g_fullscreen ? 0 : nativeui::ZenLayout().radius;
}

namespace nativeui {
// ------------------------------------------------------------ tooltip
void HideTooltip() {
  if (g_hwnd) KillTimer(g_hwnd, TIMER_TOOLTIP);
  if (g_tooltipShown && g_tooltip) ShowWindow(g_tooltip, SW_HIDE);
  g_tooltipShown = false;
}
void ScheduleTooltip(const Hit* hit, RECT anchorClient) {
  HideTooltip();
  if (!hit || ((!hit->tip || !*hit->tip) && hit->tipOwned.empty())) return;
  g_tooltipText = hit->tipOwned.empty() ? hit->tip : hit->tipOwned;
  g_tooltipAnchor = anchorClient;
  SetTimer(g_hwnd, TIMER_TOOLTIP, 450, nullptr);
}
void ShowTooltipNow() {
  if (!g_tooltip || g_tooltipText.empty()) return;
  HDC dc = GetDC(g_hwnd);
  int w = TextWidth(dc, g_tooltipText, 12, FW_NORMAL) + S(20);
  ReleaseDC(g_hwnd, dc);
  int h = S(28);
  POINT pt{g_tooltipAnchor.left + (g_tooltipAnchor.right - g_tooltipAnchor.left) / 2 - w / 2,
           g_tooltipAnchor.bottom + S(8)};
  ClientToScreen(g_hwnd, &pt);
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  pt.x = std::max((long)work.left + 4,
                  std::min(pt.x, work.right - w - 4));
  if (pt.y + h > work.bottom)
    pt.y = g_tooltipAnchor.top - h - S(8) + ClientRect(g_hwnd).top;
  SetWindowPos(g_tooltip, HWND_TOPMOST, pt.x, pt.y, w, h,
               SWP_SHOWWINDOW | SWP_NOACTIVATE);
  HRGN region = CreateRoundRectRgn(0, 0, w + 1, h + 1, S(16), S(16));
  SetWindowRgn(g_tooltip, region, TRUE);
  g_tooltipShown = true;
  InvalidateRect(g_tooltip, nullptr, TRUE);
}
LRESULT CALLBACK TooltipProc(HWND hwnd, UINT msg, WPARAM wParam,
                             LPARAM lParam) {
  if (msg == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT r = ClientRect(hwnd);
    PaintAuroraBackdrop(dc, r, r);
    PaintLiquidGlass(dc, r, S(14), g_pal.panel, 246, true);
    TextC(dc, g_tooltipText, r, g_pal.text, 12, FW_NORMAL,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    EndPaint(hwnd, &ps);
    return 0;
  }
  if (msg == WM_ERASEBKGND) return 1;
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ------------------------------------------------------------ controlli
LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam, UINT_PTR, DWORD_PTR ref);
void SetEditMargins(HWND h) {
  if (h)
    SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(S(2), S(2)));
}
// 4.2.2 EMERGENZA AVVIO: log reale 4.2.1 = stack overflow dopo
// EDIT/COMBOBOX creati, unico frame app = EditSubclassProc dopo
// DefSubclassProc (RVA 0x113200 simbolizzato sull'exe pubblicato):
// il controllo nativo rimanda un messaggio sincrono allo stesso
// EDIT e la subclass rientra in loop. Guardia per (hwnd,msg):
// rientro oltre 2 bypassa la subclass e chiama la proc originale
// della classe (niente DefSubclassProc, niente ciclo), log una
// tantum con msg/id cosi' il prossimo log nomina il messaggio.
struct SubclassGuardEntry { HWND hwnd; UINT msg; int depth; };
SubclassGuardEntry g_subclassGuard[64] = {};
bool g_subclassGuardLogged = false;
int SubclassGuardEnter(HWND hwnd, UINT msg) {
  for (auto& e : g_subclassGuard)
    if (e.hwnd == hwnd && e.msg == msg) return ++e.depth;
  for (auto& e : g_subclassGuard)
    if (!e.hwnd) { e = {hwnd, msg, 1}; return 1; }
  return 1;
}
void SubclassGuardExit(HWND hwnd, UINT msg) {
  for (auto& e : g_subclassGuard)
    if (e.hwnd == hwnd && e.msg == msg) {
      if (--e.depth <= 0) e = {};
      return;
    }
}
LRESULT CallOriginalClassProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  WNDPROC orig = (WNDPROC)GetClassLongPtrW(hwnd, GCLP_WNDPROC);
  if (orig) return CallWindowProcW(orig, hwnd, msg, w, l);
  return DefWindowProcW(hwnd, msg, w, l);
}
HWND MakeEdit(HWND parent, const wchar_t* placeholder, int id,
              bool password = false) {
  // Niente WS_BORDER/WS_EX_CLIENTEDGE: il bordo lo disegna la pillola
  // nativa, l'EDIT deve fondersi con lo stesso sfondo (3.0.7).
  HWND h = CreateWindowExW(
      0, L"EDIT", L"",
      WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | ES_AUTOHSCROLL |
          (password ? ES_PASSWORD : 0),
                           0, 0, 10, 10, parent, (HMENU)(INT_PTR)id,
                           g_instance, nullptr);
  SendMessageW(h, WM_SETFONT,
               (WPARAM)(id == 1 || id == 2 ? EditBarFont() : Font(14)),
               TRUE);
  SetWindowTheme(h, EffectiveLight() ? L"Explorer" : L"DarkMode_Explorer",
                 nullptr);
  SetEditMargins(h);
  // Address/ricerca: placeholder disegnato SOLO da noi in WM_PAINT.
  // EM_SETCUEBANNER con wParam=FALSE NON lo rimuove: significa
  // "mostralo solo senza focus" (bug ghost 4.1.0, cue nativo +
  // placeholder nostro sfalsati). Per id 1/2 cue banner vuoto.
  SendMessageW(h, EM_SETCUEBANNER, TRUE,
               (LPARAM)(id == 1 || id == 2 ? L"" : placeholder));
  SetWindowSubclass(h, EditSubclassProc, 1, (DWORD_PTR)id);
  g_allControls.push_back(h);
  g_editControls.push_back(h);
  return h;
}
HWND MakeMultilineEdit(HWND parent, const wchar_t* placeholder, int id) {
  HWND h = CreateWindowExW(
      0, L"EDIT", L"",
      WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
          ES_AUTOVSCROLL | ES_WANTRETURN,
      0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_instance, nullptr);
  SendMessageW(h, WM_SETFONT, (WPARAM)Font(14), TRUE);
  SetWindowTheme(h, EffectiveLight() ? L"Explorer" : L"DarkMode_Explorer",
                 nullptr);
  SetEditMargins(h);
  SendMessageW(h, EM_SETCUEBANNER, TRUE, (LPARAM)placeholder);
  SendMessageW(h, EM_SETLIMITTEXT, 6000, 0);
  SetWindowSubclass(h, EditSubclassProc, 1, (DWORD_PTR)id);
  g_allControls.push_back(h);
  g_editControls.push_back(h);
  return h;
}
void ConfigureCombo(HWND h) {
  if (!h) return;
  SendMessageW(h, WM_SETFONT, (WPARAM)Font(14), TRUE);
  SetWindowTheme(h, EffectiveLight() ? L"Explorer" : L"DarkMode_Explorer",
                 nullptr);
  // Altezza campo e voci lista esplicite, scalate DPI.
  SendMessageW(h, CB_SETITEMHEIGHT, (WPARAM)-1, S(28));
  SendMessageW(h, CB_SETITEMHEIGHT, 0, S(28));
  RECT r{};
  GetWindowRect(h, &r);
  int fieldW = std::max(1L, r.right - r.left);
  SendMessageW(h, CB_SETDROPPEDWIDTH,
               std::max(fieldW, S(220)), 0);
}
void RestoreComboHeight(HWND h) {
  if (!h || SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0)) return;
  auto it = g_controlPlacements.find(h);
  if (it == g_controlPlacements.end() || !it->second.set) return;
  RECT old{};
  GetWindowRect(h, &old);
  if (HWND parent = GetParent(h))
    MapWindowPoints(nullptr, parent, (POINT*)&old, 2);
  RECT r = it->second.r;
  if (!it->second.visible) {
    ShowWindow(h, SW_HIDE);
  } else {
    SetWindowPos(h, HWND_TOP, r.left, r.top,
                 std::max(1L, r.right - r.left),
                 std::max(1L, r.bottom - r.top),
                 SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOCOPYBITS);
  }
  InvalidateRect(h, nullptr, TRUE);
  // L'area temporanea sotto il campo torna all'overlay: ridipingi
  // Impostazioni/pannello li' sotto, niente rettangoli fantasma.
  if (g_overlay && old.bottom > r.bottom)
    InvalidateRect(g_overlay, &old, FALSE);
}
void ExpandComboForDropdown(HWND h) {
  if (!h) return;
  ConfigureCombo(h);
  RECT field{};
  auto it = g_controlPlacements.find(h);
  if (it != g_controlPlacements.end() && it->second.set &&
      it->second.visible) {
    field = it->second.r;
  } else {
    GetWindowRect(h, &field);
    if (HWND parent = GetParent(h))
      MapWindowPoints(nullptr, parent, (POINT*)&field, 2);
  }
  int count = (int)SendMessageW(h, CB_GETCOUNT, 0, 0);
  int rows = std::max(1, std::min(count, 8));
  int fieldH = std::max(S(30), (int)(field.bottom - field.top));
  // BUG 3.1.2: LayoutControls impostava l'altezza combo a S(34).
  // Per una CBS_DROPDOWNLIST l'altezza finestra include campo +
  // lista aperta: lista alta ~0, click senza effetto su Lingua,
  // Tema, Accento, Zoom, Motore, DNS e modalita' Shields. Prima
  // dell'apertura allarga temporaneamente a campo+lista; a
  // chiusura RestoreComboHeight torna al rect campo salvato.
  int height = fieldH + rows * S(28) + S(8);
  SetWindowPos(h, HWND_TOP, field.left, field.top,
               std::max(1L, field.right - field.left), height,
               SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOCOPYBITS);
  SendMessageW(h, CB_SETDROPPEDWIDTH,
               std::max((int)(field.right - field.left), S(220)), 0);
  InvalidateRect(h, nullptr, TRUE);
}
LRESULT CALLBACK ComboSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                   LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
  int guardDepth = SubclassGuardEnter(hwnd, msg);
  if (guardDepth > 2) {
    if (!g_subclassGuardLogged) {
      g_subclassGuardLogged = true;
      LogLine("Guardia subclass COMBO: rientro msg=" + std::to_string(msg) +
              " id=" + std::to_string((int)ref) +
              " bypass proc originale (4.2.2)");
    }
    LRESULT bypass = CallOriginalClassProc(hwnd, msg, wParam, lParam);
    SubclassGuardExit(hwnd, msg);
    return bypass;
  }
  struct GuardScope { HWND h; UINT m; ~GuardScope() { SubclassGuardExit(h, m); } };
  GuardScope guardScope{hwnd, msg};
  if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
    ExpandComboForDropdown(hwnd);
  } else if (msg == WM_KEYDOWN && wParam == VK_F4) {
    ExpandComboForDropdown(hwnd);
  } else if (msg == WM_SYSKEYDOWN &&
             (wParam == VK_DOWN || wParam == VK_UP)) {
    ExpandComboForDropdown(hwnd);
  } else if (msg == WM_SETFOCUS) {
    InvalidateRect(hwnd, nullptr, TRUE);
  }
  LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
  if (msg == WM_PAINT) {
    // Combo Material tonale: niente box bianco nativo. Il controllo
    // resta COMBOBOX vero (lista/tastiera/accessibilita'), ridipinto
    // sopra: squircle tonale, testo, chevron. A lista aperta solo
    // il campo in alto, mai sopra le voci.
    HDC dc = GetDC(hwnd);
    if (dc) {
      RECT client{}; GetClientRect(hwnd, &client);
      int fieldH = (int)(client.bottom - client.top);
      auto it = g_controlPlacements.find(hwnd);
      if (it != g_controlPlacements.end() && it->second.set)
        fieldH = std::min(fieldH,
                          (int)(it->second.r.bottom - it->second.r.top));
      RECT field{0, 0, client.right, std::max(1, fieldH)};
      bool focused = GetFocus() == hwnd;
      SquircleAlphaC(dc, field, S(16),
                     focused ? g_pal.secondaryContainer
                             : g_pal.surfaceContainerHigh,
                     255, focused ? AccentColor() : g_pal.outlineVariant,
                     focused ? 2 : 1);
      int sel = (int)SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
      std::wstring text;
      if (sel >= 0) {
        int len = (int)SendMessageW(hwnd, CB_GETLBTEXTLEN, sel, 0);
        if (len > 0 && len < 512) {
          text.assign((size_t)len + 1, L'\0');
          SendMessageW(hwnd, CB_GETLBTEXT, sel, (LPARAM)text.data());
          text.resize((size_t)len);
        }
      }
      TextC(dc, text, RECT{S(14), 0, field.right - S(38), field.bottom},
            g_pal.text, 13);
      int cx = field.right - S(20), cy = field.bottom / 2;
      LineC(dc, cx - S(5), cy - S(2), cx, cy + S(3), g_pal.muted, 2);
      LineC(dc, cx, cy + S(3), cx + S(5), cy - S(2), g_pal.muted, 2);
      ReleaseDC(hwnd, dc);
    }
  }
  if (msg == WM_KILLFOCUS) {
    InvalidateRect(hwnd, nullptr, TRUE);
    if (HWND parent = GetParent(hwnd))
      PostMessageW(parent, WM_APP_COMBO_RESTORE, 0, (LPARAM)hwnd);
  }
  return result;
}
HWND MakeCombo(HWND parent, int id,
               std::initializer_list<const wchar_t*> items) {
  HWND h = CreateWindowExW(
      0, L"COMBOBOX", L"",
      WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | CBS_DROPDOWNLIST |
          CBS_HASSTRINGS | CBS_NOINTEGRALHEIGHT | WS_VSCROLL,
      0, 0, 10, 300, parent, (HMENU)(INT_PTR)id, g_instance, nullptr);
  for (const wchar_t* item : items)
    SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)item);
  ConfigureCombo(h);
  SetWindowSubclass(h, ComboSubclassProc, 2, (DWORD_PTR)id);
  g_allControls.push_back(h);
  g_comboControls.push_back(h);
  return h;
}
void SetComboIndex(HWND h, int idx) {
  if (h && SendMessageW(h, CB_GETCURSEL, 0, 0) != idx)
    SendMessageW(h, CB_SETCURSEL, idx, 0);
}
// i18n: voci combo e placeholder sono controlli nativi, non passano da
// TextC: si ricostruiscono tradotti a ogni cambio lingua (e all'avvio).
void RefreshComboItems() {
  LogLine("Fase controlli: RefreshComboItems inizio");
  auto refill = [](HWND h, std::initializer_list<const wchar_t*> items) {
    if (!h) return;
    SendMessageW(h, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* item : items) {
      const std::wstring& shown = TrW(std::wstring(item));
      SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)shown.c_str());
    }
  };
  // Nomi lingua nella propria lingua: mai tradotti.
  if (g_comboLanguage) {
    SendMessageW(g_comboLanguage, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* item :
         {L"English", L"Italiano", L"Español", L"Français", L"Deutsch",
          L"Português"})
      SendMessageW(g_comboLanguage, CB_ADDSTRING, 0, (LPARAM)item);
  }
  refill(g_comboTheme, {L"Scuro", L"Chiaro", L"Sistema"});
  refill(g_comboEngine, {L"Google", L"Bing", L"DuckDuckGo", L"Brave Search",
                         L"Personalizzato"});
  refill(g_comboDns, {L"Predefinito", L"Cloudflare", L"Google", L"Quad9"});
  refill(g_comboAccent,
         {L"Chrome", L"Verde", L"Viola", L"Rosso", L"Grigio",
          L"Personalizzato"});
  refill(g_comboNewTabBg,
         {L"Gradiente", L"Tinta unita", L"Bagliori", L"Punti",
          L"Minimo"});
  refill(g_comboDensity,
         {L"Compatta", L"Comoda", L"Spaziosa"});
  refill(g_comboShieldsMode, {L"Standard", L"Aggressivo"});
  refill(g_comboPanelMode, {L"Standard", L"Aggressivo"});
  refill(g_comboReportType, {L"Bug", L"Idea / funzione", L"Altro"});
  LogLine("Fase controlli: combo ricaricati");
  SetComboIndex(g_comboReportType, g_reportTypeIndex);
  auto cue = [](HWND h, const wchar_t* text) {
    if (!h) return;
    const std::wstring& shown = TrW(std::wstring(text));
    SendMessageW(h, EM_SETCUEBANNER, TRUE, (LPARAM)shown.c_str());
  };
  // Mai cue nativo su address/ricerca: placeholder nostro unico
  // (RefreshComboItems lo reimpostava e ricreava il ghost 4.1.0).
  if (g_addressEdit) SendMessageW(g_addressEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"");
  if (g_ntSearchEdit) SendMessageW(g_ntSearchEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"");
  cue(g_homepageEdit, L"https://esempio.it");
  cue(g_whitelistEdit, L"esempio.it");
  cue(g_modalNameEdit, L"Es. Twitch");
  cue(g_modalUrlEdit, L"Es. twitch.tv");
  cue(g_findEdit, L"Trova in pagina");
  cue(g_customSearchEdit, L"https://esempio.it/cerca?q=%s");
  cue(g_extStoreEdit, L"Link Web Store o ID estensione");
  cue(g_extSearchEdit, L"Cerca estensioni (es. ad blocker)");
  cue(g_modalExtraEdit, L"Avatar (es. V o ★)");
  cue(g_modalPasswordEdit, L"Password");
  cue(g_modalConfirmEdit, L"Ripeti password");
  cue(g_modalNewPasswordEdit, L"Ripeti nuova password");
  cue(g_reportTitleEdit, L"Es. La ricerca centrale non risponde");
  cue(g_reportDescEdit,
      L"Cosa succede? Cosa ti aspettavi? Passaggi per riprodurlo...");
  LogLine("Fase controlli: cue banner aggiornati");
  for (HWND h : g_comboControls) {
    ConfigureCombo(h);
    InvalidateRect(h, nullptr, TRUE);
  }
  LogLine("Fase controlli: RefreshComboItems fine");
}
void SyncCombos() {
  SetComboIndex(g_comboReportType, g_reportTypeIndex);
  SetComboIndex(g_comboLanguage, LangIndex());
  SetComboIndex(g_comboTheme, g_settings.theme == "light" ? 1
                               : g_settings.theme == "system" ? 2 : 0);
  const int zooms[] = {80, 90, 100, 110, 125};
  int zi = 2;
  for (int i = 0; i < 5; ++i)
    if (zooms[i] == g_settings.zoom) zi = i;
  SetComboIndex(g_comboZoom, zi);
  SetComboIndex(g_comboEngine, g_settings.searchEngine == "bing" ? 1
                                : g_settings.searchEngine == "duckduckgo" ? 2
                                : g_settings.searchEngine == "brave" ? 3
                                : g_settings.searchEngine == "custom" ? 4 : 0);
  SetComboIndex(g_comboDns, g_settings.secureDns == "cloudflare" ? 1
                             : g_settings.secureDns == "google" ? 2
                             : g_settings.secureDns == "quad9" ? 3 : 0);
  SetComboIndex(g_comboAccent, g_settings.accent == "green" ? 1
                                : g_settings.accent == "violet" ? 2
                                : g_settings.accent == "red" ? 3
                                : g_settings.accent == "gray" ? 4
                                : g_settings.accent == "custom" ? 5 : 0);
  SetComboIndex(g_comboNewTabBg,
                g_settings.newTabBg == "solid" ? 1
                : g_settings.newTabBg == "glow" ? 2
                : g_settings.newTabBg == "dots" ? 3
                : g_settings.newTabBg == "minimal" ? 4 : 0);
  SetComboIndex(g_comboDensity,
                g_settings.density == "compact" ? 0
                : g_settings.density == "spacious" ? 2 : 1);
  if (g_customSearchEdit && GetFocus() != g_customSearchEdit)
    SetControlText(g_customSearchEdit, W(g_settings.customSearch));
  SetComboIndex(g_comboShieldsMode, g_settings.aggressive ? 1 : 0);
  SetComboIndex(g_comboPanelMode, g_settings.aggressive ? 1 : 0);
  if (GetFocus() != g_homepageEdit)
    SetControlText(g_homepageEdit, W(g_settings.homepage));
}
LRESULT CALLBACK OverlayProc(HWND hwnd, UINT msg, WPARAM wParam,
                             LPARAM lParam);
}  // namespace nativeui

bool NativeProbeTrueGlass() {
  using namespace nativeui;
  if (!g_trueGlassProbed) {
    g_trueGlassProbed = true;
    // 4.1.2 EMERGENZA: in 4.1.0 Probe/Attach/Present ok ma UI
    // invisibile/grigia su Windows reale. Vero glass SOLO opt-in
    // esplicito (--true-glass o FRABROWSER_TRUE_GLASS=1) finche' un
    // frame reale non e' verificato; default = shell opaca
    // funzionante (glass simulato), mai finestra vuota.
    std::wstring cmd = GetCommandLineW() ? GetCommandLineW() : L"";
    wchar_t env[8] = {};
    DWORD envN = GetEnvironmentVariableW(L"FRABROWSER_TRUE_GLASS", env, 8);
    bool requested =
        cmd.find(L"--true-glass") != std::wstring::npos ||
        (envN > 0 && env[0] == L'1');
    bool forbidden = cmd.find(L"--no-true-glass") != std::wstring::npos;
    if (!requested || forbidden) {
      g_trueGlass = false;
      LogLine("LiquidGlass vero: disattivato di default (4.1.2, "
              "regressione finestra grigia 4.1.0); shell opaca. "
              "Opt-in test: --true-glass");
      return false;
    }
    g_glassPresenter.SetLogCallback(
        [](const std::string& m) { LogLine(m); });
    g_trueGlass = g_glassPresenter.Probe();
    LogLine(std::string("LiquidGlass probe D3D11/DComp=") +
            (g_trueGlass ? "ok" : "non disponibile, fallback opaco ") +
            g_glassPresenter.lastError);
  }
  return g_trueGlass;
}
bool NativeGlassAttachFailed() { return nativeui::g_glassAttachFailed; }
void NativeRelaunchOpaque(const char* reason) {
  using namespace nativeui;
  if (g_glassRelaunching) return;
  g_glassRelaunching = true;
  LogLine(std::string("LiquidGlass watchdog: relaunch opaco (") + reason +
          ") mainFrames=" + std::to_string(g_glassMainFrames) +
          " overlayFrames=" + std::to_string(g_glassOverlayFrames) +
          " presentFailures=" + std::to_string(g_glassPresentFailures) +
          " maxAlphaMain=" + std::to_string(g_glassMainMaxAlpha));
  FlushSaveData();
  wchar_t exePath[32768] = {};
  DWORD n = GetModuleFileNameW(nullptr, exePath, 32768);
  if (!n || n >= 32768) return;
  std::wstring cmd = L"\"" + std::wstring(exePath) +
                     L"\" --fb-relaunch=" +
                     std::to_wstring(GetCurrentProcessId()) +
                     L" --no-true-glass";
  STARTUPINFOW si{}; si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(exePath, &cmd[0], nullptr, nullptr, FALSE, 0,
                     nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
  } else {
    LogLine("LiquidGlass watchdog: CreateProcess relaunch FALLITA err=" +
            std::to_string(GetLastError()));
    g_glassRelaunching = false;
  }
}
void NativeCreateControls() {
  using namespace nativeui;
  LogLine("Fase controlli: inizio NativeCreateControls");
  RefreshPalette();
  LogLine("Fase controlli: palette Material aggiornata");
  // Finestra overlay nativa (pannelli/settings/newtab sopra la pagina).
  WNDCLASSW oc{};
  oc.lpfnWndProc = OverlayProc;
  oc.hInstance = g_instance;
  oc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  oc.hbrBackground = nullptr;
  oc.lpszClassName = L"FraBrowserOverlay";
  RegisterClassW(&oc);
  RECT client = ClientRect(g_hwnd);
  g_overlay = CreateWindowExW(
      g_trueGlass ? WS_EX_NOREDIRECTIONBITMAP : 0, oc.lpszClassName, nullptr,
                              WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0,
                              0, client.right, client.bottom, g_hwnd, nullptr,
                              g_instance, nullptr);
  WNDCLASSW tc{};
  tc.lpfnWndProc = TooltipProc;
  tc.hInstance = g_instance;
  tc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  tc.lpszClassName = L"FraBrowserTooltip";
  RegisterClassW(&tc);
  g_tooltip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                                  WS_EX_NOACTIVATE | WS_EX_LAYERED,
                              tc.lpszClassName, nullptr, WS_POPUP, 0, 0, 10,
                              10, g_hwnd, nullptr, g_instance, nullptr);
  LogLine(std::string("Fase controlli: overlay=") +
          (g_overlay ? "ok" : "FALLITO") + " tooltip=" +
          (g_tooltip ? "ok" : "FALLITO"));
  g_addressEdit = MakeEdit(g_hwnd, L"Cerca o scrivi un indirizzo", 1);
  g_ntSearchEdit = MakeEdit(g_overlay, L"Cerca o scrivi un indirizzo", 2);
  g_homepageEdit = MakeEdit(g_overlay, L"https://esempio.it", 3);
  g_whitelistEdit = MakeEdit(g_overlay, L"esempio.it", 4);
  g_modalNameEdit = MakeEdit(g_overlay, L"Es. Twitch", 5);
  g_modalUrlEdit = MakeEdit(g_overlay, L"Es. twitch.tv", 6);
  g_modalExtraEdit = MakeEdit(g_overlay, L"Avatar (es. V o ★)", 20);
  g_modalPasswordEdit = MakeEdit(g_overlay, L"Password", 21, true);
  g_modalConfirmEdit = MakeEdit(g_overlay, L"Ripeti password", 22, true);
  g_modalNewPasswordEdit =
      MakeEdit(g_overlay, L"Ripeti nuova password", 25, true);
  g_comboLanguage = MakeCombo(g_overlay, 18,
                              {L"English", L"Italiano", L"Español",
                               L"Français", L"Deutsch", L"Português"});
  g_comboTheme = MakeCombo(g_overlay, 11, {L"Scuro", L"Chiaro", L"Sistema"});
  g_comboZoom = MakeCombo(g_overlay, 12, {L"80%", L"90%", L"100%", L"110%", L"125%"});
  g_comboEngine = MakeCombo(g_overlay, 13,
                            {L"Google", L"Bing", L"DuckDuckGo", L"Brave Search",
                             L"Personalizzato"});
  g_findEdit = MakeEdit(g_overlay, L"Trova in pagina", 7);
  g_customSearchEdit = MakeEdit(g_overlay, L"https://esempio.it/cerca?q=%s", 8);
  g_extStoreEdit = MakeEdit(g_overlay, L"Link Web Store o ID estensione", 9);
  g_extSearchEdit = MakeEdit(g_overlay, L"Cerca estensioni (es. ad blocker)", 19);
  g_comboDns = MakeCombo(g_overlay, 16,
                         {L"Predefinito", L"Cloudflare", L"Google", L"Quad9"});
  g_comboAccent = MakeCombo(g_overlay, 17,
                            {L"Chrome", L"Verde", L"Viola", L"Rosso", L"Grigio"});
  g_comboShieldsMode = MakeCombo(g_overlay, 14, {L"Standard", L"Aggressivo"});
  g_comboPanelMode = MakeCombo(g_overlay, 15, {L"Standard", L"Aggressivo"});
  g_comboNewTabBg = MakeCombo(g_overlay, 23,
                              {L"Gradiente", L"Tinta unita", L"Bagliori",
                               L"Punti", L"Minimo"});
  g_comboDensity = MakeCombo(g_overlay, 24,
                             {L"Compatta", L"Comoda", L"Spaziosa"});
  g_reportTitleEdit =
      MakeEdit(g_overlay, L"Es. La ricerca centrale non risponde", 26);
  SendMessageW(g_reportTitleEdit, EM_SETLIMITTEXT, 120, 0);
  g_reportDescEdit = MakeMultilineEdit(
      g_overlay,
      L"Cosa succede? Cosa ti aspettavi? Passaggi per riprodurlo...", 27);
  g_comboReportType = MakeCombo(g_overlay, 28,
                                {L"Bug", L"Idea / funzione", L"Altro"});
  LogLine("Fase controlli: EDIT e COMBOBOX creati (" +
          std::to_string(g_allControls.size()) + " controlli)");
  // 4.2.2: niente RefreshComboItems/SyncCombos sincroni qui: il
  // crash 4.2.1 cadeva in questa finestra (dopo controlli creati,
  // prima di "voci combo aggiornate"). Differiti in coda messaggi:
  // girano dopo ShowWindow, a finestra viva; combo/cue restano
  // quelli di MakeCombo/MakeEdit fino ad allora (identici in IT).
  if (g_hwnd) PostMessageW(g_hwnd, WM_APP_REFRESH_CONTROLS, 0, 0);
  LogLine("Fase controlli: refresh combo differito in coda");
  if (g_tooltip) SetLayeredWindowAttributes(g_tooltip, 0, 242, LWA_ALPHA);
  if (g_trueGlass) {
    bool attached = g_glassPresenter.Attach(g_hwnd, g_overlay);
    LogLine(std::string("LiquidGlass DComp attach=") +
            (attached ? "ok" : "FALLITO ") + g_glassPresenter.lastError);
    if (!attached) {
      // Mai BitBlt su finestra NOREDIRECTION (invisibile): main
      // rilancia opaco prima di mostrare la finestra.
      g_trueGlass = false;
      g_glassAttachFailed = true;
    }
  }
  // Vero glass: frame esteso a tutta client area, DWM acrylic dietro
  // alpha DComp. Fallback: solo ombra/titlebar integrata.
  MARGINS margins = g_trueGlass ? MARGINS{-1, -1, -1, -1} : MARGINS{0, 0, 1, 0};
  DwmExtendFrameIntoClientArea(g_hwnd, &margins);
  BOOL dark = EffectiveLight() ? FALSE : TRUE;
  DwmSetWindowAttribute(g_hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark,
                        sizeof(dark));
  int corner = 2;  // DWMWCP_ROUND
  DwmSetWindowAttribute(g_hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/,
                        &corner, sizeof(corner));
  COLORREF borderColor = g_pal.border;
  DwmSetWindowAttribute(g_hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderColor,
                        sizeof(borderColor));
  COLORREF captionColor = g_pal.strip;
  DwmSetWindowAttribute(g_hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &captionColor,
                        sizeof(captionColor));
  int backdrop = 3;  // DWMSBT_TRANSIENTWINDOW (acrylic), Win11 22H2+
  DwmSetWindowAttribute(g_hwnd, 38 /*DWMWA_SYSTEMBACKDROP_TYPE*/,
                        &backdrop, sizeof(backdrop));
  LogLine("Fase controlli: attributi DWM applicati");
  LogLine("Fase controlli: prima di LayoutControls");
  LayoutControls();
  LogLine("Fase controlli: dopo LayoutControls");
  LogLine("Fase controlli: prima di NativeLayoutOverlay");
  NativeLayoutOverlay();
  LogLine("Fase controlli: dopo NativeLayoutOverlay, controlli completi");
  if (g_trueGlass) SetTimer(g_hwnd, TIMER_GLASS_WATCHDOG, 1800, nullptr);
}

namespace nativeui {
// ------------------------------------------------------------ click azioni
void StepZoom(int dir) {
  const int zooms[] = {80, 90, 100, 110, 125};
  int idx = 2;
  for (int i = 0; i < 5; ++i)
    if (zooms[i] == g_settings.zoom) idx = i;
  idx = std::max(0, std::min(4, idx + dir));
  g_settings.zoom = zooms[idx];
  SyncCombos();
  ApplySettingsChange(false);
}
void OpenLinkInNewTab(const std::string& url) {
  ClosePanels();
  CreateUiTab(url, false, true);
}

void ShowInfoToast(const std::string& title, const std::string& body) {
  // Niente Personalizza aperto dietro il toast (stessa zona schermo):
  // era la sorgente del flicker e dei click rubati.
  g_customizeOpen = false;
  g_customizeAnim = 0;
  g_toastTitle = title;
  g_toastBody = body;
  g_toastIsUpdate = false;
  g_toastOpen = true;
  NativeLayoutOverlay();
  KickAnim();
}
void SetTabMenu(bool open, int64_t tabId = 0, POINT pos = POINT{0, 0}) {
  g_tabMenuOpen = open;
  if (open) {
    g_tabMenuTabId = tabId;
    g_tabMenuPos = pos;
    g_menuOpen = false;
    g_menuAnim = 0;
  }
  if (open && !ReducedMotion()) g_tabMenuAnim = 0;
  NativeLayoutOverlay();
  InvalidateOverlay();
  if (g_overlay) { UpdateWindow(g_overlay); if (open) SetFocus(g_overlay); }
  KickAnim();
  if (!open) RestoreWebFocus(true);
}
void SetFindOpen(bool open) {
  g_findOpen = open;
  if (!open) StopFindInPage();
  if (open && !ReducedMotion()) g_findAnim = 0;
  NativeLayoutOverlay();
  LayoutControls();
  InvalidateOverlay();
  if (open && g_findEdit) {
    SetFocus(g_findEdit);
    if (GetWindowTextLengthW(g_findEdit) == 0)
      SendMessageW(g_findEdit, EM_SETSEL, 0, 0);
    else
      SendMessageW(g_findEdit, EM_SETSEL, 0, -1);
  }
  KickAnim();
  if (!open) RestoreWebFocus(true);
}
void RunFind(bool next, bool previous) {
  std::string term = U(ControlText(g_findEdit));
  if (!term.empty()) FindInPage(term, next, previous);
}
void DuplicateTab(int64_t id) {
  UiTab* t = FindUiTab(id);
  if (!t || t->kind != TabKind::Web) return;
  UiTab* nt = CreateUiTab(t->url, false, true, t->incognito, t->profile);
  if (nt) { nt->group = t->group; nt->muted = t->muted; }
}
void ReopenClosedTab() {
  if (g_closedTabs.empty()) {
    ShowInfoToast("Nessuna scheda chiusa", "Non c'è niente da riaprire.");
    return;
  }
  ClosedTab c = g_closedTabs.back();
  g_closedTabs.pop_back();
  CreateUiTab(c.url, false, true, c.incognito, c.profile);
}
void CloseOtherTabs(int64_t keepId) {
  std::vector<int64_t> ids;
  for (auto& t : g_uiTabs)
    if (!t.closing && !t.pinned && t.id != keepId) ids.push_back(t.id);
  ActivateUiTab(keepId);
  for (int64_t id : ids) CloseUiTab(id);
}
void CloseTabsRight(int64_t id) {
  std::vector<int64_t> ids;
  bool after = false;
  for (auto& t : g_uiTabs) {
    if (t.id == id) { after = true; continue; }
    if (after && !t.closing && !t.pinned) ids.push_back(t.id);
  }
  for (int64_t x : ids) CloseUiTab(x);
}
void TogglePinTab(int64_t id) {
  UiTab* t = FindUiTab(id);
  if (!t || t->kind != TabKind::Web) return;
  t->pinned = !t->pinned;
  if (t->pinned) {
    // Fissate davanti, come Chrome.
    auto it = std::find_if(g_uiTabs.begin(), g_uiTabs.end(),
                           [&](const UiTab& x) { return x.id == id; });
    if (it != g_uiTabs.end()) {
      UiTab copy = *it;
      g_uiTabs.erase(it);
      size_t pos = 0;
      while (pos < g_uiTabs.size() && g_uiTabs[pos].pinned) ++pos;
      g_uiTabs.insert(g_uiTabs.begin() + (int)pos, copy);
    }
  }
  SaveData();
  InvalidateMain();
  KickAnim();
}
void ToggleSplitWith(int64_t otherId) {
  if (g_splitTabId == otherId || otherId == g_activeUiId) {
    g_splitTabId = 0;
  } else {
    UiTab* other = FindUiTab(otherId);
    if (!other || other->kind != TabKind::Web) return;
    EnsureBackendTab(*other);
    g_splitTabId = otherId;
  }
  LayoutTabs();
  InvalidateAll();
  KickAnim();
}
void ToggleSplit() {
  if (g_splitTabId) { ToggleSplitWith(g_splitTabId); return; }
  // Dividi con la prossima scheda web.
  bool after = false;
  for (auto& t : g_uiTabs) {
    if (t.id == g_activeUiId) { after = true; continue; }
    if (after && t.kind == TabKind::Web && !t.closing) {
      ToggleSplitWith(t.id);
      return;
    }
  }
  for (auto& t : g_uiTabs)
    if (t.id != g_activeUiId && t.kind == TabKind::Web && !t.closing) {
      ToggleSplitWith(t.id);
      return;
    }
  ShowInfoToast("Dividi schermo", "Apri una seconda scheda web da affiancare.");
}
std::string UrlEncode(const std::string& q) {
  std::string enc;
  for (unsigned char c : q) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
      enc += (char)c;
    else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", c);
      enc += buf;
    }
  }
  return enc;
}
bool CopyTextToClipboard(const std::string& text) {
  if (!OpenClipboard(g_hwnd)) return false;
  EmptyClipboard();
  std::wstring w = W(text);
  HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
  bool ok = false;
  if (mem) {
    void* dst = GlobalLock(mem);
    if (dst) {
      memcpy(dst, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
      GlobalUnlock(mem);
      ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
      if (!ok) GlobalFree(mem);
    } else {
      GlobalFree(mem);
    }
  }
  CloseClipboard();
  return ok;
}

// ------------------------------------------------------------ report bug
// 3.5.5: pulsante in Nuova scheda -> pannello tipo/titolo/descrizione.
// Invio SOLO via client email dell'utente (mailto precompilato verso
// musefra@muse.ai): FraBrowser non manda nulla da solo e niente va
// su GitHub pubblico. Alternative: copia negli appunti e salvataggio
// locale in %LOCALAPPDATA%\FraBrowser\reports. Log tecnico incluso
// solo con spunta esplicita (reset a ogni apertura), coda redatta.
void FocusEditEnd(HWND edit, bool selectAll = false);
void CloseProfileModal(bool restoreFocus = true);
std::string WindowsVersionText() {
  struct OsVersionInfoW {
    ULONG size;
    ULONG major, minor, build, platform;
    wchar_t csd[128];
  };
  using RtlGetVersionFn = LONG(WINAPI*)(OsVersionInfoW*);
  static std::string cached;
  if (!cached.empty()) return cached;
  cached = "Windows (versione non rilevata)";
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  auto rtl = ntdll ? (RtlGetVersionFn)GetProcAddress(ntdll, "RtlGetVersion")
                   : nullptr;
  if (rtl) {
    OsVersionInfoW info{};
    info.size = sizeof(info);
    if (rtl(&info) == 0) {
      const char* name = info.major == 10 && info.build >= 22000
                             ? "Windows 11"
                         : info.major == 10 ? "Windows 10"
                                            : "Windows";
      cached = std::string(name) + " " + std::to_string(info.major) + "." +
               std::to_string(info.minor) + " build " +
               std::to_string(info.build);
    }
  }
#if defined(_M_ARM64) || defined(__aarch64__)
  cached += " ARM64";
#else
  cached += " x64";
#endif
  return cached;
}
const char* ReportTypeCanonical(int index) {
  return index == 1 ? "Idea / funzione" : index == 2 ? "Altro" : "Bug";
}
void SetReportStatus(const std::string& text, bool error = false) {
  g_reportStatus = text;
  g_reportStatusError = error;
  InvalidateOverlayRect(ModalRect());
}
struct BugReportData {
  std::string type, title, subject, body;
};
bool BuildBugReport(BugReportData& out) {
  int idx = g_comboReportType
                ? (int)SendMessageW(g_comboReportType, CB_GETCURSEL, 0, 0)
                : g_reportTypeIndex;
  if (idx < 0 || idx > 2) idx = 0;
  g_reportTypeIndex = idx;
  out.type = ReportTypeCanonical(idx);
  out.title = TrimCopy(U(ControlText(g_reportTitleEdit)));
  std::string desc = TrimCopy(U(ControlText(g_reportDescEdit)));
  if (out.title.empty()) {
    SetReportStatus("Scrivi un titolo breve per il report.", true);
    FocusEditEnd(g_reportTitleEdit);
    return false;
  }
  if (desc.empty()) {
    SetReportStatus("Scrivi la descrizione del problema o dell'idea.", true);
    FocusEditEnd(g_reportDescEdit);
    return false;
  }
  SYSTEMTIME st{};
  GetLocalTime(&st);
  char when[64];
  snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d:%02d",
           st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  UiTab* active = ActiveTab();
  const char* context = !active ? "nessuna scheda"
                        : active->kind == TabKind::NewTab ? "Nuova scheda"
                        : active->kind == TabKind::Settings
                            ? "Impostazioni"
                            : "pagina web (URL non incluso)";
  out.subject = "[FraBrowser " + std::string(kAppVersion) + "] " + out.type +
                ": " + fbreport::TruncateUtf8(out.title, 90);
  out.body = "Report FraBrowser\n";
  out.body += "Tipo: " + out.type + "\n";
  out.body += "Titolo: " + out.title + "\n";
  out.body += "Data: " + std::string(when) + "\n";
  out.body += "FraBrowser: " + std::string(kAppVersion) + "\n";
  out.body += "Sistema: " + WindowsVersionText() + "\n";
  out.body += "WebView2: " +
              (g_webview2Version.empty()
                   ? std::string("non rilevata (motore non avviato)")
                   : g_webview2Version) +
              "\n";
  out.body += "Lingua interfaccia: " + g_settings.language + "\n";
  out.body += "Contesto: " + std::string(context) + "\n\n";
  out.body += "Descrizione:\n" + desc + "\n";
  if (g_reportIncludeLog) {
    std::string log;
    bool truncated = false;
    if (ReadFileBytes(g_logFile, log) && !log.empty()) {
      log = fbreport::TailText(log, 16000, &truncated);
      log = fbreport::RedactUserPaths(log, WideToUtf8(g_baseDir));
      out.body += "\nLog tecnico (incluso su richiesta dell'utente";
      out.body += truncated ? ", solo ultima parte" : "";
      out.body += "):\n" + log;
      if (out.body.empty() || out.body.back() != '\n') out.body += "\n";
    } else {
      out.body += "\nLog tecnico: richiesto ma non disponibile.\n";
    }
  } else {
    out.body += "\nLog tecnico: non incluso.\n";
  }
  return true;
}
void OpenBugReport() {
  if (g_profileLocked) return;
  SetMenu(false);
  ClosePanels();
  g_customizeOpen = false;
  g_customizeAnim = 0;
  g_modalKind = ModalKind::BugReport;
  g_modalError.clear();
  g_reportStatus.clear();
  g_reportStatusError = false;
  g_reportIncludeLog = false;  // opt-in fresco a ogni apertura
  SetComboIndex(g_comboReportType, g_reportTypeIndex);
  g_modalOpen = true;
  NativeLayoutOverlay();
  LayoutControls();
  InvalidateOverlay();
  KickAnim();
  FocusEditEnd(TrimCopy(U(ControlText(g_reportTitleEdit))).empty()
                   ? g_reportTitleEdit
                   : g_reportDescEdit);
}
void CopyBugReport() {
  BugReportData report;
  if (!BuildBugReport(report)) return;
  if (CopyTextToClipboard(report.body)) {
    SetReportStatus("Report copiato negli appunti.");
  } else {
    SetReportStatus("Copia fallita: usa Salva locale.", true);
  }
}
void SaveBugReportLocal() {
  BugReportData report;
  if (!BuildBugReport(report)) return;
  std::wstring dir = g_baseDir + L"\\reports";
  EnsureDir(dir);
  std::wstring path = dir + L"\\report-" + TimestampSuffix() + L".txt";
  for (int i = 2; FileExists(path) && i < 100; ++i)
    path = dir + L"\\report-" + TimestampSuffix() + L"-" +
           std::to_wstring(i) + L".txt";
  std::string content = "\xef\xbb\xbf" + report.body;
  if (WriteFileBytes(path, content.data(), content.size())) {
    SetReportStatus("Salvato in reports\\" +
                    WideToUtf8(path.substr(path.find_last_of(L"\\") + 1)));
    LogLine("Report bug salvato localmente (contenuto non nel log)");
  } else {
    SetReportStatus("Salvataggio locale fallito.", true);
  }
}
void SendBugReportEmail() {
  BugReportData report;
  if (!BuildBugReport(report)) return;
  bool truncated = false;
  std::string url = fbreport::BuildMailtoUrl(
      "musefra@muse.ai", report.subject, report.body, 14000, &truncated);
  HINSTANCE launched = ShellExecuteW(g_hwnd, L"open", W(url).c_str(), nullptr,
                                     nullptr, SW_SHOWNORMAL);
  if ((INT_PTR)launched > 32) {
    SetReportStatus(truncated
                        ? "Email aperta (report troncato: copia/salva per "
                          "la versione completa). Premi Invia nel client."
                        : "Email aperta: controlla e premi Invia nel client.");
    CloseProfileModal(false);
    ShowInfoToast("Report pronto in email",
                  "Destinatario privato musefra@muse.ai. FraBrowser non "
                  "ha inviato nulla: premi Invia nel tuo client email.");
    LogLine(std::string("Report bug: client email aperto via mailto") +
            (truncated ? " (troncato)" : "") +
            (g_reportIncludeLog ? " con log opt-in" : " senza log"));
  } else {
    SetReportStatus(
        "Nessun client email aperto: usa Copia report o Salva locale.",
        true);
  }
}
void ReaderMode() {
  ExecOnActive(
      L"(function(){var old=document.getElementById('fb-reader');"
      L"if(old){old.remove();return;}"
      L"var src=document.querySelector('article,main,[role=main]')||document.body;"
      L"var clone=src.cloneNode(true);"
      L"clone.querySelectorAll('script,style,nav,header,footer,aside,iframe,form,button')"
      L".forEach(function(e){e.remove()});"
      L"var d=document.createElement('div');d.id='fb-reader';"
      L"d.style.cssText='position:fixed;inset:0;z-index:2147483647;overflow:auto;"
      L"background:#202124;color:#e8eaed;padding:48px 20px;"
      L"font:19px/1.75 Georgia,serif';"
      L"var inner=document.createElement('div');"
      L"inner.style.cssText='max-width:760px;margin:0 auto';"
      L"var h=document.createElement('h1');h.textContent=document.title;"
      L"h.style.cssText='font:600 34px/1.25 Segoe UI,sans-serif;margin:0 0 24px';"
      L"inner.appendChild(h);inner.appendChild(clone);d.appendChild(inner);"
      L"clone.querySelectorAll('img').forEach(function(i){i.style.maxWidth='100%'});"
      L"document.body.appendChild(d);})()");
}
void PictureInPicture() {
  ExecOnActive(
      L"(function(){var v=document.querySelector('video');"
      L"if(!v)return;if(document.pictureInPictureElement)"
      L"document.exitPictureInPicture();else if(v.requestPictureInPicture)"
      L"v.requestPictureInPicture();})()");
}
void ExportData() {
  FlushSaveData();
  wchar_t path[MAX_PATH] = L"frabrowser-dati.json";
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_hwnd;
  std::wstring filter(L"JSON (*.json)\0*.json\0", 21);
  filter += TrW(L"Tutti i file");
  filter.append(L"\0*.*\0", 5);
  ofn.lpstrFilter = filter.c_str();
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
  if (GetSaveFileNameW(&ofn)) {
    std::string content;
    if (ReadFileBytes(g_dataFile, content) &&
        WriteFileBytes(path, content.data(), content.size()))
      ShowInfoToast("Dati esportati", WideToUtf8(path));
    else
      ShowInfoToast("Esportazione fallita", WideToUtf8(path));
  }
}
void ImportData() {
  wchar_t path[MAX_PATH] = L"";
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_hwnd;
  std::wstring filter(L"JSON (*.json)\0*.json\0", 21);
  filter += TrW(L"Tutti i file");
  filter.append(L"\0*.*\0", 5);
  ofn.lpstrFilter = filter.c_str();
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
  if (!GetOpenFileNameW(&ofn)) return;
  std::string content;
  Json parsed;
  if (!ReadFileBytes(path, content) || !ParseJson(content, parsed) ||
      parsed.type != Json::Obj) {
    ShowInfoToast("Importazione fallita", "File JSON non valido.");
    return;
  }
  // Backup dei dati correnti prima di sostituire.
  std::string current;
  if (ReadFileBytes(g_dataFile, current))
    WriteFileBytes(g_baseDir + L"\\frabrowser-data-prima-import.json",
                   current.data(), current.size());
  if (WriteFileBytes(g_dataFile, content.data(), content.size())) {
    ShowInfoToast("Dati importati", "FraBrowser si riavvia con i nuovi dati.");
    Relaunch();
  } else {
    ShowInfoToast("Importazione fallita", WideToUtf8(path));
  }
}
// ------------------------------------------------------------ profili/account/tema
void HandleHit(const Hit& hit, bool overlay);
bool ScrollSettingsTo(int target);
void OpenProfileModal(ModalKind kind, const std::string& profileId = "");
void CloseProfileModal(bool restoreFocus);
void StartProfileTabs(bool reopenSettings = false);
void SwitchProfile(const std::string& profileId, bool alreadyUnlocked = false,
                   bool reopenSettings = false);
void LockActiveProfile();
bool UsernameTaken(const std::string& username, const std::string& exceptId) {
  std::string wanted = ToLower(TrimCopy(username));
  for (const auto& profile : g_profiles)
    if (profile.id != exceptId &&
        ToLower(profile.accountUser) == wanted && !wanted.empty())
      return true;
  return false;
}
bool ProfileNameTaken(const std::string& name, const std::string& exceptId) {
  std::string wanted = ToLower(TrimCopy(name));
  for (const auto& profile : g_profiles)
    if (profile.id != exceptId && ToLower(profile.name) == wanted)
      return true;
  return false;
}
void CloseAllTabsForProfile() {
  for (auto& t : g_uiTabs)
    if (t.backendCreated) CloseTab(t.id);
  g_uiTabs.clear();
  g_closedTabs.clear();
  g_activeUiId = 0;
  g_activeTabId = 0;
  g_splitTabId = 0;
  g_panel = PanelKind::None;
  g_panelShown = PanelKind::None;
  g_panelAnim = 0;
  g_menuOpen = false;
  g_menuAnim = 0;
  g_tabMenuOpen = false;
  g_findOpen = false;
  g_customizeOpen = false;
  g_customizeAnim = 0;
}
void StartProfileTabs(bool reopenSettings) {
  for (auto& url : g_pinnedUrls) {
    UiTab* t = CreateUiTab(url, true, false);
    if (t) t->pinned = true;
  }
  if (g_settings.startup == "session" && !g_session.empty()) {
    for (size_t i = 0; i < g_session.size(); ++i)
      CreateUiTab(g_session[i], i > 0, i == 0);
  } else if (g_settings.startup == "homepage" &&
             !g_settings.homepage.empty()) {
    CreateUiTab(NormalizeInput(g_settings.homepage), false, true);
  } else {
    CreateUiTab("", false, true);
  }
  if (reopenSettings) OpenSettingsTab();
}
void RefreshProfileChrome() {
  RefreshPalette();
  RefreshComboItems();
  SyncCombos();
  SyncSettingsToBackend();
  BOOL dark = EffectiveLight() ? FALSE : TRUE;
  DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));
  COLORREF borderColor = g_pal.border;
  DwmSetWindowAttribute(g_hwnd, 34, &borderColor, sizeof(borderColor));
  COLORREF captionColor = g_pal.strip;
  DwmSetWindowAttribute(g_hwnd, 35, &captionColor, sizeof(captionColor));
  LayoutTabs();
  SyncToolbar();
  LayoutControls();
  NativeLayoutOverlay();
  RefreshAllEditControls();
  InvalidateAll();
  InvalidateOverlay();
}
void SwitchProfile(const std::string& profileId, bool alreadyUnlocked,
                   bool reopenSettings) {
  UserProfile* target = ProfileById(profileId);
  if (!target) return;
  if (profileId == g_activeProfileId && !g_profileLocked) {
    ClosePanels();
    return;
  }
  if (ProfileHasAccount(*target) && !alreadyUnlocked) {
    OpenProfileModal(ModalKind::UnlockProfile, profileId);
    return;
  }
  bool wasSettings = reopenSettings;
  if (UiTab* active = ActiveTab())
    wasSettings = wasSettings || active->kind == TabKind::Settings;
  CaptureIntoActiveProfile();
  FlushSaveData();
  CloseExtProfileHost();
  CloseAllTabsForProfile();
  g_activeProfileId = profileId;
  target = ProfileById(profileId);
  g_activeWebProfile = target->webProfile;
  g_profileLocked = false;
  ApplyProfileData(target->data);
  g_extensions.clear();
  LoadToolbarExtMetadata();
  StartProfileTabs(wasSettings);
  RefreshExtensions();
  RefreshProfileChrome();
  SaveData();
  FlushSaveDataAsync();
  ShowInfoToast("Profilo attivo", target->name);
}
void LockActiveProfile() {
  UserProfile* profile = ActiveProfilePtr();
  if (!profile) return;
  if (!ProfileHasAccount(*profile)) {
    OpenProfileModal(ModalKind::CreateAccount, profile->id);
    return;
  }
  CaptureIntoActiveProfile();
  FlushSaveData();
  CloseAllTabsForProfile();
  g_profileLocked = true;
  CreateUiTab("", false, true);
  RefreshProfileChrome();
  OpenProfileModal(ModalKind::UnlockProfile, profile->id);
}
void OpenProfileModal(ModalKind kind, const std::string& profileId) {
  EnsureProfiles();
  g_modalKind = kind;
  g_modalProfileId = profileId.empty() ? g_activeProfileId : profileId;
  g_modalError.clear();
  g_modalUseRecovery = false;
  UserProfile* profile = ProfileById(g_modalProfileId);
  SetControlText(g_modalNameEdit, L"");
  SetControlText(g_modalUrlEdit, L"");
  SetControlText(g_modalExtraEdit, L"");
  SetControlText(g_modalPasswordEdit, L"");
  SetControlText(g_modalConfirmEdit, L"");
  SetControlText(g_modalNewPasswordEdit, L"");
  if (kind == ModalKind::CreateProfile) {
    g_modalColor = "#f45d22";
  } else if (kind == ModalKind::EditProfile && profile) {
    SetControlText(g_modalNameEdit, W(profile->name));
    SetControlText(g_modalExtraEdit, W(profile->avatar));
    g_modalColor = profile->color;
  } else if (kind == ModalKind::CreateAccount && profile) {
    SetControlText(g_modalNameEdit, W(profile->accountUser));
  }
  g_modalOpen = true;
  g_menuOpen = false;
  NativeLayoutOverlay();
  LayoutControls();
  InvalidateOverlay();
  KickAnim();
  HWND first = g_modalNameEdit;
  if (kind == ModalKind::UnlockProfile) first = g_modalPasswordEdit;
  if (kind == ModalKind::ChangePassword) first = g_modalPasswordEdit;
  if (kind == ModalKind::RecoveryCode) first = g_overlay;
  if (first) SetFocus(first);
}
void CloseProfileModal(bool restoreFocus) {
  g_modalOpen = false;
  g_modalError.clear();
  SetControlText(g_modalPasswordEdit, L"");
  SetControlText(g_modalConfirmEdit, L"");
  SetControlText(g_modalNewPasswordEdit, L"");
  NativeLayoutOverlay();
  LayoutControls();
  InvalidateOverlay();
  KickAnim();
  if (restoreFocus && !g_profileLocked) RestoreWebFocus(true);
}
void ModalFail(const std::string& message) {
  g_modalError = message;
  InvalidateOverlay();
  KickAnim();
}
bool ValidUsername(const std::string& username) {
  if (username.size() < 3 || username.size() > 32) return false;
  for (char c : username)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
      return false;
  return true;
}
void SubmitProfileModal() {
  if (g_modalKind == ModalKind::BugReport) {
    SendBugReportEmail();
    return;
  }
  UserProfile* profile = ProfileById(g_modalProfileId);
  if (g_modalKind == ModalKind::Shortcut) {
    Hit hit{RECT{}, "modal-add", 0, nullptr};
    HandleHit(hit, true);
    return;
  }
  if (g_modalKind == ModalKind::RecoveryCode) {
    g_modalRecoveryCode.clear();
    CloseProfileModal();
    return;
  }
  if (g_modalKind == ModalKind::CreateProfile ||
      g_modalKind == ModalKind::EditProfile) {
    std::string name = TrimCopy(U(ControlText(g_modalNameEdit)));
    std::string avatar = TrimCopy(U(ControlText(g_modalExtraEdit)));
    if (name.empty()) { ModalFail("Scrivi un nome per il profilo."); return; }
    if (name.size() > 40) { ModalFail("Nome troppo lungo (max 40)."); return; }
    std::string except = g_modalKind == ModalKind::EditProfile
                             ? g_modalProfileId : std::string();
    if (ProfileNameTaken(name, except)) {
      ModalFail("Esiste gia' un profilo con questo nome.");
      return;
    }
    if (avatar.empty()) avatar = InitialAvatar(name);
    if (avatar.size() > 8) avatar = avatar.substr(0, 8);
    if (g_modalKind == ModalKind::CreateProfile) {
      CaptureIntoActiveProfile();
      UserProfile created;
      created.id = "p-" + RandomHex(6);
      created.name = name;
      created.avatar = avatar;
      created.color = g_modalColor;
      created.webProfile = "fb-" + RandomHex(8);
      created.data = DefaultProfileData();
      // Nuovo profilo: impostazioni/lingua/tema correnti come punto di
      // partenza, ma cronologia/preferiti/sessione/whitelist vuoti e
      // cookie/login WebView2 completamente separati.
      if (Json* settings = const_cast<Json*>(created.data.Find("settings"))) {
        (void)settings;
      }
      created.data.Set("adblockWhitelist", Json::MakeArr());
      std::string newId = created.id;
      g_profiles.push_back(std::move(created));
      FlushSaveData();
      CloseProfileModal(false);
      SwitchProfile(newId, true);
    } else if (profile) {
      profile->name = name;
      profile->avatar = avatar;
      profile->color = g_modalColor;
      FlushSaveData();
      CloseProfileModal(false);
      RefreshProfileChrome();
      ShowInfoToast("Profilo aggiornato", name);
    }
    return;
  }
  if (!profile) { ModalFail("Profilo non trovato."); return; }
  if (g_modalKind == ModalKind::CreateAccount) {
    std::string username = TrimCopy(U(ControlText(g_modalNameEdit)));
    std::string password = U(ControlText(g_modalPasswordEdit));
    std::string confirm = U(ControlText(g_modalConfirmEdit));
    if (!ValidUsername(username)) {
      ModalFail("Nome utente: 3-32 lettere, numeri, punto, _ o -.");
      return;
    }
    if (UsernameTaken(username, profile->id)) {
      ModalFail("Nome utente gia' usato da un altro profilo locale.");
      return;
    }
    if (password.size() < 8) {
      ModalFail("Password troppo corta: almeno 8 caratteri.");
      return;
    }
    if (password != confirm) {
      ModalFail("Le due password non coincidono.");
      return;
    }
    std::string recovery = GenerateRecoveryCode();
    if (recovery.empty() ||
        !MakeCredential(password, profile->passwordSalt,
                        profile->passwordHash,
                        profile->passwordIterations) ||
        !MakeCredential(NormalizeRecoveryCode(recovery),
                        profile->recoverySalt, profile->recoveryHash,
                        profile->recoveryIterations)) {
      ModalFail("Creazione account locale fallita (CNG non disponibile).");
      return;
    }
    profile->accountUser = username;
    g_modalRecoveryCode = recovery;
    FlushSaveData();
    OpenProfileModal(ModalKind::RecoveryCode, profile->id);
    // OpenProfileModal azzera error/field ma non il codice appena creato.
    g_modalRecoveryCode = recovery;
    InvalidateOverlay();
    return;
  }
  if (g_modalKind == ModalKind::UnlockProfile) {
    bool ok = false;
    bool usedRecovery = g_modalUseRecovery;
    if (usedRecovery) {
      std::string code = NormalizeRecoveryCode(U(ControlText(g_modalExtraEdit)));
      ok = VerifyCredential(code, profile->recoverySalt,
                            profile->recoveryHash,
                            profile->recoveryIterations);
    } else {
      std::string password = U(ControlText(g_modalPasswordEdit));
      ok = VerifyCredential(password, profile->passwordSalt,
                            profile->passwordHash,
                            profile->passwordIterations);
    }
    if (!ok) {
      ModalFail(usedRecovery ? "Codice di recupero non valido."
                             : "Password non valida.");
      return;
    }
    std::string targetId = profile->id;
    bool wasLockedActive = g_profileLocked && targetId == g_activeProfileId;
    CloseProfileModal(false);
    if (wasLockedActive) {
      CloseAllTabsForProfile();
      g_profileLocked = false;
      UserProfile* active = ActiveProfilePtr();
      ApplyProfileData(active->data);
      StartProfileTabs(false);
      RefreshProfileChrome();
    } else {
      SwitchProfile(targetId, true);
    }
    if (usedRecovery) {
      // Codice usato una volta: ruotalo e mostra il nuovo codice.
      UserProfile* unlocked = ProfileById(targetId);
      std::string recovery = GenerateRecoveryCode();
      if (unlocked && !recovery.empty() &&
          MakeCredential(NormalizeRecoveryCode(recovery),
                         unlocked->recoverySalt, unlocked->recoveryHash,
                         unlocked->recoveryIterations)) {
        FlushSaveData();
        OpenProfileModal(ModalKind::RecoveryCode, targetId);
        g_modalRecoveryCode = recovery;
        InvalidateOverlay();
      }
    }
    return;
  }
  if (g_modalKind == ModalKind::ChangePassword) {
    std::string current = g_modalUseRecovery
                              ? NormalizeRecoveryCode(
                                    U(ControlText(g_modalExtraEdit)))
                              : U(ControlText(g_modalPasswordEdit));
    bool ok = g_modalUseRecovery
                  ? VerifyCredential(current, profile->recoverySalt,
                                     profile->recoveryHash,
                                     profile->recoveryIterations)
                  : VerifyCredential(current, profile->passwordSalt,
                                     profile->passwordHash,
                                     profile->passwordIterations);
    if (!ok) {
      ModalFail(g_modalUseRecovery ? "Codice di recupero non valido."
                                   : "Password attuale non valida.");
      return;
    }
    std::string password = U(ControlText(g_modalConfirmEdit));
    std::string confirm = U(ControlText(g_modalNewPasswordEdit));
    if (password.size() < 8) {
      ModalFail("Nuova password troppo corta: almeno 8 caratteri.");
      return;
    }
    if (password != confirm) {
      ModalFail("Le due nuove password non coincidono.");
      return;
    }
    if (!MakeCredential(password, profile->passwordSalt,
                        profile->passwordHash,
                        profile->passwordIterations)) {
      ModalFail("Cambio password fallito (CNG non disponibile).");
      return;
    }
    FlushSaveData();
    CloseProfileModal(false);
    ShowInfoToast("Password aggiornata", profile->accountUser);
    return;
  }
}
void DeleteProfileById(const std::string& profileId) {
  UserProfile* profile = ProfileById(profileId);
  if (!profile) return;
  if (profile->webProfile.empty()) {
    ShowInfoToast("Profilo principale",
                  "Il profilo principale non puo' essere eliminato.");
    return;
  }
  if (profileId == g_activeProfileId) {
    ShowInfoToast("Profilo attivo",
                  "Passa a un altro profilo prima di eliminarlo.");
    return;
  }
  std::wstring text =
      L"Eliminare il profilo \"" + W(profile->name) +
      L"\"?\n\nVerranno cancellati cookie/login, cronologia, preferiti, "
      L"impostazioni, tema ed estensioni di questo profilo. "
      L"Il profilo principale non viene toccato.";
  g_extensionModalOpen = true;
  int answer = MessageBoxW(g_hwnd, TrW(text).c_str(),
                           TrW(L"Elimina profilo").c_str(),
                           MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND |
                               MB_DEFBUTTON2);
  g_extensionModalOpen = false;
  if (answer != IDYES) return;
  std::string webProfile = profile->webProfile;
  std::string name = profile->name;
  // Estensioni del profilo: metadata e cartelle Web Store non condivise.
  std::vector<ExtMetadata> metadata = LoadExtMetadata();
  std::vector<ExtMetadata> removed;
  for (const auto& item : metadata)
    if (item.profile == webProfile) removed.push_back(item);
  metadata.erase(std::remove_if(metadata.begin(), metadata.end(),
                                [&webProfile](const ExtMetadata& item) {
                                  return item.profile == webProfile;
                                }),
                 metadata.end());
  SaveExtMetadata(metadata);
  for (const auto& item : removed) DeleteExtFolderIfUnreferenced(item);
  g_profiles.erase(std::remove_if(g_profiles.begin(), g_profiles.end(),
                                  [&profileId](const UserProfile& item) {
                                    return item.id == profileId;
                                  }),
                   g_profiles.end());
  if (SafeWebProfileName(webProfile))
    g_pendingProfileDeletes.push_back(webProfile);
  CleanupPendingProfileDeletes();
  FlushSaveData();
  RefreshProfileChrome();
  ShowInfoToast("Profilo eliminato", name);
}
std::string SafeFileStem(const std::string& name) {
  std::string out;
  for (char c : ToLower(name))
    out += ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')
               ? c : '-';
  while (!out.empty() && out.front() == '-') out.erase(out.begin());
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out.empty() ? "profilo" : out;
}
void ExportActiveProfile() {
  CaptureIntoActiveProfile();
  UserProfile* profile = ActiveProfilePtr();
  if (!profile) return;
  Json root = Json::MakeObj();
  root.Set("frabrowserProfileExport", Json::MakeNum(1));
  Json meta = Json::MakeObj();
  meta.Set("name", Json::MakeStr(profile->name));
  meta.Set("avatar", Json::MakeStr(profile->avatar));
  meta.Set("color", Json::MakeStr(profile->color));
  meta.Set("accountUser", Json::MakeStr(profile->accountUser));
  root.Set("profile", std::move(meta));
  root.Set("data", profile->data);
  root.Set("note", Json::MakeStr(
                       "Cookie/login WebView2 e password/hash account "
                       "non sono inclusi."));
  std::wstring initial =
      W("frabrowser-profilo-" + SafeFileStem(profile->name) + ".json");
  wchar_t path[MAX_PATH] = {};
  wcsncpy_s(path, initial.c_str(), _TRUNCATE);
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_hwnd;
  std::wstring filter(L"JSON (*.json)\0*.json\0", 21);
  filter += TrW(L"Tutti i file");
  filter.append(L"\0*.*\0", 5);
  ofn.lpstrFilter = filter.c_str();
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
  if (!GetSaveFileNameW(&ofn)) return;
  std::string content = ToJson(root);
  if (WriteFileBytes(path, content.data(), content.size()))
    ShowInfoToast("Profilo esportato",
                  "Cookie/login e password non inclusi.");
  else
    ShowInfoToast("Esportazione fallita", WideToUtf8(path));
}
void ImportProfileFile() {
  wchar_t path[MAX_PATH] = L"";
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_hwnd;
  std::wstring filter(L"JSON (*.json)\0*.json\0", 21);
  filter += TrW(L"Tutti i file");
  filter.append(L"\0*.*\0", 5);
  ofn.lpstrFilter = filter.c_str();
  ofn.lpstrFile = path;
  ofn.nMaxFile = MAX_PATH;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
  if (!GetOpenFileNameW(&ofn)) return;
  std::string content;
  Json parsed;
  if (!ReadFileBytes(path, content) || !ParseJson(content, parsed) ||
      parsed.type != Json::Obj ||
      (int)parsed.GetNum("frabrowserProfileExport", 0) != 1) {
    ShowInfoToast("Importazione fallita",
                  "File profilo FraBrowser non valido.");
    return;
  }
  const Json* meta = parsed.Find("profile");
  const Json* data = parsed.Find("data");
  if (!meta || meta->type != Json::Obj || !data ||
      data->type != Json::Obj) {
    ShowInfoToast("Importazione fallita", "Profilo incompleto.");
    return;
  }
  CaptureIntoActiveProfile();
  UserProfile created;
  created.id = "p-" + RandomHex(6);
  created.name = TrimCopy(meta->GetStr("name", "Profilo importato"));
  if (created.name.empty()) created.name = "Profilo importato";
  std::string baseName = created.name;
  for (int i = 2; ProfileNameTaken(created.name, ""); ++i)
    created.name = baseName + " " + std::to_string(i);
  created.avatar = TrimCopy(meta->GetStr("avatar"));
  if (created.avatar.empty()) created.avatar = InitialAvatar(created.name);
  created.color = meta->GetStr("color", "#f45d22");
  created.webProfile = "fb-" + RandomHex(8);
  std::string username = TrimCopy(meta->GetStr("accountUser"));
  if (ValidUsername(username) && !UsernameTaken(username, ""))
    created.accountUser = username;
  created.data = *data;
  std::string newId = created.id;
  std::string newName = created.name;
  g_profiles.push_back(std::move(created));
  FlushSaveData();
  RefreshProfileChrome();
  ShowInfoToast("Profilo importato",
                newName + " - cookie/login e password non importati.");
  (void)newId;
}
void EnsureCustomThemeFromPalette() {
  if (g_settings.customTheme) return;
  RefreshPalette();
  g_settings.customBg = ColorHex(g_pal.strip);
  g_settings.customSurface = ColorHex(g_pal.toolbar);
  g_settings.customText = ColorHex(g_pal.text);
  g_settings.customAccent = ColorHex(AccentColor());
  g_settings.customNtBg1 = ColorHex(g_pal.ntBg1);
  g_settings.customNtBg2 = ColorHex(g_pal.ntBg2);
  g_settings.customTheme = true;
  g_settings.accent = "custom";
}
void ApplyThemePreset(int index) {
  struct Preset {
    const char* bg; const char* surface; const char* text;
    const char* accent; const char* nt1; const char* nt2;
  };
  static const Preset presets[] = {
      {"#17181c", "#24262b", "#f1f3f4", "#f45d22", "#24262b", "#111216"},
      {"#14101f", "#241b38", "#f3efff", "#9b5cff", "#2a1e47", "#0e0a18"},
      {"#0d1b24", "#16303f", "#e8f6ff", "#22a7f0", "#17384a", "#08131b"},
      {"#101a14", "#1d2d22", "#eaf7ee", "#35b558", "#20382a", "#0a120d"},
      {"#211417", "#382227", "#fff1e8", "#ff7a45", "#472a2e", "#160d10"},
      {"#f4efe6", "#fffaf0", "#2b2620", "#d95d26", "#fff7e8", "#e9dfcf"},
  };
  if (index < 0 || index >= 6) return;
  const Preset& p = presets[index];
  g_settings.customTheme = true;
  g_settings.customBg = p.bg;
  g_settings.customSurface = p.surface;
  g_settings.customText = p.text;
  g_settings.customAccent = p.accent;
  g_settings.customNtBg1 = p.nt1;
  g_settings.customNtBg2 = p.nt2;
  g_settings.accent = "custom";
  ApplySettingsChange(false);
}
void PickThemeColor(const std::string& field) {
  EnsureCustomThemeFromPalette();
  std::string* target = nullptr;
  if (field == "bg") target = &g_settings.customBg;
  else if (field == "surface") target = &g_settings.customSurface;
  else if (field == "text") target = &g_settings.customText;
  else if (field == "accent") target = &g_settings.customAccent;
  else if (field == "nt1") target = &g_settings.customNtBg1;
  else if (field == "nt2") target = &g_settings.customNtBg2;
  if (!target) return;
  static COLORREF customColors[16] = {};
  CHOOSECOLORW cc{};
  cc.lStructSize = sizeof(cc);
  cc.hwndOwner = g_hwnd;
  cc.rgbResult = HexColorOr(*target, RGB(0xf4, 0x5d, 0x22));
  cc.lpCustColors = customColors;
  cc.Flags = CC_FULLOPEN | CC_RGBINIT;
  g_extensionModalOpen = true;
  BOOL ok = ChooseColorW(&cc);
  g_extensionModalOpen = false;
  if (!ok) return;
  *target = ColorHex(cc.rgbResult);
  if (field == "accent") g_settings.accent = "custom";
  ApplySettingsChange(false);
}
bool EnsureExtensionsReadyOrPrompt(const std::string& pendingId = "",
                                   const std::string& pendingFolder = "",
                                   bool pendingIsUpdate = false);
void PickExtensionFolder() {
  g_extensionModalOpen = true;
  BROWSEINFOW bi{};
  bi.hwndOwner = g_hwnd;
  std::wstring browseTitle =
      TrW(L"Scegli la cartella dell'estensione (con manifest.json)");
  bi.lpszTitle = browseTitle.c_str();
  bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
  g_extensionModalOpen = false;
  if (!pidl) {
    SetExtMsg("Aggiunta da cartella annullata.");
    InvalidateOverlay();
    return;
  }
  wchar_t path[MAX_PATH] = {};
  bool got = SHGetPathFromIDListW(pidl, path) != FALSE;
  CoTaskMemFree(pidl);
  if (!got) return;
  if (EnsureExtensionsReadyOrPrompt("", U(path), false))
    AddExtensionFromFolder(path);
}
// Estensioni spente o motore nato senza: proponi attivazione +
// riavvio, SALVANDO la richiesta: dopo il riavvio l'installazione
// riparte da sola (TryResumePendingExtInstall). Niente piu' "dice
// riavviare, poi nulla" e niente loop da Nuova scheda (3.4.6:
// environment non ancora nato = pronto, vedi ExtensionsReadyForInstall).
bool EnsureExtensionsReadyOrPrompt(const std::string& pendingId,
                                   const std::string& pendingFolder,
                                   bool pendingIsUpdate) {
  if (ExtensionsReadyForInstall()) return true;
  LogLine("Estensioni: installazione bloccata, " + ExtDiagnosticsText());
  std::wstring text = !g_settings.extensions
      ? L"Le estensioni sono spente.\n\nAttivarle e riavviare "
        L"FraBrowser ora? Dopo il riavvio l'installazione riparte "
        L"da sola: dovrai solo confermare i permessi."
      : L"Il motore WebView2 di questa sessione e' partito senza "
        L"estensioni.\n\nRiavviare FraBrowser ora? Dopo il riavvio "
        L"l'installazione riparte da sola: dovrai solo confermare "
        L"i permessi.";
  g_extensionModalOpen = true;
  int answer = MessageBoxW(g_hwnd, TrW(text).c_str(),
                           TrW(L"Estensioni").c_str(),
                           MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND);
  g_extensionModalOpen = false;
  if (answer == IDYES) {
    g_settings.extensions = true;
    if (!pendingId.empty() || !pendingFolder.empty()) {
      PendingExtInstall pending;
      pending.valid = true;
      pending.id = pendingId;
      pending.folder = pendingFolder;
      pending.profile = g_activeWebProfile;
      pending.isUpdate = pendingIsUpdate;
      SavePendingExtInstall(pending);
    }
    ApplySettingsChange(false);
    FlushSaveData();
    SetExtMsg("Estensioni attivate: riavvio FraBrowser, "
              "l'installazione riparte da sola.");
    LogLine("Estensioni: attivate dall'utente, riavvio con resume");
    Relaunch();
  } else {
    SetExtMsg("Installazione non avviata: " + ExtDiagnosticsText());
    ShowInfoToast("Estensione non installata", g_extensionMsg);
  }
  InvalidateOverlay();
  return false;
}
// Ripresa installazione pendente dopo il riavvio: chiamata all'avvio
// e quando l'environment diventa pronto. Mai prompt di riavvio qui:
// se il motore e' nato senza estensioni lo dice e si ferma.
void TryResumePendingExtInstall() {
  if (g_profileLocked || g_extensionBusy) return;
  PendingExtInstall pending = LoadPendingExtInstall();
  if (!pending.valid) return;
  if (pending.profile != g_activeWebProfile) {
    ClearPendingExtInstall();
    SetExtMsg("Installazione in attesa annullata: era per un altro "
              "profilo. Riapri il pannello Estensioni e riprova.");
    ShowInfoToast("Estensione non installata", g_extensionMsg);
    return;
  }
  if (!g_settings.extensions) {
    ClearPendingExtInstall();
    SetExtMsg("Installazione in attesa annullata: estensioni spente "
              "in Impostazioni.");
    ShowInfoToast("Estensione non installata", g_extensionMsg);
    return;
  }
  if (!g_envRequested) {
    LogLine("Estensioni: resume pendente, avvio environment");
    EnsureEnvironment();
    return;  // NativeEnvironmentReady richiama questa funzione
  }
  if (!g_envReady) return;  // in avvio: richiama a environment pronto
  ClearPendingExtInstall();
  g_extShowResults = false;
  SetPanel(PanelKind::Extensions);
  if (!g_envExtensionsEnabled) {
    SetExtMsg("Motore partito senza estensioni anche dopo il riavvio: "
              "chiudi FraBrowser, aspetta qualche secondo e riaprilo, "
              "poi ripeti l'installazione. " +
              ExtDiagnosticsText());
    ShowInfoToast("Estensione non installata", g_extensionMsg);
    LogLine("Estensioni: resume fallito, " + ExtDiagnosticsText());
    InvalidateOverlay();
    return;
  }
  LogLine("Estensioni: resume installazione pendente id=" + pending.id +
          " folder=" + pending.folder);
  SetExtMsg("Riprendo l'installazione dopo il riavvio…");
  ShowInfoToast("Installazione estensione",
                "Riprendo da dove avevi lasciato: conferma i permessi.");
  if (!pending.id.empty())
    StartWebStoreInstall(pending.id, pending.isUpdate);
  else
    AddExtensionFromFolder(W(pending.folder));
  InvalidateOverlay();
}
// Pin/unpin icona toolbar (persistente per profilo).
void ToggleExtPin(size_t index) {
  if (index >= g_extensions.size()) return;
  std::string id = ToLower(g_extensions[index].id);
  if (!g_settings.extPinsSet) {
    // Prima scelta manuale: parti da quelle mostrate in automatico.
    g_settings.pinnedExtensions.clear();
    for (size_t i : ToolbarExtIndices())
      g_settings.pinnedExtensions.push_back(ToLower(g_extensions[i].id));
    g_settings.extPinsSet = true;
  }
  auto& pins = g_settings.pinnedExtensions;
  auto it = std::find(pins.begin(), pins.end(), id);
  bool wasPinned = it != pins.end();
  if (wasPinned) pins.erase(it);
  else pins.push_back(id);
  ApplySettingsChange(false);
  FlushSaveData();
  InvalidateMain();
  InvalidateOverlay();
  LogLine("Estensioni: pin toolbar " + id +
          (wasPinned ? " rimosso" : " aggiunto"));
}
// Popup estensione (3.4.6): finestra dedicata con controller WebView2
// dello stesso profilo su chrome-extension://<id>/<popup>. WebView2
// non offre API popup/badge: se la navigazione fallisce lo diciamo e
// apriamo pannello/opzioni, niente finto popup.
struct ExtPopupState {
  HWND hwnd = nullptr;
  ComPtr<ICoreWebView2Controller> ctrl;
  std::string id;
  std::string name;
};
ExtPopupState g_extPopup;
std::string g_pendingExtPopupId;
void CloseExtPopup() {
  if (g_extPopup.ctrl) g_extPopup.ctrl->Close();
  g_extPopup.ctrl.Reset();
  if (g_extPopup.hwnd) DestroyWindow(g_extPopup.hwnd);
  g_extPopup.hwnd = nullptr;
  g_extPopup.id.clear();
}
LRESULT CALLBACK ExtPopupProc(HWND hwnd, UINT msg, WPARAM wParam,
                              LPARAM lParam) {
  if (msg == WM_SIZE && g_extPopup.ctrl) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    g_extPopup.ctrl->put_Bounds(rc);
    return 0;
  }
  if (msg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) {
    // Chiudi come i popup Chrome, ma non durante la creazione.
    if (g_extPopup.hwnd == hwnd && g_extPopup.ctrl) CloseExtPopup();
    return 0;
  }
  if (msg == WM_CLOSE) {
    CloseExtPopup();
    return 0;
  }
  if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
    CloseExtPopup();
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
void OpenExtPopup(const ExtensionItem& item, RECT anchorClient) {
  if (g_extPopup.hwnd && g_extPopup.id == item.id) {
    CloseExtPopup();
    return;
  }
  CloseExtPopup();
  if (!g_envReady || !g_env) {
    g_pendingExtPopupId = item.id;
    EnsureEnvironment();
    ShowInfoToast("Popup estensione", "Avvio il motore, un attimo…");
    return;
  }
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = ExtPopupProc;
    wc.hInstance = g_instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"FraBrowserExtPopup";
    RegisterClassW(&wc);
    registered = true;
  }
  POINT origin{anchorClient.right, anchorClient.top};
  ClientToScreen(g_hwnd, &origin);
  int w = S(380), h = S(520);
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  // Sidebar a sinistra: popup alla sua destra, mai fuori schermo.
  int x = (int)origin.x + S(10);
  if (x + w > work.right) x = std::max((int)work.left, (int)work.right - w);
  int y = std::max((int)work.top, std::min((int)origin.y,
                                           (int)work.bottom - h));
  std::wstring title = W(item.name.empty() ? item.id : item.name);
  HWND hwnd = CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"FraBrowserExtPopup",
      title.c_str(), WS_POPUP | WS_BORDER, x, y, w, h, g_hwnd, nullptr,
      g_instance, nullptr);
  if (!hwnd) {
    ShowInfoToast("Popup estensione", "Impossibile aprire il popup.");
    return;
  }
  g_extPopup.hwnd = hwnd;
  g_extPopup.id = item.id;
  g_extPopup.name = item.name;
  ShowWindow(hwnd, SW_SHOW);
  SetForegroundWindow(hwnd);
  std::string url = "chrome-extension://" +
      (item.profileId.empty() ? item.id : item.profileId) + "/" +
      item.popupPath;
  std::string name = item.name;
  auto* hnd = MakeHandler<CtrlCompletedHandler>(
      [hwnd, url, name](HRESULT hr,
                        ICoreWebView2Controller* ctrl) -> HRESULT {
        if (FAILED(hr) || !ctrl || g_extPopup.hwnd != hwnd) {
          if (ctrl) ctrl->Close();
          LogLine("Estensioni: popup controller fallito hr=" +
                  WideToUtf8(HrHex(hr)));
          if (g_extPopup.hwnd == hwnd) {
            CloseExtPopup();
            SetExtMsg("Popup non disponibile in WebView2 per " + name +
                      ": usa il pannello Estensioni.");
            ShowInfoToast("Popup estensione", g_extensionMsg);
            g_extShowResults = false;
            SetPanel(PanelKind::Extensions);
          }
          return S_OK;
        }
        g_extPopup.ctrl = ComPtr<ICoreWebView2Controller>(ctrl);
        ctrl->AddRef();
        RECT rc;
        GetClientRect(hwnd, &rc);
        ctrl->put_Bounds(rc);
        ctrl->put_IsVisible(TRUE);
        ComPtr<ICoreWebView2> web;
        ctrl->get_CoreWebView2(web.Out());
        if (web) {
          auto* nav = MakeHandler<NavCompletedHandler>(
              [name](ICoreWebView2*,
                     ICoreWebView2NavigationCompletedEventArgs* args)
                  -> HRESULT {
                BOOL ok = FALSE;
                if (args) args->get_IsSuccess(&ok);
                LogLine(std::string("Estensioni: popup navigazione ") +
                        (ok ? "ok" : "FALLITA") + " " + name);
                if (!ok) {
                  SetExtMsg("Popup di " + name +
                            " non caricabile in WebView2 (limite del "
                            "motore): l'estensione resta attiva, usa "
                            "opzioni/pannello se disponibili.");
                  ShowInfoToast("Popup estensione", g_extensionMsg);
                }
                return S_OK;
              });
          EventRegistrationToken token{};
          web->add_NavigationCompleted(nav, &token);
          ReleaseHandler(nav);
          HRESULT navHr = web->Navigate(W(url).c_str());
          LogLine("Estensioni: popup " + url + " hr=" +
                  WideToUtf8(HrHex(navHr)));
          ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        }
        return S_OK;
      });
  bool usedOptions = false;
  if (!g_activeWebProfile.empty()) {
    ComPtr<ICoreWebView2Environment10> env10 =
        QueryTo<ICoreWebView2Environment10>(
            g_env.Get(), IID_ICoreWebView2Environment10);
    ComPtr<ICoreWebView2ControllerOptions> opts;
    if (env10 &&
        SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(opts.Out())) &&
        opts) {
      opts->put_ProfileName(W(g_activeWebProfile).c_str());
      opts->put_IsInPrivateModeEnabled(FALSE);
      usedOptions = SUCCEEDED(env10->CreateCoreWebView2ControllerWithOptions(
          hwnd, opts.Get(), hnd));
    }
  }
  if (!usedOptions) g_env->CreateCoreWebView2Controller(hwnd, hnd);
  ReleaseHandler(hnd);
}
// Click icona toolbar / riga pannello: popup, opzioni o pannello.
void OpenExtensionAction(size_t index) {
  if (index >= g_extensions.size()) return;
  ExtensionItem item = g_extensions[index];
  std::string name = item.name.empty() ? item.id : item.name;
  if (!item.inProfile || !item.ext) {
    // Stato metadata-only non prova assenza dal profilo: verifica con
    // lista vera e riprova popup da sola, niente errore prematuro/loop.
    std::string wantId = ToLower(item.id);
    g_pendingExtActionId = wantId;
    g_pendingExtAction = [wantId]() {
      for (size_t i = 0; i < g_extensions.size(); ++i)
        if (ToLower(g_extensions[i].id) == wantId) {
          if (g_extensions[i].inProfile && g_extensions[i].ext)
            OpenExtensionAction(i);
          else {
            g_extShowResults = false;
            SetPanel(PanelKind::Extensions);
            SetExtMsg("Estensione non trovata nel profilo attivo dopo "
                      "la verifica: " + ExtDiagnosticsText());
            ShowInfoToast("Estensione non attiva", g_extensionMsg);
          }
          return;
        }
    };
    ShowInfoToast(name, "Verifico profilo e popup…");
    WithExtProfile(g_activeWebProfile, [](ExtContext ready) {
      if (ready.profile) RefreshExtensions();
      else {
        g_pendingExtAction = nullptr;
        SetExtMsg("Profilo estensioni non disponibile: riprova.");
        ShowInfoToast("Estensione non attiva", g_extensionMsg);
      }
    });
    return;
  }
  if (!item.enabled) {
    if (item.desiredEnabled) {
      std::string wantId = ToLower(item.id);
      g_pendingExtActionId = wantId;
      g_pendingExtAction = [wantId]() {
        for (size_t i = 0; i < g_extensions.size(); ++i)
          if (ToLower(g_extensions[i].id) == wantId &&
              g_extensions[i].enabled) {
            OpenExtensionAction(i);
            return;
          }
      };
      ShowInfoToast(name, "La riattivo e apro il popup…");
      ToggleExtensionItem(index);
      return;
    }
    ShowInfoToast(name, "Estensione disattivata: attivala dal pannello.");
    g_extShowResults = false;
    SetPanel(PanelKind::Extensions);
    return;
  }
  if (!item.popupPath.empty()) {
    ToolbarGeom tg = GetToolbarGeom();
    RECT anchor = tg.extPuzzle.right > tg.extPuzzle.left
                      ? tg.extPuzzle
                      : RECT{S(8), ClientRect(g_hwnd).bottom - S(96),
                             S(48), ClientRect(g_hwnd).bottom - S(56)};
    for (size_t k = 0; k < tg.extIndices.size(); ++k)
      if (tg.extIndices[k] == index) anchor = tg.extIcons[k];
    ClosePanels();
    OpenExtPopup(item, anchor);
    return;
  }
  if (!item.optionsPath.empty()) {
    ClosePanels();
    CreateUiTab("chrome-extension://" +
                    (item.profileId.empty() ? item.id : item.profileId) +
                    "/" + item.optionsPath,
                false, true);
    return;
  }
  ShowInfoToast(name,
                "Nessun popup/opzioni dichiarati: resta attiva in "
                "background. Badge non esposti da WebView2.");
  g_extShowResults = false;
  SetPanel(PanelKind::Extensions);
}
void InstallFromStoreInput(const std::string& input) {
  LogLine("Estensioni: input link/id lunghezza=" +
          std::to_string(input.size()));
  std::string id = fbext::ExtractExtensionId(input);
  LogLine("Estensioni: id estratto=" + (id.empty() ? std::string("(vuoto)") : id));
  if (id.empty()) {
    SetExtMsg(
        "Link o ID non valido: incolla l'URL di una pagina del Chrome "
        "Web Store o l'ID di 32 caratteri.");
    ShowInfoToast("Estensione non installata", g_extensionMsg);
    InvalidateOverlay();
    return;
  }
  if (!EnsureExtensionsReadyOrPrompt(id, "", false)) return;
  StartWebStoreInstall(id, false);
}
void RemoveAccountFromModal() {
  UserProfile* profile = ProfileById(g_modalProfileId);
  if (!profile || !ProfileHasAccount(*profile)) return;
  std::string current = g_modalUseRecovery
                            ? NormalizeRecoveryCode(
                                  U(ControlText(g_modalExtraEdit)))
                            : U(ControlText(g_modalPasswordEdit));
  bool ok = g_modalUseRecovery
                ? VerifyCredential(current, profile->recoverySalt,
                                   profile->recoveryHash,
                                   profile->recoveryIterations)
                : VerifyCredential(current, profile->passwordSalt,
                                   profile->passwordHash,
                                   profile->passwordIterations);
  if (!ok) {
    ModalFail(g_modalUseRecovery
                  ? "Codice di recupero non valido."
                  : "Inserisci la password attuale per rimuovere l'account.");
    return;
  }
  g_extensionModalOpen = true;
  int answer = MessageBoxW(
      g_hwnd,
      TrW(L"Rimuovere l'account locale da questo profilo?\n\n"
          L"Il profilo non potra' piu' essere bloccato finche' non "
          L"crei un nuovo account. Cookie e dati restano.")
          .c_str(),
      TrW(L"Rimuovi account").c_str(),
      MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND | MB_DEFBUTTON2);
  g_extensionModalOpen = false;
  if (answer != IDYES) return;
  profile->accountUser.clear();
  profile->passwordSalt.clear();
  profile->passwordHash.clear();
  profile->passwordIterations = 0;
  profile->recoverySalt.clear();
  profile->recoveryHash.clear();
  profile->recoveryIterations = 0;
  FlushSaveData();
  CloseProfileModal(false);
  RefreshProfileChrome();
  ShowInfoToast("Account locale rimosso", profile->name);
}
void FocusEditEnd(HWND edit, bool selectAll) {
  bool modalEdit = edit == g_modalNameEdit || edit == g_modalUrlEdit ||
                   edit == g_modalExtraEdit || edit == g_modalPasswordEdit ||
                   edit == g_modalConfirmEdit ||
                   edit == g_modalNewPasswordEdit ||
                   edit == g_reportTitleEdit || edit == g_reportDescEdit;
  if (!edit || (g_profileLocked && !modalEdit)) return;
  // 3.4.4: le barre di ricerca devono ricevere focus anche se la
  // cache layout/placement credeva che nulla fosse cambiato o se
  // WebView2 rubava il focus in modo asincrono dopo il click sulla
  // cornice. Forza layout, visibilita', z-order e un retry in coda.
  g_forceControlLayout = true;
  LayoutControls();
  auto placement = g_controlPlacements.find(edit);
  if (placement != g_controlPlacements.end() && placement->second.set &&
      !placement->second.visible)
    return;
  EnableWindow(edit, TRUE);
  ShowWindow(edit, SW_SHOW);
  SetWindowPos(edit, HWND_TOP, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  if (placement != g_controlPlacements.end() && placement->second.set)
    ApplyEditFormattingRect(edit, placement->second.r);
  g_focusIntentEdit = edit;
  g_focusIntentSelectAll = selectAll;
  g_focusIntentTick = TickMs();
  SetFocus(edit);
  // Ctrl+L seleziona URL reale; campo vuoto: caret 0, mai range
  // 0..-1 che Windows puo' dipingere come blocco azzurro sul
  // placeholder (bug 4.1.5).
  if (GetWindowTextLengthW(edit) == 0)
    SendMessageW(edit, EM_SETSEL, 0, 0);
  else
    SendMessageW(edit, EM_SETSEL, selectAll ? 0 : -1, -1);
  InvalidateRect(edit, nullptr, TRUE);
  if (HWND parent = GetParent(edit))
    PostMessageW(parent, WM_APP_FOCUS_EDIT, selectAll ? 1 : 0,
                 (LPARAM)edit);
}
void RetryFocusEdit(HWND edit, bool selectAll) {
  bool modalEdit = edit == g_modalNameEdit || edit == g_modalUrlEdit ||
                   edit == g_modalExtraEdit || edit == g_modalPasswordEdit ||
                   edit == g_modalConfirmEdit ||
                   edit == g_modalNewPasswordEdit ||
                   edit == g_reportTitleEdit || edit == g_reportDescEdit;
  if (!edit || edit != g_focusIntentEdit ||
      (g_profileLocked && !modalEdit))
    return;
  if (TickMs() - g_focusIntentTick > 1000) return;
  if (!IsWindowVisible(edit) || !IsWindowEnabled(edit)) return;
  if (GetFocus() != edit) SetFocus(edit);
  if (GetWindowTextLengthW(edit) == 0)
    SendMessageW(edit, EM_SETSEL, 0, 0);
  else
    SendMessageW(edit, EM_SETSEL, selectAll ? 0 : -1, -1);
  g_focusIntentEdit = nullptr;
}
void FocusAddressBar() {
  // Da sidebar compatta l'EDIT e' nascosto: espandi prima, poi focus.
  if (SidebarCompact() && !g_fullscreen) {
    g_settings.sidebarCompact = false;
    ApplySettingsChange(false);
    LayoutTabs();
    InvalidateMain();
  }
  FocusEditEnd(g_addressEdit, true);
}
void HandleHit(const Hit& hit, bool overlay) {
  const std::string& id = hit.id;
  UiTab* active = ActiveTab();
  HideTooltip();
  if (g_profileLocked) {
    bool allowed = id == "tab" || id == "profile" ||
                   id == "menu-profile" || id == "profile-panel" ||
                   id == "profile-switch" || id == "profile-create" ||
                   id == "profile-edit" || id == "profile-delete" ||
                   id == "profile-lock-or-account" ||
                   id == "lock-unlock" ||
                   id.rfind("modal-", 0) == 0;
    if (!allowed) return;
  }
  if (id == "focus-address") {
    FocusAddressBar();
  } else if (id == "focus-ntsearch") {
    FocusEditEnd(g_ntSearchEdit);
  } else if (id == "focus-homepage") {
    FocusEditEnd(g_homepageEdit);
  } else if (id == "focus-customsearch") {
    FocusEditEnd(g_customSearchEdit);
  } else if (id == "focus-whitelist") {
    FocusEditEnd(g_whitelistEdit);
  } else if (id == "focus-find") {
    FocusEditEnd(g_findEdit);
  } else if (id == "focus-extsearch") {
    FocusEditEnd(g_extSearchEdit);
  } else if (id == "focus-extstore") {
    FocusEditEnd(g_extStoreEdit);
  } else if (id == "modal-field") {
    HWND edit = nullptr;
    if (g_modalKind == ModalKind::Shortcut)
      edit = hit.data == 0 ? g_modalNameEdit : g_modalUrlEdit;
    else if (g_modalKind == ModalKind::CreateProfile ||
             g_modalKind == ModalKind::EditProfile)
      edit = hit.data == 0 ? g_modalNameEdit : g_modalExtraEdit;
    else if (g_modalKind == ModalKind::UnlockProfile)
      edit = g_modalUseRecovery ? g_modalExtraEdit : g_modalPasswordEdit;
    else if (g_modalKind == ModalKind::CreateAccount)
      edit = hit.data == 0 ? g_modalNameEdit
             : hit.data == 1 ? g_modalPasswordEdit
                             : g_modalConfirmEdit;
    else if (g_modalKind == ModalKind::ChangePassword)
      edit = hit.data == 1
                 ? (g_modalUseRecovery ? g_modalExtraEdit
                                       : g_modalPasswordEdit)
                 : hit.data == 2 ? g_modalConfirmEdit
                                 : g_modalNewPasswordEdit;
    FocusEditEnd(edit);
  } else if (id == "settings-nav") {
    const char* targets[] = {"card-profiles", "card-appearance",
                             "card-theme", "card-search", "card-startup",
                             "card-performance", "card-privacy",
                             "card-shields", "card-about"};
    if (hit.data >= 0 && hit.data < 9) {
      int totalH = 0;
      const std::vector<SetItem>& items = BuildSettingsLayout(totalH);
      if (const SetItem* item = FindSetItem(items, targets[hit.data]))
        ScrollSettingsTo(std::max(0, item->y - S(20)));
      LayoutControls();
      InvalidateSettings();
    }
  } else if (id == "profile" || id == "profile-panel") {
    SetMenu(false);
    SetPanel(PanelKind::Profiles);
    LayoutControls();
  } else if (id == "profile-settings" ||
             id == "profile-theme-settings") {
    if (g_profileLocked) return;
    ClosePanels();
    OpenSettingsTab();
    if (id == "profile-theme-settings") {
      int totalH = 0;
      const std::vector<SetItem>& items = BuildSettingsLayout(totalH);
      if (const SetItem* item = FindSetItem(items, "card-theme"))
        ScrollSettingsTo(item->y - S(20));
    }
  } else if (id == "profile-create") {
    OpenProfileModal(ModalKind::CreateProfile);
  } else if (id == "profile-edit-active") {
    OpenProfileModal(ModalKind::EditProfile, g_activeProfileId);
  } else if (id == "profile-edit") {
    if (hit.data >= 0 && hit.data < (int64_t)g_profiles.size()) {
      const UserProfile& profile = g_profiles[(size_t)hit.data];
      if (g_profileLocked && profile.id == g_activeProfileId) {
        OpenProfileModal(ModalKind::UnlockProfile, profile.id);
      } else {
        OpenProfileModal(ModalKind::EditProfile, profile.id);
      }
    }
  } else if (id == "profile-delete") {
    if (hit.data >= 0 && hit.data < (int64_t)g_profiles.size()) {
      std::string profileId = g_profiles[(size_t)hit.data].id;
      if (!(g_profileLocked && profileId == g_activeProfileId))
        DeleteProfileById(profileId);
    }
  } else if (id == "profile-switch") {
    if (hit.data >= 0 && hit.data < (int64_t)g_profiles.size())
      SwitchProfile(g_profiles[(size_t)hit.data].id);
  } else if (id == "profile-lock-or-account") {
    if (g_profileLocked)
      OpenProfileModal(ModalKind::UnlockProfile, g_activeProfileId);
    else
      LockActiveProfile();
  } else if (id == "lock-unlock") {
    OpenProfileModal(ModalKind::UnlockProfile, g_activeProfileId);
  } else if (id == "account-create") {
    OpenProfileModal(ModalKind::CreateAccount, g_activeProfileId);
  } else if (id == "account-change-password") {
    OpenProfileModal(ModalKind::ChangePassword, g_activeProfileId);
  } else if (id == "account-info") {
    ShowInfoToast(
        "Account locale FraBrowser",
        "Nome utente e password restano su questo PC: nessun server "
        "cloud e nessun recupero via email. La password e' salvata "
        "come hash PBKDF2; conserva il codice di recupero. Il blocco "
        "non cifra i file WebView2 sul disco.");
  } else if (id == "profile-export") {
    ExportActiveProfile();
  } else if (id == "profile-import") {
    ImportProfileFile();
  } else if (id == "set-customtheme") {
    if (g_settings.customTheme) {
      g_settings.customTheme = false;
      g_settings.accent = "orange";
      SyncCombos();
      ApplySettingsChange(false);
    } else {
      EnsureCustomThemeFromPalette();
      SyncCombos();
      ApplySettingsChange(false);
    }
  } else if (id == "theme-preset") {
    ApplyThemePreset((int)hit.data);
    SyncCombos();
  } else if (id.rfind("theme-color-", 0) == 0) {
    PickThemeColor(id.substr(12));
    SyncCombos();
  } else if (id == "theme-radius-minus" ||
             id == "theme-radius-plus") {
    int next = g_settings.cornerRadius +
               (id == "theme-radius-plus" ? 2 : -2);
    g_settings.cornerRadius = std::max(0, std::min(28, next));
    ApplySettingsChange(false);
  } else if (id == "theme-reset") {
    g_settings.customTheme = false;
    g_settings.accent = "orange";
    g_settings.customBg = "#17181c";
    g_settings.customSurface = "#24262b";
    g_settings.customText = "#f1f3f4";
    g_settings.customAccent = "#f45d22";
    g_settings.customNtBg1 = "#24262b";
    g_settings.customNtBg2 = "#111216";
    g_settings.newTabBg = "gradient";
    g_settings.cornerRadius = 16;
    g_settings.density = "comfortable";
    SyncCombos();
    ApplySettingsChange(false);
  } else if (id == "modal-primary") {
    SubmitProfileModal();
  } else if (id == "modal-toggle-recovery") {
    g_modalUseRecovery = !g_modalUseRecovery;
    g_modalError.clear();
    SetControlText(g_modalPasswordEdit, L"");
    SetControlText(g_modalExtraEdit, L"");
    LayoutControls();
    InvalidateOverlayRect(ModalRect());
    FocusEditEnd(g_modalUseRecovery ? g_modalExtraEdit
                                    : g_modalPasswordEdit);
  } else if (id == "modal-copy-recovery") {
    CopyTextToClipboard(g_modalRecoveryCode);
    ShowInfoToast("Codice copiato",
                  "Conservalo fuori da FraBrowser.");
  } else if (id == "modal-color") {
    const char* colors[] = {"#f45d22", "#1e8e3e", "#7b1fa2", "#d93025",
                            "#22a7f0", "#f9ab00", "#5f6368", "#111216"};
    if (hit.data >= 0 && hit.data < 8) {
      g_modalColor = colors[hit.data];
      InvalidateOverlayRect(ModalRect());
    }
  } else if (id == "modal-delete-profile") {
    std::string profileId = g_modalProfileId;
    CloseProfileModal(false);
    DeleteProfileById(profileId);
  } else if (id == "modal-remove-account") {
    RemoveAccountFromModal();
  } else if (id == "tab") {
    ActivateUiTab(hit.data);
  } else if (id == "tab-close") {
    CloseUiTab(hit.data);
  } else if (id == "new-tab" || id == "menu-newtab") {
    SetMenu(false);
    CreateUiTab("", false, true);
  } else if (id == "back") {
    if (active && active->backendCreated) {
      auto bt = FindTab(active->id);
      if (bt && bt->web) bt->web->GoBack();
    }
    RestoreWebFocus(true);
  } else if (id == "fwd") {
    if (active && active->backendCreated) {
      auto bt = FindTab(active->id);
      if (bt && bt->web) bt->web->GoForward();
    }
    RestoreWebFocus(true);
  } else if (id == "reload") {
    ReloadActive();
  } else if (id == "home") {
    NavigateActive(g_settings.homepage);
  } else if (id == "star") {
    ToggleBookmark();
    RestoreWebFocus(true);
  } else if (id == "site-options") {
    SetMenu(false);
    bool opening = g_panel != PanelKind::Site;
    g_siteCookieConfirm = false;
    SetPanel(PanelKind::Site);
    if (opening && active) {
      g_siteInfo = SiteInfoUi{};
      g_siteInfo.tabId = active->id;
      g_siteInfo.url = active->url;
      if (active->kind == TabKind::Web) RequestSiteInfo(active->id);
      else g_siteInfo.loaded = true;
      InvalidatePanelArea();
    }
  } else if (id == "site-perm") {
    const char* names[4] = {"camera", "microphone", "notifications",
                            "geolocation"};
    int idx = (int)(hit.data / 10), state = (int)(hit.data % 10);
    if (active && idx >= 0 && idx < 4 && state >= 0 && state < 3 &&
        g_siteInfo.loaded && g_siteInfo.permissionsSupported) {
      g_siteInfo.permissions[names[idx]] = state;
      g_siteCookieConfirm = false;
      InvalidatePanelArea();
      SetSitePermission(active->id, names[idx], state);
    }
  } else if (id == "site-delete-cookies") {
    if (active && g_siteInfo.cookieCount > 0) {
      if (!g_siteCookieConfirm) {
        g_siteCookieConfirm = true;
        InvalidatePanelArea();
      } else {
        g_siteCookieConfirm = false;
        DeleteSiteCookies(active->id);
      }
    }
  } else if (id == "site-shields") {
    SetPanel(PanelKind::Shields);
  } else if (id == "site-settings") {
    ClosePanels();
    OpenSettingsTab();
    int totalH = 0;
    const std::vector<SetItem>& items = BuildSettingsLayout(totalH);
    if (const SetItem* item = FindSetItem(items, "card-privacy"))
      ScrollSettingsTo(std::max(0, item->y - S(20)));
    LayoutControls();
    InvalidateSettings();
  } else if (id == "shield" || id == "menu-shields") {
    SetMenu(false);
    SetPanel(PanelKind::Shields);
  } else if (id == "history" || id == "menu-history") {
    SetMenu(false);
    SetPanel(PanelKind::History);
  } else if (id == "bookmarks" || id == "menu-bookmarks") {
    SetMenu(false);
    SetPanel(PanelKind::Bookmarks);
  } else if (id == "menu") {
    SetMenu(!g_menuOpen);
  } else if (id == "menu-settings") {
    SetMenu(false);
    OpenSettingsTab();
  } else if (id == "menu-about") {
    SetMenu(false);
    OpenSettingsTab();
    int totalH = 0;
    BuildSettingsLayout(totalH);
    g_settingsScroll = std::max(
        0, totalH - (int)(ContentRectClient().bottom -
                          ContentRectClient().top));
    LayoutControls();
    InvalidateOverlay();
  } else if (id == "zoom-in") {
    StepZoom(1);
  } else if (id == "zoom-out") {
    StepZoom(-1);
  } else if (id == "history-open") {
    if (hit.data >= 0 && hit.data < (int64_t)g_history.size())
      OpenLinkInNewTab(g_history[(size_t)hit.data].url);
  } else if (id == "bookmark-open") {
    if (hit.data >= 0 && hit.data < (int64_t)g_bookmarks.size())
      OpenLinkInNewTab(g_bookmarks[(size_t)hit.data].url);
  } else if (id == "bookmark-delete") {
    if (hit.data >= 0 && hit.data < (int64_t)g_bookmarks.size()) {
      g_bookmarks.erase(g_bookmarks.begin() + (int)hit.data);
      SaveData();
      SyncToolbar();
      InvalidateAll();
    }
  } else if (id == "clear-history-panel") {
    g_history.clear();
    SaveData();
    InvalidateOverlay();
  } else if (id == "sh-site") {
    if (active && active->kind == TabKind::Web) {
      std::string host = HostOfUrl(active->url);
      if (StartsWith(host, "www.")) host = host.substr(4);
      if (!host.empty() && g_settings.adblock) {
        bool whitelisted = IsWhitelistedUi(host);
        g_settings.whitelist.erase(
            std::remove(g_settings.whitelist.begin(),
                        g_settings.whitelist.end(), host),
            g_settings.whitelist.end());
        if (!whitelisted) g_settings.whitelist.push_back(host);
        ApplySettingsChange(true);
      }
    }
  } else if (id == "sh-fingerprint") {
    g_settings.fingerprint = !g_settings.fingerprint;
    ApplySettingsChange(true);
  } else if (id == "sh-https") {
    g_settings.httpsUpgrade = !g_settings.httpsUpgrade;
    ApplySettingsChange(false);
  } else if (id == "sh-cookies") {
    g_settings.blockThirdPartyCookies = !g_settings.blockThirdPartyCookies;
    ApplySettingsChange(true);
  } else if (id == "startup") {
    const char* vals[] = {"newtab", "session", "homepage"};
    if (hit.data >= 0 && hit.data < 3) {
      g_settings.startup = vals[hit.data];
      ApplySettingsChange(false);
    }
  } else if (id == "open-downloads") {
    EnsureDir(g_downloadDir);
    ShellExecuteW(g_hwnd, L"open", g_downloadDir.c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
  } else if (id == "set-memory") {
    g_settings.memorySaver = !g_settings.memorySaver;
    ApplySettingsChange(false);
    if (g_settings.memorySaver) DiscardInactiveTabs();
  } else if (id == "set-prewarm") {
    g_settings.prewarmEngine = !g_settings.prewarmEngine;
    ApplySettingsChange(false);
    if (g_settings.prewarmEngine) PrewarmEnvironment("attivato in Impostazioni");
  } else if (id == "set-light") {
    g_settings.lightMode = !g_settings.lightMode;
    g_restartNeeded = true;
    ApplySettingsChange(false);
  } else if (id == "set-hwaccel") {
    g_settings.hardwareAcceleration = !g_settings.hardwareAcceleration;
    g_restartNeeded = true;
    ApplySettingsChange(false);
  } else if (id == "restart") {
    FlushSaveData();
    Relaunch();
  } else if (id == "clear-history") {
    g_clearHistory = !g_clearHistory;
    InvalidateOverlay();
  } else if (id == "clear-bookmarks") {
    g_clearBookmarks = !g_clearBookmarks;
    InvalidateOverlay();
  } else if (id == "clear-cookies") {
    g_clearCookies = !g_clearCookies;
    InvalidateOverlay();
  } else if (id == "clear-data") {
    if (!g_clearHistory && !g_clearBookmarks && !g_clearCookies) {
      g_clearMsg = "Seleziona almeno una voce da cancellare.";
      LayoutControls();
      InvalidateOverlay();
    } else {
      if (g_clearHistory) g_history.clear();
      if (g_clearBookmarks) g_bookmarks.clear();
      SaveData();
      ClearData(g_clearHistory, g_clearBookmarks, g_clearCookies, 1);
    }
  } else if (id == "set-adblock") {
    g_settings.adblock = !g_settings.adblock;
    ApplySettingsChange(true);
  } else if (id == "set-cosmetic") {
    g_settings.cosmetic = !g_settings.cosmetic;
    ApplySettingsChange(true);
  } else if (id == "set-fingerprint") {
    g_settings.fingerprint = !g_settings.fingerprint;
    ApplySettingsChange(true);
  } else if (id == "set-https") {
    g_settings.httpsUpgrade = !g_settings.httpsUpgrade;
    ApplySettingsChange(false);
  } else if (id == "set-cookies") {
    g_settings.blockThirdPartyCookies = !g_settings.blockThirdPartyCookies;
    ApplySettingsChange(false);
  } else if (id == "set-autoupdate") {
    g_settings.autoUpdateCheck = !g_settings.autoUpdateCheck;
    ApplySettingsChange(false);
  } else if (id == "set-default-browser") {
    // Registra/aggiorna la candidatura poi apri la pagina Windows:
    // Windows non lascia impostare il predefinito senza conferma.
    SyncDefaultBrowserRegistration();
    bool opened = fbdefault::OpenDefaultAppsSettings();
    DefaultBrowserStatusCached(true);
    ShowInfoToast(
        "Browser predefinito",
        opened ? "In Impostazioni Windows scegli FraBrowser e premi "
                 "Imposta predefinito. Poi torna qui: lo stato si "
                 "aggiorna da solo."
               : "Apri Impostazioni Windows > App > App predefinite, "
                 "cerca FraBrowser e premi Imposta predefinito.");
    InvalidateOverlay();
  } else if (id == "set-startshortcut") {
    SetShortcutEnabled(false, !ShortcutEnabled(false));
    InvalidateOverlay();
  } else if (id == "set-desktopshortcut") {
    SetShortcutEnabled(true, !ShortcutEnabled(true));
    InvalidateOverlay();
  } else if (id == "update-lists") {
    if (!g_listBusy) {
      g_listBusy = true;
      g_listMsg.clear();
      LayoutControls();
      InvalidateOverlay();
      StartListUpdate(true, true, 7);
    }
  } else if (id == "whitelist-remove") {
    if (hit.data >= 0 && hit.data < (int64_t)g_settings.whitelist.size()) {
      g_settings.whitelist.erase(g_settings.whitelist.begin() +
                                 (int)hit.data);
      ApplySettingsChange(false);
    }
  } else if (id == "whitelist-add") {
    std::string host = ToLower(U(ControlText(g_whitelistEdit)));
    size_t b = host.find_first_not_of(" \t");
    size_t e = host.find_last_not_of(" \t");
    host = b == std::string::npos ? "" : host.substr(b, e - b + 1);
    if (StartsWith(host, "https://")) host = host.substr(8);
    if (StartsWith(host, "http://")) host = host.substr(7);
    host = host.substr(0, host.find('/'));
    if (StartsWith(host, "www.")) host = host.substr(4);
    if (!host.empty() && host.find('.') != std::string::npos) {
      g_settings.whitelist.erase(
          std::remove(g_settings.whitelist.begin(),
                      g_settings.whitelist.end(), host),
          g_settings.whitelist.end());
      g_settings.whitelist.push_back(host);
      SetControlText(g_whitelistEdit, L"");
      ApplySettingsChange(false);
    }
  } else if (id == "update-check") {
    g_toastOpen = false;
    NativeLayoutOverlay();
    StartUpdateCheck(true);
  } else if (id == "update-install") {
    FlushSaveData();
    StartUpdateInstall();
  } else if (id == "panel-close") {
    ClosePanels();
  } else if (id == "menu-close") {
    SetMenu(false);
  } else if (id == "tabmenu-close-menu") {
    SetTabMenu(false);
  } else if (id == "modal-close") {
    CloseProfileModal();
  } else if (id == "customize-close") {
    g_customizeOpen = false;
    NativeLayoutOverlay();
    InvalidateOverlayAnimAreas();
    KickAnim();
    RestoreWebFocus(true);
  } else if (id == "toast-close") {
    g_toastOpen = false;
    NativeLayoutOverlay();
    InvalidateOverlayAnimAreas();
    KickAnim();
    RestoreWebFocus(true);
  } else if (id == "toast-body" || id == "customize-body") {
    // Click ingoiato dall'elemento in primo piano.
    return;
  } else if (id == "toast-later") {
    if (!g_toastOpen) g_toastAnim = 0;  // secondo click: chiudi subito
    g_toastOpen = false;
    NativeLayoutOverlay();
    InvalidateOverlayAnimAreas();
    KickAnim();
    RestoreWebFocus(true);
  } else if (id == "toast-open") {
    g_toastOpen = false;
    NativeLayoutOverlay();
    OpenSettingsTab();
    int totalH = 0;
    BuildSettingsLayout(totalH);
    g_settingsScroll = std::max(
        0, totalH - (int)(ContentRectClient().bottom -
                          ContentRectClient().top));
    LayoutControls();
    InvalidateOverlay();
    KickAnim();
  } else if (id == "downloads" || id == "menu-downloads") {
    SetMenu(false);
    SetPanel(PanelKind::Downloads);
  } else if (id == "menu-incognito") {
    SetMenu(false);
    CreateUiTab("", false, true, true);
  } else if (id == "menu-reopen") {
    SetMenu(false);
    ReopenClosedTab();
  } else if (id == "menu-profile") {
    SetMenu(false);
    SetPanel(PanelKind::Profiles);
    LayoutControls();
  } else if (id == "menu-duplicate") {
    SetMenu(false);
    DuplicateTab(g_activeUiId);
  } else if (id == "menu-find") {
    SetMenu(false);
    SetFindOpen(true);
  } else if (id == "find-close") {
    SetFindOpen(false);
  } else if (id == "find-next") {
    RunFind(true, false);
  } else if (id == "find-prev") {
    RunFind(false, true);
  } else if (id == "menu-print") {
    SetMenu(false);
    PrintActivePage();
  } else if (id == "menu-savepdf") {
    SetMenu(false);
    if (active) SavePdfActive(active->title);
  } else if (id == "menu-savepage") {
    SetMenu(false);
    if (active) SavePageActive(active->title);
  } else if (id == "menu-screenshot") {
    SetMenu(false);
    if (active) ScreenshotActive(active->title);
  } else if (id == "menu-reader") {
    SetMenu(false);
    ReaderMode();
    RestoreWebFocus(true);
  } else if (id == "menu-translate") {
    SetMenu(false);
    if (active && active->kind == TabKind::Web)
      CreateUiTab("https://translate.google.com/translate?sl=auto&tl=" + g_settings.language + "&u=" +
                      UrlEncode(active->url),
                  false, true, active->incognito, active->profile);
  } else if (id == "menu-pip") {
    SetMenu(false);
    PictureInPicture();
    RestoreWebFocus(true);
  } else if (id == "menu-bookmarksbar") {
    g_settings.bookmarksBar = !g_settings.bookmarksBar;
    SetMenu(false);
    ApplySettingsChange(false);
    LayoutTabs();
  } else if (id == "menu-split") {
    SetMenu(false);
    ToggleSplit();
  } else if (id == "menu-fullscreen") {
    SetMenu(false);
    if (active && active->backendCreated) {
      auto bt = FindTab(active->id);
      if (bt && bt->web)
        bt->web->ExecuteScript(
            g_fullscreen
                ? L"if(document.fullscreenElement)document.exitFullscreen();"
                : L"document.documentElement.requestFullscreen();",
            nullptr);
    }
  } else if (id == "menu-devtools") {
    SetMenu(false);
    OpenDevToolsActive();
  } else if (id == "menu-copyurl") {
    SetMenu(false);
    if (active) {
      CopyTextToClipboard(active->url);
      ShowInfoToast("Indirizzo copiato", active->url);
    }
  } else if (id == "menu-viewsource") {
    SetMenu(false);
    if (active && active->kind == TabKind::Web)
      CreateUiTab("view-source:" + active->url, false, true,
                  active->incognito, active->profile);
  } else if (id == "menu-extensions") {
    LogLine("Estensioni: apertura pannello da menu");
    SetMenu(false);
    // Non cancellare l'ultimo esito: deve restare leggibile.
    SetPanel(PanelKind::Extensions);
    LayoutControls();
    RefreshExtensions();
  } else if (id == "bookmark-bar") {
    if (hit.data >= 0 && hit.data < (int64_t)g_bookmarks.size())
      NavigateActive(g_bookmarks[(size_t)hit.data].url);
  } else if (id.rfind("tabmenu-", 0) == 0) {
    int64_t tabId = hit.data;
    SetTabMenu(false);
    if (id == "tabmenu-duplicate") DuplicateTab(tabId);
    else if (id == "tabmenu-pin") TogglePinTab(tabId);
    else if (id == "tabmenu-mute") {
      UiTab* t = FindUiTab(tabId);
      if (t) {
        t->muted = !t->muted;
        SetTabMuted(tabId, t->muted);
        InvalidateMain();
      }
    } else if (id == "tabmenu-group") {
      UiTab* t = FindUiTab(tabId);
      if (t) {
        t->group = (t->group + 1) % 6;
        InvalidateMain();
      }
    } else if (id == "tabmenu-split") {
      if (tabId != g_activeUiId) ToggleSplitWith(tabId);
      else ToggleSplit();
    } else if (id == "tabmenu-close-others") CloseOtherTabs(tabId);
    else if (id == "tabmenu-close-right") CloseTabsRight(tabId);
    else if (id == "tabmenu-close") CloseUiTab(tabId);
  } else if (id.rfind("download-", 0) == 0) {
    if (hit.data >= 0 && hit.data < (int64_t)g_downloads.size()) {
      DownloadItem& d = g_downloads[(size_t)hit.data];
      if (id == "download-open") {
        ShellExecuteW(g_hwnd, L"open", W(d.path).c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
      } else if (id == "download-folder") {
        std::wstring arg = L"/select,\"" + W(d.path) + L"\"";
        ShellExecuteW(g_hwnd, L"open", L"explorer.exe", arg.c_str(), nullptr,
                      SW_SHOWNORMAL);
      } else if (id == "download-cancel") {
        if (d.op) d.op->Cancel();
      } else if (id == "download-toggle") {
        if (d.op) {
          if (d.canResume) d.op->Resume();
          else d.op->Pause();
        }
      }
      RefreshDownload(d);
      InvalidateOverlay();
    }
  } else if (id == "extension-search") {
    if (g_extSearchBusy) {
      SetExtMsg("Ricerca già in corso: attendi i risultati.");
      InvalidateOverlay();
    } else {
      g_extShowResults = true;
      g_panelScroll = 0;
      g_extensionMsg.clear();
      StartExtSearch(U(ControlText(g_extSearchEdit)));
      LayoutControls();
      InvalidateOverlay();
    }
  } else if (id == "extension-open-search") {
    std::string q = g_extSearchQuery.empty()
                        ? U(ControlText(g_extSearchEdit))
                        : g_extSearchQuery;
    ClosePanels();
    CreateUiTab(ExtSearchPageUrl(q, g_settings.language), false, true);
  } else if (id == "extension-tab-results") {
    g_extShowResults = true;
    g_panelScroll = 0;
    LayoutControls();
    InvalidateOverlay();
  } else if (id == "extension-tab-installed") {
    g_extShowResults = false;
    g_panelScroll = 0;
    LayoutControls();
    InvalidateOverlay();
  } else if (id == "extension-result-install") {
    if (g_extensionBusy) {
      SetExtMsg("Installazione già in corso: attendi che finisca.");
      ShowInfoToast("Installazione in corso", g_extensionMsg);
      InvalidateOverlay();
    } else if (hit.data >= 0 &&
        hit.data < (int64_t)g_extSearchResults.size() &&
        EnsureExtensionsReadyOrPrompt(
            g_extSearchResults[(size_t)hit.data].id, "",
            [&] {
              for (const auto& item : g_extensions)
                if (ToLower(item.id) ==
                        g_extSearchResults[(size_t)hit.data].id &&
                    item.source == "webstore")
                  return true;
              return false;
            }())) {
      const std::string& rid = g_extSearchResults[(size_t)hit.data].id;
      bool installed = false;
      for (const auto& item : g_extensions)
        if (ToLower(item.id) == rid && item.source == "webstore")
          installed = true;
      StartWebStoreInstall(rid, installed);
    }
  } else if (id == "extension-result-page") {
    if (hit.data >= 0 && hit.data < (int64_t)g_extSearchResults.size()) {
      std::string url = "https://chromewebstore.google.com/detail/" +
                        g_extSearchResults[(size_t)hit.data].id +
                        "?hl=" + g_settings.language;
      ClosePanels();
      CreateUiTab(url, false, true);
    }
  } else if (id == "extension-add") {
    PickExtensionFolder();  // prompt+pending dopo la scelta cartella
  } else if (id == "extension-install-store") {
    if (g_extensionBusy) {
      SetExtMsg("Installazione già in corso: attendi che finisca.");
      ShowInfoToast("Installazione in corso", g_extensionMsg);
      InvalidateOverlay();
    } else
      InstallFromStoreInput(U(ControlText(g_extStoreEdit)));
  } else if (id == "extension-install-page") {
    if (g_extensionBusy) {
      SetExtMsg("Installazione già in corso: attendi che finisca.");
      ShowInfoToast("Installazione in corso", g_extensionMsg);
      InvalidateOverlay();
    } else
      InstallFromStoreInput(ActiveStoreId());
  } else if (id == "extension-toggle") {
    if (hit.data >= 0) ToggleExtensionItem((size_t)hit.data);
  } else if (id == "extension-remove") {
    if (hit.data >= 0) RemoveExtensionItem((size_t)hit.data);
  } else if (id == "extension-update") {
    if (g_extensionBusy) {
      SetExtMsg("Installazione già in corso: attendi che finisca.");
      ShowInfoToast("Installazione in corso", g_extensionMsg);
      InvalidateOverlay();
    } else if (hit.data >= 0 &&
        hit.data < (int64_t)g_extensions.size() &&
        g_extensions[(size_t)hit.data].source == "webstore" &&
        EnsureExtensionsReadyOrPrompt(
            g_extensions[(size_t)hit.data].id, "", true))
      StartWebStoreInstall(g_extensions[(size_t)hit.data].id, true);
  } else if (id == "ext-icon" || id == "extension-action") {
    if (hit.data >= 0) OpenExtensionAction((size_t)hit.data);
  } else if (id == "ext-puzzle") {
    LogLine("Estensioni: apertura pannello da puzzle toolbar");
    g_extShowResults = false;
    g_panelScroll = 0;
    SetPanel(PanelKind::Extensions);
    RefreshExtensions();
  } else if (id == "extension-pin") {
    if (hit.data >= 0) ToggleExtPin((size_t)hit.data);
  } else if (id == "extension-diag-log") {
    OpenExtLogFile();
  } else if (id == "extension-diag-copy") {
    std::wstring text = W(ExtDiagnosticsText());
    bool copied = false;
    if (OpenClipboard(g_hwnd)) {
      EmptyClipboard();
      size_t bytes = (text.size() + 1) * sizeof(wchar_t);
      HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
      if (mem) {
        void* dst = GlobalLock(mem);
        if (dst) {
          memcpy(dst, text.c_str(), bytes);
          GlobalUnlock(mem);
          copied = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
          if (!copied) GlobalFree(mem);
        }
      }
      CloseClipboard();
    }
    SetExtMsg(copied ? "Diagnostica copiata negli appunti."
                     : "Copia diagnostica fallita: usa Apri log.");
    ShowInfoToast("Diagnostica estensioni", g_extensionMsg);
    InvalidateOverlay();
  } else if (id == "set-bookmarksbar") {
    g_settings.bookmarksBar = !g_settings.bookmarksBar;
    ApplySettingsChange(false);
    LayoutTabs();
  } else if (id == "set-sidebarcompact" || id == "sidebar-toggle") {
    int fromW = ZenLayout().sidebar.Width();
    g_settings.sidebarCompact = !g_settings.sidebarCompact;
    ApplySettingsChange(false);
    if (!ReducedMotion()) {
      g_sidebarWidthAnim = fromW;
      g_sidebarWidthFrom = fromW;
      g_sidebarAnimT = 0;
      g_sidebarWidthTarget = ZenLayout().sidebar.Width();
      if (std::fabs(g_sidebarWidthAnim - g_sidebarWidthTarget) < 1)
        g_sidebarWidthAnim = -1;
    }
    LayoutTabs();
    InvalidateMain();
    KickAnim();
  } else if (id == "address-compact") {
    FocusAddressBar();
  } else if (id == "set-autofill") {
    g_settings.autofill = !g_settings.autofill;
    ApplySettingsChange(false);
    ReconfigureAllWebViews();
  } else if (id == "set-passwordsave") {
    g_settings.passwordSave = !g_settings.passwordSave;
    ApplySettingsChange(false);
    ReconfigureAllWebViews();
  } else if (id == "set-extensions") {
    g_settings.extensions = !g_settings.extensions;
    g_restartNeeded = true;
    ApplySettingsChange(false);
  } else if (id == "set-forcedark") {
    g_settings.forceDark = !g_settings.forceDark;
    ApplySettingsChange(true);
  } else if (id == "set-tracking") {
    g_settings.trackingPrevention = !g_settings.trackingPrevention;
    g_restartNeeded = true;
    ApplySettingsChange(false);
  } else if (id == "set-export") {
    ExportData();
  } else if (id == "set-import") {
    ImportData();
  } else if (id == "nt-shortcut") {
    std::vector<ShortcutItem> all;
    for (auto& d : kDefaultShortcuts) all.push_back(d);
    for (auto& c : g_customShortcuts) all.push_back(c);
    if (hit.data >= 0 && hit.data < (int64_t)all.size())
      NavigateActive(all[(size_t)hit.data].url);
  } else if (id == "nt-remove") {
    if (hit.data >= 0 && hit.data < (int64_t)g_customShortcuts.size()) {
      g_customShortcuts.erase(g_customShortcuts.begin() + (int)hit.data);
      SaveData();
      InvalidateOverlay();
    }
  } else if (id == "nt-add") {
    g_modalKind = ModalKind::Shortcut;
    g_modalError.clear();
    g_modalOpen = true;
    SetControlText(g_modalNameEdit, L"");
    SetControlText(g_modalUrlEdit, L"");
    NativeLayoutOverlay();
    LayoutControls();
    SetFocus(g_modalNameEdit);
    KickAnim();
  } else if (id == "nt-report") {
    OpenBugReport();
  } else if (id == "report-log") {
    g_reportIncludeLog = !g_reportIncludeLog;
    g_reportStatus.clear();
    InvalidateOverlayRect(ModalRect());
  } else if (id == "report-copy") {
    CopyBugReport();
  } else if (id == "report-save") {
    SaveBugReportLocal();
  } else if (id == "report-type") {
    if (g_comboReportType) {
      ExpandComboForDropdown(g_comboReportType);
      SetFocus(g_comboReportType);
      SendMessageW(g_comboReportType, CB_SHOWDROPDOWN, TRUE, 0);
    }
  } else if (id == "report-field") {
    FocusEditEnd(hit.data == 0 ? g_reportTitleEdit : g_reportDescEdit);
  } else if (id == "nt-timer-toggle") {
    if (g_focusRunning) {
      g_focusRemainingSec = std::max(0, (int)((g_focusEndTick-TickMs()+999)/1000));
      g_focusRunning = false;
      SetTimer(g_hwnd, TIMER_CLOCK, 20000, nullptr);
    } else {
      if (g_focusRemainingSec <= 0) g_focusRemainingSec = 25*60;
      g_focusEndTick = TickMs() + (int64_t)g_focusRemainingSec*1000;
      g_focusRunning = true;
      SetTimer(g_hwnd, TIMER_CLOCK, 1000, nullptr);
    }
    InvalidateOverlay();
  } else if (id == "nt-timer-reset") {
    g_focusRunning = false;
    g_focusRemainingSec = 25*60;
    SetTimer(g_hwnd, TIMER_CLOCK, 20000, nullptr);
    InvalidateOverlay();
  } else if (id == "nt-customize") {
    g_customizeOpen = !g_customizeOpen;
    NativeLayoutOverlay();
    KickAnim();
  } else if (id == "nt-pref-greeting") {
    g_prefGreeting = !g_prefGreeting;
    SaveData();
    InvalidateOverlay();
  } else if (id == "nt-pref-shortcuts") {
    g_prefShortcuts = !g_prefShortcuts;
    SaveData();
    InvalidateOverlay();
  } else if (id == "modal-cancel") {
    CloseProfileModal();
  } else if (id == "modal-add") {
    std::string name = U(ControlText(g_modalNameEdit));
    std::string url = U(ControlText(g_modalUrlEdit));
    size_t b = url.find_first_not_of(" \t");
    size_t e = url.find_last_not_of(" \t");
    url = b == std::string::npos ? "" : url.substr(b, e - b + 1);
    if (!url.empty()) {
      if (!StartsWith(ToLower(url), "http://") &&
          !StartsWith(ToLower(url), "https://"))
        url = "https://" + url;
      size_t nb = name.find_first_not_of(" \t");
      size_t ne = name.find_last_not_of(" \t");
      name = nb == std::string::npos ? "" : name.substr(nb, ne - nb + 1);
      if (name.empty()) {
        name = HostOf(url);
        if (StartsWith(name, "www.")) name = name.substr(4);
      }
      g_customShortcuts.push_back({name, url});
      SaveData();
      g_modalOpen = false;
      NativeLayoutOverlay();
      LayoutControls();
      InvalidateOverlay();
      KickAnim();
    }
  }
  (void)overlay;
}

void UpdateHover(POINT p, bool overlay) {
  if (!overlay) EnsureMainHits();
  Hit resolved{};
  bool hasResolved = overlay && ResolveOverlayHit(p, resolved);
  const Hit* hit = hasResolved ? &resolved
                   : overlay ? nullptr : FindHit(g_mainHits, p);
  std::string id = hit ? hit->id : "";
  int64_t data = hit ? hit->data : 0;
  if (id != g_hoverId || data != g_hoverData) {
    // Solo i rect vecchio/nuovo hover, mai tutta la finestra.
    RECT oldR = g_hoverRect;
    bool oldOverlay = g_hoverOverlay;
    g_hoverId = id;
    g_hoverData = data;
    g_hoverRect = hit ? hit->r : RECT{};
    g_hoverOverlay = overlay;
    UiTab* activeTab = ActiveTab();
    bool settingsHover = overlay && activeTab &&
                         activeTab->kind == TabKind::Settings &&
                         g_panel == PanelKind::None && !g_menuOpen &&
                         !g_modalOpen;
    // In Impostazioni hover immediato: il fade a 60fps ridisegnava
    // righe/card di continuo mentre si scorreva col mouse sopra.
    g_hoverAnim = ReducedMotion() || id.empty() || settingsHover ? 1 : 0;
    if (!id.empty() && g_hoverAnim < 0.999) EnsureAnimTimer();
    InflateRect(&oldR, S(6), S(6));
    if (oldOverlay) InvalidateOverlayRect(oldR);
    else InvalidateMainRect(oldR);
    RECT newR = g_hoverRect;
    InflateRect(&newR, S(6), S(6));
    if (overlay) InvalidateOverlayRect(newR);
    else InvalidateMainRect(newR);
    if (hit && ((hit->tip && *hit->tip) || !hit->tipOwned.empty()))
      ScheduleTooltip(hit, hit->r);
    else HideTooltip();
  }
}
bool HandleShortcutKey(WPARAM vk, bool ctrl, bool shift) {
  if (vk == VK_ESCAPE) {
    if (g_tabMenuOpen) { SetTabMenu(false); return true; }
    if (g_findOpen) { SetFindOpen(false); return true; }
    if (g_modalOpen) {
      CloseProfileModal();
      return true;
    }
    if (g_customizeOpen) {
      g_customizeOpen = false;
      NativeLayoutOverlay();
      KickAnim();
      RestoreWebFocus(true);
      return true;
    }
    if (g_menuOpen) {
      SetMenu(false);
      return true;
    }
    if (g_panel != PanelKind::None) {
      ClosePanels();
      return true;
    }
    if (g_fullscreen) {
      UiTab* t = ActiveTab();
      if (t && t->backendCreated) {
        auto bt = FindTab(t->id);
        if (bt && bt->web)
          bt->web->ExecuteScript(
              L"if(document.fullscreenElement)document.exitFullscreen();",
              nullptr);
      }
      SetOsFullscreen(false);
      return true;
    }
    return false;
  }
  if (g_profileLocked && !(ctrl && shift && vk == 'M')) return true;
  if (ctrl && shift) {
    switch (vk) {
      case 'M':
        SetMenu(false);
        SetPanel(PanelKind::Profiles);
        LayoutControls();
        return true;
      case 'T': ReopenClosedTab(); return true;
      case 'N': CreateUiTab("", false, true, true); return true;
      case 'B':
        g_settings.bookmarksBar = !g_settings.bookmarksBar;
        ApplySettingsChange(false);
        LayoutTabs();
        return true;
      case 'O': SetPanel(PanelKind::Bookmarks); return true;
      case 'I': OpenDevToolsActive(); return true;
      case VK_TAB: {
        int64_t prev = 0;
        for (auto& t : g_uiTabs) {
          if (t.id == g_activeUiId && prev) { ActivateUiTab(prev); break; }
          if (!t.closing) prev = t.id;
        }
        return true;
      }
      default: return false;
    }
  }
  if (!ctrl) return false;
  switch (vk) {
    case 'T': CreateUiTab("", false, true); return true;
    case 'W': CloseUiTab(g_activeUiId); return true;
    case 'L':
      FocusAddressBar();
      return true;
    case 'R': ReloadActive(); return true;
    case 'D': ToggleBookmark(); return true;
    case 'F': SetFindOpen(true); return true;
    case 'P': PrintActivePage(); return true;
    case 'S': {
      UiTab* t = ActiveTab();
      if (t) SavePdfActive(t->title);
      return true;
    }
    case 'J': SetPanel(PanelKind::Downloads); return true;
    case 'H': SetPanel(PanelKind::History); return true;
    case VK_TAB: {
      bool after = false;
      for (auto& t : g_uiTabs) {
        if (t.id == g_activeUiId) { after = true; continue; }
        if (after && !t.closing) { ActivateUiTab(t.id); return true; }
      }
      for (auto& t : g_uiTabs)
        if (!t.closing) { ActivateUiTab(t.id); break; }
      return true;
    }
    case VK_OEM_PLUS: StepZoom(1); return true;
    case VK_OEM_MINUS: StepZoom(-1); return true;
    case '0':
      g_settings.zoom = 100;
      SyncCombos();
      ApplySettingsChange(false);
      return true;
    default:
      if (vk >= '1' && vk <= '8') {
        int want = (int)(vk - '1'), seen = 0;
        for (auto& t : g_uiTabs) {
          if (t.closing) continue;
          if (seen == want) { ActivateUiTab(t.id); break; }
          ++seen;
        }
        return true;
      }
      return false;
  }
}
LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                  LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
  int id = (int)ref;
  int guardDepth = SubclassGuardEnter(hwnd, msg);
  if (guardDepth > 2) {
    if (!g_subclassGuardLogged) {
      g_subclassGuardLogged = true;
      LogLine("Guardia subclass EDIT: rientro msg=" + std::to_string(msg) +
              " id=" + std::to_string(id) +
              " bypass proc originale (4.2.2)");
    }
    LRESULT bypass = CallOriginalClassProc(hwnd, msg, wParam, lParam);
    SubclassGuardExit(hwnd, msg);
    return bypass;
  }
  struct GuardScope { HWND h; UINT m; ~GuardScope() { SubclassGuardExit(h, m); } };
  GuardScope guardScope{hwnd, msg};
  if (msg == WM_PAINT && (id == 1 || id == 2)) {
    static int editPaintDepth = 0;
    if (editPaintDepth > 0) { ValidateRect(hwnd, nullptr); return 0; }
    ++editPaintDepth;
    // 4.1.6 candidata: MAI mutare la selezione dentro WM_PAINT.
    // EM_SETSEL durante il paint puo' invalidare/redraware il
    // controllo in modo sincrono e innescare un ciclo paint ->
    // selezione -> paint sul percorso del primo frame (sospetto
    // regressione avvio 4.1.5, non provato). La selezione residua
    // viene collassata fuori dal paint: SetControlText (svuotamento
    // programmato), FocusEditEnd/RetryFocusEdit (focus/Ctrl+L) e il
    // ramo in coda qui sotto (click/tasti/focus, solo se serve).
    LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
    if (GetWindowTextLengthW(hwnd) == 0) {
      HDC dc = GetDC(hwnd);
      RECT rc = ClientRect(hwnd);
      rc.left += S(2); rc.right -= S(2);
      TextC(dc, L"Cerca o scrivi un indirizzo", rc, g_pal.muted, 15,
            FW_NORMAL, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
      ReleaseDC(hwnd, dc);
    }
    --editPaintDepth;
    return r;
  }
  if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
    if (!g_profileLocked || id == 5 || id == 6 || id == 20 || id == 21 ||
        id == 22 || id == 25) {
      EnableWindow(hwnd, TRUE);
      g_focusIntentEdit = hwnd;
      g_focusIntentSelectAll = false;
      g_focusIntentTick = TickMs();
      SetFocus(hwnd);
      if (HWND parent = GetParent(hwnd))
        PostMessageW(parent, WM_APP_FOCUS_EDIT, 0, (LPARAM)hwnd);
    }
  }
  if (msg == WM_CHAR && wParam == VK_RETURN && id == 27)
    return DefSubclassProc(hwnd, msg, wParam, lParam);  // a capo descrizione
  if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE))
    return 0;  // Invio/Esc gia' gestiti in WM_KEYDOWN, niente beep
  if (msg == WM_KEYDOWN) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool modalEdit = id == 5 || id == 6 || id == 20 || id == 21 ||
                     id == 22 || id == 25 || id == 26 || id == 27;
    if (g_profileLocked && !modalEdit &&
        !(ctrl && shift && wParam == 'M') && wParam != VK_ESCAPE)
      return 0;
    if (wParam == VK_TAB && (id == 26 || id == 27)) {
      if (id == 26 && !shift) FocusEditEnd(g_reportDescEdit);
      else if (id == 27 && shift) FocusEditEnd(g_reportTitleEdit);
      else if (id == 27 && !shift && g_comboReportType)
        SetFocus(g_comboReportType);
      else return DefSubclassProc(hwnd, msg, wParam, lParam);
      return 0;
    }
    if (wParam == VK_RETURN) {
      if (id == 27 && ctrl) {
        SendBugReportEmail();
      } else if (id == 27) {
        return DefSubclassProc(hwnd, msg, wParam, lParam);
      } else if (id == 26) {
        FocusEditEnd(g_reportDescEdit);
      } else if (id == 1 || id == 2) {
        std::string v = TrimCopy(U(ControlText(hwnd)));
        if (!v.empty()) {
          g_focusIntentEdit = nullptr;
          NavigateActive(v);
          RestoreWebFocus(true);
        } else {
          FocusEditEnd(hwnd, id == 1);
        }
      } else if (id == 3) {
        std::string v = U(ControlText(hwnd));
        size_t b = v.find_first_not_of(" \t");
        size_t e = v.find_last_not_of(" \t");
        v = b == std::string::npos ? "" : v.substr(b, e - b + 1);
        if (!v.empty() && !StartsWith(ToLower(v), "http://") &&
            !StartsWith(ToLower(v), "https://"))
          v = "https://" + v;
        g_settings.homepage = v;
        SetControlText(hwnd, W(v));
        ApplySettingsChange(false);
      } else if (id == 4) {
        Hit hit{RECT{}, "whitelist-add", 0, nullptr};
        HandleHit(hit, true);
      } else if (id == 7) {
        RunFind(!shift, shift);
      } else if (id == 8) {
        g_settings.customSearch = U(ControlText(hwnd));
        ApplySettingsChange(false);
        RestoreWebFocus(true);
      } else if (id == 5 || id == 6 || id == 20 || id == 21 ||
                 id == 22 || id == 25) {
        if (g_modalKind == ModalKind::Shortcut) {
          Hit hit{RECT{}, "modal-add", 0, nullptr};
          HandleHit(hit, true);
        } else {
          SubmitProfileModal();
        }
      } else if (id == 9) {
        Hit hit{RECT{}, "extension-install-store", 0, nullptr};
        HandleHit(hit, true);
      } else if (id == 19) {
        Hit hit{RECT{}, "extension-search", 0, nullptr};
        HandleHit(hit, true);
      }
      return 0;
    }
    if (ctrl && wParam != 'A' && wParam != 'C' && wParam != 'V' &&
        wParam != 'X' && wParam != 'Z' && wParam != 'Y') {
      if (HandleShortcutKey(wParam, true, shift)) return 0;
    }
    if (wParam == VK_ESCAPE) {
      if (id == 7) { SetFindOpen(false); return 0; }
      if (HandleShortcutKey(wParam, false, false)) return 0;
      SyncToolbar();
      if (!RestoreWebFocus(true) && g_hwnd) SetFocus(g_hwnd);
      return 0;
    }
  }
  if (msg == WM_SETFOCUS) {
    g_focusedEdit = hwnd;
    if (id == 1 || id == 2) PrewarmEnvironment("focus ricerca/indirizzi");
    if (id == 1) {
      g_addressFocused = true;
      RefreshAddressEdit();
    } else if (id == 2) {
      InvalidateOverlayRect(NewTabSearchRect());
    } else if (id == 3 || id == 4 || id == 8) {
      InvalidateSettings();
    } else if (id == 7) {
      InvalidateOverlayRect(FindRect());
    } else if (g_panel == PanelKind::Extensions) {
      InvalidateOverlayRect(PanelRect());
    } else if (g_modalOpen) {
      InvalidateOverlayRect(ModalRect());
    }
  }
  if (msg == WM_KILLFOCUS) {
    if (g_focusedEdit == hwnd) g_focusedEdit = nullptr;
    if (id == 2) InvalidateOverlayRect(NewTabSearchRect());
    else if (id == 3 || id == 4 || id == 8) InvalidateSettings();
    else if (id == 7) InvalidateOverlayRect(FindRect());
    else if (g_panel == PanelKind::Extensions)
      InvalidateOverlayRect(PanelRect());
    else if (g_modalOpen) InvalidateOverlayRect(ModalRect());
    if (id == 1) {
      g_addressFocused = false;
      SyncToolbar();
      RefreshAddressEdit();
    } else if (id == 8) {
      g_settings.customSearch = U(ControlText(hwnd));
      SaveData();
    } else if (id == 3) {
      std::string v = U(ControlText(hwnd));
      size_t b = v.find_first_not_of(" \t");
      size_t e = v.find_last_not_of(" \t");
      v = b == std::string::npos ? "" : v.substr(b, e - b + 1);
      if (!v.empty() && !StartsWith(ToLower(v), "http://") &&
          !StartsWith(ToLower(v), "https://"))
        v = "https://" + v;
      if (v != g_settings.homepage) {
        g_settings.homepage = v;
        SetControlText(hwnd, W(v));
        ApplySettingsChange(false);
      }
    }
  }
  LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
  // 4.1.6 candidata: niente WM_MOUSEMOVE (4.1.5 invalidava e
  // ridipingeva il campo a ogni movimento del mouse sul campo
  // vuoto: tempesta di paint) e collasso solo se la selezione
  // residua esiste davvero, con un solo repaint mirato.
  if ((id == 1 || id == 2) && GetWindowTextLengthW(hwnd) == 0 &&
      (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
       msg == WM_CHAR || msg == WM_KEYDOWN || msg == WM_SETFOCUS)) {
    DWORD selStart = 0, selEnd = 0;
    SendMessageW(hwnd, EM_GETSEL, (WPARAM)&selStart, (LPARAM)&selEnd);
    if (selStart != selEnd) {
      SendMessageW(hwnd, EM_SETSEL, 0, 0);
      InvalidateRect(hwnd, nullptr, FALSE);
    }
  }
  return result;
}
void HandleComboChange(int id) {
  if (id == 28) {
    int idx = (int)SendMessageW(g_comboReportType, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 3) g_reportTypeIndex = idx;
    return;
  }
  if (g_profileLocked) return;
  if (id == 18) {
    const char* langs[] = {"en", "it", "es", "fr", "de", "pt"};
    int idx = (int)SendMessageW(g_comboLanguage, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 6) g_settings.language = langs[idx];
    RefreshComboItems();
    SyncCombos();
    ApplySettingsChange(false);
    InvalidateAll();
    InvalidateOverlay();
    if (g_overlay) UpdateWindow(g_overlay);
    if (g_hwnd) UpdateWindow(g_hwnd);
  } else if (id == 11) {
    int idx = (int)SendMessageW(g_comboTheme, CB_GETCURSEL, 0, 0);
    g_settings.theme = idx == 1 ? "light" : idx == 2 ? "system" : "dark";
    BOOL dark = EffectiveLight() ? FALSE : TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));
    ApplySettingsChange(false);
  } else if (id == 12) {
    const int zooms[] = {80, 90, 100, 110, 125};
    int idx = (int)SendMessageW(g_comboZoom, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 5) g_settings.zoom = zooms[idx];
    ApplySettingsChange(false);
  } else if (id == 13) {
    const char* engines[] = {"google", "bing", "duckduckgo", "brave", "custom"};
    int idx = (int)SendMessageW(g_comboEngine, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 5) g_settings.searchEngine = engines[idx];
    ApplySettingsChange(false);
  } else if (id == 16) {
    const char* vals[] = {"off", "cloudflare", "google", "quad9"};
    int idx = (int)SendMessageW(g_comboDns, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 4) g_settings.secureDns = vals[idx];
    g_restartNeeded = true;
    ApplySettingsChange(false);
  } else if (id == 17) {
    const char* vals[] = {"orange", "green", "violet", "red", "gray",
                          "custom"};
    int idx = (int)SendMessageW(g_comboAccent, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 6) g_settings.accent = vals[idx];
    if (idx == 5 && !g_settings.customTheme) {
      // Accento personalizzato senza forzare tutto il tema: il colore
      // si sceglie in Tema personalizzato > Accento.
      g_settings.customAccent = ColorHex(AccentColor());
    }
    ApplySettingsChange(false);
  } else if (id == 23) {
    const char* vals[] = {"gradient", "solid", "glow", "dots", "minimal"};
    int idx = (int)SendMessageW(g_comboNewTabBg, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 5) g_settings.newTabBg = vals[idx];
    if (!g_settings.customTheme) EnsureCustomThemeFromPalette();
    g_settings.newTabBg = idx >= 0 && idx < 5 ? vals[idx] : "gradient";
    SyncCombos();
    ApplySettingsChange(false);
  } else if (id == 24) {
    const char* vals[] = {"compact", "comfortable", "spacious"};
    int idx = (int)SendMessageW(g_comboDensity, CB_GETCURSEL, 0, 0);
    if (idx >= 0 && idx < 3) g_settings.density = vals[idx];
    ApplySettingsChange(false);
  } else if (id == 14 || id == 15) {
    HWND h = id == 14 ? g_comboShieldsMode : g_comboPanelMode;
    int idx = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
    g_settings.aggressive = idx == 1;
    SyncCombos();
    ApplySettingsChange(true);
  }
  // Scelta dropdown persistente subito (scrittura async, niente
  // attesa debounce 3s se chiude/riavvia subito dopo).
  FlushSaveDataAsync();
  // Niente invalidazione di tutti i combo a ogni scelta (3.4.0):
  // ApplySettingsChange ridipinge gia' solo cio' che e' cambiato.
}
bool ScrollSettingsTo(int target) {
  RECT content = ContentRectClient();
  int viewH = content.bottom - content.top;
  int totalH = 0;
  BuildSettingsLayout(totalH);
  g_settingsContentH = totalH;
  target = std::max(0, std::min(std::max(0, totalH - viewH), target));
  if (target == g_settingsScroll) return false;
  g_settingsScroll = target;
  LayoutControls();
  InvalidateSettings();
  return true;
}
LRESULT CALLBACK OverlayProc(HWND hwnd, UINT msg, WPARAM wParam,
                             LPARAM lParam) {
  switch (msg) {
    case WM_NCHITTEST: {
      // Maschere angolari 4.3.2: solo visive, click alla pagina.
      bool elements = g_panelAnim > 0.001 || g_menuAnim > 0.001 ||
                      g_tabMenuOpen || g_tabMenuAnim > 0.001 ||
                      g_findOpen || g_findAnim > 0.001 ||
                      g_customizeAnim > 0.001 || g_modalAnim > 0.001 ||
                      g_toastAnim > 0.001 || g_profileLocked;
      UiTab* act = ActiveTab();
      if (!elements && act && act->kind == TabKind::Web) {
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd, &p);
        if (PointInWebCardCorner(p)) return HTTRANSPARENT;
      }
      return HTCLIENT;
    }
    case WM_PAINT: {
      static bool firstOverlayPaint = true;
      if (g_paintDepth > 0) { ValidateRect(hwnd, nullptr); return 0; }
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      ++g_paintDepth;
      PaintOverlay(dc, ps.rcPaint);
      --g_paintDepth;
      EndPaint(hwnd, &ps);
      if (firstOverlayPaint) {
        firstOverlayPaint = false;
        PerfMark("primo paint overlay");
      }
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_MOUSEMOVE: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      g_mouse = p;
      if (!g_mouseInOverlay) {
        g_mouseInOverlay = true;
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
      }
      if (g_dragScrollSettings || g_dragScrollPanel) {
        RECT content = ContentRectClient();
        int viewH = content.bottom - content.top;
        if (g_dragScrollSettings) {
          double ratio = viewH > 0 ? (double)g_settingsContentH / viewH : 1;
          ScrollSettingsTo(g_dragScrollStartVal +
                           (int)((p.y - g_dragScrollStartY) * ratio));
        } else {
          RECT pr = PanelRect();
          int panelView = pr.bottom - pr.top - S(76);
          int maxScroll = std::max(0, g_panelContentH - panelView);
          double ratio = panelView > 0 ? (double)g_panelContentH / panelView : 1;
          int next = std::max(
              0, std::min(maxScroll,
                          g_dragScrollStartVal +
                              (int)((p.y - g_dragScrollStartY) * ratio)));
          if (next != g_panelScroll) {
            g_panelScroll = next;
            InvalidateOverlayRect(pr);
          }
        }
        return 0;
      }
      UpdateHover(p, true);
      return 0;
    }
    case WM_MOUSELEAVE: {
      g_mouseInOverlay = false;
      g_pressedId.clear();
      g_hoverId.clear();
      HideTooltip();
      RECT r = g_hoverRect;
      InflateRect(&r, S(6), S(6));
      InvalidateOverlayRect(r);
      g_hoverRect = RECT{};
      return 0;
    }
    case WM_LBUTTONDOWN: {
      PerfScope perf("click overlay");
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      Hit resolved{};
      bool hasHit = ResolveOverlayHit(p, resolved);
      const Hit* hit = hasHit ? &resolved : nullptr;
      bool editHit = hit && (hit->id.rfind("focus-", 0) == 0 ||
                             hit->id == "modal-field" ||
                             hit->id == "report-field" ||
                             hit->id == "report-type");
      if (!editHit) {
        g_focusIntentEdit = nullptr;
        SetFocus(hwnd);
      }
      if (hit && hit->id == "scroll-settings") {
        g_dragScrollSettings = true;
        g_dragScrollStartY = p.y;
        g_dragScrollStartVal = g_settingsScroll;
        SetCapture(hwnd);
        return 0;
      }
      if (hit && hit->id == "scroll-panel") {
        g_dragScrollPanel = true;
        g_dragScrollStartY = p.y;
        g_dragScrollStartVal = g_panelScroll;
        SetCapture(hwnd);
        return 0;
      }
      if (hit) {
        Hit copy = *hit;
        g_pressedId = copy.id; g_pressedRect = copy.r;
        RECT pr = copy.r; InflateRect(&pr, S(6), S(6));
        InvalidateOverlayRect(pr);
        LogLine("UI click overlay id=" + copy.id + " data=" +
                std::to_string((long long)copy.data));
        try { HandleHit(copy, true); }
        catch (const std::exception& e) {
          LogLine(std::string("UI: eccezione click overlay ") + copy.id +
                  ": " + e.what());
        } catch (...) {
          LogLine("UI: eccezione sconosciuta click overlay " + copy.id);
        }
      } else {
        if (g_menuOpen)
          LogLine("UI click overlay senza hit menu x=" +
                  std::to_string(p.x) + " y=" + std::to_string(p.y) +
                  " anim=" + std::to_string(g_menuAnim));
        // Click fuori da menu/pannelli/modali li chiude.
        RECT content = ContentRectClient();
        if (g_modalOpen && !RectContains(ModalRect(), p)) {
          CloseProfileModal();
        } else if (g_menuOpen && !RectContains(MenuRect(), p)) {
          SetMenu(false);
        } else if (g_customizeOpen && !RectContains(CustomizeRect(), p) &&
                   !RectContains(CustomizeButtonRect(), p)) {
          g_customizeOpen = false;
          NativeLayoutOverlay();
          KickAnim();
          RestoreWebFocus(true);
        } else if (g_panel != PanelKind::None &&
                   !RectContains(PanelRect(), p) &&
                   RectContains(content, p)) {
          ClosePanels();
        }
      }
      return 0;
    }
    case WM_LBUTTONUP:
      g_dragScrollSettings = g_dragScrollPanel = false;
      if (!g_pressedId.empty()) {
        g_pressedId.clear(); RECT pr=g_pressedRect; InflateRect(&pr,S(6),S(6)); InvalidateOverlayRect(pr);
      }
      ReleaseCapture();
      return 0;
    case WM_MOUSEWHEEL: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ScreenToClient(hwnd, &p);
      int delta = GET_WHEEL_DELTA_WPARAM(wParam);
      UiTab* active = ActiveTab();
      if (g_profileLocked) return 0;
      if (g_modalOpen && g_modalKind == ModalKind::BugReport &&
          RectContains(GetReportLayout().descField, p)) {
        int lines = delta > 0 ? -3 : 3;
        SendMessageW(g_reportDescEdit, EM_LINESCROLL, 0, lines);
        return 0;
      }
      if (g_panel != PanelKind::None && RectContains(PanelRect(), p)) {
        int step = (int)std::lround(-delta * S(64) / 120.0);
        int next = std::max(0, g_panelScroll + step);
        if (next != g_panelScroll) {
          g_panelScroll = next;
          InvalidateOverlayRect(PanelRect());
        }
      } else if (active && active->kind == TabKind::Settings &&
                 !g_menuOpen && !g_modalOpen) {
        // Rotella proporzionale + accumulo frazionario (touchpad):
        // niente repaint se lo scroll non cambia davvero.
        static double wheelRemainder = 0;
        wheelRemainder += -delta * S(96) / 120.0;
        int step = (int)wheelRemainder;
        wheelRemainder -= step;
        if (step != 0) ScrollSettingsTo(g_settingsScroll + step);
      }
      return 0;
    }
    case WM_KILLFOCUS: {
      HWND next = (HWND)wParam;
      // Click fuori su pagina/toolbar: chiudi menu/pannello. Non chiudere
      // se focus va a un controllo overlay (combo Shields, edit modale).
      bool overlayControl = next && GetParent(next) == hwnd;
      if (!overlayControl && !g_extensionModalOpen &&
          (g_menuOpen || g_tabMenuOpen || g_panel != PanelKind::None)) {
        g_menuOpen = false;
        g_tabMenuOpen = false;
        g_panel = PanelKind::None;
        HidePanelNativeControls();
        NativeLayoutOverlay();
        InvalidatePanelArea();
        InvalidateOverlayAnimAreas();
        KickAnim();
      }
      break;
    }
    case WM_APP_FOCUS_EDIT:
      RetryFocusEdit((HWND)lParam, wParam != 0);
      return 0;
    case WM_APP_COMBO_RESTORE:
      RestoreComboHeight((HWND)lParam);
      return 0;
    case WM_COMMAND: {
      int id = LOWORD(wParam);
      UINT code = HIWORD(wParam);
      HWND ctrl = (HWND)lParam;
      if (code == CBN_DROPDOWN) ExpandComboForDropdown(ctrl);
      else if (code == CBN_SELCHANGE) HandleComboChange(id);
      else if (code == CBN_CLOSEUP || code == CBN_SELENDCANCEL)
        PostMessageW(hwnd, WM_APP_COMBO_RESTORE, 0, (LPARAM)ctrl);
      return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX: {
      HDC dc = (HDC)wParam;
      SetBkMode(dc, OPAQUE);
      SetTextColor(dc, g_pal.text);
      COLORREF bg = msg == WM_CTLCOLORLISTBOX
                        ? g_pal.surfaceContainerHigh
                        : LiquidEditColor(g_pal.input);
      HWND ctrl = (HWND)lParam;
      if (ctrl == g_ntSearchEdit) bg = NewTabSearchBg();
      SetBkColor(dc, bg);
      return (LRESULT)BrushC(bg);
    }
    case WM_KEYDOWN: {
      bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
      bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
      if (HandleShortcutKey(wParam, ctrl, shift)) return 0;
      break;
    }
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}  // namespace nativeui

// ------------------------------------------------------------ dispatch backend
void NativeDispatch(const Json& msg) {
  using namespace nativeui;
  std::string type = msg.GetStr("type");
  if (type == "tab-event") {
    std::string event = msg.GetStr("event");
    int64_t id = (int64_t)msg.GetNum("id", 0);
    if (event == "new-window") {
      if (g_profileLocked) return;
      std::string url = msg.GetStr("url");
      if (!url.empty()) CreateUiTab(url, false, true);
      return;
    }
    UiTab* t = FindUiTab(id);
    if (!t || t->kind != TabKind::Web) return;
    if (event == "fullscreen") {
      bool fs = msg.GetBool("fullscreen", false);
      g_fullscreen = fs;
      if (fs) {
        g_menuOpen = false;
        g_panel = PanelKind::None;
        g_panelShown = PanelKind::None;
        g_panelAnim = 0;
        g_menuAnim = 0;
      }
      LayoutTabs();
      LayoutControls();
      NativeLayoutOverlay();
      InvalidateAll();
      if (id == g_activeUiId) RestoreWebFocus(true);
      return;
    }
    if (msg.Find("canBack")) t->canBack = msg.GetBool("canBack", t->canBack);
    if (msg.Find("canForward"))
      t->canForward = msg.GetBool("canForward", t->canForward);
    std::string title = msg.GetStr("title");
    std::string url = msg.GetStr("url");
    if (!title.empty()) t->title = title;
    if (event == "controller-ready") {
      if (id == g_activeUiId) RestoreWebFocus(false);
    } else if (event == "loading") {
      t->loading = true;
      if (!url.empty()) t->url = url;
    } else if (event == "loaded") {
      t->loading = false;
      if (!url.empty()) t->url = url;
      PerfMark("pagina caricata");
      if (id == g_activeUiId) RestoreWebFocus(false);
    } else if (event == "url") {
      if (!url.empty() && url != t->url) t->blocked = 0;
      if (!url.empty()) t->url = url;
      if (!t->incognito) AddHistory(t->url, t->title);
      SaveData();
    } else if (event == "history") {
      if (!url.empty()) t->url = url;
    } else if (event == "favicon") {
      std::string fav = msg.GetStr("favicon");
      if (!fav.empty() && fav != t->favicon) {
        t->favicon = fav;
        RequestFavicon(fav);
      }
    } else if (event == "title") {
      if (title.empty() && t->title.empty()) t->title = "Nuova scheda";
    }
    if ((event == "url" || event == "loaded") && id == g_activeUiId &&
        g_settings.extensions && !g_extensionBusy &&
        g_panel != PanelKind::Extensions) {
      std::string storeId = fbext::ExtractExtensionId(t->url);
      static std::unordered_set<std::string> toastedStoreUrls;
      if (!storeId.empty() && !toastedStoreUrls.count(t->url)) {
        bool installed = false;
        for (const ExtMetadata& m : LoadExtMetadata())
          if (ToLower(m.id) == storeId && m.profile == t->profile)
            installed = true;
        if (!installed) {
          toastedStoreUrls.insert(t->url);
          ShowInfoToast(
              "Chrome Web Store",
              "Per installarla in FraBrowser: menu > Estensioni > "
              "Installa da questa pagina.");
        }
      }
    }
    if (g_panelShown == PanelKind::Site && id == g_activeUiId &&
        (event == "url" || event == "loaded" ||
         event == "controller-ready")) {
      g_siteCookieConfirm = false;
      RequestSiteInfo(id);
    }
    if (g_panelShown == PanelKind::Extensions &&
        (event == "url" || event == "loaded")) {
      LayoutControls();
      InvalidateOverlay();
    }
    // Solo chrome (scheda/toolbar), mai overlay intero per eventi
    // titolo/url/favicon/loading della pagina (3.0.3).
    SyncToolbar();
    if (event == "loading" || event == "loaded") KickAnim();
  } else if (type == "update-status") {
    g_updateUi.state = msg.GetStr("state", "idle");
    g_updateUi.latest = msg.GetStr("latest");
    g_updateUi.message = msg.GetStr("message");
    g_updateUi.progress = (int)msg.GetNum("progress", 0);
    g_updateUi.manual = msg.GetBool("manual", false);
    if (g_updateUi.state == "available" && !g_updateUi.manual) {
      g_toastTitle.clear();
      g_toastBody.clear();
      g_toastIsUpdate = true;
      g_customizeOpen = false;
      g_customizeAnim = 0;
      g_toastOpen = true;
      NativeLayoutOverlay();
      KickAnim();
    }
    LayoutControls();
    InvalidateMain();
    // Repaint pulito (3.5.11): stato updater e label pulsante
    // cambiano insieme; invalida tutta l'area Impostazioni/content
    // e ridisegna subito, niente testo vecchio sovrapposto.
    InvalidateOverlay();
    if (g_overlay) UpdateWindow(g_overlay);
  } else if (type == "lists-updated") {
    g_listBusy = false;
    bool ok = msg.GetBool("ok", false);
    if (ok) {
      g_listMsg = "Liste aggiornate: " + FormatInt(g_listInfo.count) +
                  " domini bloccati.";
    } else {
      g_listMsg = "Aggiornamento fallito (" + msg.GetStr("error", "errore") +
                  "). Uso le liste in cache/incorporate.";
    }
    LayoutControls();
    InvalidateOverlay();
  } else if (type == "site-info") {
    int64_t id = (int64_t)msg.GetNum("id", 0);
    if (id == g_activeUiId) {
      g_siteInfo.tabId = id;
      g_siteInfo.url = msg.GetStr("url");
      g_siteInfo.origin = msg.GetStr("origin");
      g_siteInfo.cookieCount = (int)msg.GetNum("cookieCount", -1);
      g_siteInfo.permissionsSupported =
          msg.GetBool("permissionsSupported", false);
      g_siteInfo.permissions.clear();
      if (const Json* perms = msg.Find("permissions");
          perms && perms->type == Json::Obj) {
        for (const auto& kv : perms->obj)
          if (kv.second.type == Json::Num)
            g_siteInfo.permissions[kv.first] = (int)kv.second.num;
      }
      g_siteInfo.loaded = true;
      if (g_panelShown == PanelKind::Site) InvalidatePanelArea();
    }
  } else if (type == "shields-info") {
    if (g_panelShown == PanelKind::Shields)
      InvalidateOverlayRect(PanelRect());
  } else if (type == "downloads") {
    InvalidateMain();
    if (g_panelShown == PanelKind::Downloads) InvalidateOverlay();
  } else if (type == "extensions") {
    for (const auto& r : g_extSearchResults)
      if (!r.iconUrl.empty()) RequestFavicon(r.iconUrl);
    LayoutControls();
    InvalidateMain();
    if (g_panelShown == PanelKind::Extensions) InvalidateOverlay();
  } else if (type == "find-count") {
    int count = (int)msg.GetNum("count", -1);
    int index = (int)msg.GetNum("index", -1);
    g_findCountText = count < 0 ? "" : count == 0 ? "0 risultati"
                        : std::to_string(index + 1) + "/" + std::to_string(count);
    InvalidateOverlayRect(FindRect());
  } else if (type == "toast") {
    ShowInfoToast(msg.GetStr("title"), msg.GetStr("body"));
  } else if (type == "clear-done") {
    bool ok = msg.GetBool("ok", false);
    if (ok) {
      std::string done;
      if (const Json* arr = msg.Find("done"); arr && arr->type == Json::Arr) {
        for (size_t i = 0; i < arr->arr.size(); ++i) {
          if (i) done += ", ";
          done += arr->arr[i].str;
        }
      }
      g_clearMsg = "Cancellati: " + done + ".";
    } else {
      g_clearMsg = "Errore durante la cancellazione: " +
                   msg.GetStr("error", "errore");
    }
    SaveData();
    LayoutControls();
    InvalidateOverlay();
  }
}
void NativeBlocked(int64_t tabId, int64_t count, int64_t total) {
  using namespace nativeui;
  UiTab* t = FindUiTab(tabId);
  if (t) t->blocked = count;
  g_adblockTotal = total;
  // 3.0.3: niente KickAnim/InvalidateAll/SaveData a ogni notifica
  // (YouTube ne genera a raffica e la coda UI restava indietro:
  // click/menu lenti). Solo badge, max 2 fps, salvataggio coalescente.
  int64_t now = TickMs();
  if (tabId == g_activeUiId && now - g_lastBlockedPaint >= 500) {
    g_lastBlockedPaint = now;
    ToolbarGeom tg = GetToolbarGeom();
    RECT badge = tg.shield;
    InflateRect(&badge, S(6), S(6));
    InvalidateMainRect(badge);
    if (g_panelShown == PanelKind::Shields && g_panelAnim > 0.001)
      InvalidateOverlayRect(PanelRect());
    SaveData();
  }
}
void NativeShortcut(const char* action) {
  using namespace nativeui;
  std::string a = action ? action : "";
  if (g_profileLocked && a != "profiles") return;
  if (a == "profiles") {
    SetMenu(false);
    SetPanel(PanelKind::Profiles);
    LayoutControls();
  }
  else if (a == "new-tab") CreateUiTab("", false, true);
  else if (a == "close-tab") CloseUiTab(g_activeUiId);
  else if (a == "focus-address") {
    FocusAddressBar();
  } else if (a == "reload") ReloadActive();
  else if (a == "bookmark") ToggleBookmark();
  else if (a == "reopen-tab") ReopenClosedTab();
  else if (a == "incognito") CreateUiTab("", false, true, true);
  else if (a == "find") SetFindOpen(true);
  else if (a == "print") PrintActivePage();
  else if (a == "save-pdf") {
    UiTab* t = ActiveTab();
    if (t) SavePdfActive(t->title);
  } else if (a == "downloads") SetPanel(PanelKind::Downloads);
  else if (a == "history") SetPanel(PanelKind::History);
  else if (a == "bookmarks") SetPanel(PanelKind::Bookmarks);
  else if (a == "bookmarks-bar") {
    g_settings.bookmarksBar = !g_settings.bookmarksBar;
    ApplySettingsChange(false);
    LayoutTabs();
  } else if (a == "devtools") OpenDevToolsActive();
  else if (a == "next-tab" || a == "prev-tab") {
    bool after = false;
    int64_t prev = 0, first = 0;
    for (auto& t : g_uiTabs) {
      if (t.closing) continue;
      if (!first) first = t.id;
      if (t.id == g_activeUiId) {
        if (a == "prev-tab" && prev) { ActivateUiTab(prev); return; }
        after = true;
        continue;
      }
      if (after && a == "next-tab") { ActivateUiTab(t.id); return; }
      prev = t.id;
    }
    if (a == "next-tab" && first) ActivateUiTab(first);
  } else if (a == "zoom-in") StepZoom(1);
  else if (a == "zoom-out") StepZoom(-1);
  else if (a == "zoom-reset") {
    g_settings.zoom = 100;
    SyncCombos();
    ApplySettingsChange(false);
  } else if (a.rfind("tab-", 0) == 0 && a.size() == 5) {
    int want = a[4] - '1', seen = 0;
    for (auto& t : g_uiTabs) {
      if (t.closing) continue;
      if (seen == want) { ActivateUiTab(t.id); break; }
      ++seen;
    }
  }
}
void NativeEnvironmentReady() {
  using namespace nativeui;
  LayoutTabs();
  RefreshExtensions();
  TryResumePendingExtInstall();
  if (!g_pendingExtPopupId.empty()) {
    std::string want = g_pendingExtPopupId;
    g_pendingExtPopupId.clear();
    for (size_t i = 0; i < g_extensions.size(); ++i)
      if (ToLower(g_extensions[i].id) == ToLower(want)) {
        OpenExtensionAction(i);
        break;
      }
  }
  InvalidateAll();
}
void NativeOpenExternalUrl(const std::string& url) {
  using namespace nativeui;
  std::string target = NormalizeInput(url);
  if (target.empty()) return;
  if (g_profileLocked) {
    // Profilo bloccato: niente navigazione finche' non sblocchi.
    g_externalUrl = target;
    return;
  }
  ClosePanels();
  CreateUiTab(target, false, true);
}
bool NativeIsProfileLocked() { return nativeui::g_profileLocked; }
void NativeStartBrowser() {
  using namespace nativeui;
  g_started = true;
  if (g_profileLocked) {
    CreateUiTab("", false, true);
    SetTimer(g_hwnd, TIMER_DISCARD, 30000, nullptr);
    SetTimer(g_hwnd, TIMER_CLOCK, 20000, nullptr);
    SyncToolbar();
    LayoutControls();
    NativeLayoutOverlay();
    OpenProfileModal(ModalKind::UnlockProfile, g_activeProfileId);
    PerfMark("browser avviato (profilo bloccato)");
    return;
  }
  for (auto& url : g_pinnedUrls) {
    UiTab* t = CreateUiTab(url, true, false);
    if (t) t->pinned = true;
  }
  if (g_settings.startup == "session" && !g_session.empty()) {
    for (size_t i = 0; i < g_session.size(); ++i)
      CreateUiTab(g_session[i], i > 0, i == 0);
  } else if (g_settings.startup == "homepage" &&
             !g_settings.homepage.empty()) {
    CreateUiTab(NormalizeInput(g_settings.homepage), false, true);
  } else {
    CreateUiTab("", false, true);
  }
  // Link/file passato da Windows (browser predefinito): scheda sua,
  // attiva, sopra sessione/homepage/Nuova scheda.
  if (!g_externalUrl.empty()) {
    std::string external = g_externalUrl;
    g_externalUrl.clear();
    CreateUiTab(NormalizeInput(external), false, true);
  }
  SetTimer(g_hwnd, TIMER_DISCARD, 30000, nullptr);
  SetTimer(g_hwnd, TIMER_CLOCK, 20000, nullptr);
  LoadToolbarExtMetadata();  // icone toolbar senza avviare WebView2
  SyncToolbar();
  LayoutControls();
  NativeLayoutOverlay();
  TryResumePendingExtInstall();
  PerfMark("browser avviato (UI nativa)");
}
void NativeSaveDataNow() { nativeui::FlushSaveData(); }
void NativeBeforeDestroy() {
  using namespace nativeui;
  FlushSaveData();
  HideTooltip();
  if (g_tooltip) DestroyWindow(g_tooltip);
  for (auto& kv : g_faviconCache)
    if (kv.second) DeleteObject(kv.second);
  g_faviconCache.clear();
  for (auto& kv : g_extIconCache)
    if (kv.second) DeleteObject(kv.second);
  g_extIconCache.clear();
  CloseExtPopup();
  ClearFonts();
  ClearGdiCaches();
  FreeBackBuffers();
  if (g_ntBgBmp) { DeleteObject(g_ntBgBmp); g_ntBgBmp = nullptr; }
  for (auto& e : g_auroraCache) if (e.bmp) DeleteObject(e.bmp);
  g_auroraCache.clear();
  if (g_gdiplusToken) Gdiplus::GdiplusShutdown(g_gdiplusToken);
}
void NativeThemeChanged() {
  using namespace nativeui;
  if (g_settings.theme == "system") {
    RefreshPalette();
    BOOL dark = EffectiveLight() ? FALSE : TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &dark, sizeof(dark));
    InvalidateFull();
    RefreshAllEditControls();
  }
}
void NativeOnTimer(UINT_PTR id) {
  using namespace nativeui;
  if (id == TIMER_SAVE) {
    FlushSaveDataAsync();
  } else if (id == TIMER_DISCARD) {
    DiscardInactiveTabs();
  } else if (id == TIMER_CLOCK) {
    if (g_focusRunning && TickMs() >= g_focusEndTick) {
      g_focusRunning = false;
      g_focusRemainingSec = 0;
      SetTimer(g_hwnd, TIMER_CLOCK, 20000, nullptr);
      ShowInfoToast("Focus completato", "Timer da 25 minuti finito.");
    }
    UiTab* active = ActiveTab();
    if (active && active->kind == TabKind::NewTab) InvalidateOverlay();
  } else if (id == TIMER_GLASS_WATCHDOG) {
    KillTimer(g_hwnd, TIMER_GLASS_WATCHDOG);
    if (!g_trueGlass || g_glassRelaunching) return;
    ++g_glassWatchdogChecks;
    bool bad = g_glassPresentFailures > 0 || g_glassMainFrames == 0 ||
               g_glassMainMaxAlpha < 200;
    // Verifica frame reale: cattura locale client (mai salvata),
    // sidebar deve contenere testo/icone scuri; grigio uniforme =
    // regressione 4.1.0. Solo se finestra in primo piano/visibile.
    if (!bad && GetForegroundWindow() == g_hwnd && IsWindowVisible(g_hwnd) &&
        !IsIconic(g_hwnd)) {
      RECT client = ClientRect(g_hwnd);
      fbzen::Layout z = ZenLayout();
      int sw = std::max(1, z.sidebar.right), sh = std::max(1, (int)client.bottom);
      POINT origin{0, 0};
      ClientToScreen(g_hwnd, &origin);
      HDC screen = GetDC(nullptr);
      HDC mem = screen ? CreateCompatibleDC(screen) : nullptr;
      uint8_t* bits = nullptr;
      HBITMAP bmp = mem ? MakeDib32(screen, sw, sh, &bits) : nullptr;
      if (screen && mem && bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        if (BitBlt(mem, 0, 0, sw, sh, screen, origin.x, origin.y, SRCCOPY)) {
          GdiFlush();
          long long samples = 0, dark = 0;
          for (int y = 0; y < sh; y += 3)
            for (int x = 0; x < sw; x += 3) {
              const uint8_t* px = bits + ((size_t)y * sw + x) * 4;
              int lum = (px[2] * 299 + px[1] * 587 + px[0] * 114) / 1000;
              ++samples;
              if (lum < 110) ++dark;
            }
          LogLine("LiquidGlass watchdog frame sidebar dark=" +
                  std::to_string(dark) + "/" + std::to_string(samples));
          if (samples > 0 && dark * 1000 < samples) bad = true;  // <0.1%
        }
        SelectObject(mem, old);
      }
      if (bmp) DeleteObject(bmp);
      if (mem) DeleteDC(mem);
      if (screen) ReleaseDC(nullptr, screen);
    }
    if (bad) {
      NativeRelaunchOpaque("frame glass non verificato");
    } else {
      LogLine("LiquidGlass watchdog: frame verificato, vero glass attivo");
    }
  } else if (id == TIMER_TOOLTIP) {
    KillTimer(g_hwnd, TIMER_TOOLTIP);
    ShowTooltipNow();
  } else if (id == TIMER_ANIM) {
    int64_t now = TickMs();
    double dt = fbperf::AnimDeltaSeconds(now - g_lastAnimTick);
    g_lastAnimTick = now;
    auto approach = [&](double& v, double target, double speed) {
      v = fbperf::Approach(v, target, speed, dt);
    };
    double prevPanel = g_panelAnim, prevMenu = g_menuAnim;
    double prevCustomize = g_customizeAnim, prevModal = g_modalAnim;
    double prevToast = g_toastAnim;
    g_panelAnim = fbperf::AnimStep(g_panelAnim, g_panel == PanelKind::None ? 0 : 1, fbperf::kAnimSlowSeconds, dt);
    if (g_panel == PanelKind::None && g_panelAnim <= 0.001)
      g_panelShown = PanelKind::None;
    g_menuAnim = fbperf::AnimStep(g_menuAnim, g_menuOpen ? 1 : 0, fbperf::kAnimSeconds, dt);
    g_customizeAnim = fbperf::AnimStep(g_customizeAnim, g_customizeOpen ? 1 : 0, fbperf::kAnimSeconds, dt);
    g_modalAnim = fbperf::AnimStep(g_modalAnim, g_modalOpen ? 1 : 0, fbperf::kAnimSeconds, dt);
    g_toastAnim = fbperf::AnimStep(g_toastAnim, g_toastOpen ? 1 : 0, fbperf::kAnimSlowSeconds, dt);
    g_findAnim = fbperf::AnimStep(g_findAnim, g_findOpen ? 1 : 0, fbperf::kAnimFastSeconds, dt);
    g_tabMenuAnim = fbperf::AnimStep(g_tabMenuAnim, g_tabMenuOpen ? 1 : 0, fbperf::kAnimFastSeconds, dt);
    g_contentAnim = fbperf::AnimStep(g_contentAnim, 1, fbperf::kAnimSlowSeconds, dt);
    g_hoverAnim = fbperf::AnimStep(g_hoverAnim, 1, fbperf::kAnimFastSeconds, dt);
    if (g_sidebarWidthAnim > 0) {
      g_sidebarAnimT = fbperf::AnimStep(g_sidebarAnimT, 1, fbperf::kAnimSlowSeconds, dt);
      double e = EaseSpring(g_sidebarAnimT);
      g_sidebarWidthAnim = g_sidebarWidthFrom +
          (g_sidebarWidthTarget - g_sidebarWidthFrom) * e;
      if (g_sidebarAnimT >= 0.999) g_sidebarWidthAnim = -1;
      // Regione overlay e controlli nativi seguono OGNI frame:
      // prima restavano alla geometria espansa (ghost rettangolo,
      // ricerca tagliata, pagina apparentemente sovrapposta).
      NativeLayoutOverlay();
      LayoutControls();
      LayoutTabs();
      InvalidateMain();
      InvalidateOverlay();
    }
    LayoutTabRects();
    for (auto& t : g_uiTabs) {
      double diff = t.targetW - t.animW;
      t.animW += diff * std::min(1.0, dt * 14);
      if (std::fabs(diff) < 0.6) t.animW = t.targetW;
    }
    FinishClosingTabs();
    // Tick mirato: layout overlay/controlli solo se un elemento
    // overlay sta davvero animando; repaint solo delle aree mosse
    // (vecchia+nuova, vedi InvalidateOverlayAnimAreas).
    bool overlayAnim =
        (g_panelAnim > 0.001 && g_panelAnim < 0.999) ||
        g_panel != g_panelShown ||
        (g_menuOpen && g_menuAnim < 0.999) ||
        (!g_menuOpen && g_menuAnim > 0.001) ||
        (g_customizeOpen && g_customizeAnim < 0.999) ||
        (!g_customizeOpen && g_customizeAnim > 0.001) ||
        (g_modalOpen && g_modalAnim < 0.999) ||
        (!g_modalOpen && g_modalAnim > 0.001) ||
        (g_toastOpen && g_toastAnim < 0.999) ||
        (!g_toastOpen && g_toastAnim > 0.001) ||
        (g_findOpen && g_findAnim < 0.999) ||
        (!g_findOpen && g_findAnim > 0.001) ||
        (g_tabMenuOpen && g_tabMenuAnim < 0.999) ||
        (!g_tabMenuOpen && g_tabMenuAnim > 0.001);
    // 3.4.2: anche il tick che COMPLETA l'apertura (anim -> 1) deve
    // fare layout+invalidate. Prima overlayAnim diventava false e
    // overlayFinished guardava solo la chiusura: la regione overlay
    // restava alla reveal del tick precedente e la fascia finale del
    // menu (bordo/ombra/fondo) non veniva mai esposta ne' ridipinta,
    // lasciando un rettangolo fantasma con i pixel vecchi sotto.
    if (g_menuOpen && prevMenu < 0.999 && g_menuAnim >= 0.999 && g_menuOpenStartUs) {
      char buf[128]; snprintf(buf,sizeof(buf),"Perf: apertura menu %.1f ms",(PerfNowUs()-g_menuOpenStartUs)/1000.0); LogLine(buf); g_menuOpenStartUs=0;
    }
    if (g_panel != PanelKind::None && prevPanel < 0.999 && g_panelAnim >= 0.999 && g_panelOpenStartUs) {
      char buf[128]; snprintf(buf,sizeof(buf),"Perf: apertura pannello %.1f ms",(PerfNowUs()-g_panelOpenStartUs)/1000.0); LogLine(buf); g_panelOpenStartUs=0;
    }
    bool overlayFinished =
        (prevPanel > 0.001 && g_panelAnim <= 0.001) ||
        (prevMenu > 0.001 && g_menuAnim <= 0.001) ||
        (prevCustomize > 0.001 && g_customizeAnim <= 0.001) ||
        (prevModal > 0.001 && g_modalAnim <= 0.001) ||
        (prevToast > 0.001 && g_toastAnim <= 0.001) ||
        (prevPanel < 0.999 && g_panelAnim >= 0.999) ||
        (prevMenu < 0.999 && g_menuAnim >= 0.999) ||
        (prevCustomize < 0.999 && g_customizeAnim >= 0.999) ||
        (prevModal < 0.999 && g_modalAnim >= 0.999) ||
        (prevToast < 0.999 && g_toastAnim >= 0.999);
    if (overlayAnim || overlayFinished) {
      NativeLayoutOverlay();
      LayoutControls();  // signature: no-op se nulla cambia
      InvalidateOverlayAnimAreas();
    } else if (g_contentAnim < 0.999) {
      InvalidateOverlay();
    }
    if (!g_hoverId.empty() && g_hoverAnim < 0.999) {
      RECT hr = g_hoverRect;
      InflateRect(&hr, S(8), S(8));
      if (g_hoverOverlay) InvalidateOverlayRect(hr);
      else InvalidateMainRect(hr);
    }
    // Chrome solo se si muove lei (3.5.12): menu/pannelli/hover hanno
    // invalidazioni mirate; prima repaint chrome intera a ogni tick.
    bool tabMoving = false;
    for (auto& t : g_uiTabs)
      if (t.closing || std::fabs(t.animW - t.targetW) > 0.5)
        tabMoving = true;
    UiTab* activeTab = ActiveTab();
    bool popActive = now < g_starPopUntil || now < g_shieldPopUntil;
    if (fbperf::ChromeAnimRepaint(
            tabMoving, activeTab && activeTab->loading, popActive)) {
      // Solo viewport schede + caption/barra caricamento, mai sidebar
      // intera a ogni tick.
      fbzen::Layout z = ZenLayout();
      InvalidateMainRect(ToRect(z.tabsViewport));
      InvalidateMainRect(ToRect(z.caption));
      RECT content = ToRect(z.content);
      InvalidateMainRect(RECT{content.left, content.top - S(12),
                              content.right, content.top - S(4)});
      if (popActive) {
        ToolbarGeom tg = GetToolbarGeom();
        InvalidateMainRect(tg.omni);
        InvalidateMainRect(tg.shield);
      }
    }
    EnsureAnimTimer();
  }
}

// ------------------------------------------------------------ finestra main
LRESULT NativeWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                      bool& handled) {
  using namespace nativeui;
  handled = true;
  switch (msg) {
    case WM_NCCALCSIZE: {
      // Titlebar integrata: tutta la finestra e' client area.
      if (wParam == TRUE && IsZoomed(hwnd) && !g_fullscreen) {
        NCCALCSIZE_PARAMS* params = (NCCALCSIZE_PARAMS*)lParam;
        int frame = GetSystemMetrics(SM_CXSIZEFRAME) +
                    GetSystemMetrics(SM_CXPADDEDBORDER);
        params->rgrc[0].left += frame;
        params->rgrc[0].right -= frame;
        params->rgrc[0].bottom -= frame;
        // In alto niente inset: schede a filo come Chrome massimizzato.
      }
      return 0;
    }
    case WM_NCHITTEST: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      RECT wr{};
      GetWindowRect(hwnd, &wr);
      if (g_fullscreen) return HTCLIENT;
      int border = S(8);
      bool left = p.x < wr.left + border;
      bool right = p.x >= wr.right - border;
      bool top = p.y < wr.top + border;
      bool bottom = p.y >= wr.bottom - border;
      if (!IsZoomed(hwnd)) {
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (bottom) return HTBOTTOM;
        if (top && p.y < wr.top + S(4)) return HTTOP;
      }
      POINT client = p;
      ScreenToClient(hwnd, &client);
      RECT c = ClientRect(hwnd);
      fbzen::Layout z = ZenLayout();
      if (client.y < TabStripH() && client.x >= z.sidebar.right) {
        if (client.x >= c.right - CaptionButtonW()) return HTCLOSE;
        if (client.x >= c.right - CaptionButtonW()*2) return HTMAXBUTTON;
        if (client.x >= c.right - CaptionButtonW()*3) return HTMINBUTTON;
        return HTCAPTION;  // drag dalla striscia sopra la card
      }
      // Sidebar tutta interattiva; header vuoto sopra i controlli
      // resta drag (solo fascia alta senza hit).
      if (client.x < z.sidebar.right && client.y < S(8))
        return HTCAPTION;
      return HTCLIENT;
    }
    case WM_NCLBUTTONDOWN: {
      // Pulsanti caption gestiti esplicitamente (3.0.2): con titlebar
      // custom + WM_NCCALCSIZE a client intero, affidarsi solo a
      // DefWindowProc rendeva massimizza/ripristina inaffidabile.
      // 3.0.7: mai azione al mouse-down. Cattura mouse e azione solo
      // al mouse-up sopra lo stesso pulsante; trascinare fuori annulla.
      // Cosi' la finestra non sparisce sotto il dito e il click non
      // passa all'app sotto (chiudeva anche quella).
      int hit = (int)wParam;
      int button = hit == HTMINBUTTON ? 1 : hit == HTMAXBUTTON ? 2
                   : hit == HTCLOSE  ? 3
                                     : 0;
      if (button) {
        g_captionPressed = button;
        g_captionPressInside = true;
        g_captionHover = button;
        SetCapture(hwnd);
        InvalidateCaption();
        return 0;
      }
      handled = false;  // HTCAPTION/bordi: drag e resize di sistema
      return 0;
    }
    case WM_NCLBUTTONUP: {
      if (g_captionPressed) {
        POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        int button = g_captionPressed;
        bool activate =
            CaptionButtonAtScreenPoint(hwnd, screen) == button;
        CancelCaptionPress(hwnd, true);
        if (activate) ActivateCaptionButton(hwnd, button);
        return 0;  // mouse-up consumato: niente click-through
      }
      handled = false;
      return 0;
    }
    case WM_NCLBUTTONDBLCLK: {
      int hit = (int)wParam;
      if (hit == HTMINBUTTON || hit == HTMAXBUTTON || hit == HTCLOSE)
        return 0;  // niente azione extra su doppio click pulsante
      if (hit == HTCAPTION) {
        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        return 0;
      }
      handled = false;
      return 0;
    }
    case WM_NCMOUSEMOVE: {
      if (g_captionPressed) {
        POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        UpdateCaptionPress(hwnd, screen);
        return 0;
      }
      int hit = (int)wParam;
      int hover = hit == HTMINBUTTON ? 1 : hit == HTMAXBUTTON ? 2
                  : hit == HTCLOSE  ? 3
                                    : 0;
      if (hover != g_captionHover) {
        g_captionHover = hover;
        InvalidateCaption();
      }
      handled = false;  // snap layout Windows 11 sul pulsante massimizza
      return 0;
    }
    case WM_NCMOUSELEAVE:
      if (g_captionPressed) {
        g_captionPressInside = false;
        g_captionHover = 0;
        InvalidateCaption();
        return 0;
      }
      if (g_captionHover) {
        g_captionHover = 0;
        InvalidateCaption();
      }
      handled = false;
      return 0;
    case WM_CAPTURECHANGED:
      // Cattura persa senza mouse-up nostro: annulla, nessuna azione.
      // Nel mouse-up normale lo stato e' gia' azzerato prima di
      // ReleaseCapture, quindi qui non si annulla un click valido.
      if (g_captionPressed) CancelCaptionPress(hwnd, false);
      return 0;
    case WM_CANCELMODE:
      if (g_captionPressed) CancelCaptionPress(hwnd, true);
      handled = false;
      return 0;
    case WM_NCACTIVATE:
      return TRUE;  // niente ridisegno titlebar di sistema
    case WM_ACTIVATE:
      InvalidateMain();
      if (LOWORD(wParam) != WA_INACTIVE && !NativeControlHasFocus())
        RestoreWebFocus(false);
      handled = false;
      return 0;
    case WM_SETFOCUS:
      // Focus alla cornice nativa ma scheda web attiva e nessun
      // campo/menu aperto: inoltra subito alla pagina/player.
      RestoreWebFocus(false);
      return 0;
    case WM_APP_FOCUS_EDIT:
      RetryFocusEdit((HWND)lParam, wParam != 0);
      return 0;
    case WM_PAINT: {
      static bool firstMainPaint = true;
      if (g_paintDepth > 0) { ValidateRect(hwnd, nullptr); return 0; }
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      ++g_paintDepth;
      PaintMain(dc, ps.rcPaint);
      --g_paintDepth;
      EndPaint(hwnd, &ps);
      if (firstMainPaint) {
        firstMainPaint = false;
        PerfMark("primo paint finestra principale");
      }
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_MOUSEMOVE: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      g_mouse = p;
      if (g_captionPressed) {
        POINT screen = p;
        ClientToScreen(hwnd, &screen);
        UpdateCaptionPress(hwnd, screen);
        return 0;
      }
      if (g_captionHover) {
        g_captionHover = 0;
        InvalidateCaption();
      }
      if (!g_mouseInMain) {
        g_mouseInMain = true;
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
      }
      UpdateHover(p, false);
      return 0;
    }
    case WM_MOUSELEAVE: {
      g_mouseInMain = false;
      g_pressedId.clear();
      g_hoverId.clear();
      HideTooltip();
      RECT r = g_hoverRect;
      InflateRect(&r, S(6), S(6));
      InvalidateMainRect(r);
      g_hoverRect = RECT{};
      return 0;
    }
    case WM_LBUTTONDOWN: {
      PerfScope perf("click chrome");
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      EnsureMainHits();
      const Hit* hit = FindHit(g_mainHits, p);
      bool editHit = hit && hit->id == "focus-address";
      if (!editHit) {
        g_focusIntentEdit = nullptr;
        SetFocus(hwnd);
      }
      if (hit) {
        Hit copy = *hit;
        g_pressedId = copy.id; g_pressedRect = copy.r;
        RECT pr = copy.r; InflateRect(&pr, S(6), S(6));
        InvalidateMainRect(pr);
        LogLine("UI click chrome id=" + copy.id);
        try { HandleHit(copy, false); }
        catch (const std::exception& e) {
          LogLine(std::string("UI: eccezione click chrome ") + copy.id +
                  ": " + e.what());
        } catch (...) {
          LogLine("UI: eccezione sconosciuta click chrome " + copy.id);
        }
      } else if (g_tabMenuOpen) {
        SetTabMenu(false);
      } else if (g_menuOpen) {
        SetMenu(false);
      } else if (g_panel != PanelKind::None) {
        ClosePanels();
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (!g_pressedId.empty()) {
        g_pressedId.clear(); RECT pr=g_pressedRect; InflateRect(&pr,S(6),S(6)); InvalidateMainRect(pr); InvalidateOverlayRect(pr);
      }
      if (g_captionPressed) {
        POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(hwnd, &screen);
        int button = g_captionPressed;
        bool activate =
            CaptionButtonAtScreenPoint(hwnd, screen) == button;
        CancelCaptionPress(hwnd, true);
        if (activate) ActivateCaptionButton(hwnd, button);
        return 0;  // mouse-up consumato: niente click-through sotto
      }
      return 0;
    }
    case WM_RBUTTONDOWN: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      EnsureMainHits();
      const Hit* hit = FindHit(g_mainHits, p);
      if (hit && hit->id == "tab") {
        SetTabMenu(true, hit->data, p);
        return 0;
      }
      handled = false;
      return 0;
    }
    case WM_MBUTTONDOWN: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      EnsureMainHits();
      const Hit* hit = FindHit(g_mainHits, p);
      if (hit && hit->id == "tab") CloseUiTab(hit->data);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ScreenToClient(hwnd, &p);
      {
        fbzen::Layout z = ZenLayout();
        RECT viewport = ToRect(z.tabsViewport);
        if (RectContains(viewport, p)) {
          int delta = GET_WHEEL_DELTA_WPARAM(wParam);
          int count = 0;
          for (auto& t : g_uiTabs) if (!t.closing) ++count;
          g_tabScroll = fbzen::ClampTabScroll(
              (int)std::lround(g_tabScroll) + (delta > 0 ? -S(72) : S(72)),
              count, z, Dpi());
          InvalidateMainRect(viewport);
          return 0;
        }
      }
      handled = false;
      return 0;
    }
    case WM_KEYDOWN: {
      bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
      bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
      if (wParam == VK_F11) {
        UiTab* t = ActiveTab();
        if (t && t->kind == TabKind::Web && t->backendCreated) {
          auto bt = FindTab(t->id);
          if (bt && bt->web)
            bt->web->ExecuteScript(
                g_fullscreen
                    ? L"if(document.fullscreenElement)document.exitFullscreen();"
                    : L"document.documentElement.requestFullscreen();",
                nullptr);
        }
        return 0;
      }
      if (HandleShortcutKey(wParam, ctrl, shift)) return 0;
      handled = false;
      return 0;
    }
    case WM_COMMAND: {
      int id = LOWORD(wParam);
      if (HIWORD(wParam) == CBN_SELCHANGE) HandleComboChange(id);
      return 0;
    }
    case WM_CTLCOLOREDIT: {
      HDC dc = (HDC)wParam;
      SetBkMode(dc, OPAQUE);
      SetTextColor(dc, g_pal.text);
      // Fix barra nera: stesso colore centrale della pillola glass,
      // focus cambia solo il bordo, mai il bg EDIT.
      COLORREF bg = LiquidEditColor(g_pal.pill);
      SetBkColor(dc, bg);
      return (LRESULT)BrushC(bg);
    }
    case WM_APP_REFRESH_CONTROLS:
      LogLine("Fase controlli: refresh differito inizio");
      RefreshComboItems();
      SyncCombos();
      LogLine("Fase controlli: refresh differito fine");
      return 0;
    case WM_APP_LAYOUT:
      // Layout differito dalla guardia anti-ricorsione: eseguito
      // fuori dal rientro sincrono, una sola volta in coda.
      LayoutControls();
      NativeLayoutOverlay();
      LayoutTabs();
      InvalidateMain();
      return 0;
    case WM_SIZE:
      if (g_layoutControlsGuard.depth > 0 ||
          g_layoutOverlayGuard.depth > 0) {
        // WM_SIZE rientrato durante un layout: mai layout sincrono
        // ricorsivo, differisci in coda messaggi (4.2.1).
        g_layoutControlsGuard.pending = true;
        g_layoutOverlayGuard.pending = true;
        LogLayoutGuardOnce("WM_SIZE");
        PostMessageW(hwnd, WM_APP_LAYOUT, 0, 0);
        return 0;
      }
      EnsureMainHits();
      LayoutControls();
      NativeLayoutOverlay();
      InvalidateMain();
      handled = false;  // LayoutTabs nel WndProc principale
      return 0;
    case WM_DPICHANGED:
      NativeInvalidateDpiCache();
      ClearFonts();
      for (HWND h : g_allControls)
        SendMessageW(h, WM_SETFONT,
                     (WPARAM)(h == g_addressEdit || h == g_ntSearchEdit
                                  ? EditBarFont()
                                  : Font(14)),
                     TRUE);
      for (HWND h : g_comboControls) ConfigureCombo(h);
      for (HWND h : {g_addressEdit, g_ntSearchEdit, g_homepageEdit,
                     g_whitelistEdit, g_modalNameEdit, g_modalUrlEdit,
                     g_findEdit, g_customSearchEdit, g_extStoreEdit,
                     g_extSearchEdit, g_modalExtraEdit, g_modalPasswordEdit,
                     g_modalConfirmEdit, g_modalNewPasswordEdit})
        SetEditMargins(h);
      RefreshAllEditControls();
      EnsureMainHits();
      LayoutControls();
      NativeLayoutOverlay();
      handled = false;
      return 0;
    case WM_SETTINGCHANGE:
      NativeThemeChanged();
      handled = false;
      return 0;
    case WM_APP_FAVICON: {
      FaviconDone* done = (FaviconDone*)lParam;
      if (done) {
        g_faviconPending.erase(done->url);
        auto old = g_faviconCache.find(done->url);
        if (old != g_faviconCache.end() && old->second)
          DeleteObject(old->second);
        g_faviconCache[done->url] = done->bmp;
        delete done;
        InvalidateMain();
        if (g_panelShown == PanelKind::Extensions) InvalidateOverlay();
      }
      return 0;
    }
    case WM_CLOSE:
      FlushSaveData();
      handled = false;
      return 0;
    default:
      handled = false;
      return 0;
  }
}
