#include "status_window.h"

#include <windowsx.h>

#include <algorithm>
#include <cstdlib>

namespace wubi_tsf {

namespace {

const wchar_t kStatusClass[] = L"WubiImeStatusBar";
const wchar_t kHintClass[] = L"WubiImeSwitchHint";
constexpr UINT_PTR kHideTimer = 1;

constexpr int kSegW = 30, kSegH = 30, kLogoW = 26, kRadius = 10;

struct Colors {
  COLORREF bg, border, ink, muted, accent, hot;
};

Colors ColorsFor(bool dark) {
  if (dark) return {RGB(0x1F, 0x2A, 0x30), RGB(0x3E, 0x4D, 0x55), RGB(0xE7, 0xEE, 0xF0),
                    RGB(0x9D, 0xB0, 0xB8), RGB(0x5F, 0xE0, 0xC6), RGB(0x1F, 0x4A, 0x43)};
  return {RGB(0xFF, 0xFF, 0xFF), RGB(0xCF, 0xD7, 0xDE), RGB(0x22, 0x31, 0x3F),
          RGB(0x5B, 0x6B, 0x7A), RGB(0x2D, 0xB3, 0x9E), RGB(0xE3, 0xF6, 0xF1)};
}

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

HFONT MakeFont(int px, bool bold) {
  return CreateFontW(-px, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                     L"Microsoft YaHei UI");
}

void RegisterClassOnce(const wchar_t* name, WNDPROC proc) {
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  if (GetClassInfoExW(g_module, name, &wc)) return;
  wc.cbSize = sizeof(wc);
  wc.style = CS_IME;
  wc.lpfnWndProc = proc;
  wc.hInstance = g_module;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.lpszClassName = name;
  RegisterClassExW(&wc);
}

void FillRound(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
  HBRUSH b = CreateSolidBrush(fill);
  HPEN p = CreatePen(PS_SOLID, 1, border);
  HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
  RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
  SelectObject(dc, ob);
  SelectObject(dc, op);
  DeleteObject(b);
  DeleteObject(p);
}

const wchar_t* ModeText(wubi::InputMode m) {
  switch (m) {
    case wubi::InputMode::Wubi: return L"五";
    case wubi::InputMode::Pinyin: return L"拼";
    default: return L"混";
  }
}

}  // namespace

float ScaleAt(POINT pt) {
  static GetDpiForMonitorFn fn = [] {
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    return shcore ? reinterpret_cast<GetDpiForMonitorFn>(
                        reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor")))
                  : nullptr;
  }();
  UINT dx = 96, dy = 96;
  if (fn && SUCCEEDED(fn(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), 0, &dx, &dy))) return dx / 96.f;
  return 1.f;
}

// ---------------------------------------------------------------- 状态条

void StatusBar::Create(Handler h) {
  handler_ = std::move(h);
  RegisterClassOnce(kStatusClass, &StatusBar::WndProc);
}

void StatusBar::EnsureWindow(HWND owner) {
  if (hwnd_ && !IsWindow(hwnd_)) hwnd_ = nullptr;
  if (hwnd_ && owner == owner_) return;
  if (hwnd_) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  owner_ = owner;
  visible_ = false;
  hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kStatusClass, L"",
                          WS_POPUP, 0, 0, 1, 1, owner, nullptr, g_module, this);
  if (!hwnd_ && owner) {
    owner_ = nullptr;
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kStatusClass, L"",
                            WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_module, this);
  }
}

void StatusBar::Destroy() {
  if (hwnd_ && IsWindow(hwnd_)) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
  }
  hwnd_ = nullptr;
  visible_ = false;
}

void StatusBar::Show(const StatusInfo& s, int x, int y, HWND owner) {
  EnsureWindow(owner);
  if (!hwnd_) return;
  info_ = s;
  POINT probe = {x, y};
  if (x < 0 || y < 0) {
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    probe = {wa.right - 10, wa.bottom - 10};
  }
  scale_ = ScaleAt(probe);
  const int w = static_cast<int>((kLogoW + kSegW * 4 + 8) * scale_);
  const int h = static_cast<int>(kSegH * scale_);
  HMONITOR mon = MonitorFromPoint(probe, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(mon, &mi);
  if (x < 0 || y < 0) {
    x = mi.rcWork.right - w - static_cast<int>(120 * scale_);
    y = mi.rcWork.bottom - h - static_cast<int>(12 * scale_);
  }
  x = std::clamp<int>(x, mi.rcWork.left, mi.rcWork.right - w);
  y = std::clamp<int>(y, mi.rcWork.top, mi.rcWork.bottom - h);
  HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, static_cast<int>(kRadius * scale_),
                                static_cast<int>(kRadius * scale_));
  SetWindowRgn(hwnd_, rgn, FALSE);
  SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  InvalidateRect(hwnd_, nullptr, TRUE);
  visible_ = true;
}

