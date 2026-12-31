#pragma once
// liquid_glass_presenter.h - presenter DirectComposition per il vero
// Liquid Glass (FraBrowser 4.1.0). Header-only, nessuna dipendenza dal
// resto dell'app, niente Direct2D: bitmap CPU BGRA premoltiplicata ->
// texture intermedia D3D11 (UpdateSubresource) -> CopySubresourceRegion
// sul backbuffer di una swapchain di composizione -> Present + Commit.
//
// Link: -ld3d11 -ldxgi -ldcomp   (C++17, x86_64-windows-gnu / MSVC)
// Requisiti OS: Windows 8+ (DirectComposition + CreateSwapChainForComposition).
// Solo thread UI: tutte le chiamate dallo stesso thread che possiede le HWND.
//
// SEQUENZA OBBLIGATORIA (la trasparenza vera si decide alla creazione):
//   LiquidGlassPresenter glass;
//   glass.SetLogCallback([](const std::string& m){ /* log app */ });
//   bool useGlass = glass.Probe();          // PRIMA di CreateWindow
//   DWORD ex = useGlass ? WS_EX_NOREDIRECTIONBITMAP : 0;
//   main    = CreateWindowExW(ex, ...);     // niente redirection bitmap
//   overlay = CreateWindowExW(ex, ..., main /*parent*/, ...);
//   // z-order a carico del chiamante (il presenter non chiama mai
//   // SetWindowPos e non tocca topmost): overlay SOPRA il container
//   // WebView2 e SOTTO gli EDIT; gli EDIT/WebView2, figli della main,
//   // stanno sopra il vetro della main perche' il target main e'
//   // topmost=FALSE. Idem overlay: topmost=FALSE.
//   if (useGlass && !glass.Attach(main, overlaySizeHwnd)) { /* vedi sotto */ }
//   glass.PresentMain(bgra, w, h, stride);      // frame intero
//   glass.PresentOverlay(bgra, w, h, stride);
//   glass.PresentMain(bgra, w, h, stride, dirtyRect);  // solo dirty
//   // WM_SIZE: glass.ResizeMain(w,h) / ResizeOverlay(w,h), oppure
//   // niente: Present ridimensiona da solo se la bitmap cambia taglia.
//   // WM_PAINT: BeginPaint/EndPaint per validare, poi Present se serve.
//   // Il paint GDI su una finestra NOREDIRECTION non si vede: non usarlo.
//
// BITMAP: BGRA premoltiplicata top-down, stride >= w*4 (es. GDI+
// PixelFormat32bppPARGB). Dove alpha=0 anche RGB deve essere 0, altrimenti
// il compositore premoltiplicato mostra aloni/ghost colorati.
//
// FALLBACK: Probe()==false PRIMA della finestra = crea finestre normali
// e usa il paint GDI di sempre. DOPO la creazione con
// WS_EX_NOREDIRECTIONBITMAP non esiste fallback GDI (la finestra resterebbe
// trasparente/vuota): se Attach/Present falliscono per device loss,
// chiama Recover() e ripresenta entrambi i frame interi; se anche Recover
// fallisce, l'unica via e' ricreare le finestre senza lo stile.
//
// AIRSPACE / INPUT: EDIT e WebView2 sono HWND figli opachi: il vetro non
// puo' stare sopra di loro (main) e l'overlay sopra WebView2 blocca il
// mouse dove la sua HWND/regione copre, anche con alpha 0: servono la
// regione o WM_NCHITTEST->HTTRANSPARENT del chiamante, come gia' oggi.

#ifndef WIN32_LEAN_AND_MEAN
#define LIQUID_GLASS_PRESENTER_UNDEF_LEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define LIQUID_GLASS_PRESENTER_UNDEF_NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef LIQUID_GLASS_PRESENTER_UNDEF_LEAN
#undef WIN32_LEAN_AND_MEAN
#undef LIQUID_GLASS_PRESENTER_UNDEF_LEAN
#endif
#ifdef LIQUID_GLASS_PRESENTER_UNDEF_NOMINMAX
#undef NOMINMAX
#undef LIQUID_GLASS_PRESENTER_UNDEF_NOMINMAX
#endif

