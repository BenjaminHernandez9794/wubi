#include "candidate_window.h"

#include <algorithm>
#include <cmath>

namespace wubi_tsf {

namespace {

const wchar_t kWindowClass[] = L"WubiImeCandidateWindow";
const wchar_t kUiFont[] = L"Microsoft YaHei UI";
const wchar_t kCodeFont[] = L"Consolas";

// 尺寸（DIP，对应 UI 稿 100% 缩放）
constexpr float kShadow = 14.f;      // 阴影留边
constexpr float kRadius = 12.f;      // 窗口圆角
constexpr float kItemRadius = 8.f;   // 高亮圆角
constexpr float kPadX = 10.f, kPadTop = 8.f, kPadBottom = 10.f;
constexpr float kItemPadX = 10.f, kItemPadY = 5.f, kItemGap = 2.f, kInnerGap = 5.f;
constexpr float kPreeditPadX = 6.f;
constexpr float kPagerSize = 22.f;
constexpr float kSmallSize = 12.f, kPreeditSize = 14.f;

D2D1_COLOR_F Hex(UINT32 rgb, float a = 1.f) {
  return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
}

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

float ScaleForPoint(POINT pt) {
  static GetDpiForMonitorFn fn = [] {
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    return shcore ? reinterpret_cast<GetDpiForMonitorFn>(reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor")))
                  : nullptr;
  }();
  HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  UINT dx = 96, dy = 96;
  if (fn && SUCCEEDED(fn(mon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy))) return dx / 96.f;
  HDC dc = GetDC(nullptr);
  int d = GetDeviceCaps(dc, LOGPIXELSX);
  ReleaseDC(nullptr, dc);
  return d / 96.f;
}

bool InRect(const D2D1_RECT_F& r, float x, float y) {
  return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

}  // namespace

CandidateWindow::CandidateWindow() = default;
CandidateWindow::~CandidateWindow() { Destroy(); }

bool CandidateWindow::Create(ClickHandler on_click) {
  on_click_ = std::move(on_click);
  if (hwnd_) return true;

  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  if (!GetClassInfoExW(g_module, kWindowClass, &wc)) {
    wc.cbSize = sizeof(wc);
    wc.style = CS_IME;
    wc.lpfnWndProc = &CandidateWindow::WndProc;
    wc.hInstance = g_module;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return false;
  }
  return CreateHwnd(nullptr) && EnsureFactories();
}

bool CandidateWindow::CreateHwnd(HWND owner) {
  hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                          kWindowClass, L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, g_module, this);
  owner_ = owner;
  visible_ = false;
  return hwnd_ != nullptr;
}

void CandidateWindow::SetOwner(HWND owner) {
  if (hwnd_ && !IsWindow(hwnd_)) hwnd_ = nullptr;  // 主人窗口关闭时系统会连带销毁我们
  if (hwnd_ && owner == owner_) return;
  // 窗口所在的 z 序层级（band）在创建时决定，换主人要重建
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  if (!CreateHwnd(owner)) CreateHwnd(nullptr);
}

void CandidateWindow::Destroy() {
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  visible_ = false;
  ReleaseFormats();
  dwrite_.Reset();
  d2d_.Reset();
}

bool CandidateWindow::EnsureFactories() {
  if (!d2d_) {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                                 reinterpret_cast<void**>(d2d_.Put()))))
      return false;
  }
  if (!dwrite_) {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.Put()))))
      return false;
  }
  return true;
}

void CandidateWindow::ReleaseFormats() {
  fmt_text_.Reset();
  fmt_small_.Reset();
  fmt_code_.Reset();
  fmt_preedit_.Reset();
  formats_font_size_ = 0;
}

