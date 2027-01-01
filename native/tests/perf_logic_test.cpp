// Test + micro-benchmark logica prestazioni 3.5.12.
// Confronta il percorso vecchio (allocazioni per richiesta, repaint
// chrome a ogni tick, blit Nuova scheda a tutto contenuto) con quello
// nuovo (viste senza allocazioni, repaint mirato, blit solo dirty).
#include <cassert>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "../perf_logic.h"

using namespace fbperf;

static std::string OldRegistrable(const std::string& host) {
  size_t last = host.rfind('.');
  if (last == std::string::npos) return host;
  size_t prev = host.rfind('.', last - 1);
  if (prev == std::string::npos) return host;
  return host.substr(prev + 1);
}
static bool OldEndsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

int main() {
  // Correttezza matching host.
  assert(RegistrableView("www.youtube.com") == "youtube.com");
  assert(RegistrableView("a.b.c.example.co") == "example.co");
  assert(RegistrableView("localhost") == "localhost");
  assert(RegistrableView("") == "");
  assert(SameRegistrable("cdn.example.com", "www.example.com"));
  assert(!SameRegistrable("cdn.example.com", "www.other.com"));
  assert(HostMatchesDomain("youtube.com", "youtube.com"));
  assert(HostMatchesDomain("www.youtube.com", "youtube.com"));
  assert(!HostMatchesDomain("notyoutube.com", "youtube.com"));
  assert(!HostMatchesDomain("youtube.com.evil.it", "youtube.com"));
  assert(!HostMatchesDomain("", "youtube.com"));

  // Decisione repaint chrome.
  assert(!ChromeAnimRepaint(false, false, false));  // solo menu/hover
  assert(ChromeAnimRepaint(true, false, false));
  assert(ChromeAnimRepaint(false, true, false));
  assert(ChromeAnimRepaint(false, false, true));

  // Geometria dirty.
  RectI content{0, 86, 1280, 800};
  RectI menu{620, 86, 1264, 640};
  assert(Intersects(content, menu));
  assert(Area(Intersection(content, menu)) == 644LL * 554LL);
  assert(Area(content) == 1280LL * 714LL);
  RectI hover{900, 44, 942, 86};
  assert(Area(hover) == 42LL * 42LL);
  std::printf("paint: chrome intera %lld px -> hover %lld px (%.1fx meno)\n",
              (long long)Area(RectI{0, 0, 1280, 86}),
              (long long)Area(hover),
              (double)Area(RectI{0, 0, 1280, 86}) / (double)Area(hover));
  std::printf("paint: sfondo Nuova scheda %lld px -> dirty menu %lld px "
              "(%.2fx meno)\n",
              (long long)Area(content),
              (long long)Area(Intersection(content, menu)),
              (double)Area(content) /
                  (double)Area(Intersection(content, menu)));

  // Benchmark matching per richiesta: vecchio vs nuovo.
  const std::vector<std::string> hosts = {
      "www.youtube.com", "i.ytimg.com", "googlevideo.com",
      "connect.facebook.net", "cdn.example.com", "api.tracker.io"};
  const std::string page = "www.youtube.com";
  const int kIter = 300000;
  volatile int sink = 0;
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < kIter; ++i) {
    const std::string& h = hosts[(size_t)i % hosts.size()];
    bool crit = h == "youtube.com" || OldEndsWith(h, std::string(".") + "youtube.com") ||
                h == "ytimg.com" || OldEndsWith(h, std::string(".") + "ytimg.com");
    bool same = OldRegistrable(h) == OldRegistrable(page);
    sink += (crit || same) ? 1 : 0;
  }
  auto t1 = std::chrono::steady_clock::now();
  for (int i = 0; i < kIter; ++i) {
    const std::string& h = hosts[(size_t)i % hosts.size()];
    bool crit = HostMatchesDomain(h, "youtube.com") ||
                HostMatchesDomain(h, "ytimg.com");
    bool same = SameRegistrable(h, page);
    sink += (crit || same) ? 1 : 0;
  }
  auto t2 = std::chrono::steady_clock::now();
  double oldMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
  double newMs = std::chrono::duration<double, std::milli>(t2 - t1).count();
  std::printf("host match x%d: vecchio %.1f ms -> nuovo %.1f ms (%.1fx)\n",
              kIter, oldMs, newMs, oldMs / std::max(0.001, newMs));
  assert(kAnimIntervalMs == 16);
  assert(AnimDeltaSeconds(0) == 0.001);
  assert(AnimDeltaSeconds(16) == 0.016);
  assert(AnimDeltaSeconds(500) == 0.05);
  assert(Approach(0, 1, 6.0, 0.016) > 0.09);
  assert(Approach(0.99, 1, 6.0, 0.05) == 1);
  assert(Approach(1, 0, 6.0, 0.016) < 0.91);
  // 4.1.4 animazioni visibili finite.
  assert(kAnimFastSeconds >= 0.16 && kAnimSlowSeconds <= 0.28);
  assert(EaseOutCubic(0) == 0 && EaseOutCubic(1) == 1);
  assert(EaseOutCubic(0.5) > 0.8);
  assert(AnimStep(0, 1, kAnimSeconds, 0.016) > 0.07);
  assert(AnimStep(0.99, 1, kAnimSeconds, 0.05) == 1);
  assert(SlideOffset(0, 34) == 34 && SlideOffset(1, 34) == 0);
  assert(SlideOffset(0.5, 34) < 6);
  assert(EaseOutSpring(0) == 0 && EaseOutSpring(1) == 1);
  assert(EaseOutSpring(0.8) > 1.0 && EaseOutSpring(0.8) < 1.08);
  assert(FadeVeilAlpha(0) == 150 && FadeVeilAlpha(1) == 0);
  std::printf("perf_logic_test OK (sink=%d)\n", (int)sink);
  return 0;
}