#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

namespace liquid_glass_detail {

// Smart pointer COM minimale (niente WRL: zig/mingw non lo fornisce).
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
  // Per le API COM che scrivono un T** (rilascia prima il vecchio).
  T** Put() { Reset(); return &p; }
};

inline std::string HResultText(HRESULT hr) {
  char buf[96];
  std::snprintf(buf, sizeof(buf), "hr=0x%08lX", (unsigned long)(uint32_t)hr);
  std::string out(buf);
  char msg[256] = {};
  DWORD n = FormatMessageA(
      FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
      (DWORD)hr, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), msg,
      (DWORD)sizeof(msg), nullptr);
  if (n > 0) {
    while (n > 0 && (msg[n - 1] == '\r' || msg[n - 1] == '\n' ||
                     msg[n - 1] == ' ' || msg[n - 1] == '.'))
      msg[--n] = '\0';
    if (n > 0) { out += " ("; out += msg; out += ")"; }
  }
  return out;
}

inline std::string WideToUtf8(const wchar_t* w) {
  if (!w || !*w) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (n <= 1) return std::string();
  std::string s((size_t)n - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
  return s;
}

inline const char* FeatureLevelText(D3D_FEATURE_LEVEL fl) {
  switch (fl) {
    case D3D_FEATURE_LEVEL_11_1: return "11_1";
    case D3D_FEATURE_LEVEL_11_0: return "11_0";
    case D3D_FEATURE_LEVEL_10_1: return "10_1";
    case D3D_FEATURE_LEVEL_10_0: return "10_0";
    default: return "sconosciuto";
  }
}

}  // namespace liquid_glass_detail

struct LiquidGlassPresenter {
  // Ultimo errore (vuoto se l'ultima operazione e' riuscita).
  std::string lastError;

  LiquidGlassPresenter() = default;
  LiquidGlassPresenter(const LiquidGlassPresenter&) = delete;
  LiquidGlassPresenter& operator=(const LiquidGlassPresenter&) = delete;
  LiquidGlassPresenter(LiquidGlassPresenter&&) = delete;
  LiquidGlassPresenter& operator=(LiquidGlassPresenter&&) = delete;
  ~LiquidGlassPresenter() { Shutdown(); }

  void SetLogCallback(std::function<void(const std::string&)> cb) {
    log_ = std::move(cb);
  }

  // Crea device D3D11 (BGRA), factory DXGI2 e device DirectComposition e
  // prova davvero una swapchain di composizione + visual 2x2, cosi' il
  // chiamante puo' decidere WS_EX_NOREDIRECTIONBITMAP prima di creare le
  // finestre. Idempotente; dopo una device loss ricrea tutto da zero.
  // false = fallback GDI (finestre normali). Il device resta vivo per
  // Attach: niente doppia creazione.
  bool Probe() {
    if (probed_ && !deviceLost_) return true;
    if (deviceLost_) Shutdown();

    static const D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, kLevels,
        (UINT)(sizeof(kLevels) / sizeof(kLevels[0])), D3D11_SDK_VERSION,
        device_.Put(), &level, context_.Put());
    if (FAILED(hr)) return ProbeFail("D3D11CreateDevice", hr);

    liquid_glass_detail::ComPtr<IDXGIDevice> dxgiDevice;
    hr = device_->QueryInterface(__uuidof(IDXGIDevice),
                                 (void**)dxgiDevice.Put());
    if (FAILED(hr)) return ProbeFail("QueryInterface(IDXGIDevice)", hr);

    liquid_glass_detail::ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(adapter.Put());
    if (FAILED(hr)) return ProbeFail("IDXGIDevice::GetAdapter", hr);

    DXGI_ADAPTER_DESC desc = {};
    std::string adapterName;
    if (SUCCEEDED(adapter->GetDesc(&desc)))
      adapterName = liquid_glass_detail::WideToUtf8(desc.Description);

    hr = adapter->GetParent(__uuidof(IDXGIFactory2), (void**)factory_.Put());
    if (FAILED(hr)) return ProbeFail("GetParent(IDXGIFactory2)", hr);

