// FraBrowser Setup 3.4.11 - wizard moderno Win32, installazione per-utente.
// Niente admin: default %LOCALAPPDATA%\Programs\FraBrowser.
// Dati/cookie in %LOCALAPPDATA%\FraBrowser non vengono toccati in
// installazione/aggiornamento; in disinstallazione si conservano di
// default e si cancellano solo su scelta esplicita.
__attribute__((section(".drectve"), used)) static const char kSubsystemDir[] =
    "/subsystem:windows";
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <shellapi.h>
#include <commctrl.h>
#include <algorithm>
#include <atomic>
#include <string>
#include <thread>
#include <vector>
#include "shortcut_logic.h"
#include "setup_payload.h"  // generato da build.py: exe + LEGGIMI incorporati

namespace {
const wchar_t* kVersion = L"3.4.11";
bool g_italian = true;
const wchar_t* T(const wchar_t* it, const wchar_t* en) {
  return g_italian ? it : en;
}
std::wstring KnownFolder(const KNOWNFOLDERID& id) {
  PWSTR p = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
    std::wstring w = p;
    CoTaskMemFree(p);
    return w;
  }
  return std::wstring();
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
bool EnsureDir(const std::wstring& path) {
  if (path.empty()) return false;
  if (CreateDirectoryW(path.c_str(), nullptr)) return true;
  if (GetLastError() == ERROR_ALREADY_EXISTS) return true;
  size_t pos = path.find_last_of(L"\\/");
  if (pos == std::wstring::npos || pos <= 2) return false;
  return EnsureDir(path.substr(0, pos)) &&
         (CreateDirectoryW(path.c_str(), nullptr) ||
          GetLastError() == ERROR_ALREADY_EXISTS);
}
bool FileExists(const std::wstring& path) {
  DWORD a = GetFileAttributesW(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool WriteBytes(const std::wstring& path, const unsigned char* data,
                size_t size) {
  size_t pos = path.find_last_of(L"\\/");
  if (pos != std::wstring::npos) EnsureDir(path.substr(0, pos));
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  size_t left = size;
  bool ok = true;
  while (left > 0) {
    DWORD chunk = (DWORD)std::min<size_t>(left, 1u << 20);
    DWORD wrote = 0;
    if (!WriteFile(h, data, chunk, &wrote, nullptr) || wrote == 0) {
      ok = false;
      break;
    }
    data += wrote;
    left -= wrote;
  }
  CloseHandle(h);
  return ok;
}
// Sostituzione atomica; se il file e' in uso (FraBrowser aperto durante
// l'aggiornamento) il vecchio exe viene rinominato e il nuovo scritto:
// Windows permette di rinominare un exe in esecuzione.
bool ReplaceFile(const std::wstring& target, const unsigned char* data,
                 size_t size) {
  std::wstring tmp = target + L".setup-tmp";
  if (!WriteBytes(tmp, data, size)) return false;
  if (MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
    return true;
  if (FileExists(target)) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t suffix[64];
    swprintf(suffix, 64, L".old-%04d%02d%02d%02d%02d%02d", st.wYear,
             st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::wstring old = target + suffix;
    if (MoveFileExW(target.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING) &&
        MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
      MoveFileExW(old.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
      return true;
    }
  }
  DeleteFileW(tmp.c_str());
  return false;
}
bool CopySelfTo(const std::wstring& target) {
  wchar_t self[32768] = {};
  DWORD n = GetModuleFileNameW(nullptr, self, 32768);
  if (!n || n >= 32768) return false;
  if (_wcsicmp(self, target.c_str()) == 0) return true;
  HANDLE h = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER size{};
  std::vector<unsigned char> data;
  bool ok = GetFileSizeEx(h, &size) && size.QuadPart > 0 &&
            size.QuadPart < 64 * 1024 * 1024;
  if (ok) {
    data.resize((size_t)size.QuadPart);
    DWORD got = 0;
    ok = ReadFile(h, data.data(), (DWORD)data.size(), &got, nullptr) &&
         got == data.size();
  }
  CloseHandle(h);
  return ok && ReplaceFile(target, data.data(), data.size());
}
bool CreateShortcut(const std::wstring& linkPath, const std::wstring& exe) {
  size_t slash = linkPath.find_last_of(L"\\/");
  if (slash != std::wstring::npos) EnsureDir(linkPath.substr(0, slash));
  IShellLinkW* link = nullptr;
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                              IID_IShellLinkW, (void**)&link)) ||
      !link)
    return false;
  std::wstring dir = exe;
  size_t pos = dir.find_last_of(L"\\/");
  if (pos != std::wstring::npos) dir = dir.substr(0, pos);
  link->SetPath(exe.c_str());
  link->SetWorkingDirectory(dir.c_str());
  link->SetIconLocation(exe.c_str(), 0);
  link->SetDescription(L"FraBrowser");
  IPersistFile* file = nullptr;
  HRESULT hr = link->QueryInterface(IID_IPersistFile, (void**)&file);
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
  if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                              IID_IShellLinkW, (void**)&link)) ||
      !link)
    return false;
  IPersistFile* file = nullptr;
  bool ours = false;
  if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)&file)) &&
      file && SUCCEEDED(file->Load(linkPath.c_str(), STGM_READ))) {
    wchar_t target[32768] = {};
    if (SUCCEEDED(link->GetPath(target, 32768, nullptr, 0)))
      ours = fblogic::IsFraBrowserExePath(WideToUtf8(target));
  }
  if (file) file->Release();
  link->Release();
  return !ours || DeleteFileW(linkPath.c_str()) != FALSE;
}
void SyncShortcut(const KNOWNFOLDERID& folder, bool enabled,
                  const std::wstring& exe) {
  std::wstring dir = KnownFolder(folder);
  if (dir.empty()) return;
  std::wstring link = dir + L"\\FraBrowser.lnk";
  if (enabled)
    CreateShortcut(link, exe);
  else
    RemoveOurShortcut(link);
}
bool RegSetStr(HKEY root, const wchar_t* sub, const wchar_t* name,
               const std::wstring& value) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(root, sub, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                      nullptr) != ERROR_SUCCESS)
    return false;
  LONG r = RegSetValueExW(key, name, 0, REG_SZ,
                          (const BYTE*)value.c_str(),
                          (DWORD)((value.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
  return r == ERROR_SUCCESS;
}
std::wstring RegGetStr(const wchar_t* sub, const wchar_t* name) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, sub, 0, KEY_QUERY_VALUE, &key) !=
      ERROR_SUCCESS)
    return std::wstring();
  wchar_t buf[32768] = {};
  DWORD bytes = sizeof(buf);
  DWORD type = 0;
  LONG r = RegQueryValueExW(key, name, nullptr, &type, (BYTE*)buf, &bytes);
  RegCloseKey(key);
  return r == ERROR_SUCCESS && type == REG_SZ ? std::wstring(buf)
                                              : std::wstring();
}
std::wstring NormalizeInstallDir(std::wstring dir) {
  while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/'))
    dir.pop_back();
  if (dir.empty()) return dir;
  // La cartella finale e' sempre FraBrowser: la disinstallazione non
  // deve mai rischiare di svuotare una cartella generica dell'utente.
  if (!fblogic::EndsWithFraBrowserFolder(WideToUtf8(dir)))
    dir += L"\\FraBrowser";
  return dir;
}
std::wstring DefaultInstallDir() {
  std::wstring existing =
      RegGetStr(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                L"FraBrowser",
                L"InstallLocation");
  if (!existing.empty()) return NormalizeInstallDir(existing);
  std::wstring local = KnownFolder(FOLDERID_LocalAppData);
  return local.empty() ? std::wstring()
                       : local + L"\\Programs\\FraBrowser";
}
bool WriteShortcutPrefs(bool startMenu, bool desktop) {
  std::wstring local = KnownFolder(FOLDERID_LocalAppData);
  if (local.empty()) return false;
  std::string text = fblogic::ShortcutPrefsText(startMenu, desktop);
  return WriteBytes(local + L"\\FraBrowser\\shortcuts.ini",
                    (const unsigned char*)text.data(), text.size());
}
bool DeleteTree(const std::wstring& dir) {
  WIN32_FIND_DATAW fd{};
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return true;
  bool ok = true;
  do {
    std::wstring name = fd.cFileName;
    if (name == L"." || name == L"..") continue;
    std::wstring path = dir + L"\\" + name;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
      ok = DeleteFileW(path.c_str()) && ok;
    } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      ok = DeleteTree(path) && ok;
    } else {
      SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
      ok = DeleteFileW(path.c_str()) && ok;
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return RemoveDirectoryW(dir.c_str()) && ok;
}