bool CandidateWindow::EnsureFormats(float) {
  if (formats_font_size_ == settings_.font_size && fmt_text_) return true;
  ReleaseFormats();
  auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT w, ComPtr<IDWriteTextFormat>* out) {
    HRESULT hr = dwrite_->CreateTextFormat(family, nullptr, w, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, size, L"zh-cn", out->Put());
    if (SUCCEEDED(hr)) (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return SUCCEEDED(hr);
  };
  if (!make(kUiFont, static_cast<float>(settings_.font_size), DWRITE_FONT_WEIGHT_NORMAL, &fmt_text_) ||
      !make(kUiFont, kSmallSize, DWRITE_FONT_WEIGHT_NORMAL, &fmt_small_) ||
      !make(kCodeFont, kSmallSize, DWRITE_FONT_WEIGHT_NORMAL, &fmt_code_) ||
      !make(kUiFont, kPreeditSize, DWRITE_FONT_WEIGHT_NORMAL, &fmt_preedit_))
    return false;
  formats_font_size_ = settings_.font_size;
  return true;
}

float CandidateWindow::Measure(IDWriteTextFormat* fmt, const std::wstring& s, float* height,
                               float* baseline) {
  ComPtr<IDWriteTextLayout> layout;
  if (FAILED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), fmt, 4096.f, 4096.f,
                                       layout.Put()))) {
    *height = fmt->GetFontSize() * 1.3f;
    *baseline = fmt->GetFontSize();
    return fmt->GetFontSize() * s.size();
  }
  DWRITE_TEXT_METRICS m = {};
  layout->GetMetrics(&m);
  DWRITE_LINE_METRICS lm = {};
  UINT32 count = 0;
  layout->GetLineMetrics(&lm, 1, &count);
  *height = m.height;
  *baseline = count ? lm.baseline : fmt->GetFontSize();
  return m.widthIncludingTrailingWhitespace;
}

