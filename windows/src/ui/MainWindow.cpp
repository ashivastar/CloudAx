#include "MainWindow.h"

#include <dwmapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>

#include "../core/App.h"
#include "../core/Remotes.h"
#include "../net/Relay.h"
#include "InputBox.h"
#include "../core/Util.h"
#include "../../res/resource.h"

namespace cx {

namespace {

constexpr float kSide = 232;
constexpr UINT_PTR kTimer = 1;
constexpr int kEditId = 100;

// Segoe Fluent Icons / Segoe MDL2 Assets code points
constexpr const wchar_t* G_HOME = L"";
constexpr const wchar_t* G_FOLDER = L"";
constexpr const wchar_t* G_LINK = L"";
constexpr const wchar_t* G_PEOPLE = L"";
constexpr const wchar_t* G_WIFI = L"";
constexpr const wchar_t* G_HISTORY = L"";
constexpr const wchar_t* G_SETTINGS = L"";
constexpr const wchar_t* G_ADD = L"";
constexpr const wchar_t* G_DELETE = L"";
constexpr const wchar_t* G_CANCEL = L"";
constexpr const wchar_t* G_SHIELD = L"";
constexpr const wchar_t* G_COPY = L"";
constexpr const wchar_t* G_REFRESH = L"";
constexpr const wchar_t* G_GLOBE = L"";
constexpr const wchar_t* G_PC = L"";
constexpr const wchar_t* G_PHONE = L"";
constexpr const wchar_t* G_CLOUD = L"";
constexpr const wchar_t* G_LOCK = L"";
constexpr const wchar_t* G_INFO = L"";
constexpr const wchar_t* G_WARN = L"";
constexpr const wchar_t* G_OPEN = L"";
constexpr const wchar_t* G_SAVE = L"";

struct NavItem {
  const wchar_t* glyph;
  const wchar_t* label;
};
const NavItem kNav[] = {{G_HOME, L"Overview"},       {G_FOLDER, L"Shared folders"}, {G_LINK, L"Pair a device"},   {G_PEOPLE, L"Connected apps"},
                        {G_WIFI, L"Nearby devices"}, {G_HISTORY, L"Activity"},      {G_SETTINGS, L"Settings"}, {G_PHONE, L"Phones & devices"}};
// Sidebar order (page ids): "Phones & devices" sits after "Connected apps".
const int kNavOrder[] = {0, 1, 2, 3, 7, 4, 5, 6};

D2D1_COLOR_F Hex(uint32_t rgb, float a = 1.f) { return D2D1::ColorF(rgb, a); }
D2D1_COLOR_F Alpha(D2D1_COLOR_F c, float a) { return {c.r, c.g, c.b, a}; }
bool In(D2D1_RECT_F r, D2D1_POINT_2F p) { return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom; }
COLORREF Ref(D2D1_COLOR_F c) { return RGB((int)(c.r * 255), (int)(c.g * 255), (int)(c.b * 255)); }

bool SystemUsesLightTheme() {
  DWORD v = 0, sz = sizeof v;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                   RRF_RT_REG_DWORD, nullptr, &v, &sz) != ERROR_SUCCESS)
    return false;
  return v != 0;
}

std::wstring PermLabel(const std::string& p) {
  if (p == "files.read") return L"Browse & download";
  if (p == "files.write") return L"Upload & edit";
  if (p == "files.delete") return L"Delete";
  if (p == "diagnostics") return L"Diagnostics";
  if (p == "pairing") return L"Manage pairing";
  return Widen(p);
}

}  // namespace

// ====================================================================== setup

bool MainWindow::Create(HINSTANCE inst, bool startHidden) {
  D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_.GetAddressOf());
  DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dw_.GetAddressOf()));

  // Prefer the Windows 11 fonts; fall back to the Windows 10 ones.
  ComPtr<IDWriteFontCollection> fonts;
  dw_->GetSystemFontCollection(&fonts);
  auto has = [&](const wchar_t* name) {
    UINT32 idx;
    BOOL exists = FALSE;
    fonts->FindFamilyName(name, &idx, &exists);
    return exists == TRUE;
  };
  if (has(L"Segoe UI Variable Text")) uiFont_ = L"Segoe UI Variable Text";
  if (has(L"Segoe Fluent Icons")) iconFont_ = L"Segoe Fluent Icons";
  if (has(L"Cascadia Mono")) monoFont_ = L"Cascadia Mono";

  fTitle_.Attach(MakeFormat(uiFont_.c_str(), 24, DWRITE_FONT_WEIGHT_SEMI_BOLD));
  fH2_.Attach(MakeFormat(uiFont_.c_str(), 15, DWRITE_FONT_WEIGHT_SEMI_BOLD));
  fBody_.Attach(MakeFormat(uiFont_.c_str(), 13.5f, DWRITE_FONT_WEIGHT_NORMAL));
  fBold_.Attach(MakeFormat(uiFont_.c_str(), 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD));
  fSmall_.Attach(MakeFormat(uiFont_.c_str(), 12, DWRITE_FONT_WEIGHT_NORMAL));
  fMono_.Attach(MakeFormat(monoFont_.c_str(), 13, DWRITE_FONT_WEIGHT_NORMAL));
  fIcon_.Attach(MakeFormat(iconFont_.c_str(), 16, DWRITE_FONT_WEIGHT_NORMAL));
  fIconLg_.Attach(MakeFormat(iconFont_.c_str(), 22, DWRITE_FONT_WEIGHT_NORMAL));
  fCode_.Attach(MakeFormat(monoFont_.c_str(), 46, DWRITE_FONT_WEIGHT_BOLD));
  fStat_.Attach(MakeFormat(uiFont_.c_str(), 26, DWRITE_FONT_WEIGHT_BOLD));

  icon_ = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
  iconSmall_ =
      (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);

  WNDCLASSEXW wc{sizeof wc};
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = Proc;
  wc.hInstance = inst;
  wc.hIcon = icon_;
  wc.hIconSm = iconSmall_;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"CloudAxMainWindow";
  RegisterClassExW(&wc);

  float sys = (float)GetDpiForSystem();
  int w = (int)(1120 * sys / 96), h = (int)(740 * sys / 96);
  hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"CloudAx", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, w, h,
                          nullptr, nullptr, inst, this);
  if (!hwnd_) return false;
  App::I().hwnd = hwnd_;
  dpi_ = (float)GetDpiForWindow(hwnd_);

  edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_, (HMENU)(INT_PTR)kEditId, inst, nullptr);
  SendMessageW(edit_, EM_SETLIMITTEXT, 60, 0);
  CreateEditFont();
  ApplyTheme();
  TrayIcon(true);
  RefreshFirewall();
  SetTimer(hwnd_, kTimer, 1000, nullptr);
  if (!startHidden) {
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    UpdateWindow(hwnd_);
    ShowFromTray();  // make sure it ends up in front, not behind the window that launched it
  }
  return true;
}

