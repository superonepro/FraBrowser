#pragma once
// Logica pura prestazioni (3.5.12): decisioni repaint e matching host
// senza allocazioni, testabili fuori da Windows.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace fbperf {

struct RectI {
  int left = 0, top = 0, right = 0, bottom = 0;
};

inline bool Intersects(RectI a, RectI b) {
  return a.left < b.right && b.left < a.right && a.top < b.bottom &&
         b.top < a.bottom;
}
inline RectI Intersection(RectI a, RectI b) {
  RectI r{std::max(a.left, b.left), std::max(a.top, b.top),
          std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
  if (r.right < r.left) r.right = r.left;
  if (r.bottom < r.top) r.bottom = r.top;
  return r;
}
inline int64_t Area(RectI r) {
  return (int64_t)std::max(0, r.right - r.left) *
         (int64_t)std::max(0, r.bottom - r.top);
}

// Il tick animazione ridipinge la chrome solo se qualcosa nella chrome
// si muove davvero: schede in animazione/chiusura, spinner+barra di
// caricamento della scheda attiva, pop stella/Shields. Menu/pannelli/
// hover hanno gia' le loro invalidazioni mirate: prima ogni tick
// invalidava tutta la chrome (paint ~11 ms dal log reale a 60 fps).
inline bool ChromeAnimRepaint(bool tabMoving, bool activeLoading,
                              bool popActive) {
  return tabMoving || activeLoading || popActive;
}

// Dominio registrabile approssimato (ultime due etichette) come vista:
// niente substr/allocazioni per ogni richiesta web.
inline std::string_view RegistrableView(std::string_view host) {
  size_t last = host.rfind('.');
  if (last == std::string_view::npos || last == 0) return host;
  size_t prev = host.rfind('.', last - 1);
  if (prev == std::string_view::npos) return host;
  return host.substr(prev + 1);
}
inline bool SameRegistrable(std::string_view a, std::string_view b) {
  return RegistrableView(a) == RegistrableView(b);
}
// host == domain oppure host finisce con ".domain", senza costruire
// la stringa "."+domain a ogni chiamata.
inline bool HostMatchesDomain(std::string_view host,
                              std::string_view domain) {
  if (host == domain) return true;
  if (host.size() <= domain.size() + 1) return false;
  size_t off = host.size() - domain.size();
  return host[off - 1] == '.' && host.substr(off) == domain;
}

// Prewarm: abbastanza presto da coprire il primo click/Invio, abbastanza
// tardi da non contendere CPU con il primo paint della finestra.
inline constexpr int kPrewarmDelayMs = 400;

// 4.1.3 frame pacing: timer ~60fps, delta clampato (niente salti dopo
// paint lento), easing esponenziale indipendente dal frame rate.
inline constexpr int kAnimIntervalMs = 16;
inline double AnimDeltaSeconds(int64_t elapsedMs) {
  if (elapsedMs < 1) elapsedMs = 1;
  if (elapsedMs > 50) elapsedMs = 50;
  return elapsedMs / 1000.0;
}
inline double Approach(double v, double target, double speed, double dt) {
  double step = speed * dt;
  if (v < target) return std::min(target, v + step);
  return std::max(target, v - step);
}
// 4.1.4 animazioni visibili: durate finite 160-280ms. Prima lo
// stato cambiava ma il paint ignorava la trasformazione (solo clip
// overlay, assente sulle card native): movimento impercepibile.
inline constexpr double kAnimFastSeconds = 0.12;
inline constexpr double kAnimSeconds = 0.14;
inline constexpr double kAnimSlowSeconds = 0.18;
inline double EaseOutCubic(double t) {
  t = std::max(0.0, std::min(1.0, t));
  double u = 1.0 - t;
  return 1.0 - u * u * u;
}
inline double AnimStep(double v, double target, double duration, double dt) {
  if (duration <= 0) return target;
  return Approach(v, target, 1.0 / duration, dt);
}
// 4.2.0 Material Expressive spring: overshoot piccolo e finito,
// niente rimbalzo infinito; reduced motion resta gestito dai caller.
inline double EaseOutSpring(double t) {
  t = std::max(0.0, std::min(1.0, t));
  if (t <= 0.0) return 0.0;
  if (t >= 1.0) return 1.0;
  double u = t - 1.0;
  return 1.0 + 2.2 * u * u * u + 1.2 * u * u;
}
inline int SlideOffset(double progress, int distance) {
  return (int)std::lround((1.0 - EaseOutSpring(progress)) * distance);
}
inline int FadeVeilAlpha(double progress, int maxAlpha = 150) {
  return (int)std::lround((1.0 - EaseOutCubic(progress)) * maxAlpha);
}
// Paint sopra ~8ms in animazione = frame a rischio (budget 16.7ms);
// log solo sopra soglia per non inondare il file.
inline constexpr double kSlowPaintLogMs = 8.0;

}  // namespace fbperf
