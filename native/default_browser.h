#pragma once
// Registrazione FraBrowser come browser predefinito candidato (3.5.3).
// Solo HKCU (per-utente, niente admin): ProgId FraBrowserHTML,
// Capabilities con http/https/.html/.htm, RegisteredApplications,
// StartMenuInternet, OpenWithProgids, App Paths.
// Windows 10/11 NON lascia a un'app impostarsi da sola come
// predefinita (UserChoice e' protetto da hash): qui registriamo la
// candidatura e apriamo la pagina Impostazioni Windows dove l'utente
// conferma con "Imposta predefinito". Niente trucchi sull'hash.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include "default_browser_logic.h"

namespace fbdefault {
inline const wchar_t* kProgId = L"FraBrowserHTML";
inline const wchar_t* kAppName = L"FraBrowser";
inline const wchar_t* kCapabilitiesPath =
    L"Software\\Clients\\StartMenuInternet\\FraBrowser\\Capabilities";

inline bool SetRegStr(const std::wstring& sub, const wchar_t* name,
                      const std::wstring& value) {
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, nullptr, 0,
                      KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    return false;
  LONG r = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE*)value.c_str(),
                          (DWORD)((value.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
  return r == ERROR_SUCCESS;
}
inline std::wstring GetRegStr(const std::wstring& sub, const wchar_t* name) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, KEY_QUERY_VALUE,
                    &key) != ERROR_SUCCESS)
    return std::wstring();
  wchar_t buf[8192] = {};
  DWORD bytes = sizeof(buf);
  DWORD type = 0;
  LONG r = RegQueryValueExW(key, name, nullptr, &type, (BYTE*)buf, &bytes);
  RegCloseKey(key);
  if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
    return std::wstring();
  buf[8191] = L'\0';
  return std::wstring(buf);
}
inline void NotifyAssocChanged() {
  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

// Registra/aggiorna la candidatura puntando a exePath (segue update e
// spostamenti portable, come i collegamenti Start/Desktop).
inline bool RegisterDefaultBrowser(const std::wstring& exePath) {
  if (exePath.empty()) return false;
  const std::wstring icon = fblogic::IconValueW(exePath);
  const std::wstring openCmd = fblogic::OpenCommandW(exePath);
  bool ok = true;
  auto set = [&](const std::wstring& sub, const wchar_t* name,
                 const std::wstring& value) {
    ok = SetRegStr(sub, name, value) && ok;
  };
  // ProgId: cosa Windows esegue per http/https/.html/.htm.
  const std::wstring progId = std::wstring(L"Software\\Classes\\") + kProgId;
  set(progId, nullptr, L"FraBrowser HTML Document");
  set(progId + L"\\DefaultIcon", nullptr, icon);
  set(progId + L"\\shell\\open\\command", nullptr, openCmd);
  set(progId + L"\\Application", L"ApplicationName", kAppName);
  set(progId + L"\\Application", L"ApplicationDescription",
      L"Browser leggero basato su Microsoft Edge WebView2");
  set(progId + L"\\Application", L"ApplicationIcon", icon);
  set(progId + L"\\Application", L"AppUserModelId", L"FraBrowser");
  // Client StartMenuInternet + Capabilities (pagina App predefinite).
  const std::wstring client =
      L"Software\\Clients\\StartMenuInternet\\FraBrowser";
  set(client, nullptr, kAppName);
  set(client + L"\\DefaultIcon", nullptr, icon);
  set(client + L"\\shell\\open\\command", nullptr,
      fblogic::QuotePathW(exePath));
  const std::wstring caps = kCapabilitiesPath;
  set(caps, L"ApplicationName", kAppName);
  set(caps, L"ApplicationDescription",
      L"Browser leggero basato su Microsoft Edge WebView2");
  set(caps, L"ApplicationIcon", icon);
  set(caps + L"\\StartMenu", L"StartMenuInternet", kAppName);
  set(caps + L"\\FileAssociations", L".htm", kProgId);
  set(caps + L"\\FileAssociations", L".html", kProgId);
  set(caps + L"\\URLAssociations", L"http", kProgId);
  set(caps + L"\\URLAssociations", L"https", kProgId);
  set(caps + L"\\MIMEAssociations", L"text/html", kProgId);
  set(L"Software\\RegisteredApplications", kAppName, caps);
  // "Apri con" per file HTML e percorso app.
  set(L"Software\\Classes\\.htm\\OpenWithProgids", kProgId, L"");
  set(L"Software\\Classes\\.html\\OpenWithProgids", kProgId, L"");
  const std::wstring appExe =
      L"Software\\Classes\\Applications\\FraBrowser.exe";
  set(appExe + L"\\shell\\open\\command", nullptr, openCmd);
  set(appExe + L"\\SupportedTypes", L".htm", L"");
  set(appExe + L"\\SupportedTypes", L".html", L"");
  const std::wstring appPaths =
      L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\"
      L"FraBrowser.exe";
  set(appPaths, nullptr, exePath);
  std::wstring dir = exePath;
  size_t slash = dir.find_last_of(L"\\/");
  if (slash != std::wstring::npos) dir = dir.substr(0, slash);
  set(appPaths, L"Path", dir);
  NotifyAssocChanged();
  return ok;
}

// Pulizia disinstallazione: rimuove solo le chiavi/valori nostri.
// UserChoice NON si tocca (lo gestisce Windows: se FraBrowser era il
// predefinito, Windows ricade sul browser successivo).
inline void UnregisterDefaultBrowser() {
  RegDeleteTreeW(HKEY_CURRENT_USER,
                 (std::wstring(L"Software\\Classes\\") + kProgId).c_str());
  RegDeleteTreeW(HKEY_CURRENT_USER,
                 L"Software\\Clients\\StartMenuInternet\\FraBrowser");
  RegDeleteTreeW(HKEY_CURRENT_USER,
                 L"Software\\Classes\\Applications\\FraBrowser.exe");
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", 0,
                    KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
    RegDeleteValueW(key, kAppName);
    RegCloseKey(key);
  }
  const wchar_t* exts[] = {L".htm", L".html"};
  for (const wchar_t* ext : exts) {
    std::wstring sub =
        std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids";
    if (RegOpenKeyExW(HKEY_CURRENT_USER, sub.c_str(), 0, KEY_SET_VALUE,
                      &key) == ERROR_SUCCESS) {
      RegDeleteValueW(key, kProgId);
      RegCloseKey(key);
    }
  }
  // App Paths solo se punta davvero a un FraBrowser.exe.
  std::wstring appPath = GetRegStr(
      L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\"
      L"FraBrowser.exe",
      nullptr);
  if (!appPath.empty() &&
      fblogic::LowerWideAscii(appPath).find(L"frabrowser.exe") !=
          std::wstring::npos)
    RegDeleteTreeW(HKEY_CURRENT_USER,
                   L"Software\\Microsoft\\Windows\\CurrentVersion\\App "
                   L"Paths\\FraBrowser.exe");
  NotifyAssocChanged();
}