void CandidateWindow::DrawText(ID2D1RenderTarget* rt, IDWriteTextFormat* fmt, const std::wstring& s,
                               float x, float y, ID2D1Brush* brush) {
  if (s.empty()) return;
  rt->DrawText(s.c_str(), static_cast<UINT32>(s.size()), fmt, D2D1::RectF(x, y, x + 4096.f, y + 4096.f),
               brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
}

void CandidateWindow::Show(const wubi::Context& ctx, const Settings& settings, const RECT& caret) {
  if (hwnd_ && !IsWindow(hwnd_)) hwnd_ = nullptr;
  if (!hwnd_ && !CreateHwnd(nullptr)) return;
  if (!EnsureFactories()) return;
  settings_ = settings;
  const bool dark = settings.theme == 2 || (settings.theme == 0 && SystemUsesDarkTheme());
  if (dark) {
    theme_ = {Hex(0x1F2A30), Hex(0xFFFFFF, 0.06f), Hex(0xE7EEF0), Hex(0x9DB0B8), Hex(0x6F858F),
              Hex(0x5FE0C6), Hex(0x1F4A43), Hex(0x7FE3CF), Hex(0x2F3D44), Hex(0x2A363C),
              Hex(0x3E4D55), 0.35f};
  } else {
    theme_ = {Hex(0xFFFFFF), Hex(0x22313F, 0.06f), Hex(0x22313F), Hex(0x5B6B7A), Hex(0x9AA7B4),
              Hex(0x2DB39E), Hex(0xE3F6F1), Hex(0x127D6C), Hex(0xE8EEF2), Hex(0xF4F8F7),
              Hex(0xCFD7DE), 0.10f};
  }

  preedit_ = Utf8ToWide(ctx.preedit);
  items_.clear();
  for (size_t i = 0; i < ctx.page.size(); ++i) {
    Item it;
    it.index = std::to_wstring(i + 1);
    it.text = Utf8ToWide(ctx.page[i].text);
    it.comment = Utf8ToWide(ctx.page[i].comment);
    it.comment_is_hint = ctx.page[i].source == wubi::CandidateSource::WubiHint;
    items_.push_back(std::move(it));
  }
  has_prev_ = ctx.has_prev;
  has_next_ = ctx.has_next;
  page_index_ = ctx.page_index;
  highlighted_index_ = ctx.highlighted;

  POINT pt = {caret.left, caret.bottom};
  scale_ = ScaleForPoint(pt);
  if (!EnsureFormats(scale_)) return;
  Layout(scale_);
  Place(caret, scale_);
  Render(scale_);
  if (!visible_) {
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    visible_ = true;
  }
}

bool CandidateWindow::SaveSnapshot(const std::wstring& bmp_path) {
  if (!hwnd_) return false;
  Render(scale_, &bmp_path);
  return true;
}

void CandidateWindow::Hide() {
  if (hwnd_ && visible_ && IsWindow(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
  visible_ = false;
}

void CandidateWindow::Layout(float) {
  float h, b;
  // 编码栏
  float pre_w = Measure(fmt_preedit_.Get(), preedit_.empty() ? L" " : preedit_, &h, &b);
  const float pre_h = h;
  const float content_left = kShadow + kPadX;
  preedit_y_ = kShadow + kPadTop + 2.f;
  separator_y_ = preedit_y_ + pre_h + 7.f;
  const float items_top = separator_y_ + 1.f + 7.f;

  // 每个候选的尺寸与基线
  float idx_h, idx_b, txt_h, txt_b, cm_h, cm_b;
  Measure(fmt_small_.Get(), L"1", &idx_h, &idx_b);
  Measure(fmt_text_.Get(), L"中", &txt_h, &txt_b);
  Measure(fmt_code_.Get(), L"a", &cm_h, &cm_b);
  const float baseline = std::max({idx_b, txt_b, cm_b});
  const float line_h = baseline + std::max({idx_h - idx_b, txt_h - txt_b, cm_h - cm_b});
  const float item_h = line_h + 2 * kItemPadY;

  std::vector<float> widths;
  for (auto& it : items_) {
    float w = kItemPadX;
    it.x_index = w;
    w += Measure(fmt_small_.Get(), it.index, &h, &b) + kInnerGap;
    it.x_text = w;
    w += Measure(fmt_text_.Get(), it.text, &h, &b);
    if (!it.comment.empty()) {
      w += kInnerGap;
      it.x_comment = w;
      w += Measure(fmt_code_.Get(), it.comment, &h, &b);
    }
    w += kItemPadX;
    widths.push_back(w);
    it.y_index = kItemPadY + baseline - idx_b;
    it.y_text = kItemPadY + baseline - txt_b;
    it.y_comment = kItemPadY + baseline - cm_b;
  }

  float content_w = pre_w + 2 * kPreeditPadX;
  float y = items_top;
  if (!settings_.vertical) {
    float x = content_left;
    for (size_t i = 0; i < items_.size(); ++i) {
      items_[i].rect = D2D1::RectF(x, y, x + widths[i], y + item_h);
      x += widths[i] + kItemGap;
    }
    // 翻页箭头
    x += 6.f;
    pager_line_x_ = x;
    x += 8.f;
    const float py = y + (item_h - kPagerSize) / 2;
    prev_rect_ = D2D1::RectF(x, py, x + kPagerSize, py + kPagerSize);
    x += kPagerSize + 2.f;
    next_rect_ = D2D1::RectF(x, py, x + kPagerSize, py + kPagerSize);
    x += kPagerSize;
    content_w = std::max(content_w, x - content_left);
    y += item_h;
    footer_y_ = 0;
  } else {
    float max_w = 150.f - 2 * kPadX;
    for (float w : widths) max_w = std::max(max_w, w + 2.f);
    for (size_t i = 0; i < items_.size(); ++i) {
      items_[i].rect = D2D1::RectF(content_left, y, content_left + max_w, y + item_h + 2.f);
      y += item_h + 2.f + 1.f;
    }
    // 底栏：页码 + 翻页箭头
    footer_y_ = y + 5.f;
    const float fy = footer_y_ + 6.f;
    const float right = content_left + max_w;
    next_rect_ = D2D1::RectF(right - kPagerSize, fy, right, fy + kPagerSize);
    prev_rect_ = D2D1::RectF(right - 2 * kPagerSize - 2.f, fy, right - kPagerSize - 2.f, fy + kPagerSize);
    content_w = std::max(content_w, max_w);
    y = fy + kPagerSize;
  }

  panel_ = D2D1::RectF(kShadow, kShadow, content_left + content_w + kPadX, y + kPadBottom);
  width_ = panel_.right + kShadow;
  height_ = panel_.bottom + kShadow;
}

void CandidateWindow::Place(const RECT& caret, float scale) {
  const int w = static_cast<int>(std::ceil(width_ * scale));
  const int h = static_cast<int>(std::ceil(height_ * scale));
  const int shadow = static_cast<int>(kShadow * scale);
  POINT anchor = {caret.left, caret.bottom};
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &mi);
  const RECT& wa = mi.rcWork;

  int x = caret.left - shadow - static_cast<int>(kPadX * scale);
  int y = caret.bottom + static_cast<int>(4 * scale) - shadow;
  if (y + h - shadow > wa.bottom) {  // 下方放不下：翻到光标上方
    y = caret.top - static_cast<int>(4 * scale) - h + shadow;
  }
  x = std::max<int>(wa.left - shadow, std::min<int>(x, wa.right - w + shadow));
  y = std::max<int>(wa.top - shadow, y);
  SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
}

void CandidateWindow::Render(float scale, const std::wstring* save_path) {
  const int w = static_cast<int>(std::ceil(width_ * scale));
  const int h = static_cast<int>(std::ceil(height_ * scale));

  HDC screen = GetDC(nullptr);
  HDC mem = CreateCompatibleDC(screen);
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(mem, bmp);

  D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f * scale,
      96.f * scale);
  ComPtr<ID2D1DCRenderTarget> rt;
  if (bmp && SUCCEEDED(d2d_->CreateDCRenderTarget(&props, rt.Put()))) {
    RECT rc = {0, 0, w, h};
    rt->BindDC(mem, &rc);
    rt->BeginDraw();
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);  // 透明背景上 ClearType 会发虚
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    ComPtr<ID2D1SolidColorBrush> brush;
    rt->CreateSolidColorBrush(theme_.bg, brush.Put());
    auto color = [&](const D2D1_COLOR_F& c) { brush->SetColor(c); return brush.Get(); };

    // 柔和阴影：一圈圈逐渐变淡的圆角矩形
    for (int i = 10; i >= 1; --i) {
      const float spread = i * 1.2f;
      const float a = theme_.shadow_alpha * 0.22f * (1.f - i / 11.f);
      D2D1_ROUNDED_RECT s = D2D1::RoundedRect(
          D2D1::RectF(panel_.left - spread, panel_.top - spread + 5.f, panel_.right + spread,
                      panel_.bottom + spread + 5.f),
          kRadius + spread, kRadius + spread);
      rt->FillRoundedRectangle(s, color(D2D1::ColorF(0.13f, 0.19f, 0.25f, a)));
    }

    // 面板
    D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(panel_, kRadius, kRadius);
    rt->FillRoundedRectangle(panel, color(theme_.bg));
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(panel_.left + .5f, panel_.top + .5f,
                                                           panel_.right - .5f, panel_.bottom - .5f),
                                               kRadius, kRadius),
                             color(theme_.border), 1.f);

    // 编码栏 + 光标 + 分隔线
    const float content_left = kShadow + kPadX;
    float pre_h, pre_b;
    float pre_w = Measure(fmt_preedit_.Get(), preedit_, &pre_h, &pre_b);
    DrawText(rt.Get(), fmt_preedit_.Get(), preedit_, content_left + kPreeditPadX, preedit_y_,
             color(theme_.ink));
    const float cx = content_left + kPreeditPadX + pre_w + 1.5f;
    rt->FillRectangle(D2D1::RectF(cx, preedit_y_ + 2.f, cx + 1.5f, preedit_y_ + pre_h - 2.f),
                      color(theme_.hint));
    rt->FillRectangle(D2D1::RectF(content_left, separator_y_, panel_.right - kPadX, separator_y_ + 1.f),
                      color(theme_.line));

    // 候选
    for (size_t i = 0; i < items_.size(); ++i) {
      const Item& it = items_[i];
      const bool on = static_cast<int>(i) == highlighted_index_;
      if (on) rt->FillRoundedRectangle(D2D1::RoundedRect(it.rect, kItemRadius, kItemRadius), color(theme_.hl_bg));
      const float x = it.rect.left, y = it.rect.top;
      DrawText(rt.Get(), fmt_small_.Get(), it.index, x + it.x_index, y + it.y_index,
               color(on ? theme_.hint : theme_.muted));
      DrawText(rt.Get(), fmt_text_.Get(), it.text, x + it.x_text, y + it.y_text,
               color(on ? theme_.hl_ink : theme_.ink));
      if (!it.comment.empty())
        DrawText(rt.Get(), fmt_code_.Get(), it.comment, x + it.x_comment, y + it.y_comment,
                 color(it.comment_is_hint ? theme_.hint : theme_.muted));
    }

    // 翻页
    if (!settings_.vertical) {
      const float top = items_.empty() ? prev_rect_.top : items_[0].rect.top + 4.f;
      const float bottom = items_.empty() ? prev_rect_.bottom : items_[0].rect.bottom - 4.f;
      rt->FillRectangle(D2D1::RectF(pager_line_x_, top, pager_line_x_ + 1.f, bottom), color(theme_.line));
    } else {
      rt->FillRectangle(D2D1::RectF(content_left, footer_y_, panel_.right - kPadX, footer_y_ + 1.f),
                        color(theme_.line));
      std::wstring page = L"第 " + std::to_wstring(page_index_ + 1) + L" 页";
      DrawText(rt.Get(), fmt_small_.Get(), page, content_left + 6.f, prev_rect_.top + 3.f,
               color(theme_.muted));
    }
    auto arrow = [&](const D2D1_RECT_F& r, bool enabled, bool left) {
      if (enabled) rt->FillRoundedRectangle(D2D1::RoundedRect(r, 6.f, 6.f), color(theme_.pager_bg));
      const float cx2 = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, d = 3.5f;
      const float dir = left ? 1.f : -1.f;
      ID2D1Brush* br = color(enabled ? theme_.ink2 : theme_.pager_off);
      rt->DrawLine(D2D1::Point2F(cx2 + dir * d / 2, cy - d), D2D1::Point2F(cx2 - dir * d / 2, cy), br, 1.5f);
      rt->DrawLine(D2D1::Point2F(cx2 - dir * d / 2, cy), D2D1::Point2F(cx2 + dir * d / 2, cy + d), br, 1.5f);
    };
    arrow(prev_rect_, has_prev_, true);
    arrow(next_rect_, has_next_, false);

    rt->EndDraw();

    if (save_path) {
      BITMAPFILEHEADER fh = {};
      fh.bfType = 0x4D42;
      fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
      fh.bfSize = fh.bfOffBits + w * h * 4;
      HANDLE f = CreateFileW(save_path->c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
      if (f != INVALID_HANDLE_VALUE) {
        DWORD n;
        WriteFile(f, &fh, sizeof(fh), &n, nullptr);
        WriteFile(f, &bi.bmiHeader, sizeof(bi.bmiHeader), &n, nullptr);
        WriteFile(f, bits, w * h * 4, &n, nullptr);
        CloseHandle(f);
      }
    }
    POINT src = {0, 0};
    SIZE size = {w, h};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    RECT wr;
    GetWindowRect(hwnd_, &wr);
    POINT dst = {wr.left, wr.top};
    UpdateLayeredWindow(hwnd_, screen, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA);
  }

  SelectObject(mem, old);
  if (bmp) DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
  }
  auto* self = reinterpret_cast<CandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self && self->hwnd_ == hwnd) return self->HandleMessage(msg, wp, lp);
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CandidateWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_LBUTTONUP: {
      const float x = static_cast<short>(LOWORD(lp)) / scale_;
      const float y = static_cast<short>(HIWORD(lp)) / scale_;
      int action = -100;
      for (size_t i = 0; i < items_.size(); ++i)
        if (InRect(items_[i].rect, x, y)) action = static_cast<int>(i);
      if (has_prev_ && InRect(prev_rect_, x, y)) action = kPrevPage;
      if (has_next_ && InRect(next_rect_, x, y)) action = kNextPage;
      if (action != -100 && on_click_) on_click_(action);
      return 0;
    }
    default:
      return DefWindowProcW(hwnd_, msg, wp, lp);
  }
}

}  // namespace wubi_tsf