IDWriteTextFormat* MainWindow::MakeFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT w) {
  IDWriteTextFormat* f = nullptr;
  dw_->CreateTextFormat(family, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
  return f;
}

void MainWindow::CreateEditFont() {
  if (editFont_) DeleteObject(editFont_);
  editFont_ = CreateFontW(-MulDiv(14, (int)dpi_, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                          uiFont_.c_str());
  SendMessageW(edit_, WM_SETFONT, (WPARAM)editFont_, TRUE);
}

void MainWindow::ApplyTheme() {
  light_ = SystemUsesLightTheme();
  if (light_) {
    p_ = {Hex(0xf5f7fb), Hex(0xeef1f7), Hex(0xffffff), Hex(0xf3f5fa), Hex(0xe2e7f0), Hex(0xcfd7e5), Hex(0x121826), Hex(0x4a5568),
          Hex(0x7c879b), Hex(0x2563eb), Hex(0x1d4ed8), Hex(0x16a34a), Hex(0xd97706), Hex(0xdc2626), Hex(0xffffff)};
  } else {
    p_ = {Hex(0x0b0f17), Hex(0x0f1520), Hex(0x131a27), Hex(0x182133), Hex(0x222c3f), Hex(0x2d3a52), Hex(0xe6ebf3), Hex(0xa3aec2),
          Hex(0x6f7b91), Hex(0x3b82f6), Hex(0x60a5fa), Hex(0x22c55e), Hex(0xf59e0b), Hex(0xef4444), Hex(0xffffff)};
  }
  BOOL dark = light_ ? FALSE : TRUE;
  DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
  COLORREF cap = Ref(p_.side), txt = Ref(p_.text);
  DwmSetWindowAttribute(hwnd_, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof cap);
  DwmSetWindowAttribute(hwnd_, 36 /*DWMWA_TEXT_COLOR*/, &txt, sizeof txt);
  if (editBrush_) DeleteObject(editBrush_);
  editBrush_ = CreateSolidBrush(Ref(p_.bg));
  if (edit_) InvalidateRect(edit_, nullptr, TRUE);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::CreateResources() {
  RECT rc;
  GetClientRect(hwnd_, &rc);
  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
  props.dpiX = props.dpiY = dpi_;
  d2d_->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd_, D2D1::SizeU(rc.right, rc.bottom)), &rt_);
  rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
  rt_->CreateSolidColorBrush(p_.text, &brush_);
}

void MainWindow::DiscardResources() {
  brush_.Reset();
  rt_.Reset();
}

void MainWindow::ShowFromTray() {
  ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
  if (!SetForegroundWindow(hwnd_)) {
    // Windows refused to change focus: at least flash the taskbar button.
    FLASHWINFO fi{sizeof fi, hwnd_, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0};
    FlashWindowEx(&fi);
  }
}

// ====================================================================== primitives

void MainWindow::Fill(D2D1_RECT_F r, D2D1_COLOR_F c, float radius) {
  brush_->SetColor(c);
  if (radius > 0) rt_->FillRoundedRectangle({r, radius, radius}, brush_.Get());
  else rt_->FillRectangle(r, brush_.Get());
}

void MainWindow::Stroke(D2D1_RECT_F r, D2D1_COLOR_F c, float radius, float width) {
  brush_->SetColor(c);
  D2D1_RECT_F h{r.left + 0.5f, r.top + 0.5f, r.right - 0.5f, r.bottom - 0.5f};
  if (radius > 0) rt_->DrawRoundedRectangle({h, radius, radius}, brush_.Get(), width);
  else rt_->DrawRectangle(h, brush_.Get(), width);
}

void MainWindow::Card(D2D1_RECT_F r) {
  Fill(r, p_.panel, 12);
  Stroke(r, p_.line, 12);
}

void MainWindow::Dot(float cx, float cy, float r, D2D1_COLOR_F c) {
  brush_->SetColor(c);
  rt_->FillEllipse({{cx, cy}, r, r}, brush_.Get());
}

float MainWindow::Text(std::wstring_view s, D2D1_RECT_F r, IDWriteTextFormat* f, D2D1_COLOR_F c, Align a, bool wrap, bool vcenter) {
  if (s.empty()) return 0;
  ComPtr<IDWriteTextLayout> layout;
  float w = std::max(1.f, r.right - r.left), h = std::max(1.f, r.bottom - r.top);
  if (FAILED(dw_->CreateTextLayout(s.data(), (UINT32)s.size(), f, w, wrap ? 100000.f : h, &layout))) return 0;
  layout->SetTextAlignment(a == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER
                           : a == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                               : DWRITE_TEXT_ALIGNMENT_LEADING);
  if (!wrap) {
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    auto& e = ellipsis_[f];
    if (!e) dw_->CreateEllipsisTrimmingSign(f, &e);
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    layout->SetTrimming(&trim, e.Get());
    layout->SetParagraphAlignment(vcenter ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
  }
  brush_->SetColor(c);
  rt_->DrawTextLayout({r.left, r.top}, layout.Get(), brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
  DWRITE_TEXT_METRICS m{};
  layout->GetMetrics(&m);
  return m.height;
}

float MainWindow::Measure(std::wstring_view s, IDWriteTextFormat* f) {
  ComPtr<IDWriteTextLayout> layout;
  if (FAILED(dw_->CreateTextLayout(s.data(), (UINT32)s.size(), f, 10000.f, 100.f, &layout))) return 0;
  DWRITE_TEXT_METRICS m{};
  layout->GetMetrics(&m);
  return m.widthIncludingTrailingWhitespace;
}

bool MainWindow::Hover(D2D1_RECT_F r) const { return In(r, mouse_) && In(clip_, mouse_); }

void MainWindow::AddHit(D2D1_RECT_F r, std::function<void()> fn) { hits_.push_back({r, clip_, std::move(fn)}); }

// ====================================================================== widgets

float MainWindow::ButtonWidth(std::wstring_view label, const wchar_t* glyph) {
  return Measure(label, fBold_.Get()) + (glyph ? (label.empty() ? 16 : 24) : 0) + 30;
}

void MainWindow::Button(D2D1_RECT_F r, std::wstring_view label, Btn kind, std::function<void()> fn, const wchar_t* glyph, bool enabled) {
  bool hov = enabled && Hover(r);
  D2D1_COLOR_F bg{}, fg{}, border{};
  switch (kind) {
    case Btn::Primary: bg = hov ? p_.accentHover : p_.accent; fg = p_.white; border = Alpha(bg, 0); break;
    case Btn::Normal: bg = hov ? p_.line : p_.panel2; fg = p_.text; border = p_.line2; break;
    case Btn::Danger: bg = hov ? Alpha(p_.bad, 0.14f) : p_.panel2; fg = p_.bad; border = hov ? p_.bad : p_.line2; break;
    case Btn::Ghost: bg = hov ? p_.panel2 : Alpha(p_.panel2, 0); fg = p_.text2; border = Alpha(bg, 0); break;
  }
  if (!enabled) {
    fg = Alpha(fg, 0.45f);
    bg = Alpha(bg, bg.a * 0.6f);
  }
  Fill(r, bg, 6);
  if (border.a > 0) Stroke(r, border, 6);
  float lw = label.empty() ? 0 : Measure(label, fBold_.Get());
  float iw = glyph ? (label.empty() ? 16.f : 24.f) : 0.f;
  float x = (r.left + r.right - lw - iw) / 2;
  if (glyph) Text(glyph, {x, r.top, x + 16, r.bottom}, fIcon_.Get(), fg, Align::Center);
  if (!label.empty()) Text(label, {x + iw, r.top, x + iw + lw + 2, r.bottom}, fBold_.Get(), fg);
  if (enabled) AddHit(r, std::move(fn));
}

void MainWindow::Toggle(float x, float y, bool on, std::function<void()> fn, bool enabled) {
  D2D1_RECT_F r{x, y, x + 40, y + 22};
  bool hov = enabled && Hover(r);
  D2D1_COLOR_F track = on ? (hov ? p_.accentHover : p_.accent) : (hov ? p_.text3 : p_.line2);
  if (!enabled) track = Alpha(track, 0.4f);
  Fill(r, track, 11);
  Dot(on ? x + 29 : x + 11, y + 11, 7, p_.white);
  if (enabled) AddHit(r, std::move(fn));
}

void MainWindow::Callout(float x, float& y, float w, std::wstring_view text, D2D1_COLOR_F tone, const wchar_t* glyph) {
  ComPtr<IDWriteTextLayout> l;
  dw_->CreateTextLayout(text.data(), (UINT32)text.size(), fBody_.Get(), w - 56, 1000, &l);
  DWRITE_TEXT_METRICS m{};
  l->GetMetrics(&m);
  float h = m.height + 24;
  Fill({x, y, x + w, y + h}, Alpha(tone, light_ ? 0.09f : 0.13f), 10);
  Text(glyph, {x + 14, y + 12, x + 34, y + 30}, fIcon_.Get(), tone, Align::Left, false, false);
  Text(text, {x + 42, y + 12, x + w - 14, y + h}, fBody_.Get(), p_.text, Align::Left, true);
  y += h + 16;
}

void MainWindow::Empty(float x, float& y, float w, const wchar_t* glyph, std::wstring_view title, std::wstring_view text) {
  D2D1_RECT_F r{x, y, x + w, y + 170};
  Card(r);
  float cx = x + w / 2;
  Fill({cx - 24, y + 24, cx + 24, y + 72}, p_.panel2, 12);
  Text(glyph, {cx - 24, y + 24, cx + 24, y + 72}, fIconLg_.Get(), p_.text3, Align::Center);
  Text(title, {x + 20, y + 84, x + w - 20, y + 106}, fH2_.Get(), p_.text, Align::Center);
  Text(text, {x + 40, y + 110, x + w - 40, y + 160}, fBody_.Get(), p_.text2, Align::Center, false);
  y += 186;
}

void MainWindow::KeyValue(float x, float& y, float w, std::wstring_view k, std::wstring_view v, IDWriteTextFormat* vf) {
  Text(k, {x, y, x + 150, y + 24}, fBody_.Get(), p_.text3);
  Text(v, {x + 150, y, x + w, y + 24}, vf ? vf : fBody_.Get(), p_.text, Align::Right);
  y += 30;
}

void MainWindow::Header(float x, float& y, float w, std::wstring_view title, std::wstring_view sub) {
  Text(title, {x, y, x + w, y + 34}, fTitle_.Get(), p_.text);
  y += 36;
  if (!sub.empty()) {
    Text(sub, {x, y, x + w, y + 22}, fBody_.Get(), p_.text2);
    y += 24;
  }
  y += 18;
}

// ====================================================================== paint

void MainWindow::Paint() {
  if (!rt_) CreateResources();
  if (!rt_) return;
  hits_.clear();
  rt_->BeginDraw();
  rt_->SetTransform(D2D1::Matrix3x2F::Identity());
  rt_->Clear(p_.bg);
  auto sz = rt_->GetSize();
  W_ = sz.width;
  H_ = sz.height;

  clip_ = {0, 0, W_, H_};
  DrawSidebar();

  clip_ = {kSide, 0, W_, H_};
  rt_->PushAxisAlignedClip(clip_, D2D1_ANTIALIAS_MODE_ALIASED);
  float x = kSide + 36, w = std::max(300.f, W_ - x - 36);
  if (w > 980) w = 980;
  float top = 30 - scroll_[page_], y = top;
  editVisible_ = false;
  switch (page_) {
    case 0: PageOverview(x, y, w); break;
    case 1: PageFolders(x, y, w); break;
    case 2: PagePairing(x, y, w); break;
    case 3: PageApps(x, y, w); break;
    case 4: PageNearby(x, y, w); break;
    case 5: PageActivity(x, y, w); break;
    case 6: PageSettings(x, y, w); break;
    case 7: PageRemotes(x, y, w); break;
  }
  maxScroll_ = std::max(0.f, (y - top + 40) - H_);
  rt_->PopAxisAlignedClip();
  clip_ = {0, 0, W_, H_};

  if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) DiscardResources();

  // Native edit box (only on Settings)
  if (editVisible_) {
    if (!IsWindowVisible(edit_)) ShowWindow(edit_, SW_SHOW);
  } else if (IsWindowVisible(edit_)) {
    ShowWindow(edit_, SW_HIDE);
  }
}

void MainWindow::DrawSidebar() {
  Fill({0, 0, kSide, H_}, p_.side);
  Fill({kSide - 1, 0, kSide, H_}, p_.line);

  // brand
  ComPtr<ID2D1GradientStopCollection> stops;
  D2D1_GRADIENT_STOP gs[] = {{0, Hex(0x3b82f6)}, {1, Hex(0x06b6d4)}};
  rt_->CreateGradientStopCollection(gs, 2, &stops);
  ComPtr<ID2D1LinearGradientBrush> grad;
  rt_->CreateLinearGradientBrush({{20, 20}, {54, 54}}, stops.Get(), &grad);
  rt_->FillRoundedRectangle({{20, 22, 54, 56}, 9, 9}, grad.Get());
  Text(G_CLOUD, {20, 22, 54, 56}, fIcon_.Get(), p_.white, Align::Center);
  Text(L"CloudAx", {66, 20, kSide - 10, 40}, fH2_.Get(), p_.text);
  Text(L"by Axaption", {66, 39, kSide - 10, 56}, fSmall_.Get(), p_.text3);

  float y = 86;
  for (int i : kNavOrder) {
    D2D1_RECT_F r{12, y, kSide - 12, y + 38};
    bool active = page_ == i, hov = Hover(r);
    if (active) Fill(r, Alpha(p_.accent, light_ ? 0.10f : 0.16f), 8);
    else if (hov) Fill(r, p_.panel, 8);
    D2D1_COLOR_F c = active ? (light_ ? p_.accent : p_.accentHover) : (hov ? p_.text : p_.text2);
    Text(kNav[i].glyph, {26, y, 46, y + 38}, fIcon_.Get(), c, Align::Left);
    Text(kNav[i].label, {56, y, kSide - 16, y + 38}, active ? fBold_.Get() : fBody_.Get(), c);
    if (i == 2) {
      int n = App::I().PendingRequests();
      if (n) {
        D2D1_RECT_F b{kSide - 46, y + 10, kSide - 22, y + 28};
        Fill(b, p_.accent, 9);
        Text(std::to_wstring(n), b, fSmall_.Get(), p_.white, Align::Center);
      }
    }
    if (i == 3) {
      size_t n;
      {
        std::lock_guard lk(App::I().mu);
        n = App::I().cfg.clients.size();
      }
      if (n) Text(std::to_wstring(n), {kSide - 50, y, kSide - 22, y + 38}, fSmall_.Get(), p_.text3, Align::Right);
    }
    AddHit(r, [this, i] { Navigate(i); });
    y += 42;
  }

  // agent status
  auto& app = App::I();
  float fy = H_ - 70;
  Fill({12, fy - 12, kSide - 12, fy - 11}, p_.line);
  bool ok = app.agentRunning;
  Dot(26, fy + 12, 4.5f, ok ? p_.ok : p_.bad);
  Text(ok ? L"Agent running" : L"Agent stopped", {38, fy, kSide - 12, fy + 24}, fBold_.Get(), p_.text);
  int port;
  {
    std::lock_guard lk(app.mu);
    port = app.cfg.port;
  }
  std::wstring sub = ok ? L"127.0.0.1:" + std::to_wstring(port) + L" · v" CLOUDAX_VERSION_W : Widen(app.agentError);
  Text(sub, {38, fy + 22, kSide - 12, fy + 42}, fSmall_.Get(), ok ? p_.text3 : p_.bad);
}

// ---------------------------------------------------------------------- Overview

void MainWindow::PageOverview(float x, float& y, float w) {
  auto& app = App::I();
  std::wstring name;
  size_t folders, clients, peers;
  {
    std::lock_guard lk(app.mu);
    name = Widen(app.cfg.deviceName);
    folders = app.cfg.folders.size();
    clients = app.cfg.clients.size();
    peers = app.peers.size();
  }
  Header(x, y, w, name, Widen(app.sys.osName) + L" · this PC");

  if (!app.agentRunning) Callout(x, y, w, L"The CloudAx agent could not start: " + Widen(app.agentError), p_.bad, G_WARN);
  else if (folders == 0)
    Callout(x, y, w, L"No folders are shared yet. Share a folder so your paired browser and devices can reach it.", p_.accent, G_INFO);

  // stat cards
  struct Stat {
    const wchar_t* glyph;
    const wchar_t* label;
    std::wstring value;
    std::wstring sub;
  };
  uint64_t traffic = app.bytesIn + app.bytesOut;
  Stat stats[] = {
      {G_FOLDER, L"Shared folders", std::to_wstring(folders), L"Only these are reachable"},
      {G_PEOPLE, L"Connected apps", std::to_wstring(clients), clients ? L"Paired with this PC" : L"Pair a browser to start"},
      {G_WIFI, L"Nearby devices", std::to_wstring(peers), L"CloudAx on this network"},
      {G_REFRESH, L"Data this session", FormatBytes(traffic), std::to_wstring(app.activeTransfers.load()) + L" active transfers"},
  };
  int cols = w >= 760 ? 4 : 2;
  float gap = 14, cw = (w - gap * (cols - 1)) / cols, ch = 108;
  for (int i = 0; i < 4; ++i) {
    float cx = x + (i % cols) * (cw + gap), cy = y + (i / cols) * (ch + gap);
    Card({cx, cy, cx + cw, cy + ch});
    Text(stats[i].glyph, {cx + 18, cy + 16, cx + 38, cy + 36}, fIcon_.Get(), p_.text3);
    Text(stats[i].label, {cx + 42, cy + 16, cx + cw - 12, cy + 36}, fBody_.Get(), p_.text2);
    Text(stats[i].value, {cx + 18, cy + 40, cx + cw - 12, cy + 74}, fStat_.Get(), p_.text);
    Text(stats[i].sub, {cx + 18, cy + 76, cx + cw - 12, cy + 96}, fSmall_.Get(), p_.text3);
  }
  y += (4 / cols) * (ch + gap) + 6;

  // device + identity
  bool two = w >= 760;
  float colW = two ? (w - gap) / 2 : w;
  float y0 = y;
  {
    float cy = y, h = 250;
    Card({x, cy, x + colW, cy + h});
    float iy = cy + 18;
    Text(L"Device", {x + 20, iy, x + colW - 20, iy + 22}, fH2_.Get(), p_.text);
    iy += 36;
    KeyValue(x + 20, iy, colW - 40, L"Windows", Widen(app.sys.osName));
    KeyValue(x + 20, iy, colW - 40, L"Build", Widen(app.sys.osBuild));
    std::wstring ips;
    for (auto& ip : SysInfo::LocalIps()) ips += (ips.empty() ? L"" : L", ") + Widen(ip);
    KeyValue(x + 20, iy, colW - 40, L"Local IP", ips.empty() ? L"No network" : ips);
    KeyValue(x + 20, iy, colW - 40, L"Running for", FormatDuration(NowMs() - app.startedAt));
    KeyValue(x + 20, iy, colW - 40, L"CloudAx", L"v" CLOUDAX_VERSION_W L" · protocol v1");
    y = cy + h + gap;
  }
  {
    float cx = two ? x + colW + gap : x, cy = two ? y0 : y, h = 250;
    Card({cx, cy, cx + colW, cy + h});
    float iy = cy + 18;
    Text(L"Identity", {cx + 20, iy, cx + colW - 20, iy + 22}, fH2_.Get(), p_.text);
    iy += 34;
    Text(L"Key fingerprint (SHA-256)", {cx + 20, iy, cx + colW - 20, iy + 20}, fSmall_.Get(), p_.text3);
    iy += 24;
    D2D1_RECT_F fr{cx + 20, iy, cx + colW - 20, iy + 40};
    Fill(fr, p_.bg, 8);
    Stroke(fr, p_.line, 8);
    std::wstring fp = Widen(app.identity.fingerprint());
    Text(fp, {fr.left + 12, fr.top, fr.right - 12, fr.bottom}, fMono_.Get(), p_.text);
    iy += 52;
    Text(L"ECDSA P-256 key in Windows key storage. The private key can't be exported, so this PC can't be impersonated by copying files.",
         {cx + 20, iy, cx + colW - 20, iy + 60}, fSmall_.Get(), p_.text2, Align::Left, true);
    iy += 58;
    Button({cx + 20, iy, cx + 20 + ButtonWidth(L"Copy fingerprint", G_COPY), iy + 34}, L"Copy fingerprint", Btn::Normal,
           [this, fp] { CopyText(fp); }, G_COPY);
    if (two) y = std::max(y, cy + h + gap);
    else y = cy + h + gap;
  }

  float bx = x;
  float bw = ButtonWidth(L"Pair a browser", G_LINK);
  Button({bx, y, bx + bw, y + 38}, L"Pair a browser", Btn::Primary, [this] { Navigate(2); }, G_LINK);
  bx += bw + 10;
  bw = ButtonWidth(L"Open web panel", G_GLOBE);
  Button({bx, y, bx + bw, y + 38}, L"Open web panel", Btn::Normal, [this] {
    std::string url;
    {
      std::lock_guard lk(App::I().mu);
      url = App::I().cfg.webPanelUrl;
    }
    OpenUrl(Widen(url));
  }, G_GLOBE);
  y += 50;
}

// ---------------------------------------------------------------------- Folders

void MainWindow::PageFolders(float x, float& y, float w) {
  auto& app = App::I();
  float bw = ButtonWidth(L"Add folder", G_ADD);
  Button({x + w - bw, y + 2, x + w, y + 38}, L"Add folder", Btn::Primary, [this] { AddFolder(); }, G_ADD);
  Header(x, y, w - bw - 20, L"Shared folders", L"Only folders listed here can be reached by paired apps. Never the whole disk.");
  Callout(x, y, w,
          L"Deleted files go to this PC's Recycle Bin. \"Web access\" controls whether the browser panel can see a folder; "
          L"\"Read-only\" blocks uploads, renames and deletes for everyone.",
          p_.accent, G_INFO);

  std::vector<SharedFolder> folders;
  {
    std::lock_guard lk(app.mu);
    folders = app.cfg.folders;
  }
  if (folders.empty()) {
    Empty(x, y, w, G_FOLDER, L"Nothing shared yet", L"Click \"Add folder\" and pick a folder, e.g. Documents\\CloudAx.");
    return;
  }
  for (auto& f : folders) {
    float h = 74;
    Card({x, y, x + w, y + h});
    Fill({x + 18, y + 17, x + 58, y + 57}, Alpha(p_.accent, 0.14f), 10);
    Text(G_FOLDER, {x + 18, y + 17, x + 58, y + 57}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover, Align::Center);
    float right = x + w - 18;
    // remove
    Button({right - 36, y + 19, right, y + 55}, L"", Btn::Ghost, [this, id = f.id, n = f.name] {
      std::wstring q = L"Stop sharing \"" + Widen(n) + L"\"?\n\nThe files stay on this PC; paired apps just can't reach them any more.";
      if (MessageBoxW(hwnd_, q.c_str(), L"CloudAx", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
      auto& a = App::I();
      std::lock_guard lk(a.mu);
      std::erase_if(a.cfg.folders, [&](const SharedFolder& s) { return s.id == id; });
      a.SaveLocked();
      a.Log(0, L"Stopped sharing " + Widen(n));
    }, G_DELETE);
    right -= 52;
    auto toggle = [this](std::string id, bool SharedFolder::*field, std::wstring what) {
      return [id, field, what] {
        auto& a = App::I();
        std::lock_guard lk(a.mu);
        for (auto& s : a.cfg.folders)
          if (s.id == id) {
            s.*field = !(s.*field);
            a.Log(0, Widen(s.name) + L": " + what + (s.*field ? L" on" : L" off"));
          }
        a.SaveLocked();
      };
    };
    Toggle(right - 40, y + 26, f.readOnly, toggle(f.id, &SharedFolder::readOnly, L"read-only"));
    Text(L"Read-only", {right - 130, y + 20, right - 48, y + 54}, fSmall_.Get(), p_.text2, Align::Right);
    right -= 140;
    Toggle(right - 40, y + 26, f.webAccess, toggle(f.id, &SharedFolder::webAccess, L"web access"));
    Text(L"Web access", {right - 130, y + 20, right - 48, y + 54}, fSmall_.Get(), p_.text2, Align::Right);
    right -= 140;

    bool exists = GetFileAttributesW(f.path.c_str()) != INVALID_FILE_ATTRIBUTES;
    Text(Widen(f.name), {x + 72, y + 16, right, y + 38}, fBold_.Get(), p_.text);
    Text(exists ? f.path : f.path + L"  (missing)", {x + 72, y + 38, right, y + 58}, fSmall_.Get(), exists ? p_.text3 : p_.bad);
    y += h + 10;
  }
}

// ---------------------------------------------------------------------- Pairing

void MainWindow::CopyRow(float x, float& y, float w, std::wstring_view label, std::wstring_view value, bool copy, IDWriteTextFormat* vf) {
  Text(label, {x, y, x + 140, y + 36}, fBody_.Get(), p_.text3);
  float cw = copy ? ButtonWidth(L"Copy", G_COPY) : 0;
  Text(value, {x + 140, y, x + w - cw - 12, y + 36}, vf ? vf : fBold_.Get(), p_.text);
  if (copy) Button({x + w - cw, y + 1, x + w, y + 35}, L"Copy", Btn::Normal, [this, v = std::wstring(value)] { CopyText(v); }, G_COPY);
  y += 42;
}

void MainWindow::PagePairing(float x, float& y, float w) {
  Header(x, y, w, L"Pair a device", L"Link this PC with your phone, Chromebox or another PC. Pairing is done once and can be removed any time.");

  // segmented tabs
  int pending = App::I().PendingRequests();
  std::wstring t0 = L"Receive pairing request" + (pending ? L"  (" + std::to_wstring(pending) + L")" : std::wstring());
  const wchar_t* labels[] = {t0.c_str(), L"Send pairing request"};
  const wchar_t* glyphs[] = {L"\uE896", L"\uE898"};
  float tw = (w - 8) / 2;
  Fill({x, y, x + w, y + 52}, p_.panel2, 14);
  for (int i = 0; i < 2; i++) {
    D2D1_RECT_F r{x + 4 + i * tw, y + 4, x + 4 + (i + 1) * tw, y + 48};
    bool on = pairTab_ == i, hov = Hover(r);
    if (on) {
      Fill(r, p_.panel, 11);
      Stroke(r, p_.line, 11);
    } else if (hov) {
      Fill(r, Alpha(p_.panel, 0.5f), 11);
    }
    D2D1_COLOR_F c = on ? (light_ ? p_.accent : p_.accentHover) : p_.text2;
    float lw = Measure(labels[i], fBold_.Get()) + 28;
    float lx = r.left + (tw - lw) / 2;
    Text(glyphs[i], {lx, r.top, lx + 22, r.bottom}, fIcon_.Get(), c);
    Text(labels[i], {lx + 28, r.top, r.right, r.bottom}, on ? fBold_.Get() : fBody_.Get(), c);
    AddHit(r, [this, i] {
      pairTab_ = i;
      InvalidateRect(hwnd_, nullptr, FALSE);
    });
  }
  y += 70;
  if (pairTab_ == 0) PairReceive(x, y, w);
  else PairSend(x, y, w);
}

void MainWindow::PairReceive(float x, float& y, float w) {
  auto& app = App::I();
  bool lan;
  int lanPort;
  PairingCode pc;
  std::vector<PairRequest> reqs;
  {
    std::lock_guard lk(app.mu);
    lan = app.cfg.lanEnabled && app.lanRunning;
    lanPort = app.cfg.lanPort;
    pc = app.pairing;
    if (!pc.code.empty() && NowMs() > pc.expiresAt) app.pairing = pc = {};
    app.PruneRequestsLocked();
    for (auto& r : app.requests)
      if (r.state == 0) reqs.push_back(r);
  }

  // --- requests first: they need an answer
  if (!reqs.empty()) {
    Text(L"Waiting for your answer", {x, y, x + w, y + 22}, fH2_.Get(), p_.text);
    y += 32;
    for (auto& r : reqs) {
      float h = 92;
      Card({x, y, x + w, y + h});
      Stroke({x, y, x + w, y + h}, p_.accent, 14, 1.5f);
      Fill({x + 18, y + 18, x + 58, y + 58}, Alpha(p_.accent, 0.14f), 10);
      const wchar_t* g = r.platform == "android" ? G_PHONE : r.platform == "windows" ? G_PC : G_GLOBE;
      Text(g, {x + 18, y + 18, x + 58, y + 58}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover, Align::Center);
      float ab = ButtonWidth(L"Accept", L"\uE73E"), rb = ButtonWidth(L"Reject", G_CANCEL);
      Button({x + w - 18 - ab, y + 28, x + w - 18, y + 64}, L"Accept", Btn::Primary, [this, id = r.id] {
        std::string err;
        if (!App::I().AnswerPairRequest(id, true, err)) MessageBoxW(hwnd_, Widen(err).c_str(), L"CloudAx", MB_ICONWARNING);
        Remotes::I().RefreshNow();
      }, L"\uE73E");
      Button({x + w - 28 - ab - rb, y + 28, x + w - 28 - ab, y + 64}, L"Reject", Btn::Normal, [this, id = r.id] {
        std::string err;
        App::I().AnswerPairRequest(id, false, err);
      }, G_CANCEL);
      float right = x + w - 40 - ab - rb;
      Text(Widen(r.name) + L" wants to pair", {x + 72, y + 14, right, y + 36}, fBold_.Get(), p_.text);
      int64_t left = std::max<int64_t>(0, (r.expiresAt - NowMs()) / 1000);
      Text(Widen(r.platform) + L" · from " + Widen(r.ip) + L" · " + std::to_wstring(left) + L" s left", {x + 72, y + 36, right, y + 56}, fSmall_.Get(),
           p_.text3);
      Text(L"Key " + Widen(r.fingerprint), {x + 72, y + 56, right, y + 76}, fSmall_.Get(), p_.text3);
      y += h + 10;
    }
    Text(L"Only accept a device you are pairing right now. Compare the key with the one shown on that device.", {x, y, x + w, y + 22},
         fSmall_.Get(), p_.text3);
    y += 36;
  }

  // --- how others find this PC
  std::vector<std::string> ips = SysInfo::LanIps();
  std::string net = SysInfo::NetworkName();
  float h = 34 + 42.f * (float)(std::max<size_t>(1, ips.size()) + 3) + 10;
  Card({x, y, x + w, y + h});
  float cy = y + 18;
  Text(L"This PC", {x + 20, cy, x + w - 20, cy + 22}, fH2_.Get(), p_.text);
  cy += 34;
  std::wstring name;
  {
    std::lock_guard lk(app.mu);
    name = Widen(app.cfg.deviceName);
  }
  CopyRow(x + 20, cy, w - 40, L"Name", name, false);
  if (ips.empty()) CopyRow(x + 20, cy, w - 40, L"IP address", L"Not connected to a network", false);
  for (auto& ip : ips) CopyRow(x + 20, cy, w - 40, L"IP address", Widen(ip) + L":" + std::to_wstring(lanPort), true, fMono_.Get());
  CopyRow(x + 20, cy, w - 40, L"Wi-Fi / network", net.empty() ? L"Unknown" : Widen(net), false);
  CopyRow(x + 20, cy, w - 40, L"Device key", Widen(app.identity.fingerprint()), true, fMono_.Get());
  y += h + 16;

  if (!lan) {
    Callout(x, y, w - 210, L"Other devices can't reach this PC yet: network access is off. Browsers on this PC work without it.", p_.warn, G_WIFI);
    float bw = ButtonWidth(L"Allow on this network", G_WIFI);
    Button({x + w - bw, y - 16 - 46, x + w, y - 16 - 8}, L"Allow on this network", Btn::Primary, [this] { ToggleLan(); }, G_WIFI);
  } else if (fw_.blocked()) {
    Callout(x, y, w - 130, L"Windows Firewall is blocking other devices from reaching this PC. Fix it once and devices on your Wi-Fi can connect.",
            p_.warn, G_WARN);
    float bw = ButtonWidth(L"Fix", G_SHIELD);
    Button({x + w - bw, y - 16 - 46, x + w, y - 16 - 8}, L"Fix", Btn::Primary, [this] { FixFirewall(); }, G_SHIELD);
  }

  // --- pairing code
  h = pc.code.empty() ? 168.f : 236.f;
  Card({x, y, x + w, y + h});
  cy = y + 18;
  Text(L"Pairing code", {x + 20, cy, x + w - 20, cy + 22}, fH2_.Get(), p_.text);
  cy += 30;
  if (pc.code.empty()) {
    Text(L"Or create a one-time code and type it on the other device, together with the IP address above.", {x + 20, cy, x + w - 20, cy + 22},
         fBody_.Get(), p_.text2);
    cy += 40;
    float bw = ButtonWidth(L"Create pairing code", G_ADD) + 10;
    Button({x + 20, cy, x + 20 + bw, cy + 42}, L"Create pairing code", Btn::Primary, [] { App::I().NewPairingCode(); }, G_ADD);
  } else {
    std::wstring code = Widen(pc.code.substr(0, 4) + "-" + pc.code.substr(4));
    Text(code, {x, cy, x + w, cy + 70}, fCode_.Get(), p_.text, Align::Center);
    cy += 76;
    int64_t left = std::max<int64_t>(0, (pc.expiresAt - NowMs()) / 1000);
    wchar_t buf[64];
    swprintf_s(buf, L"Expires in %lld:%02lld · single use", left / 60, left % 60);
    Text(buf, {x, cy, x + w, cy + 22}, fBody_.Get(), left < 60 ? p_.warn : p_.text3, Align::Center);
    cy += 34;
    float b1 = ButtonWidth(L"Copy code", G_COPY), b2 = ButtonWidth(L"New code", G_REFRESH), b3 = ButtonWidth(L"Cancel", G_CANCEL);
    float bx = x + (w - b1 - b2 - b3 - 20) / 2;
    Button({bx, cy, bx + b1, cy + 38}, L"Copy code", Btn::Normal, [this, c = Widen(pc.code.substr(0, 4) + "-" + pc.code.substr(4))] { CopyText(c); }, G_COPY);
    bx += b1 + 10;
    Button({bx, cy, bx + b2, cy + 38}, L"New code", Btn::Normal, [] { App::I().NewPairingCode(); }, G_REFRESH);
    bx += b2 + 10;
    Button({bx, cy, bx + b3, cy + 38}, L"Cancel", Btn::Ghost, [] { App::I().CancelPairing(); }, G_CANCEL);
  }
  y += h + 16;

  if (reqs.empty()) {
    Callout(x, y, w,
            L"Waiting for requests. On the other device open CloudAx → Pair a device → Send pairing request and pick this PC. "
            L"It shows up here to accept or reject.",
            p_.accent, G_INFO);
  }
  Callout(x, y, w,
          L"New devices start read-only. Allow uploads or deletes under Connected apps. Codes expire after 5 minutes, requests after 2.",
          p_.warn, G_SHIELD);
}

void MainWindow::PairSend(float x, float& y, float w) {
  auto& app = App::I();
  auto& R = Remotes::I();
  std::vector<Peer> peers;
  std::vector<RemoteLink> links;
  {
    std::lock_guard lk(app.mu);
    peers = app.peers;
    links = app.cfg.remotes;
  }
  std::vector<ScanHit> hits;
  std::vector<Outgoing> out;
  {
    std::lock_guard lk(R.mu);
    hits = R.scan;
    out = R.outgoing;
  }
  // discovery + scan, one row per device
  struct Row {
    std::string id, name, platform, fp, ip;
    int port;
  };
  std::vector<Row> rows;
  for (auto& p : peers) rows.push_back({p.id, p.name, p.platform, p.fingerprint, p.ip, p.tlsPort});
  for (auto& h : hits)
    if (std::none_of(rows.begin(), rows.end(), [&](const Row& r) { return r.id == h.id; }))
      rows.push_back({h.id, h.name, h.platform, h.fingerprint, h.ip, h.port});

  bool scanning = R.scanning;
  float sb = ButtonWidth(scanning ? L"Scanning…" : L"Scan network", scanning ? G_REFRESH : L"\uE721");
  Text(L"Devices on this network", {x, y, x + w - sb - 20, y + 38}, fH2_.Get(), p_.text);
  Button({x + w - sb, y, x + w, y + 38}, scanning ? L"Scanning…" : L"Scan network", Btn::Normal, [] { Remotes::I().Scan(); },
         scanning ? G_REFRESH : L"\uE721", !scanning);
  y += 50;
  if (rows.empty()) {
    Empty(x, y, w, G_WIFI, scanning ? L"Scanning this network…" : L"No other CloudAx devices found yet",
          L"Open CloudAx on the other device (phone: turn on Share), then press Scan network.");
  }
  for (auto& r : rows) {
    bool paired = std::any_of(links.begin(), links.end(), [&](const RemoteLink& l) { return l.deviceId == r.id; });
    float h = 72;
    Card({x, y, x + w, y + h});
    const wchar_t* g = r.platform == "android" ? G_PHONE : r.platform == "windows" ? G_PC : G_GLOBE;
    Fill({x + 18, y + 16, x + 58, y + 56}, Alpha(p_.accent, 0.14f), 10);
    Text(g, {x + 18, y + 16, x + 58, y + 56}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover, Align::Center);
    float b1 = ButtonWidth(L"Send request", L"\uE898"), b2 = ButtonWidth(L"Use code", G_LINK);
    bool ready = r.port > 0 && !paired;
    if (!paired) {
      Button({x + w - 18 - b1, y + 18, x + w - 18, y + 54}, L"Send request", Btn::Primary,
             [ip = r.ip, port = r.port, fp = r.fp] { Remotes::I().SendRequest(ip, port, fp); }, L"\uE898", ready);
      Button({x + w - 28 - b1 - b2, y + 18, x + w - 28 - b1, y + 54}, L"Use code", Btn::Normal,
             [this, r] { PairRemote(r.ip, r.port, r.fp, r.name); }, G_LINK, ready);
    }
    float right = x + w - 40 - b1 - b2;
    Text(Widen(r.name), {x + 72, y + 14, right, y + 36}, fBold_.Get(), p_.text);
    std::wstring sub = Widen(r.platform) + L" · " + Widen(r.ip) +
                       (paired ? L" · already paired" : r.port > 0 ? L" · ready" : L" · not accepting connections (phone: turn on Share)");
    Text(sub, {x + 72, y + 36, right, y + 56}, fSmall_.Get(), paired ? p_.ok : r.port > 0 ? p_.text3 : p_.warn);
    y += h + 10;
  }
  y += 8;

  // by address
  float h = 120;
  Card({x, y, x + w, y + h});
  Text(L"Pair by IP address", {x + 20, y + 18, x + w - 20, y + 40}, fH2_.Get(), p_.text);
  Text(L"Not in the list? Type the address the other device shows under Pair a device → Receive pairing request (e.g. 192.168.1.23:47102). "
       L"Add its pairing code, or leave the code empty to send a request.",
       {x + 20, y + 44, x + w - 220, y + 104}, fBody_.Get(), p_.text2, Align::Left, true, false);
  float bw = ButtonWidth(L"Enter IP address", G_ADD);
  Button({x + w - 20 - bw, y + 42, x + w - 20, y + 80}, L"Enter IP address", Btn::Primary, [this] { PairByAddress(); }, G_ADD);
  y += h + 16;

  if (!out.empty()) {
    Text(L"Sent requests", {x, y, x + w, y + 22}, fH2_.Get(), p_.text);
    y += 32;
    for (auto& o : out) {
      float rh = 60;
      Card({x, y, x + w, y + rh});
      const wchar_t* st[] = {L"Connecting…", L"Waiting — accept it on the other device", L"Paired", L"Rejected", L"Failed"};
      D2D1_COLOR_F col = o.state == 2 ? p_.ok : o.state >= 3 ? p_.bad : p_.accent;
      Dot(x + 26, y + rh / 2, 5, col);
      Text(Widen(o.name) + L"  ·  " + Widen(o.host) + L":" + std::to_wstring(o.port), {x + 44, y + 8, x + w - 20, y + 30}, fBold_.Get(), p_.text);
      Text(o.error.empty() ? st[std::clamp(o.state, 0, 4)] : Widen(o.error), {x + 44, y + 30, x + w - 20, y + 52}, fSmall_.Get(),
           o.state >= 3 ? p_.bad : p_.text3);
      y += rh + 8;
    }
  }
}

void MainWindow::PairByAddress() {
  auto a = InputBox(hwnd_, L"Pair by IP address", L"Address of the other device (shown on it under Receive pairing request), e.g. 192.168.1.23:47102");
  if (!a || a->empty()) return;
  std::string s = Narrow(*a), host;
  int port = 47102;
  if (s.rfind("https://", 0) == 0) s = s.substr(8);
  while (!s.empty() && (s.back() == '/' || s.back() == ' ')) s.pop_back();
  while (!s.empty() && s.front() == ' ') s.erase(s.begin());
  size_t c = s.rfind(':');
  if (c != std::string::npos && s.find(':') == c) {
    host = s.substr(0, c);
    port = atoi(s.c_str() + c + 1);
  } else {
    host = s;
  }
  if (host.empty() || port <= 0 || port > 65535) {
    MessageBoxW(hwnd_, L"That doesn't look like an address.", L"CloudAx", MB_ICONWARNING);
    return;
  }
  auto code = InputBox(hwnd_, L"Pairing code (optional)",
                       L"Pairing code shown on the other device. Leave it empty to send a pairing request instead, then accept it there.");
  if (!code) return;
  if (code->empty()) {
    Remotes::I().SendRequest(host, port, "");
    return;
  }
  HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
  std::string seenName, seen, err;
  bool ok = Remotes::I().Probe(host, port, seenName, seen, err) && Remotes::I().Pair(host, port, seen, Narrow(*code), err);
  SetCursor(old);
  if (!ok) MessageBoxW(hwnd_, (L"Pairing failed:\n\n" + Widen(err)).c_str(), L"CloudAx", MB_ICONWARNING);
  else MessageBoxW(hwnd_, (L"Paired with " + Widen(seenName) + L".").c_str(), L"CloudAx", MB_ICONINFORMATION);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------------- Connected apps

void MainWindow::PageApps(float x, float& y, float w) {
  auto& app = App::I();
  Header(x, y, w, L"Connected apps", L"Browsers and devices paired with this PC, and what each one may do.");
  std::vector<Client> clients;
  {
    std::lock_guard lk(app.mu);
    clients = app.cfg.clients;
  }
  if (clients.empty()) {
    Empty(x, y, w, G_PEOPLE, L"No apps paired yet", L"Go to Pairing to connect your browser to this PC.");
    float bw = ButtonWidth(L"Pair a device", G_LINK);
    Button({x + (w - bw) / 2, y, x + (w + bw) / 2, y + 38}, L"Pair a device", Btn::Primary, [this] { Navigate(2); }, G_LINK);
    y += 50;
    return;
  }
  static const char* perms[] = {"files.read", "files.write", "files.delete", "diagnostics", "pairing"};
  for (auto& c : clients) {
    float h = 132;
    Card({x, y, x + w, y + h});
    Fill({x + 18, y + 18, x + 58, y + 58}, p_.panel2, 10);
    Text(c.platform == "android" ? G_PHONE : G_GLOBE, {x + 18, y + 18, x + 58, y + 58}, fIcon_.Get(), p_.text2, Align::Center);
    float rw = ButtonWidth(L"Revoke", G_DELETE);
    Button({x + w - 18 - rw, y + 20, x + w - 18, y + 54}, L"Revoke", Btn::Danger, [this, id = c.id, n = c.name] {
      std::wstring q = L"Revoke \"" + Widen(n) + L"\"?\n\nIt loses all access immediately and must be paired again.";
      if (MessageBoxW(hwnd_, q.c_str(), L"CloudAx", MB_YESNO | MB_ICONWARNING) != IDYES) return;
      auto& a = App::I();
      std::lock_guard lk(a.mu);
      std::erase_if(a.cfg.clients, [&](const Client& k) { return k.id == id; });
      a.SaveLocked();
      a.Log(1, L"Revoked " + Widen(n));
    }, G_DELETE);
    Text(Widen(c.name), {x + 72, y + 16, x + w - rw - 40, y + 38}, fBold_.Get(), p_.text);
    std::wstring meta = L"Paired " + FormatAgo(c.pairedAt) + L" · last active " + FormatAgo(c.lastSeen);
    Text(meta, {x + 72, y + 38, x + w - rw - 40, y + 58}, fSmall_.Get(), p_.text3);
    if (!c.fingerprint.empty())
      Text(L"Key " + Widen(c.fingerprint), {x + 72, y + 56, x + w - rw - 40, y + 74}, fSmall_.Get(), p_.text3);

    // permission chips
    float px = x + 72, py = y + 86;
    for (auto p : perms) {
      // "Manage pairing" lets a browser (e.g. a Chromebox) pair devices for this PC; phones have their own screen.
      if (std::string(p) == "pairing" && c.platform != "web" && c.platform != "chromeos") continue;
      bool on = c.can(p);
      std::wstring label = PermLabel(p);
      float cw = Measure(label, fSmall_.Get()) + (on ? 40 : 26);
      D2D1_RECT_F r{px, py, px + cw, py + 30};
      bool hov = Hover(r);
      if (on) Fill(r, Alpha(p_.accent, hov ? 0.26f : 0.16f), 15);
      else {
        Fill(r, hov ? p_.panel2 : Alpha(p_.panel2, 0), 15);
        Stroke(r, p_.line2, 15);
      }
      D2D1_COLOR_F fg = on ? (light_ ? p_.accent : p_.accentHover) : p_.text3;
      if (on) Text(L"", {px + 9, py, px + 27, py + 30}, fIcon_.Get(), fg);
      Text(label, {px + (on ? 28 : 13), py, px + cw, py + 30}, fSmall_.Get(), fg);
      AddHit(r, [id = c.id, perm = std::string(p), on, label] {
        auto& a = App::I();
        std::lock_guard lk(a.mu);
        for (auto& k : a.cfg.clients) {
          if (k.id != id) continue;
          if (on) std::erase(k.permissions, perm);
          else k.permissions.push_back(perm);
          a.Log(on ? 0 : 1, Widen(k.name) + L": " + label + (on ? L" removed" : L" allowed"));
        }
        a.SaveLocked();
      });
      px += cw + 8;
    }
    y += h + 10;
  }
  Text(L"Click a permission to turn it on or off. Changes apply to the next request; paired apps cannot change their own permissions.",
       {x, y, x + w, y + 40}, fSmall_.Get(), p_.text3, Align::Left, true);
  y += 40;
}

// ---------------------------------------------------------------------- Nearby

void MainWindow::PageNearby(float x, float& y, float w) {
  auto& app = App::I();
  Header(x, y, w, L"Nearby devices", L"Other CloudAx devices announcing themselves on this local network.");
  std::vector<Peer> peers;
  {
    std::lock_guard lk(app.mu);
    peers = app.peers;
  }
  if (peers.empty()) {
    Empty(x, y, w, G_WIFI, L"No other CloudAx devices found",
          L"Devices appear here when CloudAx runs on them on the same Wi-Fi or LAN. Checking every 5 seconds.");
    Callout(x, y, w,
            L"Discovery uses UDP multicast 239.255.67.88:47101 and never leaves your network. If Windows asked about "
            L"firewall access, allow CloudAx on Private networks.",
            p_.accent, G_INFO);
    return;
  }
  for (auto& p : peers) {
    float h = 70;
    Card({x, y, x + w, y + h});
    const wchar_t* g = p.platform == "android" ? G_PHONE : p.platform == "web" ? G_GLOBE : G_PC;
    Fill({x + 18, y + 15, x + 58, y + 55}, Alpha(p_.accent, 0.14f), 10);
    Text(g, {x + 18, y + 15, x + 58, y + 55}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover, Align::Center);
    Text(Widen(p.name), {x + 72, y + 14, x + w - 200, y + 36}, fBold_.Get(), p_.text);
    Text(Widen(p.platform) + L" · " + Widen(p.ip) + L" · key " + Widen(p.fingerprint), {x + 72, y + 36, x + w - 200, y + 56},
         fSmall_.Get(), p_.text3);
    Dot(x + w - 150, y + 35, 4, p_.ok);
    Text(L"Seen " + FormatAgo(p.lastSeen), {x + w - 140, y, x + w - 18, y + h}, fSmall_.Get(), p_.text2);
    y += h + 10;
  }
  Text(L"Seeing a device here does not give it any access. Pair it explicitly to connect.", {x, y, x + w, y + 22}, fSmall_.Get(),
       p_.text3);
  y += 26;
}

// ---------------------------------------------------------------------- Activity

void MainWindow::PageActivity(float x, float& y, float w) {
  auto& app = App::I();
  float bw = ButtonWidth(L"Open log file", G_OPEN);
  Button({x + w - bw, y + 2, x + w, y + 38}, L"Open log file", Btn::Normal, [this] { OpenUrl(AppDataDir() + L"\\cloudax.log"); }, G_OPEN);
  Header(x, y, w - bw - 20, L"Activity", L"What happened on this PC's CloudAx agent. Tokens and codes are never logged.");
  std::vector<LogLine> lines;
  {
    std::lock_guard lk(app.logMu);
    lines.assign(app.logs.begin(), app.logs.begin() + std::min<size_t>(app.logs.size(), 200));
  }
  if (lines.empty()) {
    Empty(x, y, w, G_HISTORY, L"No activity yet", L"Pairing, transfers and changes will show up here.");
    return;
  }
  float h = 20 + lines.size() * 38.f;
  Card({x, y, x + w, y + h});
  float ly = y + 10;
  for (auto& l : lines) {
    D2D1_COLOR_F c = l.level == 2 ? p_.bad : l.level == 1 ? p_.warn : p_.ok;
    Dot(x + 24, ly + 19, 4, c);
    SYSTEMTIME st;
    FILETIME ft;
    ULARGE_INTEGER u;
    u.QuadPart = (uint64_t)(l.time + 11644473600000LL) * 10000ULL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    FILETIME lft;
    FileTimeToLocalFileTime(&ft, &lft);
    FileTimeToSystemTime(&lft, &st);
    wchar_t ts[16];
    swprintf_s(ts, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    Text(ts, {x + 38, ly, x + 110, ly + 38}, fMono_.Get(), p_.text3);
    Text(l.text, {x + 116, ly, x + w - 16, ly + 38}, fBody_.Get(), p_.text);
    ly += 38;
  }
  y += h + 10;
}

// ---------------------------------------------------------------------- Settings

void MainWindow::PageSettings(float x, float& y, float w) {
  auto& app = App::I();
  Header(x, y, w, L"Settings", L"");
  Config c;
  {
    std::lock_guard lk(app.mu);
    c = app.cfg;
  }

  // device name
  float h = 120;
  Card({x, y, x + w, y + h});
  Text(L"Device name", {x + 20, y + 16, x + w, y + 38}, fH2_.Get(), p_.text);
  Text(L"How this PC appears to your other devices and the web panel.", {x + 20, y + 38, x + w, y + 58}, fSmall_.Get(), p_.text3);
  float bw = ButtonWidth(L"Save", G_SAVE);
  D2D1_RECT_F box{x + 20, y + 68, x + w - 36 - bw, y + 104};
  Fill(box, p_.bg, 6);
  Stroke(box, GetFocus() == edit_ ? p_.accent : p_.line2, 6);
  Button({x + w - 20 - bw, y + 68, x + w - 20, y + 104}, L"Save", Btn::Primary, [this] { SaveDeviceName(); }, G_SAVE);
  // place the native edit control inside the box (pixels)
  float k = dpi_ / 96.f;
  RECT er{(LONG)((box.left + 10) * k), (LONG)((box.top + 9) * k), (LONG)((box.right - 10) * k), (LONG)((box.bottom - 8) * k)};
  bool inView = box.top >= 0 && box.bottom <= H_;
  editVisible_ = inView;
  if (inView && memcmp(&er, &editRect_, sizeof er) != 0) {
    editRect_ = er;
    MoveWindow(edit_, er.left, er.top, er.right - er.left, er.bottom - er.top, TRUE);
  }
  if (GetFocus() != edit_) {
    wchar_t cur[128];
    GetWindowTextW(edit_, cur, 128);
    if (Widen(c.deviceName) != cur) SetWindowTextW(edit_, Widen(c.deviceName).c_str());
  }
  y += h + 14;

  // behaviour
  bool packaged = IsPackaged();
  h = 150;
  Card({x, y, x + w, y + h});
  Text(L"Keep running in the tray when closed", {x + 20, y + 18, x + w - 80, y + 40}, fBold_.Get(), p_.text);
  Text(L"Paired apps can only reach this PC while CloudAx is running.", {x + 20, y + 40, x + w - 80, y + 60}, fSmall_.Get(), p_.text3);
  Toggle(x + w - 60, y + 26, c.closeToTray, [] {
    auto& a = App::I();
    std::lock_guard lk(a.mu);
    a.cfg.closeToTray = !a.cfg.closeToTray;
    a.SaveLocked();
  });
  Fill({x + 20, y + 74, x + w - 20, y + 75}, p_.line);
  Text(L"Start with Windows", {x + 20, y + 88, x + w - 80, y + 110}, fBold_.Get(), p_.text);
  Text(packaged ? L"Managed by Windows: Settings > Apps > Startup." : L"Starts minimized in the tray when you sign in.",
       {x + 20, y + 110, x + w - 80, y + 130}, fSmall_.Get(), p_.text3);
  Toggle(x + w - 60, y + 96, c.startWithWindows, [this] {
    auto& a = App::I();
    bool on;
    {
      std::lock_guard lk(a.mu);
      on = !a.cfg.startWithWindows;
    }
    if (!App::SetRunAtStartup(on)) {
      MessageBoxW(hwnd_, L"Windows did not allow changing the startup setting.", L"CloudAx", MB_ICONWARNING);
      return;
    }
    std::lock_guard lk(a.mu);
    a.cfg.startWithWindows = on;
    a.SaveLocked();
  }, !packaged);
  y += h + 14;

  // local network access
  h = 112;
  bool fwWarn = app.lanRunning && fw_.blocked();
  Card({x, y, x + w, y + h + (fwWarn ? 52.f : 0.f)});
  Text(L"Allow phones and devices on this network", {x + 20, y + 18, x + w - 80, y + 40}, fBold_.Get(), p_.text);
  std::wstring lanSub;
  D2D1_COLOR_F lanColor = p_.text3;
  if (app.lanRunning) {
    std::wstring ip;
    for (auto& a : SysInfo::LocalIps())
      if (a.find(':') == std::string::npos) {
        ip = Widen(a);
        break;
      }
    lanSub = L"On · https://" + (ip.empty() ? L"this-pc" : ip) + L":" + std::to_wstring(c.lanPort) + L" · TLS 1.2, pinned to this PC's key";
    lanColor = p_.ok;
  } else if (!app.lanError.empty() && c.lanEnabled) {
    lanSub = L"Could not start: " + Widen(app.lanError);
    lanColor = p_.bad;
  } else {
    lanSub = L"Off. Paired phones can only reach this PC when this is on.";
  }
  Text(lanSub, {x + 20, y + 40, x + w - 80, y + 60}, fSmall_.Get(), lanColor);
  Text(L"Web panel for a Chromebox or another computer: open the address above in Chrome and accept the certificate warning once "
       L"(it's this PC's own key). Only devices paired with a code get access; the firewall rule is for Private networks only.",
       {x + 20, y + 64, x + w - 80, y + 100}, fSmall_.Get(), p_.text3, Align::Left, true);
  Toggle(x + w - 60, y + 26, c.lanEnabled, [this] { ToggleLan(); });
  if (fwWarn) {
    std::wstring why = !fw_.publicNetworks.empty()
                           ? L"Windows Firewall blocks phones: \"" + fw_.publicNetworks[0] + L"\" is set to Public."
                           : L"Windows Firewall blocks phones: CloudAx isn't allowed on private networks yet.";
    D2D1_RECT_F wr{x + 20, y + 104, x + w - 20, y + 150};
    Fill(wr, Alpha(p_.warn, light_ ? 0.10f : 0.14f), 8);
    Text(G_WARN, {wr.left + 12, wr.top, wr.left + 32, wr.bottom}, fIcon_.Get(), p_.warn);
    float fb = ButtonWidth(L"Fix", G_SHIELD);
    Text(why, {wr.left + 40, wr.top, wr.right - fb - 20, wr.bottom}, fSmall_.Get(), p_.text);
    Button({wr.right - fb - 6, wr.top + 6, wr.right - 6, wr.bottom - 6}, L"Fix", Btn::Primary, [this] { FixFirewall(); }, G_SHIELD);
    h += 52;
  }
  y += h + 14;

  // about
  h = 194;
  Card({x, y, x + w, y + h});
  float iy = y + 18;
  Text(L"About", {x + 20, iy, x + w, iy + 22}, fH2_.Get(), p_.text);
  iy += 34;
  KeyValue(x + 20, iy, w - 40, L"Version", L"CloudAx for Windows " CLOUDAX_VERSION_W);
  KeyValue(x + 20, iy, w - 40, L"Web panel", Widen(c.webPanelUrl));
  KeyValue(x + 20, iy, w - 40, L"Data folder", AppDataDir());
  float b = ButtonWidth(L"Open data folder", G_OPEN);
  Button({x + 20, iy + 2, x + 20 + b, iy + 36}, L"Open data folder", Btn::Normal, [this] { OpenUrl(AppDataDir()); }, G_OPEN);
  y += h + 14;
}

// ---------------------------------------------------------------------- Phones & devices (this PC as a client)

static std::string JoinPath(const std::string& parent, const std::string& name) { return parent == "/" ? "/" + name : parent + "/" + name; }

void MainWindow::PageRemotes(float x, float& y, float w) {
  auto& R = Remotes::I();
  bool browsing;
  {
    std::lock_guard lk(R.mu);
    browsing = !R.browse.deviceId.empty();
  }
  if (browsing) return PageBrowse(x, y, w);

  auto& app = App::I();
  std::vector<RemoteLink> links;
  std::vector<Peer> peers;
  {
    std::lock_guard lk(app.mu);
    links = app.cfg.remotes;
    peers = app.peers;
  }
  std::map<std::string, RemoteStatus> status;
  {
    std::lock_guard lk(R.mu);
    status = R.status;
  }

  float bw = ButtonWidth(L"Pair a device", G_ADD);
  Button({x + w - bw, y + 2, x + w, y + 38}, L"Pair a device", Btn::Normal, [this] { pairTab_ = 1; Navigate(2); }, G_ADD);
  Header(x, y, w - bw - 20, L"Phones & devices", L"Open folders that your phones and other devices (e.g. a Chromebox) share with this PC.");

  if (links.empty()) {
    Empty(x, y, w, G_PHONE, L"No phones paired yet",
          L"Pair a device → Send pairing request, pick the phone and accept on the phone. Its shared folders then show up here.");
  }
  for (auto& l : links) {
    RemoteStatus s = status[l.deviceId];
    float h = 78 + (s.online && !s.revoked ? s.folders.size() * 48.f : 0.f) + (!s.error.empty() ? 26.f : 0.f);
    Card({x, y, x + w, y + h});
    Fill({x + 18, y + 18, x + 58, y + 58}, Alpha(p_.accent, 0.14f), 10);
    Text(l.platform == "android" ? G_PHONE : G_PC, {x + 18, y + 18, x + 58, y + 58}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover, Align::Center);
    float rw = ButtonWidth(L"Remove", G_DELETE);
    Button({x + w - 18 - rw, y + 20, x + w - 18, y + 54}, L"Remove", Btn::Danger, [this, id = l.deviceId, n = l.name] {
      std::wstring q = L"Remove \"" + Widen(n) + L"\"?\n\nThis PC forgets the phone and gives up its access. You can pair again any time.";
      if (MessageBoxW(hwnd_, q.c_str(), L"CloudAx", MB_YESNO | MB_ICONQUESTION) == IDYES) Remotes::I().Forget(id);
    }, G_DELETE);
    Text(Widen(l.name), {x + 72, y + 16, x + w - rw - 40, y + 38}, fBold_.Get(), p_.text);
    std::wstring line = !s.checked ? L"Checking…"
                        : s.revoked ? L"Access removed on the phone"
                        : s.online  ? L"Online · " + std::to_wstring(s.latencyMs) + L" ms · " + Widen(s.os)
                                    : L"Offline · open CloudAx on the phone with sharing on";
    Dot(x + 76, y + 48, 4, s.online && !s.revoked ? p_.ok : s.revoked ? p_.bad : p_.text3);
    Text(line, {x + 86, y + 38, x + w - rw - 40, y + 58}, fSmall_.Get(), p_.text3);
    float fy = y + 70;
    if (!s.error.empty()) {
      Text(Widen(s.error), {x + 72, fy, x + w - 18, fy + 22}, fSmall_.Get(), s.revoked ? p_.bad : p_.warn);
      fy += 26;
    }
    if (s.online && !s.revoked) {
      for (auto& f : s.folders) {
        Fill({x + 72, fy, x + w - 18, fy + 1}, p_.line);
        Text(G_FOLDER, {x + 72, fy + 4, x + 96, fy + 44}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover);
        Text(Widen(f.name) + (f.readOnly ? L"  · read-only" : L""), {x + 102, fy + 4, x + w - 140, fy + 44}, fBody_.Get(), p_.text);
        float ob = ButtonWidth(L"Open");
        Button({x + w - 18 - ob, fy + 8, x + w - 18, fy + 40}, L"Open", Btn::Primary,
               [id = l.deviceId, fid = f.id, fn = f.name] { Remotes::I().Open(id, fid, fn, "/"); }, nullptr, s.can("files.read"));
        fy += 48;
      }
    }
    y += h + 10;
  }

  // browsers sharing folders through this PC (relay; only while their CloudAx tab is open)
  auto browsers = relay::Online();
  if (!browsers.empty()) {
    y += 8;
    Text(L"Browsers sharing with this PC", {x, y, x + w, y + 22}, fH2_.Get(), p_.text);
    y += 30;
    for (auto& b : browsers) {
      float h = 70 + b.shares.size() * 48.f;
      Card({x, y, x + w, y + h});
      Text(G_GLOBE, {x + 18, y + 14, x + 58, y + 54}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover, Align::Center);
      Text(Widen(b.clientName), {x + 72, y + 14, x + w - 20, y + 36}, fBold_.Get(), p_.text);
      Text(L"Online · shares while its CloudAx tab is open", {x + 72, y + 36, x + w - 20, y + 56}, fSmall_.Get(), p_.text3);
      float fy = y + 66;
      for (auto& s : b.shares) {
        Fill({x + 72, fy, x + w - 18, fy + 1}, p_.line);
        Text(G_FOLDER, {x + 72, fy + 4, x + 96, fy + 44}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover);
        Text(Widen(s.name) + (s.readOnly ? L"  · read-only" : L""), {x + 102, fy + 4, x + w - 140, fy + 44}, fBody_.Get(), p_.text);
        float ob = ButtonWidth(L"Open");
        Button({x + w - 18 - ob, fy + 8, x + w - 18, fy + 40}, L"Open", Btn::Primary,
               [id = "web~" + b.clientId, sid = s.id, sn = s.name] { Remotes::I().Open(id, sid, sn, "/"); });
        fy += 48;
      }
      y += h + 10;
    }
  }

  // phones announcing themselves on this network
  std::vector<Peer> unpaired;
  for (auto& p : peers)
    if ((p.platform == "android" || p.platform == "chromeos") && std::none_of(links.begin(), links.end(), [&](const RemoteLink& l) { return l.deviceId == p.id; }))
      unpaired.push_back(p);
  if (!unpaired.empty()) {
    y += 8;
    Text(L"On this network", {x, y, x + w, y + 22}, fH2_.Get(), p_.text);
    y += 30;
    for (auto& p : unpaired) {
      float h = 70;
      Card({x, y, x + w, y + h});
      Text(G_PHONE, {x + 18, y, x + 58, y + h}, fIcon_.Get(), p_.text2, Align::Center);
      Text(Widen(p.name), {x + 72, y + 14, x + w - 160, y + 36}, fBold_.Get(), p_.text);
      Text(p.tlsPort ? Widen(p.ip) + L" · ready to pair" : Widen(p.ip) + L" · sharing is off on this phone", {x + 72, y + 36, x + w - 160, y + 56},
           fSmall_.Get(), p.tlsPort ? p_.text3 : p_.warn);
      float pb = ButtonWidth(L"Pair", G_LINK);
      Button({x + w - 18 - pb, y + 17, x + w - 18, y + 53}, L"Pair", Btn::Primary,
             [this, p] { PairRemote(p.ip, p.tlsPort, p.fingerprint, p.name); }, G_LINK, p.tlsPort > 0);
      y += h + 10;
    }
  }
  TransfersPanel(x, y, w);
}

void MainWindow::PageBrowse(float x, float& y, float w) {
  auto& R = Remotes::I();
  Remotes::Browse b;
  RemoteStatus s;
  {
    std::lock_guard lk(R.mu);
    b = R.browse;
    s = R.status[b.deviceId];
  }
  std::wstring device;
  bool readOnly = false, canWrite, canDelete;
  if (b.deviceId.rfind("web~", 0) == 0) {  // a browser's share: its own read-only switch decides
    relay::Share sh;
    std::string cname;
    if (relay::FindShare(b.deviceId.substr(4), b.folderId, sh, cname)) device = Widen(cname), readOnly = sh.readOnly;
    else device = L"Browser (offline)";
    canWrite = canDelete = !readOnly;
    s.perms = {"files.read"};
  } else {
    auto& app = App::I();
    {
      std::lock_guard lk(app.mu);
      for (auto& l : app.cfg.remotes)
        if (l.deviceId == b.deviceId) device = Widen(l.name);
    }
    for (auto& f : s.folders)
      if (f.id == b.folderId) readOnly = f.readOnly;
    canWrite = s.can("files.write") && !readOnly;
    canDelete = s.can("files.delete") && !readOnly;
  }

  Button({x, y, x + ButtonWidth(L"Phones & devices", G_OPEN) - 4, y + 32}, L"Phones & devices", Btn::Ghost, [] { Remotes::I().Close(); }, L"\uE72B");
  y += 44;
  float bx = x + w;
  float b1 = ButtonWidth(L"Refresh", G_REFRESH), b2 = ButtonWidth(L"New folder", G_ADD), b3 = ButtonWidth(L"Upload", G_OPEN);
  bx -= b1;
  Button({bx, y + 2, bx + b1, y + 38}, L"Refresh", Btn::Normal, [] { Remotes::I().Reload(); }, G_REFRESH);
  bx -= b2 + 10;
  Button({bx, y + 2, bx + b2, y + 38}, L"New folder", Btn::Normal, [this, device] {
    auto n = InputBox(hwnd_, L"New folder", L"Name of the new folder on " + device + L":");
    if (n && !n->empty()) Remotes::I().Mkdir(Narrow(*n));
  }, G_ADD, canWrite);
  bx -= b3 + 10;
  Button({bx, y + 2, bx + b3, y + 38}, L"Upload", Btn::Primary, [this] {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD o = 0;
    dlg->GetOptions(&o);
    dlg->SetOptions(o | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dlg->SetTitle(L"Choose files to send");
    if (FAILED(dlg->Show(hwnd_))) return;
    ComPtr<IShellItemArray> items;
    if (FAILED(dlg->GetResults(&items))) return;
    DWORD count = 0;
    items->GetCount(&count);
    std::vector<std::wstring> files;
    for (DWORD i = 0; i < count; ++i) {
      ComPtr<IShellItem> it;
      PWSTR p = nullptr;
      if (SUCCEEDED(items->GetItemAt(i, &it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) files.push_back(p);
      CoTaskMemFree(p);
    }
    Remotes::I().Upload(files);
  }, G_OPEN, canWrite);
  Header(x, y, bx - x - 20, device + L" · " + Widen(b.folderName), b.path == "/" ? L"Shared folder on " + device : Widen(b.path));

  if (!canWrite || !canDelete)
    Callout(x, y, w,
            readOnly ? L"This folder is shared read-only by " + device + L"."
                     : L"Some actions are off. On the phone: CloudAx → Share → allow “Upload & edit” / “Delete” for this PC.",
            p_.accent, G_INFO);
  if (!b.error.empty()) Callout(x, y, w, Widen(b.error), p_.bad, G_WARN);

  size_t rows = b.entries.size() + (b.path != "/" ? 1 : 0);
  float h = rows ? 12 + rows * 46.f : 120.f;
  Card({x, y, x + w, y + h});
  if (!rows) {
    Text(b.loading ? L"Loading…" : L"This folder is empty.", {x, y, x + w, y + h}, fBody_.Get(), p_.text2, Align::Center);
  }
  float ry = y + 6;
  auto row = [&](const wchar_t* glyph, std::wstring name, std::wstring meta, std::function<void()> open) {
    D2D1_RECT_F r{x + 6, ry, x + w - 6, ry + 46};
    if (open && Hover({r.left, r.top, r.right - 330, r.bottom})) Fill(r, p_.panel2, 8);
    Text(glyph, {x + 18, ry, x + 44, ry + 46}, fIcon_.Get(), glyph == G_FOLDER ? (light_ ? p_.accent : p_.accentHover) : p_.text3);
    Text(name, {x + 52, ry, x + w - 520, ry + 46}, fBody_.Get(), p_.text);
    Text(meta, {x + w - 510, ry, x + w - 280, ry + 46}, fSmall_.Get(), p_.text3, Align::Right);
    if (open) AddHit({r.left, r.top, r.right - 330, r.bottom}, std::move(open));
  };
  if (b.path != "/") {
    std::string up = b.path.substr(0, b.path.find_last_of('/'));
    if (up.empty()) up = "/";
    row(L"\uE74A", L"..", L"Up one level", [b, up] { Remotes::I().Open(b.deviceId, b.folderId, b.folderName, up); });
    ry += 46;
  }
  for (auto& e : b.entries) {
    std::wstring meta = e.dir ? L"Folder" : FormatBytes(e.size);
    if (e.modified) meta += L" · " + FormatAgo(e.modified);
    if (e.dir)
      row(G_FOLDER, Widen(e.name), meta, [b, e] { Remotes::I().Open(b.deviceId, b.folderId, b.folderName, JoinPath(b.path, e.name)); });
    else
      row(L"\uE8A5", Widen(e.name), meta, nullptr);
    float bxr = x + w - 18;
    float db = 34;
    Button({bxr - db, ry + 6, bxr, ry + 40}, L"", Btn::Ghost, [this, e, device] {
      std::wstring q = L"Delete \"" + Widen(e.name) + L"\" on " + device + L"?\n\nIt is deleted permanently (no recycle bin).";
      if (MessageBoxW(hwnd_, q.c_str(), L"CloudAx", MB_YESNO | MB_ICONWARNING) == IDYES) Remotes::I().Remove(e);
    }, G_DELETE, canDelete);
    float dw = ButtonWidth(L"Download", L"\uE896");
    if (!e.dir)
      Button({bxr - db - 8 - dw, ry + 6, bxr - db - 8, ry + 40}, L"Download", Btn::Normal, [e] { Remotes::I().Download(e); }, L"\uE896",
             s.can("files.read"));
    float mx = bxr - db - 8 - dw - 8;  // Move, then Rename, left of Download
    Button({mx - db, ry + 6, mx, ry + 40}, L"", Btn::Ghost, [this, e, cur = b.path] {
      auto t = InputBox(hwnd_, L"Move", L"Move \"" + Widen(e.name) + L"\" to which folder? (a path inside this shared folder, / is the top)",
                        Widen(cur));
      if (t && !t->empty() && Narrow(*t) != cur) Remotes::I().Move(e, Narrow(*t));
    }, L"\uE8DE", canWrite);
    Button({mx - 2 * db - 6, ry + 6, mx - db - 6, ry + 40}, L"", Btn::Ghost, [this, e] {
      auto n = InputBox(hwnd_, L"Rename", L"New name:", Widen(e.name));
      if (n && !n->empty() && Narrow(*n) != e.name) Remotes::I().Rename(e, Narrow(*n));
    }, L"\uE8AC", canWrite);
    ry += 46;
  }
  y += h + 16;
  TransfersPanel(x, y, w);
}

void MainWindow::TransfersPanel(float x, float& y, float w) {
  std::vector<RTransfer> ts;
  {
    std::lock_guard lk(Remotes::I().mu);
    ts.assign(Remotes::I().transfers.begin(), Remotes::I().transfers.begin() + std::min<size_t>(6, Remotes::I().transfers.size()));
  }
  if (ts.empty()) return;
  Text(L"Transfers", {x, y, x + w, y + 22}, fH2_.Get(), p_.text);
  y += 30;
  float h = 12 + ts.size() * 58.f;
  Card({x, y, x + w, y + h});
  float ty = y + 8;
  for (auto& t : ts) {
    Text(t.upload ? L"\uE898" : L"\uE896", {x + 18, ty, x + 40, ty + 28}, fIcon_.Get(), light_ ? p_.accent : p_.accentHover);
    std::wstring st = t.state == 0 ? FormatBytes(t.done) + L" of " + FormatBytes(t.total)
                      : t.state == 1 ? (t.upload ? L"Sent · verified by the phone" : L"Saved to Downloads\\CloudAx")
                      : t.state == 3 ? L"Canceled"
                                     : L"Failed: " + Widen(t.error);
    Text(t.name, {x + 48, ty, x + w - 260, ty + 26}, fBold_.Get(), p_.text);
    Text((t.upload ? L"To " : L"From ") + Widen(t.device) + L" · " + st, {x + 48, ty + 24, x + w - 140, ty + 44}, fSmall_.Get(),
         t.state == 2 ? p_.bad : p_.text3);
    if (t.state == 0) {
      float pw = 160, px = x + w - 18 - 80 - pw;
      Fill({px, ty + 12, px + pw, ty + 18}, p_.line, 3);
      Fill({px, ty + 12, px + pw * (t.total ? (float)t.done / t.total : 0.f), ty + 18}, p_.accent, 3);
      Button({x + w - 18 - 72, ty + 2, x + w - 18, ty + 32}, L"Cancel", Btn::Ghost, [id = t.id] { Remotes::I().Cancel(id); });
    } else if (t.state == 1 && !t.savedTo.empty()) {
      Button({x + w - 18 - 72, ty + 2, x + w - 18, ty + 32}, L"Show", Btn::Ghost, [this, p = t.savedTo] {
        ShellExecuteW(hwnd_, L"open", L"explorer.exe", (L"/select,\"" + p + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
      });
    }
    ty += 58;
  }
  y += h + 10;
}

void MainWindow::PairRemote(std::string host, int port, std::string fingerprint, std::string name) {
  if (host.empty()) {
    auto a = InputBox(hwnd_, L"Pair a phone", L"Enter the phone's address, shown in CloudAx on the phone under Share (for example 192.168.1.23:47102).");
    if (!a || a->empty()) return;
    std::string s = Narrow(*a);
    if (s.rfind("https://", 0) == 0) s = s.substr(8);
    while (!s.empty() && (s.back() == '/' || s.back() == ' ')) s.pop_back();
    size_t c = s.rfind(':');
    if (c != std::string::npos && s.find(':') == c) {
      host = s.substr(0, c);
      port = atoi(s.c_str() + c + 1);
    } else {
      host = s;
      port = 47102;
    }
  }
  HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
  std::string seenName, seen, err;
  bool ok = Remotes::I().Probe(host, port, seenName, seen, err);
  SetCursor(old);
  if (!ok) {
    MessageBoxW(hwnd_, (L"Couldn't reach the phone:\n\n" + Widen(err)).c_str(), L"CloudAx", MB_ICONWARNING);
    return;
  }
  if (!fingerprint.empty() && seen != fingerprint) {
    MessageBoxW(hwnd_, L"The device at that address presented a different key than it announced. Not pairing.", L"CloudAx", MB_ICONERROR);
    return;
  }
  if (name.empty()) name = seenName;
  std::wstring prompt = L"Phone: " + Widen(name) + L"\nKey: " + Widen(seen) +
                        L"\n\nCheck this key matches the phone (Share tab), then enter the pairing code shown there.";
  auto code = InputBox(hwnd_, L"Pair with " + Widen(name), prompt);
  if (!code || code->empty()) return;
  old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
  ok = Remotes::I().Pair(host, port, seen, Narrow(*code), err);
  SetCursor(old);
  if (!ok) MessageBoxW(hwnd_, (L"Pairing failed:\n\n" + Widen(err)).c_str(), L"CloudAx", MB_ICONWARNING);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

// ====================================================================== actions

void MainWindow::Navigate(int page) {
  page_ = page;
  if (page_ != 6) SetFocus(hwnd_);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::AddFolder() {
  ComPtr<IFileOpenDialog> dlg;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
  DWORD opts = 0;
  dlg->GetOptions(&opts);
  dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
  dlg->SetTitle(L"Choose a folder to share with your paired apps");
  if (FAILED(dlg->Show(hwnd_))) return;
  ComPtr<IShellItem> item;
  if (FAILED(dlg->GetResult(&item))) return;
  PWSTR raw = nullptr;
  if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw))) return;
  std::wstring path = raw;
  CoTaskMemFree(raw);

  wchar_t full[MAX_PATH * 4];
  if (GetFullPathNameW(path.c_str(), (DWORD)std::size(full), full, nullptr)) path = full;
  while (path.size() > 3 && path.back() == L'\\') path.pop_back();

  wchar_t win[MAX_PATH];
  GetWindowsDirectoryW(win, MAX_PATH);
  auto lower = [](std::wstring s) {
    for (auto& ch : s) ch = towlower(ch);
    return s;
  };
  std::wstring lp = lower(path), lw = lower(win);
  if (path.size() <= 3) {
    MessageBoxW(hwnd_, L"Sharing a whole drive is not allowed. Choose a folder instead.", L"CloudAx", MB_ICONWARNING);
    return;
  }
  if (lp == lw || lp.starts_with(lw + L"\\") || lp.find(L"\\program files") != std::wstring::npos ||
      lp.find(L"\\appdata") != std::wstring::npos) {
    MessageBoxW(hwnd_, L"System and program folders can't be shared.", L"CloudAx", MB_ICONWARNING);
    return;
  }
  auto& app = App::I();
  std::lock_guard lk(app.mu);
  for (auto& f : app.cfg.folders)
    if (lower(f.path) == lp) {
      MessageBoxW(hwnd_, L"This folder is already shared.", L"CloudAx", MB_ICONINFORMATION);
      return;
    }
  SharedFolder f;
  f.id = "f-" + HexEncode(RandomBytes(5));
  f.path = path;
  f.name = Narrow(path.substr(path.find_last_of(L'\\') + 1));
  app.cfg.folders.push_back(f);
  app.SaveLocked();
  app.Log(0, L"Shared folder " + path);
}

void MainWindow::ToggleLan() {
  auto& app = App::I();
  bool on;
  {
    std::lock_guard lk(app.mu);
    on = !app.cfg.lanEnabled;
  }
  bool ok = app.setLan && app.setLan(on);
  {
    std::lock_guard lk(app.mu);
    app.cfg.lanEnabled = on && ok;
    app.SaveLocked();
  }
  if (on && !ok) {
    std::wstring m = L"CloudAx could not start local network access:\n\n" + Widen(app.lanError);
    MessageBoxW(hwnd_, m.c_str(), L"CloudAx", MB_ICONWARNING);
  }
  RefreshFirewall();
  if (on && ok && fw_.blocked()) FixFirewall();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::RefreshFirewall() {
  if (IsPackaged()) {
    fw_ = {};  // MSIX: the package's network capabilities handle the firewall
    return;
  }
  fw_ = fw::Check();
}

void MainWindow::FixFirewall() {
  RefreshFirewall();
  if (!fw_.blocked()) return;
  std::wstring msg = L"Windows Firewall is blocking phones and other devices from reaching CloudAx.";
  bool makePrivate = !fw_.publicNetworks.empty();
  if (makePrivate) {
    msg += L"\n\nYour network ";
    for (size_t i = 0; i < fw_.publicNetworks.size(); ++i) msg += (i ? L", \"" : L"\"") + fw_.publicNetworks[i] + L"\"";
    msg += L" is set to Public. CloudAx will set it to Private. Only do this on your own home or office network.";
  }
  msg += L"\n\nCloudAx will be allowed on Private networks only (TCP 47102, UDP 47101). Windows will ask for administrator permission.\n\nContinue?";
  if (MessageBoxW(hwnd_, msg.c_str(), L"Allow phones to connect", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
  std::wstring err;
  bool ok = fw::FixElevated(hwnd_, makePrivate, err);
  RefreshFirewall();
  if (ok && !fw_.blocked()) {
    App::I().Log(0, L"Windows Firewall now allows CloudAx on private networks");
  } else {
    if (err.empty()) err = L"The firewall still blocks CloudAx.";
    App::I().Log(2, L"Firewall fix failed: " + err);
    MessageBoxW(hwnd_, err.c_str(), L"CloudAx", MB_ICONWARNING);
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::CopyText(const std::wstring& s) {
  if (!OpenClipboard(hwnd_)) return;
  EmptyClipboard();
  size_t bytes = (s.size() + 1) * sizeof(wchar_t);
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (h) {
    memcpy(GlobalLock(h), s.c_str(), bytes);
    GlobalUnlock(h);
    SetClipboardData(CF_UNICODETEXT, h);
  }
  CloseClipboard();
}

void MainWindow::OpenUrl(const std::wstring& url) { ShellExecuteW(hwnd_, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void MainWindow::SaveDeviceName() {
  wchar_t buf[128];
  GetWindowTextW(edit_, buf, 128);
  std::wstring n = buf;
  while (!n.empty() && iswspace(n.back())) n.pop_back();
  while (!n.empty() && iswspace(n.front())) n.erase(0, 1);
  if (n.empty()) {
    MessageBoxW(hwnd_, L"Device name can't be empty.", L"CloudAx", MB_ICONWARNING);
    return;
  }
  auto& app = App::I();
  {
    std::lock_guard lk(app.mu);
    app.cfg.deviceName = Narrow(n);
    app.SaveLocked();
  }
  app.Log(0, L"Device renamed to " + n);
  SetFocus(hwnd_);
}

void MainWindow::TrayIcon(bool add) {
  nid_.cbSize = sizeof nid_;
  nid_.hWnd = hwnd_;
  nid_.uID = 1;
  if (!add) {
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    return;
  }
  nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  nid_.uCallbackMessage = WM_APP_TRAY;
  nid_.hIcon = iconSmall_;
  wcscpy_s(nid_.szTip, L"CloudAx");
  Shell_NotifyIconW(NIM_ADD, &nid_);
  nid_.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &nid_);
}

void MainWindow::TrayMenu() {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, 1, L"Open CloudAx");
  AppendMenuW(m, MF_STRING, 2, L"Create pairing code");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, 3, L"Quit CloudAx");
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd_);
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
  DestroyMenu(m);
  if (cmd == 1) ShowFromTray();
  else if (cmd == 2) {
    App::I().NewPairingCode();
    page_ = 2;
    ShowFromTray();
  } else if (cmd == 3) Quit();
}

void MainWindow::Quit() {
  quitting_ = true;
  DestroyWindow(hwnd_);
}

// ====================================================================== messages

LRESULT CALLBACK MainWindow::Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  MainWindow* self;
  if (msg == WM_NCCREATE) {
    self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
  } else {
    self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  }
  return self ? self->Handle(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

LRESULT MainWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      Paint();
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
      if (rt_) rt_->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
      scroll_[page_] = std::min(scroll_[page_], maxScroll_);
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_DPICHANGED: {
      dpi_ = (float)HIWORD(wp);
      DiscardResources();
      CreateEditFont();
      editRect_ = {};
      auto r = reinterpret_cast<RECT*>(lp);
      SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_GETMINMAXINFO: {
      auto mm = reinterpret_cast<MINMAXINFO*>(lp);
      mm->ptMinTrackSize = {(LONG)(880 * dpi_ / 96), (LONG)(600 * dpi_ / 96)};
      return 0;
    }
    case WM_MOUSEMOVE: {
      mouse_ = {GET_X_LPARAM(lp) * 96.f / dpi_, GET_Y_LPARAM(lp) * 96.f / dpi_};
      int hit = -1;
      for (int i = (int)hits_.size() - 1; i >= 0; --i)
        if (In(hits_[i].r, mouse_) && In(hits_[i].clip, mouse_)) {
          hit = i;
          break;
        }
      if (hit != hoverHit_) {
        hoverHit_ = hit;
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
      TrackMouseEvent(&t);
      return 0;
    }
    case WM_MOUSELEAVE:
      mouse_ = {-1, -1};
      hoverHit_ = -1;
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && hoverHit_ >= 0) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    case WM_LBUTTONDOWN: SetFocus(hwnd_); return 0;
    case WM_LBUTTONUP: {
      D2D1_POINT_2F pt{GET_X_LPARAM(lp) * 96.f / dpi_, GET_Y_LPARAM(lp) * 96.f / dpi_};
      for (int i = (int)hits_.size() - 1; i >= 0; --i) {
        if (In(hits_[i].r, pt) && In(hits_[i].clip, pt)) {
          auto fn = hits_[i].fn;  // copy: the list is rebuilt on repaint
          fn();
          break;
        }
      }
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      float delta = -(float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 56.f;
      scroll_[page_] = std::clamp(scroll_[page_] + delta, 0.f, maxScroll_);
      editRect_ = {};
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    }
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE && page_ == 6) SetFocus(hwnd_);
      return 0;
    case WM_COMMAND:
      if (LOWORD(wp) == kEditId && (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS)) InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_CTLCOLOREDIT: {
      HDC dc = (HDC)wp;
      SetTextColor(dc, Ref(p_.text));
      SetBkColor(dc, Ref(p_.bg));
      return (LRESULT)editBrush_;
    }
    case WM_TIMER: {
      static int ticks = 0;
      if ((page_ == 2 || page_ == 6) && ++ticks % 5 == 0) RefreshFirewall();
      int pending = App::I().PendingRequests();
      if (pending > lastPending_) {
        if (!IsWindowVisible(hwnd_) || GetForegroundWindow() != hwnd_) {
          nid_.uFlags = NIF_INFO;
          wcscpy_s(nid_.szInfoTitle, L"Pairing request");
          wcscpy_s(nid_.szInfo, L"A device wants to pair with this PC. Open CloudAx → Pair a device to accept or reject it.");
          nid_.dwInfoFlags = NIIF_INFO;
          Shell_NotifyIconW(NIM_MODIFY, &nid_);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      if (pending != lastPending_) InvalidateRect(hwnd_, nullptr, FALSE);
      lastPending_ = pending;
      if (page_ == 0 || page_ == 2 || page_ == 3 || page_ == 4 || page_ == 6 || page_ == 7) InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    }
    case WM_APP_QUIT: Quit(); return 0;
    case WM_APP_SHOW: ShowFromTray(); return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
      if (wp) {
        std::lock_guard lk(App::I().mu);
        App::I().SaveLocked();
      }
      return 0;
    case WM_APP_REFRESH:
      App::I().refreshPending = false;
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_APP_TRAY:
      switch (LOWORD(lp)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
        case WM_LBUTTONDBLCLK: ShowFromTray(); break;
        case WM_CONTEXTMENU: TrayMenu(); break;
      }
      return 0;
    case WM_SETTINGCHANGE:
      if (lp && wcscmp(reinterpret_cast<const wchar_t*>(lp), L"ImmersiveColorSet") == 0) ApplyTheme();
      return 0;
    case WM_CLOSE: {
      bool toTray;
      {
        std::lock_guard lk(App::I().mu);
        toTray = App::I().cfg.closeToTray;
      }
      if (toTray && !quitting_) {
        ShowWindow(hwnd_, SW_HIDE);
        if (!trayHintShown_) {
          trayHintShown_ = true;
          nid_.uFlags = NIF_INFO;
          wcscpy_s(nid_.szInfoTitle, L"CloudAx is still running");
          wcscpy_s(nid_.szInfo, L"Your shared folders stay reachable. Right-click the tray icon to quit.");
          nid_.dwInfoFlags = NIIF_INFO;
          Shell_NotifyIconW(NIM_MODIFY, &nid_);
        }
        return 0;
      }
      DestroyWindow(hwnd_);
      return 0;
    }
    case WM_DESTROY:
      KillTimer(hwnd_, kTimer);
      TrayIcon(false);
      App::I().hwnd = nullptr;
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace cx
