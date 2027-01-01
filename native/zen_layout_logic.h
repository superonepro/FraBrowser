#pragma once
// Geometria pura della shell Zen-like 4.0.2. Una sola fonte per
// paint, hit-test, controlli nativi, overlay e bounds WebView2.
// Nessuna dipendenza Win32: testabile su Linux.
#include <algorithm>
#include <cmath>

namespace fbzen {

struct RectI {
  int left = 0, top = 0, right = 0, bottom = 0;
  int Width() const { return std::max(0, right - left); }
  int Height() const { return std::max(0, bottom - top); }
  bool Empty() const { return Width() <= 0 || Height() <= 0; }
};

inline bool Intersects(const RectI& a, const RectI& b) {
  return a.left < b.right && b.left < a.right && a.top < b.bottom &&
         b.top < a.bottom;
}
inline bool Contains(const RectI& outer, const RectI& inner) {
  return inner.left >= outer.left && inner.top >= outer.top &&
         inner.right <= outer.right && inner.bottom <= outer.bottom;
}

struct Layout {
  RectI client;
  RectI sidebar;
  RectI content;
  RectI caption;       // striscia drag/pulsanti sopra la card
  RectI header;
  RectI nav;
  RectI address;
  RectI bookmarks;     // sezione verticale (puo' essere vuota)
  RectI tabsViewport;
  RectI newTab;
  RectI bottom;        // utility/estensioni in fondo alla sidebar
  bool compact = false;
  bool fullscreen = false;
  int radius = 14;
  int bookmarkRows = 0;
};

inline int Scale(double scale, int v) {
  return std::max(0, (int)std::lround(v * scale));
}

inline Layout Compute(int clientW, int clientH, double scale,
                      bool compactSetting, bool bookmarksBar,
                      int bookmarkCount, bool fullscreen, int sidebarWidthOverride = -1) {
  Layout z;
  clientW = std::max(0, clientW);
  clientH = std::max(0, clientH);
  if (scale <= 0) scale = 1.0;
  z.client = RectI{0, 0, clientW, clientH};
  z.fullscreen = fullscreen;
  z.radius = Scale(scale, 32);
  if (fullscreen) {
    z.content = z.client;
    z.radius = 0;
    return z;
  }

  // Sotto ~860px logici la sidebar estesa mangerebbe la pagina:
  // compatta automatica, senza perdere controlli (icone + menu).
  z.compact = compactSetting || clientW < Scale(scale, 860);
  int sidebarW = Scale(scale, z.compact ? 84 : 292);
  if (sidebarWidthOverride > 0) {
    sidebarW = sidebarWidthOverride;
    // Durante lo slide il layout interno cambia a meta' percorso.
    z.compact = sidebarW < Scale(scale, 180);
  }
  // Finestra piccolissima: lascia sempre almeno 240px logici alla card.
  int minContent = Scale(scale, 240);
  if (clientW - sidebarW - Scale(scale, 20) < minContent)
    sidebarW = std::max(Scale(scale, 56), clientW - minContent - Scale(scale, 20));
  z.sidebar = RectI{0, 0, sidebarW, clientH};

  int gap = Scale(scale, 20);
  int top = Scale(scale, 52);  // caption/drag sopra la card flottante
  z.caption = RectI{sidebarW, 0, clientW, top};
  z.content = RectI{sidebarW + gap, top, std::max(sidebarW + gap, clientW - gap),
                    std::max(top, clientH - gap)};

  int pad = Scale(scale, z.compact ? 14 : 20);
  int innerL = pad;
  int innerR = std::max(innerL, sidebarW - pad);
  z.header = RectI{innerL, Scale(scale, 18), innerR, Scale(scale, 74)};

  if (z.compact) {
    // Navigazione verticale: indietro/avanti/ricarica/home, poi
    // pulsante indirizzo (espande e mette a fuoco), nuova scheda.
    // Compatta 4.3.2: controlli centrati 48-56px, mai blocchi enormi
    // a tutta larghezza; pagina sempre dopo sidebar+gap.
    z.nav = RectI{innerL, Scale(scale, 84), innerR, Scale(scale, 292)};
    z.address = RectI{innerL, Scale(scale, 304), innerR, Scale(scale, 356)};
    z.newTab = RectI{innerL, Scale(scale, 368), innerR, Scale(scale, 424)};
    z.bookmarks = RectI{innerL, Scale(scale, 436), innerR, Scale(scale, 436)};
    z.bookmarkRows = 0;
    int bottomH = Scale(scale, 224);
    z.bottom = RectI{innerL, std::max(Scale(scale, 436), clientH - bottomH),
                     innerR, std::max(0, clientH - Scale(scale, 12))};
    z.tabsViewport = RectI{innerL, Scale(scale, 436), innerR,
                           std::max(Scale(scale, 436), z.bottom.top - Scale(scale, 12))};
  } else {
    z.nav = RectI{innerL, Scale(scale, 88), innerR, Scale(scale, 144)};
    z.address = RectI{innerL, Scale(scale, 158), innerR, Scale(scale, 218)};
    int y = Scale(scale, 234);
    if (bookmarksBar) {
      z.bookmarkRows = std::min(std::max(0, bookmarkCount), 3);
      int h = z.bookmarkRows * Scale(scale, 44) +
              (z.bookmarkRows ? Scale(scale, 16) : Scale(scale, 40));
      z.bookmarks = RectI{innerL, y, innerR, y + h};
      y = z.bookmarks.bottom + Scale(scale, 16);
    } else {
      z.bookmarks = RectI{innerL, y, innerR, y};
    }
    z.newTab = RectI{innerL, y, innerR, y + Scale(scale, 62)};
    int tabsTop = z.newTab.bottom + Scale(scale, 38);
    int bottomH = Scale(scale, 140);
    z.bottom = RectI{innerL, std::max(tabsTop, clientH - bottomH), innerR,
                     std::max(0, clientH - Scale(scale, 16))};
    z.tabsViewport = RectI{innerL, tabsTop, innerR,
                           std::max(tabsTop, z.bottom.top - Scale(scale, 16))};
  }
  return z;
}

inline RectI BookmarkRow(const Layout& z, double scale, int index) {
  if (index < 0 || index >= z.bookmarkRows) return RectI{};
  int h = Scale(scale, 44);
  int top = z.bookmarks.top + index * h;
  return RectI{z.bookmarks.left, top, z.bookmarks.right, top + h};
}

inline int TabHeight(double scale) { return Scale(scale, 58); }
inline int TabGap(double scale) { return Scale(scale, 12); }

// Scroll verticale schede: clamp deterministico.
inline int ClampTabScroll(int scroll, int tabCount, const Layout& z,
                          double scale) {
  int contentH = tabCount > 0
                     ? tabCount * TabHeight(scale) +
                           (tabCount - 1) * TabGap(scale)
                     : 0;
  int maxScroll = std::max(0, contentH - z.tabsViewport.Height());
  return std::clamp(scroll, 0, maxScroll);
}

}  // namespace fbzen