    hr = DCompositionCreateDevice(dxgiDevice.Get(),
                                  __uuidof(IDCompositionDevice),
                                  (void**)dcomp_.Put());
    if (FAILED(hr)) return ProbeFail("DCompositionCreateDevice", hr);

    // Prova reale del percorso swapchain+visual (senza HWND: il target
    // richiede una finestra, che a questo punto non deve ancora esistere).
    liquid_glass_detail::ComPtr<IDXGISwapChain1> testSwap;
    if (!CreateSwapChain(2, 2, testSwap)) return ProbeFailKeepError();
    liquid_glass_detail::ComPtr<IDCompositionVisual> testVisual;
    hr = dcomp_->CreateVisual(testVisual.Put());
    if (FAILED(hr)) return ProbeFail("IDCompositionDevice::CreateVisual", hr);
    hr = testVisual->SetContent(testSwap.Get());
    if (FAILED(hr)) return ProbeFail("IDCompositionVisual::SetContent", hr);
    liquid_glass_detail::ComPtr<ID3D11Texture2D> testTex;
    if (!CreateIntermediate(2, 2, testTex)) return ProbeFailKeepError();

    probed_ = true;
    deviceLost_ = false;
    lastError.clear();
    Log("LiquidGlass Probe OK: adapter=\"" + adapterName +
        "\" featureLevel=" + liquid_glass_detail::FeatureLevelText(level));
    return true;
  }

  // Collega i due target (main + overlay child, entrambi topmost=FALSE).
  // overlay puo' essere nullptr (solo main). Tutto-o-niente: se l'overlay
  // fallisce, anche la main viene scollegata. Se il device era perso,
  // viene ricreato (Probe interno) prima di collegare.
  bool Attach(HWND main, HWND overlay) {
    if (!main || !IsWindow(main))
      return FailPlain("Attach: HWND main non valida");
    if (overlay && !IsWindow(overlay))
      return FailPlain("Attach: HWND overlay non valida");
    if (attached_ && !deviceLost_ && mainHwnd_ == main &&
        overlayHwnd_ == overlay)
      return true;
    if (!Probe()) return false;  // ricrea anche dopo device loss
    Detach();

    // 4.1.1: UN solo target topmost sulla finestra principale, con
    // due visual figli (shell sotto, overlay sopra). In 4.1.0 shell
    // non-topmost + target su overlay child: i figli HWND a tutto
    // client clippavano/coprivano la visual tree e la UI restava
    // invisibile sopra acrylic grigio pur con Attach/Present ok.
    HRESULT hr = dcomp_->CreateTargetForHwnd(main, TRUE, target_.Put());
    if (FAILED(hr)) { Detach(); return Fail("CreateTargetForHwnd(main,topmost)", hr); }
    hr = dcomp_->CreateVisual(root_.Put());
    if (FAILED(hr)) { Detach(); return Fail("CreateVisual(root)", hr); }
    if (!CreateVisualTarget(main_, main, "main")) { Detach(); return false; }
    if (overlay && !CreateVisualTarget(overlay_, overlay, "overlay")) {
      Detach();
      return false;
    }
    hr = root_->AddVisual(main_.visual.Get(), FALSE, nullptr);
    if (FAILED(hr)) { Detach(); return Fail("Root::AddVisual(main)", hr); }
    if (overlay_.visual) {
      hr = root_->AddVisual(overlay_.visual.Get(), TRUE, main_.visual.Get());
      if (FAILED(hr)) { Detach(); return Fail("Root::AddVisual(overlay)", hr); }
    }
    hr = target_->SetRoot(root_.Get());
    if (FAILED(hr)) { Detach(); return Fail("Target::SetRoot", hr); }
    mainHwnd_ = main;
    overlayHwnd_ = overlay;
    attached_ = true;
    if (!CommitInternal("Attach Commit")) { Detach(); return false; }
    lastError.clear();
    Log("LiquidGlass Attach OK");
    return true;
  }

  // Scollega target/visual/swapchain, tiene vivo il device (Probe resta
  // valido). Da chiamare prima di distruggere le HWND.
  void Detach() {
    main_.Reset();
    overlay_.Reset();
    root_.Reset();
    target_.Reset();
    mainHwnd_ = nullptr;
    overlayHwnd_ = nullptr;
    attached_ = false;
  }

  // Rilascia tutto, device incluso. Dopo, serve un nuovo Probe().
  void Shutdown() {
    Detach();
    dcomp_.Reset();
    factory_.Reset();
    if (context_) {
      context_->ClearState();
      context_->Flush();
      context_.Reset();
    }
    device_.Reset();
    probed_ = false;
    deviceLost_ = false;
  }

  // Dopo una device loss: ricrea device e target sulle stesse HWND.
  // Il chiamante deve poi ripresentare entrambi i frame interi.
  bool Recover() {
    if (!mainHwnd_) return FailPlain("Recover: nessuna HWND collegata");
    HWND main = mainHwnd_;
    HWND overlay = overlayHwnd_;
    Shutdown();
    if (!Probe()) return false;
    return Attach(main, overlay);
  }

  bool PresentMain(const uint8_t* bgra, int w, int h, int stride) {
    return Present(main_, "main", bgra, w, h, stride, nullptr);
  }
  bool PresentMain(const uint8_t* bgra, int w, int h, int stride,
                   const RECT& dirty) {
    return Present(main_, "main", bgra, w, h, stride, &dirty);
  }
  bool PresentOverlay(const uint8_t* bgra, int w, int h, int stride) {
    return Present(overlay_, "overlay", bgra, w, h, stride, nullptr);
  }
  bool PresentOverlay(const uint8_t* bgra, int w, int h, int stride,
                      const RECT& dirty) {
    return Present(overlay_, "overlay", bgra, w, h, stride, &dirty);
  }

  // w/h <= 0 (minimizzata): no-op, la swapchain resta com'e' e il prossimo
  // Present con taglia vera la ridimensiona. Dopo un resize il contenuto
  // e' perso: il prossimo Present viene forzato a frame intero.
  bool ResizeMain(int w, int h) { return ResizeTarget(main_, "main", w, h, true); }
  bool ResizeOverlay(int w, int h) {
    return ResizeTarget(overlay_, "overlay", w, h, true);
  }
  bool Resize(int mainW, int mainH, int overlayW, int overlayH) {
    return ResizeTarget(main_, "main", mainW, mainH, false) &&
           ResizeTarget(overlay_, "overlay", overlayW, overlayH, false) &&
           CommitInternal("Resize Commit");
  }

  bool Commit() { return CommitInternal("Commit"); }

  // Controllo esplicito device loss (D3D11 + DirectComposition).
  bool CheckDevice() {
    if (!probed_ || !device_) return false;
    if (deviceLost_) return false;
    HRESULT hr = device_->GetDeviceRemovedReason();
    if (FAILED(hr)) return Fail("GetDeviceRemovedReason", hr);
    BOOL valid = TRUE;
    hr = dcomp_->CheckDeviceState(&valid);
    if (FAILED(hr)) return Fail("IDCompositionDevice::CheckDeviceState", hr);
    if (!valid) {
      deviceLost_ = true;
      return FailPlain("DirectComposition device non piu' valido");
    }
    return true;
  }

  bool active() const {
    return attached_ && !deviceLost_ && (bool)main_.swap;
  }
  bool overlayActive() const {
    return attached_ && !deviceLost_ && (bool)overlay_.swap;
  }
  bool probed() const { return probed_ && !deviceLost_; }
  bool deviceLost() const { return deviceLost_; }
  int mainWidth() const { return main_.width; }
  int mainHeight() const { return main_.height; }
  int overlayWidth() const { return overlay_.width; }
  int overlayHeight() const { return overlay_.height; }

 private:
  struct Target {
    HWND hwnd = nullptr;
    liquid_glass_detail::ComPtr<IDCompositionVisual> visual;
    liquid_glass_detail::ComPtr<IDXGISwapChain1> swap;
    liquid_glass_detail::ComPtr<ID3D11Texture2D> intermediate;
    int width = 0;
    int height = 0;
    bool needsFull = true;  // contenuto perso/nuovo: prossimo frame intero
    void Reset() {
      intermediate.Reset();
      swap.Reset();
      visual.Reset();
      hwnd = nullptr;
      width = 0;
      height = 0;
      needsFull = true;
    }
  };

  liquid_glass_detail::ComPtr<ID3D11Device> device_;
  liquid_glass_detail::ComPtr<ID3D11DeviceContext> context_;
  liquid_glass_detail::ComPtr<IDXGIFactory2> factory_;
  liquid_glass_detail::ComPtr<IDCompositionDevice> dcomp_;
  Target main_;
  Target overlay_;
  liquid_glass_detail::ComPtr<IDCompositionTarget> target_;
  liquid_glass_detail::ComPtr<IDCompositionVisual> root_;
  HWND mainHwnd_ = nullptr;
  HWND overlayHwnd_ = nullptr;
  bool probed_ = false;
  bool attached_ = false;
  bool deviceLost_ = false;
  std::function<void(const std::string&)> log_;

  void Log(const std::string& msg) {
    if (log_) log_(msg);
  }

  bool FailPlain(const std::string& msg) {
    lastError = msg;
    Log("LiquidGlass ERRORE: " + msg);
    return false;
  }

  // Registra l'errore e marca la device loss se l'HRESULT (o lo stato del
  // device) la indica. Da li' in poi active()==false finche' Recover().
  bool Fail(const char* stage, HRESULT hr) {
    lastError = std::string(stage) + " " +
                liquid_glass_detail::HResultText(hr);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
      deviceLost_ = true;
    if (!deviceLost_ && device_ &&
        FAILED(device_->GetDeviceRemovedReason()))
      deviceLost_ = true;
    Log(std::string("LiquidGlass ERRORE: ") + lastError +
        (deviceLost_ ? " [device lost: Recover() + frame interi]" : ""));
    return false;
  }

  bool ProbeFail(const char* stage, HRESULT hr) {
    bool r = Fail(stage, hr);
    Shutdown();  // non lascia device a meta' (lastError resta)
    return r;
  }
  bool ProbeFailKeepError() {
    Shutdown();
    return false;
  }

  bool CreateSwapChain(int w, int h,
                       liquid_glass_detail::ComPtr<IDXGISwapChain1>& out) {
    DXGI_SWAP_CHAIN_DESC1 desc = {};
    desc.Width = (UINT)w;
    desc.Height = (UINT)h;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Stereo = FALSE;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;  // durante il resize niente nero
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;  // dirty rect ok
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    desc.Flags = 0;
    HRESULT hr = factory_->CreateSwapChainForComposition(
        device_.Get(), &desc, nullptr, out.Put());
    if (FAILED(hr)) return Fail("CreateSwapChainForComposition", hr);
    return true;
  }

  bool CreateIntermediate(
      int w, int h, liquid_glass_detail::ComPtr<ID3D11Texture2D>& out) {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)w;
    desc.Height = (UINT)h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;  // mai campionata: solo copy
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    HRESULT hr = device_->CreateTexture2D(&desc, nullptr, out.Put());
    if (FAILED(hr)) return Fail("CreateTexture2D(intermedia)", hr);
    return true;
  }

  bool CreateVisualTarget(Target& t, HWND sizeHwnd, const char* name) {
    RECT rc = {};
    GetClientRect(sizeHwnd, &rc);
    int w = (int)(rc.right - rc.left);
    int h = (int)(rc.bottom - rc.top);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    HRESULT hr = dcomp_->CreateVisual(t.visual.Put());
    if (FAILED(hr))
      return Fail((std::string("CreateVisual(") + name + ")").c_str(), hr);
    if (!CreateSwapChain(w, h, t.swap)) return false;
    if (!CreateIntermediate(w, h, t.intermediate)) return false;
    hr = t.visual->SetContent(t.swap.Get());
    if (FAILED(hr))
      return Fail((std::string("Visual::SetContent(") + name + ")").c_str(),
                  hr);
    t.hwnd = sizeHwnd;
    t.width = w;
    t.height = h;
    t.needsFull = true;
    return true;
  }

  bool ResizeTarget(Target& t, const char* name, int w, int h, bool commit) {
    if (!t.swap) return true;  // target assente (overlay nullptr): no-op
    if (w < 1 || h < 1) return true;  // minimizzata: tieni la vecchia
    if (w == t.width && h == t.height) return true;
    t.intermediate.Reset();  // contenuto comunque perso nel resize
    HRESULT hr = t.swap->ResizeBuffers(2, (UINT)w, (UINT)h,
                                       DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
      t.needsFull = true;
      return Fail((std::string("ResizeBuffers(") + name + ")").c_str(), hr);
    }
    if (!CreateIntermediate(w, h, t.intermediate)) {
      t.needsFull = true;
      return false;
    }
    t.width = w;
    t.height = h;
    t.needsFull = true;
    if (commit) return CommitInternal("Resize Commit");
    return true;
  }

  bool Present(Target& t, const char* name, const uint8_t* bgra, int w,
               int h, int stride, const RECT* dirtyPtr) {
    if (!active() || !t.swap)
      return FailPlain(std::string("Present(") + name +
                       "): presenter non attivo");
    if (!bgra || w < 1 || h < 1 || stride < w * 4)
      return FailPlain(std::string("Present(") + name +
                       "): bitmap non valida (serve BGRA premoltiplicata "
                       "top-down, stride >= w*4)");
    if (w != t.width || h != t.height) {
      if (!ResizeTarget(t, name, w, h, false)) return false;
    }

    RECT dirty = {0, 0, w, h};
    if (dirtyPtr && !t.needsFull) {
      dirty = *dirtyPtr;
      if (dirty.left < 0) dirty.left = 0;
      if (dirty.top < 0) dirty.top = 0;
      if (dirty.right > w) dirty.right = w;
      if (dirty.bottom > h) dirty.bottom = h;
      if (dirty.right <= dirty.left || dirty.bottom <= dirty.top)
        return true;  // niente da presentare
    }
    bool partial = !(dirty.left == 0 && dirty.top == 0 && dirty.right == w &&
                     dirty.bottom == h);

    D3D11_BOX box = {};
    box.left = (UINT)dirty.left;
    box.top = (UINT)dirty.top;
    box.front = 0;
    box.right = (UINT)dirty.right;
    box.bottom = (UINT)dirty.bottom;
    box.back = 1;
    const uint8_t* src = bgra + (size_t)dirty.top * (size_t)stride +
                         (size_t)dirty.left * 4;
    context_->UpdateSubresource(t.intermediate.Get(), 0, &box, src,
                                (UINT)stride, 0);

    liquid_glass_detail::ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = t.swap->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                   (void**)backBuffer.Put());
    if (FAILED(hr))
      return Fail((std::string("SwapChain::GetBuffer(") + name + ")").c_str(),
                  hr);
    context_->CopySubresourceRegion(backBuffer.Get(), 0, (UINT)dirty.left,
                                    (UINT)dirty.top, 0,
                                    t.intermediate.Get(), 0, &box);
    backBuffer.Reset();  // nessun riferimento vivo oltre il Present

    if (partial) {
      DXGI_PRESENT_PARAMETERS params = {};
      params.DirtyRectsCount = 1;
      params.pDirtyRects = &dirty;
      params.pScrollRect = nullptr;
      params.pScrollOffset = nullptr;
      hr = t.swap->Present1(0, 0, &params);
    } else {
      hr = t.swap->Present(0, 0);
    }
    // DXGI_STATUS_OCCLUDED e' un successo (finestra coperta/minimizzata).
    if (FAILED(hr))
      return Fail((std::string("Present(") + name + ")").c_str(), hr);
    t.needsFull = false;
    if (!CommitInternal("Present Commit")) return false;
    lastError.clear();
    return true;
  }

  bool CommitInternal(const char* stage) {
    if (!dcomp_) return FailPlain(std::string(stage) + ": nessun device");
    HRESULT hr = dcomp_->Commit();
    if (FAILED(hr)) return Fail(stage, hr);
    return true;
  }
};