// ------------------------------------------------------------ stato wizard
enum Page { kWelcome, kOptions, kInstalling, kFinish, kUninstall, kDone };
HWND g_hwnd = nullptr;
UINT g_dpi = 96;
HICON g_iconBig = nullptr, g_iconSmall = nullptr;
int S(int v) { return MulDiv(v, (int)g_dpi, 96); }
HFONT g_font = nullptr, g_fontBig = nullptr, g_fontSmall = nullptr;
HBRUSH g_bgBrush = nullptr, g_editBrush = nullptr;
Page g_page = kWelcome;
bool g_uninstallMode = false;
bool g_silent = false;
bool g_optStart = true, g_optDesktop = true, g_optLaunch = true;
bool g_keepData = true;
std::wstring g_installDir;
std::wstring g_status;
std::atomic<int> g_progress{0};
bool g_success = false;
bool g_wasRunning = false;

enum {
  IDC_PATH = 101,
  IDC_BROWSE,
  IDC_START,
  IDC_DESKTOP,
  IDC_LAUNCH,
  IDC_KEEPDATA,
  IDC_BACK,
  IDC_NEXT,
  IDC_CANCEL,
  IDC_PROGRESS
};
HWND g_pathEdit = nullptr, g_progressBar = nullptr;
// Bottoni/checkbox CUSTOM disegnati dal parent: i BUTTON nativi con
// WM_CTLCOLORBTN+brush sfondo risultavano mimetizzati/invisibili sul
// tema scuro (screenshot 3.4.8-3.4.10). Niente piu' controlli BUTTON.
struct CustomBtn { RECT r{}; bool visible=false; bool enabled=true; };
CustomBtn g_bBrowse, g_bBack, g_bNext, g_bCancel;
CustomBtn g_cStart, g_cDesktop, g_cLaunch, g_cKeep;
int g_hover=-1, g_pressed=-1, g_focusBtn=IDC_NEXT;
std::wstring NextLabel();