// Stato reale dalle scelte utente Windows (UserChoice, sola lettura).
inline fblogic::DefaultBrowserStatus QueryDefaultStatus() {
  auto urlChoice = [](const wchar_t* scheme) {
    return GetRegStr(std::wstring(L"Software\\Microsoft\\Windows\\Shell\\"
                                  L"Associations\\UrlAssociations\\") +
                         scheme + L"\\UserChoice",
                     L"ProgId");
  };
  auto fileChoice = [](const wchar_t* ext) {
    return GetRegStr(std::wstring(L"Software\\Microsoft\\Windows\\"
                                  L"CurrentVersion\\Explorer\\FileExts\\") +
                         ext + L"\\UserChoice",
                     L"ProgId");
  };
  return fblogic::DecideDefaultStatus(urlChoice(L"https"), urlChoice(L"http"),
                                      fileChoice(L".html"),
                                      fileChoice(L".htm"));
}

// Apre Impostazioni Windows > App predefinite direttamente sulla pagina
// FraBrowser (Win11 aggiornato; su versioni vecchie apre la lista).
inline bool OpenDefaultAppsSettings() {
  HINSTANCE r = ShellExecuteW(
      nullptr, L"open",
      L"ms-settings:defaultapps?registeredAppUser=FraBrowser", nullptr,
      nullptr, SW_SHOWNORMAL);
  if ((INT_PTR)r > 32) return true;
  r = ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps", nullptr,
                    nullptr, SW_SHOWNORMAL);
  return (INT_PTR)r > 32;
}
}  // namespace fbdefault
