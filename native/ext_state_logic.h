#pragma once
#include <string>
namespace fbextstate {
// Manifest paths are relative to extension root. Normalize common
// declarations: /popup.html, ./popup.html, popup\popup.html.
inline std::string NormalizeManifestPath(std::string path) {
  for (char& c : path) if (c == '\\') c = '/';
  while (path.rfind("./", 0) == 0) path.erase(0, 2);
  while (!path.empty() && path.front() == '/') path.erase(path.begin());
  return path;
}
// Re-enable only an extension the user did not explicitly disable,
// and only once per browser session/profile/id.
inline bool ShouldReenable(bool inProfile, bool enabled,
                           bool desiredEnabled, bool alreadyTried) {
  return inProfile && !enabled && desiredEnabled && !alreadyTried;
}
// WebView2 removes an unpacked extension if its folder content changes
// or profile registration is lost. Metadata + intact folder can repair
// it by AddBrowserExtension again, once per session/profile/id.
inline bool ShouldRepairMissing(bool inProfile, bool desiredEnabled,
                                bool folderHasManifest, bool alreadyTried) {
  return !inProfile && desiredEnabled && folderHasManifest && !alreadyTried;
}
}  // namespace fbextstate
