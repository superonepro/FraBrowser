// Geometria shell Zen-like 4.0.0: sidebar, card flottante, compatta,
// fullscreen, finestre piccole, bookmarks verticali, scroll schede.
#include <cassert>
#include <cstdio>

#include "../zen_layout_logic.h"

using namespace fbzen;

static void CheckCommon(const Layout& z) {
  assert(Contains(z.client, z.content));
  if (!z.fullscreen) {
    assert(!Intersects(z.sidebar, z.content));
    assert(!Intersects(z.caption, z.content));
    assert(!Intersects(z.header, z.nav));
    assert(!Intersects(z.nav, z.address));
    assert(Contains(z.sidebar, z.header));
    assert(Contains(z.sidebar, z.nav));
    assert(Contains(z.sidebar, z.address));
    assert(Contains(z.sidebar, z.newTab));
    assert(Contains(z.sidebar, z.tabsViewport));
    assert(Contains(z.sidebar, z.bottom));
    assert(z.tabsViewport.bottom <= z.bottom.top);
    assert(z.content.left > z.sidebar.right);
    assert(z.content.top >= z.caption.bottom);
    assert(z.radius > 0);
  }
}

int main() {
  // Estesa 1280x800, niente bookmarks.
  Layout a = Compute(1280, 800, 1.0, false, false, 0, false);
  CheckCommon(a);
  assert(!a.compact);
  assert(a.sidebar.Width() == 292);
  assert(a.content.left == 312 && a.content.top == 52);
  assert(a.content.right == 1260 && a.content.bottom == 780);
  assert(a.bookmarkRows == 0);

  // Bookmarks verticali: max 3 righe, schede sotto, niente overlap.
  Layout b = Compute(1440, 900, 1.0, false, true, 9, false);
  CheckCommon(b);
  assert(b.bookmarkRows == 3);
  for (int i = 0; i < b.bookmarkRows; ++i) {
    RectI r = BookmarkRow(b, 1.0, i);
    assert(Contains(b.bookmarks, r));
    assert(!Intersects(r, b.newTab));
    if (i) assert(!Intersects(r, BookmarkRow(b, 1.0, i - 1)));
  }
  assert(BookmarkRow(b, 1.0, 3).Empty());

  // Compatta da impostazione e automatica su finestra stretta.
  Layout c = Compute(1280, 800, 1.0, true, true, 5, false);
  CheckCommon(c);
  assert(c.compact && c.sidebar.Width() == 84);
  assert(c.content.left == 104);  // sidebar 84 + gap 20, mai overlap
  assert(c.address.Height() == 52 && c.newTab.Height() == 56);
  assert(c.nav.Height() == 208 && c.tabsViewport.top == 436);
  assert(c.content.Width() > a.content.Width());
  Layout narrow = Compute(760, 700, 1.0, false, false, 0, false);
  CheckCommon(narrow);
  assert(narrow.compact);
  assert(narrow.content.Width() >= 600);

  // DPI 150%: proporzioni conservate.
  Layout d = Compute(1920, 1080, 1.5, false, true, 2, false);
  CheckCommon(d);
  assert(d.sidebar.Width() == 438);
  assert(d.content.top == 78);
  assert(d.radius == 48);

  // DPI 200% + scala UI 1.08 (4.0.2): geometria proporzionale.
  Layout e = Compute(2560, 1600, 2.16, false, false, 0, false);
  CheckCommon(e);
  assert(e.sidebar.Width() == 631);
  assert(e.content.top == 112);

  // Fullscreen: solo contenuto, niente sidebar/caption.
  Layout f = Compute(1920, 1080, 1.0, false, true, 3, true);
  assert(f.fullscreen && f.content.Width() == 1920);
  assert(f.sidebar.Empty() && f.caption.Empty() && f.radius == 0);

  // Scroll schede clampato.
  assert(ClampTabScroll(-50, 30, a, 1.0) == 0);
  int maxScroll = ClampTabScroll(100000, 30, a, 1.0);
  assert(maxScroll == 30 * 58 + 29 * 12 - a.tabsViewport.Height());
  assert(ClampTabScroll(100, 2, a, 1.0) == 0);

  std::printf("zen_layout_logic_test OK (content %dx%d, viewport %d)\n",
              a.content.Width(), a.content.Height(),
              a.tabsViewport.Height());
  return 0;
}