void StatusBar::Update(const StatusInfo& s) {
  info_ = s;
  if (hwnd_ && visible_) InvalidateRect(hwnd_, nullptr, TRUE);
}

void StatusBar::Hide() {
  if (hwnd_ && visible_ && IsWindow(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
  visible_ = false;
}

POINT StatusBar::position() const {
  RECT r = {};
  if (hwnd_) GetWindowRect(hwnd_, &r);
  return {r.left, r.top};
}

int StatusBar::HitSegment(int x) const {
  int lx = static_cast<int>(x / scale_) - kLogoW - 4;
  if (lx < 0) return 0;  // 标志区：拖动
  int seg = lx / kSegW + 1;
  return seg >= 1 && seg <= 4 ? seg : -1;
}

void StatusBar::Paint(HDC dc) {
  RECT rc;
  GetClientRect(hwnd_, &rc);
  Colors c = ColorsFor(info_.dark);
  HDC mem = CreateCompatibleDC(dc);
  HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
  HGDIOBJ obmp = SelectObject(mem, bmp);
  FillRound(mem, {0, 0, rc.right, rc.bottom}, static_cast<int>(kRadius * scale_), c.bg, c.border);
  SetBkMode(mem, TRANSPARENT);

  // 标志：薄荷色圆角方块里一个“五”
  const int s = static_cast<int>(scale_ + 0.5f);
  RECT logo = {static_cast<int>(5 * scale_), static_cast<int>(5 * scale_),
               static_cast<int>((5 + 20) * scale_), static_cast<int>(25 * scale_)};
  FillRound(mem, logo, static_cast<int>(6 * scale_), c.accent, c.accent);
  HFONT font_small = MakeFont(static_cast<int>(12 * scale_), true);
  HGDIOBJ of = SelectObject(mem, font_small);
  SetTextColor(mem, info_.dark ? RGB(0x10, 0x20, 0x1C) : RGB(255, 255, 255));
  DrawTextW(mem, L"五", -1, &logo, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

  HFONT font_big = MakeFont(static_cast<int>(15 * scale_), true);
  SelectObject(mem, font_big);
  const wchar_t* texts[4] = {info_.ascii ? L"英" : L"中", info_.full_shape ? L"全" : L"半",
                             info_.chinese_punct ? L"。" : L".", ModeText(info_.mode)};
  for (int i = 0; i < 4; ++i) {
    RECT r = {static_cast<int>((kLogoW + 4 + i * kSegW) * scale_), 0,
              static_cast<int>((kLogoW + 4 + (i + 1) * kSegW) * scale_), rc.bottom};
    if (hot_ == i + 1) {
      RECT hr = {r.left + 2 * s, r.top + 3 * s, r.right - 2 * s, r.bottom - 3 * s};
      FillRound(mem, hr, static_cast<int>(6 * scale_), c.hot, c.hot);
    }
    bool on = (i == 0 && !info_.ascii) || i == 3 || (i == 1 && info_.full_shape) ||
              (i == 2 && info_.chinese_punct);
    SetTextColor(mem, i == 0 && !info_.ascii ? c.accent : (on ? c.ink : c.muted));
    DrawTextW(mem, texts[i], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }
  SelectObject(mem, of);
  DeleteObject(font_small);
  DeleteObject(font_big);
  BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
  SelectObject(mem, obmp);
  DeleteObject(bmp);
  DeleteDC(mem);
}

LRESULT CALLBACK StatusBar::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
  }
  auto* self = reinterpret_cast<StatusBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self && self->hwnd_ == hwnd) return self->Handle(msg, wp, lp);
  return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT StatusBar::Handle(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd_, &ps);
      Paint(dc);
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      SetCapture(hwnd_);
      dragging_ = true;
      moved_ = false;
      GetCursorPos(&drag_start_);
      win_start_ = position();
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (dragging_) {
        POINT p;
        GetCursorPos(&p);
        int dx = p.x - drag_start_.x, dy = p.y - drag_start_.y;
        if (moved_ || abs(dx) > 3 || abs(dy) > 3) {
          moved_ = true;
          SetWindowPos(hwnd_, nullptr, win_start_.x + dx, win_start_.y + dy, 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
      } else {
        int seg = HitSegment(GET_X_LPARAM(lp));
        if (seg != hot_) {
          hot_ = seg;
          InvalidateRect(hwnd_, nullptr, FALSE);
          TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, hwnd_, 0};
          TrackMouseEvent(&t);
        }
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      hot_ = -1;
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_LBUTTONUP: {
      if (!dragging_) return 0;
      dragging_ = false;
      ReleaseCapture();
      POINT p;
      GetCursorPos(&p);
      if (moved_) {
        if (handler_) handler_(kMoved, position());
      } else {
        int seg = HitSegment(GET_X_LPARAM(lp));
        if (seg >= 1 && seg <= 4 && handler_) handler_(seg, p);
      }
      return 0;
    }
    case WM_RBUTTONUP: {
      POINT p;
      GetCursorPos(&p);
      if (handler_) handler_(kMenu, p);
      return 0;
    }
  }
  return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---------------------------------------------------------------- 切换提示

void HintWindow::Show(const std::wstring& text, const RECT& caret, HWND owner, bool dark) {
  RegisterClassOnce(kHintClass, &HintWindow::WndProc);
  if (hwnd_ && !IsWindow(hwnd_)) hwnd_ = nullptr;
  if (hwnd_ && owner != owner_) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  if (!hwnd_) {
    owner_ = owner;
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                            kHintClass, L"", WS_POPUP, 0, 0, 1, 1, owner, nullptr, g_module, nullptr);
    if (!hwnd_) return;
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  }
  text_ = text;
  dark_ = dark;
  POINT pt = {caret.left, caret.bottom};
  scale_ = ScaleAt(pt);
  HDC dc = GetDC(hwnd_);
  HFONT f = MakeFont(static_cast<int>(15 * scale_), true);
  HGDIOBJ of = SelectObject(dc, f);
  SIZE sz = {};
  GetTextExtentPoint32W(dc, text_.c_str(), static_cast<int>(text_.size()), &sz);
  SelectObject(dc, of);
  DeleteObject(f);
  ReleaseDC(hwnd_, dc);
  const int w = sz.cx + static_cast<int>(20 * scale_);
  const int h = static_cast<int>(28 * scale_);
  int x = caret.left;
  int y = caret.bottom + static_cast<int>(6 * scale_);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi);
  if (y + h > mi.rcWork.bottom) y = caret.top - h - static_cast<int>(6 * scale_);
  x = std::clamp<int>(x, mi.rcWork.left, std::max<int>(mi.rcWork.left, mi.rcWork.right - w));
  HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, static_cast<int>(8 * scale_), static_cast<int>(8 * scale_));
  SetWindowRgn(hwnd_, rgn, FALSE);
  SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  InvalidateRect(hwnd_, nullptr, TRUE);
  UpdateWindow(hwnd_);
  SetTimer(hwnd_, kHideTimer, 900, nullptr);
}

void HintWindow::Hide() {
  if (hwnd_ && IsWindow(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
}

void HintWindow::Destroy() {
  if (hwnd_ && IsWindow(hwnd_)) {
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    DestroyWindow(hwnd_);
  }
  hwnd_ = nullptr;
}

LRESULT CALLBACK HintWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto* self = reinterpret_cast<HintWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_TIMER:
      KillTimer(hwnd, kHideTimer);
      ShowWindow(hwnd, SW_HIDE);
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      if (self) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        Colors c = ColorsFor(self->dark_);
        FillRound(dc, rc, static_cast<int>(8 * self->scale_), c.accent, c.accent);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, self->dark_ ? RGB(0x10, 0x20, 0x1C) : RGB(255, 255, 255));
        HFONT f = MakeFont(static_cast<int>(15 * self->scale_), true);
        HGDIOBJ of = SelectObject(dc, f);
        DrawTextW(dc, self->text_.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of);
        DeleteObject(f);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace wubi_tsf
