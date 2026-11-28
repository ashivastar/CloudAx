#pragma once
#include "../core/Platform.h"

#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "../core/Firewall.h"

namespace cx {

using Microsoft::WRL::ComPtr;

struct Palette {
  D2D1_COLOR_F bg, side, panel, panel2, line, line2, text, text2, text3, accent, accentHover, ok, warn, bad, white;
};

enum class Btn { Primary, Normal, Danger, Ghost };
enum class Align { Left, Center, Right };

class MainWindow {
 public:
  bool Create(HINSTANCE inst, bool startHidden);
  void ShowFromTray();
  HWND hwnd() const { return hwnd_; }

 private:
  static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);

  // resources
  void CreateResources();
  void DiscardResources();
  void ApplyTheme();
  void CreateEditFont();
  IDWriteTextFormat* MakeFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT w);

  // painting
  void Paint();
  void DrawSidebar();
  void PageOverview(float x, float& y, float w);
  void PageFolders(float x, float& y, float w);
  void PagePairing(float x, float& y, float w);
  void PageApps(float x, float& y, float w);
  void PageNearby(float x, float& y, float w);
  void PageActivity(float x, float& y, float w);
  void PageSettings(float x, float& y, float w);
  void PageRemotes(float x, float& y, float w);
  void PageBrowse(float x, float& y, float w);
  void TransfersPanel(float x, float& y, float w);
  void PairRemote(std::string host, int port, std::string fingerprint, std::string name);
  void PairReceive(float x, float& y, float w);
  void PairSend(float x, float& y, float w);
  void PairByAddress();
  void CopyRow(float x, float& y, float w, std::wstring_view label, std::wstring_view value, bool copy, IDWriteTextFormat* vf = nullptr);
  void Header(float x, float& y, float w, std::wstring_view title, std::wstring_view sub);

  // primitives
  void Fill(D2D1_RECT_F r, D2D1_COLOR_F c, float radius = 0);
  void Stroke(D2D1_RECT_F r, D2D1_COLOR_F c, float radius = 0, float width = 1);
  void Card(D2D1_RECT_F r);
  float Text(std::wstring_view s, D2D1_RECT_F r, IDWriteTextFormat* f, D2D1_COLOR_F c, Align a = Align::Left, bool wrap = false,
             bool vcenter = true);
  float Measure(std::wstring_view s, IDWriteTextFormat* f);
  void Dot(float cx, float cy, float r, D2D1_COLOR_F c);

  // widgets
  void Button(D2D1_RECT_F r, std::wstring_view label, Btn kind, std::function<void()> fn, const wchar_t* glyph = nullptr,
              bool enabled = true);
  float ButtonWidth(std::wstring_view label, const wchar_t* glyph = nullptr);
  void Toggle(float x, float y, bool on, std::function<void()> fn, bool enabled = true);
  void Callout(float x, float& y, float w, std::wstring_view text, D2D1_COLOR_F tone, const wchar_t* glyph);
  void Empty(float x, float& y, float w, const wchar_t* glyph, std::wstring_view title, std::wstring_view text);
  void KeyValue(float x, float& y, float w, std::wstring_view k, std::wstring_view v, IDWriteTextFormat* vf = nullptr);

  bool Hover(D2D1_RECT_F r) const;
  void AddHit(D2D1_RECT_F r, std::function<void()> fn);

  // actions
  void Navigate(int page);
  void AddFolder();
  void ToggleLan();
  void RefreshFirewall();
  void FixFirewall();
  void CopyText(const std::wstring& s);
  void OpenUrl(const std::wstring& url);
  void SaveDeviceName();
  void TrayIcon(bool add);
  void TrayMenu();
  void Quit();

  HWND hwnd_ = nullptr;
  HWND edit_ = nullptr;
  HFONT editFont_ = nullptr;
  HBRUSH editBrush_ = nullptr;
  HICON icon_ = nullptr, iconSmall_ = nullptr;
  NOTIFYICONDATAW nid_{};
  bool trayHintShown_ = false;
  bool quitting_ = false;

  ComPtr<ID2D1Factory> d2d_;
  ComPtr<IDWriteFactory> dw_;
  ComPtr<ID2D1HwndRenderTarget> rt_;
  ComPtr<ID2D1SolidColorBrush> brush_;
  ComPtr<IDWriteTextFormat> fTitle_, fH2_, fBody_, fBold_, fSmall_, fMono_, fIcon_, fIconLg_, fCode_, fStat_;
  std::map<IDWriteTextFormat*, ComPtr<IDWriteInlineObject>> ellipsis_;
  std::wstring uiFont_ = L"Segoe UI", iconFont_ = L"Segoe MDL2 Assets", monoFont_ = L"Consolas";

  Palette p_{};
  bool light_ = false;
  float dpi_ = 96;
  float W_ = 0, H_ = 0;

  int page_ = 0;
  int pairTab_ = 0;  // 0 receive, 1 send
  int lastPending_ = 0;
  float scroll_[8] = {};
  float maxScroll_ = 0;
  D2D1_POINT_2F mouse_{-1, -1};
  D2D1_RECT_F clip_{};
  struct Hit {
    D2D1_RECT_F r, clip;
    std::function<void()> fn;
  };
  std::vector<Hit> hits_;
  int hoverHit_ = -1;
  RECT editRect_{};
  bool editVisible_ = false;
  fw::Status fw_;
};

}  // namespace cx