void RecreateFonts() {
  HFONT old[3] = {g_font, g_fontBig, g_fontSmall};
  auto make = [](int px, int weight, const wchar_t* face) {
    return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, face);
  };
  g_font = make(17, FW_NORMAL, L"Segoe UI Variable Text");
  g_fontBig = make(32, FW_SEMIBOLD, L"Segoe UI Variable Display");
  g_fontSmall = make(14, FW_NORMAL, L"Segoe UI Variable Text");
  HWND ctrls[] = {g_pathEdit, g_progressBar};
  for (HWND c : ctrls)
    if (c) SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
  for (HFONT f : old) if (f) DeleteObject(f);
}
void ReloadIcons() {
  HICON oldBig = g_iconBig, oldSmall = g_iconSmall;
  int big = S(56), small = GetSystemMetricsForDpi(SM_CXSMICON, g_dpi);
  g_iconBig = (HICON)LoadImageW(GetModuleHandleW(nullptr),
                                MAKEINTRESOURCEW(1), IMAGE_ICON, big, big,
                                LR_DEFAULTCOLOR);
  g_iconSmall = (HICON)LoadImageW(GetModuleHandleW(nullptr),
                                  MAKEINTRESOURCEW(1), IMAGE_ICON, small,
                                  small, LR_DEFAULTCOLOR);
  if (g_hwnd) {
    if (g_iconBig) SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)g_iconBig);
    if (g_iconSmall) SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_iconSmall);
  }
  if (oldBig) DestroyIcon(oldBig);
  if (oldSmall) DestroyIcon(oldSmall);
}
// Layout ancorato al client reale: footer sempre dentro la finestra,
// a qualsiasi DPI/dimensione. Niente coordinate fisse fuori schermo.
void LayoutControls() {
  if (!g_hwnd) return;
  RECT c{}; GetClientRect(g_hwnd, &c);
  int W=c.right,H=c.bottom,m=S(48),contentW=std::max(S(280),W-2*m);
  int footerH=S(44),footerY=H-S(30)-footerH; // sopra separatore H-S(18)
  int bw=S(128),gap=S(10),cancelX=W-m-S(104),nextX=cancelX-gap-bw,backX=nextX-gap-S(112);
  int browseW=S(116);
  if(g_pathEdit) SetWindowPos(g_pathEdit,HWND_TOP,m,S(268),std::max(S(180),contentW-browseW-gap),S(38),SWP_NOACTIVATE);
  g_bBrowse.r={m+contentW-browseW,S(268),m+contentW,S(306)};
  g_cStart.r={m,S(322),m+contentW,S(352)};
  g_cDesktop.r={m,S(358),m+contentW,S(388)};
  g_cLaunch.r={m,g_page==kFinish?S(252):S(394),m+contentW,(g_page==kFinish?S(252):S(394))+S(30)};
  g_cKeep.r={m,S(252),m+contentW,S(282)};
  if(g_progressBar) SetWindowPos(g_progressBar,HWND_TOP,m,S(258),contentW,S(24),SWP_NOACTIVATE);
  g_bBack.r={backX,footerY,backX+S(112),footerY+footerH};
  g_bNext.r={nextX,footerY,nextX+bw,footerY+footerH};
  g_bCancel.r={cancelX,footerY,cancelX+S(104),footerY+footerH};
  if(g_pathEdit) SendMessageW(g_pathEdit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(S(10),S(10)));
}
HWND MakeControl(const wchar_t* cls, const wchar_t* text, DWORD style, int x,
                 int y, int w, int h, int id) {
  HWND c = CreateWindowExW(0, cls, text, WS_CHILD | style, x, y, w, h, g_hwnd,
                           (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr),
                           nullptr);
  SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
  return c;
}
std::wstring NextLabel(){
 return g_page==kWelcome?T(L"Avanti",L"Next"):g_page==kOptions?T(L"Installa",L"Install"):g_page==kUninstall?T(L"Disinstalla",L"Uninstall"):g_page==kInstalling?T(L"Installazione…",L"Installing…"):T(L"Fine",L"Finish");
}
void ShowPage(Page page) {
  g_page=page; bool options=page==kOptions;
  ShowWindow(g_pathEdit,options?SW_SHOW:SW_HIDE);
  ShowWindow(g_progressBar,page==kInstalling?SW_SHOW:SW_HIDE);
  g_bBrowse.visible=options; g_cStart.visible=options; g_cDesktop.visible=options;
  g_cLaunch.visible=options||page==kFinish; g_cKeep.visible=page==kUninstall;
  g_bBack.visible=options; g_bNext.visible=true;
  g_bCancel.visible=!(page==kFinish||page==kDone||page==kInstalling);
  g_bNext.enabled=page!=kInstalling; g_focusBtn=IDC_NEXT; g_hover=g_pressed=-1;
  LayoutControls(); SetFocus(g_hwnd); InvalidateRect(g_hwnd,nullptr,FALSE);
}
std::wstring PathFromEdit() {
  wchar_t buf[32768] = {};
  GetWindowTextW(g_pathEdit, buf, 32768);
  return NormalizeInstallDir(buf);
}
bool DoInstall(std::wstring& error) {
  auto step = [&](int pct, const wchar_t* it, const wchar_t* en) {
    g_progress = pct;
    g_status = T(it, en);
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP + 1, 0, 0);
  };
  step(5, L"Preparazione cartella…", L"Preparing folder…");
  if (g_installDir.empty() || !EnsureDir(g_installDir)) {
    error = T(L"Impossibile creare la cartella di installazione.",
              L"Could not create the install folder.");
    return false;
  }
  g_wasRunning = FindWindowW(L"FraBrowserWindow", nullptr) != nullptr;
  step(25, L"Installazione di FraBrowser…", L"Installing FraBrowser…");
  const std::wstring exe = g_installDir + L"\\FraBrowser.exe";
  if (!ReplaceFile(exe, kFraBrowserExe, kFraBrowserExeSize)) {
    error = T(L"Impossibile scrivere FraBrowser.exe. Chiudi FraBrowser e "
              L"riprova.",
              L"Could not write FraBrowser.exe. Close FraBrowser and retry.");
    return false;
  }
  step(55, L"File di supporto…", L"Support files…");
  ReplaceFile(g_installDir + L"\\LEGGIMI.txt", kLeggimiTxt, kLeggimiTxtSize);
  CopySelfTo(g_installDir + L"\\Uninstall.exe");
  step(70, L"Collegamenti…", L"Shortcuts…");
  WriteShortcutPrefs(g_optStart, g_optDesktop);
  SyncShortcut(FOLDERID_Programs, g_optStart, exe);
  SyncShortcut(FOLDERID_Desktop, g_optDesktop, exe);
  step(85, L"Registrazione disinstallazione…",
       L"Registering uninstaller…");
  const wchar_t* uninst =
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FraBrowser";
  RegSetStr(HKEY_CURRENT_USER, uninst, L"DisplayName", L"FraBrowser");
  RegSetStr(HKEY_CURRENT_USER, uninst, L"DisplayVersion", kVersion);
  RegSetStr(HKEY_CURRENT_USER, uninst, L"Publisher", L"Valerio");
  RegSetStr(HKEY_CURRENT_USER, uninst, L"InstallLocation", g_installDir);
  RegSetStr(HKEY_CURRENT_USER, uninst, L"DisplayIcon", exe + L",0");
  RegSetStr(HKEY_CURRENT_USER, uninst, L"UninstallString",
            L"\"" + g_installDir + L"\\Uninstall.exe\" /uninstall");
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, uninst, 0, nullptr, 0,
                      KEY_SET_VALUE, nullptr, &key, nullptr) ==
      ERROR_SUCCESS) {
    DWORD one = 1;
    RegSetValueExW(key, L"NoModify", 0, REG_DWORD, (BYTE*)&one, sizeof(one));
    RegSetValueExW(key, L"NoRepair", 0, REG_DWORD, (BYTE*)&one, sizeof(one));
    DWORD kb = (DWORD)(kFraBrowserExeSize / 1024);
    RegSetValueExW(key, L"EstimatedSize", 0, REG_DWORD, (BYTE*)&kb,
                   sizeof(kb));
    RegCloseKey(key);
  }
  step(100, L"Completato.", L"Done.");
  return true;
}
bool DoUninstall(std::wstring& error) {
  if (FindWindowW(L"FraBrowserWindow", nullptr)) {
    error = T(L"Chiudi FraBrowser prima di disinstallarlo.",
              L"Close FraBrowser before uninstalling it.");
    return false;
  }
  std::wstring dir = DefaultInstallDir();
  wchar_t self[32768] = {};
  GetModuleFileNameW(nullptr, self, 32768);
  std::wstring selfPath = self;
  size_t slash = selfPath.find_last_of(L"\\/");
  if (slash != std::wstring::npos &&
      fblogic::EndsWithFraBrowserFolder(WideToUtf8(selfPath.substr(0, slash))))
    dir = selfPath.substr(0, slash);
  SyncShortcut(FOLDERID_Programs, false, L"");
  SyncShortcut(FOLDERID_Desktop, false, L"");
  RegDeleteKeyW(HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                L"FraBrowser");
  // Solo file noti nella cartella FraBrowser: mai svuotare altro.
  const wchar_t* files[] = {L"FraBrowser.exe", L"LEGGIMI.txt",
                            L"FraBrowser.exe.old"};
  for (const wchar_t* f : files) DeleteFileW((dir + L"\\" + f).c_str());
  WIN32_FIND_DATAW fd{};
  HANDLE h = FindFirstFileW((dir + L"\\FraBrowser.exe.old-*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  if (!g_keepData) {
    std::wstring local = KnownFolder(FOLDERID_LocalAppData);
    if (!local.empty()) DeleteTree(local + L"\\FraBrowser");
  }
  // L'uninstaller si cancella da solo dopo la chiusura.
  std::wstring uninstaller = dir + L"\\Uninstall.exe";
  if (_wcsicmp(selfPath.c_str(), uninstaller.c_str()) == 0) {
    std::wstring cmd = L"/c ping 127.0.0.1 -n 2 >nul & del /q \"" +
                       uninstaller + L"\" & rmdir \"" + dir + L"\"";
    ShellExecuteW(nullptr, L"open", L"cmd.exe", cmd.c_str(), nullptr,
                  SW_HIDE);
  } else {
    DeleteFileW(uninstaller.c_str());
    RemoveDirectoryW(dir.c_str());
  }
  return true;
}
void LaunchInstalled() {
  std::wstring exe = g_installDir + L"\\FraBrowser.exe";
  ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr,
                g_installDir.c_str(), SW_SHOWNORMAL);
}
void StartInstallThread() {
  ShowPage(kInstalling);
  std::thread([] {
    std::wstring error;
    g_success = DoInstall(error);
    if (!g_success) g_status = error;
    PostMessageW(g_hwnd, WM_APP + 2, 0, 0);
  }).detach();
}
void DrawTextAt(HDC dc, const wchar_t* text, RECT r, COLORREF color,
                HFONT font, UINT flags = DT_LEFT | DT_TOP | DT_WORDBREAK) {
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, color);
  SelectObject(dc, font);
  DrawTextW(dc, text, -1, &r, flags);
}
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CREATE: {
      RecreateFonts();
      ReloadIcons();
      g_fontBig = CreateFontW(-30, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH, L"Segoe UI Variable Display");
      g_fontSmall = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH, L"Segoe UI Variable Text");
      g_bgBrush = CreateSolidBrush(RGB(0x17, 0x18, 0x1c));
      g_editBrush = CreateSolidBrush(RGB(0x24, 0x26, 0x2b));
      g_pathEdit = MakeControl(L"EDIT", g_installDir.c_str(),
                               WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 48,
                               190, 520, 34, IDC_PATH);
      g_progressBar = MakeControl(PROGRESS_CLASSW, L"", WS_VISIBLE, 48, 250,
                                  642, 22, IDC_PROGRESS);
      SendMessageW(g_progressBar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
      ShowPage(g_uninstallMode ? kUninstall : kWelcome);
      return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
      HDC dc = (HDC)wp;
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, RGB(0xf1, 0xf3, 0xf4));
      return (LRESULT)g_bgBrush;
    }
    case WM_CTLCOLOREDIT: {
      HDC dc = (HDC)wp;
      SetBkColor(dc, RGB(0x24, 0x26, 0x2b));
      SetTextColor(dc, RGB(0xf1, 0xf3, 0xf4));
      return (LRESULT)g_editBrush;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      RECT client;
      GetClientRect(hwnd, &client);
      FillRect(dc, &client, g_bgBrush);
      HBRUSH accent = CreateSolidBrush(RGB(0xf4, 0x5d, 0x22));
      RECT bar{0, 0, client.right, std::max(3, S(6))};
      FillRect(dc, &bar, accent);
      DeleteObject(accent);
      if (g_iconBig)
        DrawIconEx(dc, S(48), S(36), g_iconBig, S(56), S(56), 0, nullptr,
                   DI_NORMAL);
      std::wstring title =
          g_uninstallMode
              ? T(L"Disinstalla FraBrowser", L"Uninstall FraBrowser")
              : T(L"Installa FraBrowser", L"Install FraBrowser");
      DrawTextAt(dc, title.c_str(), RECT{S(122), S(38), client.right - S(48), S(84)},
                 RGB(0xf1, 0xf3, 0xf4), g_fontBig, DT_LEFT | DT_VCENTER);
      std::wstring version = std::wstring(L"Versione ") + kVersion +
                             T(L" · per questo utente, niente admin",
                               L" · per-user, no admin needed");
      DrawTextAt(dc, version.c_str(), RECT{S(124), S(84), client.right - S(48), S(112)},
                 RGB(0x9a, 0xa0, 0xa6), g_fontSmall);
      const wchar_t* body = L"";
      std::wstring dynamic;
      if (g_page == kWelcome)
        body = T(L"Benvenuto. FraBrowser verrà installato per il tuo "
                 L"utente, con collegamento chiamato semplicemente "
                 L"FraBrowser. Dati, cookie e impostazioni esistenti "
                 L"restano intatti, anche aggiornando.",
                 L"Welcome. FraBrowser will be installed for your user, "
                 L"with a shortcut simply named FraBrowser. Existing "
                 L"data, cookies and settings stay intact, even when "
                 L"updating.");
      else if (g_page == kOptions)
        body = T(L"Scegli cartella e collegamenti. La cartella finale "
                 L"sarà sempre FraBrowser.",
                 L"Choose folder and shortcuts. The final folder is "
                 L"always FraBrowser.");
      else if (g_page == kInstalling) {
        dynamic = g_status;
        body = dynamic.c_str();
      } else if (g_page == kFinish)
        body = g_success
                   ? (g_wasRunning
                          ? T(L"Aggiornamento installato. FraBrowser era "
                              L"aperto: chiudilo e riaprilo per usare la "
                              L"nuova versione.",
                              L"Update installed. FraBrowser was open: "
                              L"close and reopen it to use the new "
                              L"version.")
                          : T(L"Installazione completata. Trovi FraBrowser "
                              L"nel menu Start, senza .exe nel nome.",
                              L"Installation complete. Find FraBrowser "
                              L"in the Start menu, with no .exe in the "
                              L"name."))
                   : g_status.c_str();
      else if (g_page == kUninstall)
        body = T(L"Verranno rimossi programma e collegamenti. Di default "
                 L"dati, cookie e impostazioni restano sul PC.",
                 L"The program and shortcuts will be removed. By "
                 L"default data, cookies and settings stay on this PC.");
      else if (g_page == kDone)
        body = g_success
                   ? T(L"Disinstallazione completata.",
                       L"Uninstallation complete.")
                   : g_status.c_str();
      DrawTextAt(dc, body, RECT{S(48), S(132), client.right - S(48), S(232)}, RGB(0xd8, 0xdb, 0xde),
                 g_font);
      if (g_page == kOptions)
        DrawTextAt(dc, T(L"Cartella di installazione", L"Install folder"),
                   RECT{S(48), S(238), client.right - S(48), S(266)}, RGB(0x9a, 0xa0, 0xa6),
                   g_fontSmall);
      {
        HBRUSH sep = CreateSolidBrush(RGB(0x2e, 0x31, 0x38));
        RECT line{S(48), client.bottom - S(18), client.right - S(48),
                  client.bottom - S(17)};
        FillRect(dc, &line, sep);
        DeleteObject(sep);
      }
      auto drawBtn=[&](const CustomBtn& b,int id,const std::wstring& label,bool primary){
        if(!b.visible) return;
        COLORREF fill=!b.enabled?RGB(0x55,0x55,0x55):primary?(g_pressed==id?RGB(0xc9,0x45,0x16):g_hover==id?RGB(0xff,0x6f,0x35):RGB(0xf4,0x5d,0x22)):(g_pressed==id?RGB(0x2b,0x2e,0x35):g_hover==id?RGB(0x45,0x49,0x52):RGB(0x35,0x38,0x40));
        HBRUSH br=CreateSolidBrush(fill); HPEN pen=CreatePen(PS_SOLID,std::max(1,S(1)),g_focusBtn==id?RGB(0xff,0xff,0xff):RGB(0x5a,0x5e,0x66));
        HGDIOBJ ob=SelectObject(dc,br),op=SelectObject(dc,pen);
        RoundRect(dc,b.r.left,b.r.top,b.r.right,b.r.bottom,S(10),S(10));
        SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(br);DeleteObject(pen);
        DrawTextAt(dc,label.c_str(),b.r,RGB(0xff,0xff,0xff),g_font,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
      };
      auto drawCheck=[&](const CustomBtn& b,int id,const wchar_t* label,bool checked){
        if(!b.visible)return; RECT box{b.r.left,b.r.top+S(4),b.r.left+S(22),b.r.top+S(26)};
        HBRUSH br=CreateSolidBrush(checked?RGB(0xf4,0x5d,0x22):RGB(0x24,0x26,0x2b));
        HPEN pen=CreatePen(PS_SOLID,std::max(1,S(1)),g_focusBtn==id?RGB(0xff,0xff,0xff):RGB(0x8a,0x8f,0x98));
        HGDIOBJ ob=SelectObject(dc,br),op=SelectObject(dc,pen); RoundRect(dc,box.left,box.top,box.right,box.bottom,S(5),S(5));
        SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(br);DeleteObject(pen);
        if(checked) DrawTextAt(dc,L"✓",box,RGB(255,255,255),g_fontSmall,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        DrawTextAt(dc,label,RECT{b.r.left+S(34),b.r.top,b.r.right,b.r.bottom},RGB(0xf1,0xf3,0xf4),g_font,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
      };
      drawBtn(g_bBrowse,IDC_BROWSE,T(L"Sfoglia…",L"Browse…"),false);
      drawCheck(g_cStart,IDC_START,T(L"Crea collegamento nel menu Start (FraBrowser, senza .exe)",L"Create Start menu shortcut (FraBrowser, no .exe)"),g_optStart);
      drawCheck(g_cDesktop,IDC_DESKTOP,T(L"Crea collegamento sul Desktop",L"Create Desktop shortcut"),g_optDesktop);
      drawCheck(g_cLaunch,IDC_LAUNCH,T(L"Avvia FraBrowser al termine",L"Launch FraBrowser when finished"),g_optLaunch);
      drawCheck(g_cKeep,IDC_KEEPDATA,T(L"Conserva dati, cookie e impostazioni",L"Keep data, cookies and settings"),g_keepData);
      drawBtn(g_bBack,IDC_BACK,T(L"Indietro",L"Back"),false);
      drawBtn(g_bNext,IDC_NEXT,NextLabel(),true);
      drawBtn(g_bCancel,IDC_CANCEL,T(L"Annulla",L"Cancel"),false);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_SIZE:
      LayoutControls();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_GETMINMAXINFO: {
      auto* mmi = (MINMAXINFO*)lp;
      mmi->ptMinTrackSize.x = S(700);
      mmi->ptMinTrackSize.y = S(560);
      return 0;
    }
    case WM_DPICHANGED: {
      g_dpi = HIWORD(wp) ? HIWORD(wp) : 96;
      RECT* suggested = (RECT*)lp;
      SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                   suggested->right - suggested->left,
                   suggested->bottom - suggested->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      RecreateFonts();
      ReloadIcons();
      LayoutControls();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: {
      POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
      struct Item{int id;CustomBtn* b;}; Item items[]={{IDC_BROWSE,&g_bBrowse},{IDC_START,&g_cStart},{IDC_DESKTOP,&g_cDesktop},{IDC_LAUNCH,&g_cLaunch},{IDC_KEEPDATA,&g_cKeep},{IDC_BACK,&g_bBack},{IDC_NEXT,&g_bNext},{IDC_CANCEL,&g_bCancel}};
      int hit=-1; for(auto&it:items) if(it.b->visible&&it.b->enabled&&PtInRect(&it.b->r,pt)) hit=it.id;
      if(msg==WM_MOUSEMOVE){ if(g_hover!=hit){g_hover=hit;InvalidateRect(hwnd,nullptr,FALSE);} TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,hwnd,0};TrackMouseEvent(&t); }
      else if(msg==WM_LBUTTONDOWN){ if(hit!=-1){g_pressed=hit;g_focusBtn=hit;SetCapture(hwnd);SetFocus(hwnd);InvalidateRect(hwnd,nullptr,FALSE);} }
      else { int was=g_pressed; g_pressed=-1; ReleaseCapture(); InvalidateRect(hwnd,nullptr,FALSE);
        if(was!=-1&&was==hit){ if(was==IDC_START)g_optStart=!g_optStart; else if(was==IDC_DESKTOP)g_optDesktop=!g_optDesktop; else if(was==IDC_LAUNCH)g_optLaunch=!g_optLaunch; else if(was==IDC_KEEPDATA)g_keepData=!g_keepData; else SendMessageW(hwnd,WM_COMMAND,was,0); InvalidateRect(hwnd,nullptr,FALSE);} }
      return 0;
    }
    case WM_MOUSELEAVE: g_hover=-1; InvalidateRect(hwnd,nullptr,FALSE); return 0;
    case WM_KEYDOWN: {
      int ids[]={IDC_BROWSE,IDC_START,IDC_DESKTOP,IDC_LAUNCH,IDC_KEEPDATA,IDC_BACK,IDC_NEXT,IDC_CANCEL};
      auto visible=[&](int id){return id==IDC_BROWSE?g_bBrowse.visible:id==IDC_START?g_cStart.visible:id==IDC_DESKTOP?g_cDesktop.visible:id==IDC_LAUNCH?g_cLaunch.visible:id==IDC_KEEPDATA?g_cKeep.visible:id==IDC_BACK?g_bBack.visible:id==IDC_NEXT?g_bNext.visible&&g_bNext.enabled:g_bCancel.visible;};
      if(wp==VK_TAB){ int cur=0; for(int i=0;i<8;i++)if(ids[i]==g_focusBtn)cur=i; for(int k=1;k<=8;k++){int id=ids[(cur+(GetKeyState(VK_SHIFT)&0x8000?8-k:k))%8]; if(visible(id)){g_focusBtn=id;break;}} InvalidateRect(hwnd,nullptr,FALSE); return 0;}
      if(wp==VK_ESCAPE&&g_bCancel.visible){DestroyWindow(hwnd);return 0;}
      if(wp==VK_RETURN||wp==VK_SPACE){int id=(wp==VK_RETURN&&g_focusBtn==IDC_PATH)?IDC_NEXT:g_focusBtn; if(id==IDC_START)g_optStart=!g_optStart; else if(id==IDC_DESKTOP)g_optDesktop=!g_optDesktop; else if(id==IDC_LAUNCH)g_optLaunch=!g_optLaunch; else if(id==IDC_KEEPDATA)g_keepData=!g_keepData; else if(visible(id))SendMessageW(hwnd,WM_COMMAND,id,0); InvalidateRect(hwnd,nullptr,FALSE); return 0;}
      return 0;
    }
    case WM_COMMAND: {
      int id = LOWORD(wp);
      if (id == IDC_CANCEL) {
        DestroyWindow(hwnd);
      } else if (id == IDC_BACK) {
        ShowPage(kWelcome);
      } else if (id == IDC_BROWSE) {
        wchar_t folder[MAX_PATH] = {};
        BROWSEINFOW bi{};
        bi.hwndOwner = hwnd;
        bi.pszDisplayName = folder;
        bi.lpszTitle = T(L"Scegli la cartella", L"Choose the folder");
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (pidl) {
          wchar_t path[32768] = {};
          if (SHGetPathFromIDListW(pidl, path))
            SetWindowTextW(g_pathEdit, NormalizeInstallDir(path).c_str());
          CoTaskMemFree(pidl);
        }
      } else if (id == IDC_NEXT) {
        if (g_page == kWelcome) {
          ShowPage(kOptions);
        } else if (g_page == kOptions) {
          g_installDir = PathFromEdit();

          if (g_installDir.empty()) {
            MessageBoxW(hwnd,
                        T(L"Scegli una cartella valida.",
                          L"Choose a valid folder."),
                        L"FraBrowser Setup", MB_ICONWARNING);
          } else {
            StartInstallThread();
          }
        } else if (g_page == kUninstall) {

          std::wstring error;
          g_success = DoUninstall(error);
          g_status = error;
          ShowPage(kDone);
        } else if (g_page == kFinish) {
          bool launch = g_optLaunch;
          if (g_success && launch && !g_wasRunning) LaunchInstalled();
          DestroyWindow(hwnd);
        } else if (g_page == kDone) {
          DestroyWindow(hwnd);
        }
      }
      return 0;
    }
    case WM_APP + 1:
      SendMessageW(g_progressBar, PBM_SETPOS, g_progress.load(), 0);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_APP + 2:
      SendMessageW(g_progressBar, PBM_SETPOS, 100, 0);
      ShowPage(kFinish);
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}
bool HasArg(const wchar_t* cmd, const wchar_t* arg) {
  return cmd && wcsstr(cmd, arg) != nullptr;
}
}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCmd) {
  // PerMonitorV2 anche a runtime (manifest in setup.rc): niente
  // bitmap-stretch sfocato di Windows a DPI > 100%.
  if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
    using SetCtxFn = BOOL(WINAPI*)(HANDLE);
    auto setCtx = (SetCtxFn)GetProcAddress(
        user32, "SetProcessDpiAwarenessContext");
    if (setCtx) setCtx((HANDLE)-4);  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    using GetDpiFn = UINT(WINAPI*)();
    auto getDpi = (GetDpiFn)GetProcAddress(user32, "GetDpiForSystem");
    if (getDpi) g_dpi = getDpi();
  }
  LANGID lang = GetUserDefaultUILanguage();
  g_italian = PRIMARYLANGID(lang) == LANG_ITALIAN;
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS};
  InitCommonControlsEx(&icc);
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  g_installDir = DefaultInstallDir();
  for (int i = 1; i < argc; ++i) {
    std::wstring a = argv[i];
    if (a == L"/uninstall" || a == L"--uninstall") g_uninstallMode = true;
    else if (a == L"/S" || a == L"/silent" || a == L"--silent") g_silent = true;
    else if (a == L"/start=0") g_optStart = false;
    else if (a == L"/desktop=0") g_optDesktop = false;
    else if (a == L"/launch") g_optLaunch = true;
    else if (a.rfind(L"/D=", 0) == 0)
      g_installDir = NormalizeInstallDir(a.substr(3));
  }
  if (argv) LocalFree(argv);
  if (g_silent) {
    std::wstring error;
    bool ok = g_uninstallMode ? DoUninstall(error) : DoInstall(error);
    if (ok && !g_uninstallMode && g_optLaunch && !g_wasRunning)
      LaunchInstalled();
    CoUninitialize();
    return ok ? 0 : 1;
  }
  WNDCLASSW wc{};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = instance;
  wc.lpszClassName = L"FraBrowserSetupWindow";
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hbrBackground = CreateSolidBrush(RGB(0x17, 0x18, 0x1c));
  RegisterClassW(&wc);
  const DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                       WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME |
                       WS_CLIPCHILDREN; // paint genitore non copre controlli
  RECT r{0, 0, S(760), S(560)};
  AdjustWindowRectExForDpi(&r, kStyle, FALSE, 0, g_dpi);
  g_hwnd = CreateWindowExW(
      0, wc.lpszClassName,
      g_uninstallMode ? T(L"Disinstalla FraBrowser", L"Uninstall FraBrowser")
                      : L"FraBrowser Setup",
      kStyle, CW_USEDEFAULT,
      CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr,
      instance, nullptr);
  if (!g_hwnd) return 1;
  ShowWindow(g_hwnd, showCmd);
  UpdateWindow(g_hwnd);
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  CoUninitialize();
  return (int)msg.wParam;
}
