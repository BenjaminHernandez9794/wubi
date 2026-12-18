// 五笔拼音混输 设置程序（清新薄荷风，设计稿见 design/settings-v1）。
// 整个窗口用 Direct2D/DirectWrite 自绘：左侧竖向导航，右侧按组放在圆角卡片里，
// 开关、分段按钮、步进器都是自绘控件。只有两个文本框（搜索、新词）是系统 EDIT。
// 设置改完立即写入 HKCU\Software\WubiIME，输入法在下次按键或切换输入框时自动读取。
#ifndef UNICODE
#define UNICODE
#endif
#include "settings.h"

#include <objbase.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "wubi/engine.h"

#ifndef WUBI_VERSION_STR
#define WUBI_VERSION_STR "0.3"
#endif

using namespace wubi_tsf;

namespace {

// ---------------------------------------------------------------- 小工具

template <class T>
class Ptr {
 public:
  Ptr() = default;
  ~Ptr() { Reset(); }
  Ptr(const Ptr&) = delete;
  Ptr& operator=(const Ptr&) = delete;
  T* Get() const { return p_; }
  T* operator->() const { return p_; }
  T** Put() { Reset(); return &p_; }
  explicit operator bool() const { return p_ != nullptr; }
  void Reset() { if (p_) { p_->Release(); p_ = nullptr; } }
 private:
  T* p_ = nullptr;
};

std::wstring W(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
  return w;
}

std::string U(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
  return s;
}

std::wstring ExeDir() {
  wchar_t buf[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  std::wstring p(buf, n);
  return p.substr(0, p.find_last_of(L"\\/"));
}

D2D1_COLOR_F Hex(uint32_t rgb, float a = 1.f) {
  return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
}
COLORREF Ref(uint32_t rgb) { return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }

D2D1_RECT_F R(float x, float y, float w, float h) { return D2D1::RectF(x, y, x + w, y + h); }
bool In(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

// ---------------------------------------------------------------- 配色（与候选窗一致）

struct Palette {
  uint32_t mint, deep, soft, mint_line, ink, ink2, muted, bg, line, paper, side, toggle_off, on_mint;
};
const Palette kLight = {0x2DB39E, 0x127D6C, 0xE3F6F1, 0xBFE9DF, 0x22313F, 0x5B6B7A, 0x9AA7B4,
                        0xFFFFFF, 0xE8EEF2, 0xF4F8F7, 0xEEF5F3, 0xCFD7DE, 0xFFFFFF};
const Palette kDark = {0x5FE0C6, 0x5FE0C6, 0x1F4A43, 0x2E6A60, 0xE7EEF0, 0xA9B8BF, 0x6F818A,
                       0x1F2A30, 0x2E3B42, 0x172126, 0x1A252A, 0x3A4A52, 0x10201C};

// ---------------------------------------------------------------- 全局状态

constexpr float kWinW = 780, kWinH = 522;   // 客户区（DIP）
constexpr float kSideW = 184, kBarH = 60;
constexpr float kMainX = kSideW, kMainW = kWinW - kSideW;
constexpr float kPad = 26;
constexpr float kScrollH = kWinH - kBarH;

HINSTANCE g_inst;
HWND g_main, g_search, g_new_word, g_mirror;
D2D1_RECT_F g_mirror_box = {};  // 关于页镜像地址输入框（DIP，含滚动偏移）
bool g_mirror_drawn = false;
HFONT g_edit_font;
HBRUSH g_edit_brush;
float g_scale = 1;
Settings g_settings;
std::unique_ptr<wubi::Engine> g_engine;
bool g_engine_ok = false;
bool g_dark = false;
const Palette* P = &kLight;

Ptr<ID2D1Factory> g_d2d;
Ptr<IDWriteFactory> g_dw;
Ptr<ID2D1HwndRenderTarget> g_rt;
Ptr<ID2D1SolidColorBrush> g_brush;
std::map<int, Ptr<IDWriteTextFormat>*> g_formats;

enum Page { kGeneral, kLook, kDict, kKeys, kAbout, kPageCount };
int g_page = kGeneral;
float g_scroll[kPageCount] = {};
float g_content_h[kPageCount] = {};
float g_table_scroll = 0, g_table_content = 0;
D2D1_RECT_F g_table_rect = {};

// 自绘控件的点击区：每次绘制时重建
enum Kind { kNav, kToggle, kSeg, kStepDown, kStepUp, kDrop, kBtn, kLinkBtn, kRowDel, kRow, kAddBtn };
struct Hit {
  D2D1_RECT_F r;
  int kind, id, arg;
};
std::vector<Hit> g_hits;
int g_hover = -1;            // g_hits 下标
long long g_hover_key = -1;  // 悬停控件的标识（重绘后保持）
long long Key(int kind, int id, int arg) {
  return (static_cast<long long>(kind) << 48) | (static_cast<long long>(id) << 16) | static_cast<unsigned>(arg & 0xFFFF);
}
long long HitKey(const Hit& h) { return Key(h.kind, h.id, h.arg); }

// 词库
std::vector<wubi::UserEntry> g_words;      // 全部
std::vector<int> g_view;                   // 过滤后的下标
std::wstring g_selected;                   // 选中的词
std::wstring g_toast;                      // 底部提示
UINT_PTR kToastTimer = 7;

enum Field {
  fAutoCommit = 1, fFifth, fEmptyClear, fPrefixHints, fPinyinHint, fCommaPaging, fPunct, fFullShape,
  fLearn, fAdaptivePinyin, fAdaptiveWubi, fTempPinyin, fSmartPunct, fShortcuts, fScope, fScopeUrl,
  fStatusBar, fSwitchHint, fTraditional, fAutoUpdate, fAutoDict,
  fMode = 50, fVertical, fTheme, fPageSize, fFontSize, fCharset,
};
enum BtnId { bDone = 1, bDefaults, bImport, bExport, bClear, bCheckUpdate };

bool* BoolField(int f) {
  Settings& s = g_settings;
  switch (f) {
    case fAutoCommit: return &s.auto_commit_unique;
    case fFifth: return &s.fifth_code_commit;
    case fEmptyClear: return &s.empty_code_clear;
    case fPrefixHints: return &s.prefix_hints;
    case fPinyinHint: return &s.pinyin_wubi_hint;
    case fCommaPaging: return &s.comma_period_paging;
    case fPunct: return &s.chinese_punct;
    case fFullShape: return &s.full_shape;
    case fLearn: return &s.learn_words;
    case fAdaptivePinyin: return &s.adaptive_pinyin;
    case fAdaptiveWubi: return &s.adaptive_wubi;
    case fTempPinyin: return &s.temp_pinyin;
    case fSmartPunct: return &s.smart_punct;
    case fShortcuts: return &s.shortcuts;
    case fScope: return &s.scope_ascii;
    case fScopeUrl: return &s.scope_ascii_url;
    case fStatusBar: return &s.show_status_bar;
    case fSwitchHint: return &s.switch_hint;
    case fTraditional: return &s.traditional;
    case fAutoUpdate: return &s.auto_update;
    case fAutoDict: return &s.auto_dict_update;
  }
  return nullptr;
}

void Invalidate() { InvalidateRect(g_main, nullptr, FALSE); }

void Toast(const std::wstring& t) {
  g_toast = t;
  SetTimer(g_main, kToastTimer, 4000, nullptr);
  Invalidate();
}

void UpdateTheme();

void Save() {
  g_settings.Save();
}

// ---------------------------------------------------------------- 绘制基础

IDWriteTextFormat* Fmt(float size, bool bold = false, bool mono = false) {
  int key = static_cast<int>(size * 10) * 4 + (bold ? 1 : 0) + (mono ? 2 : 0);
  auto it = g_formats.find(key);
  if (it != g_formats.end()) return it->second->Get();
  auto* p = new Ptr<IDWriteTextFormat>();
  g_dw->CreateTextFormat(mono ? L"Consolas" : L"Microsoft YaHei UI", nullptr,
                         bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-cn", p->Put());
  if (*p) {
    (*p)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    (*p)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    Ptr<IDWriteInlineObject> sign;
    DWRITE_TRIMMING trim = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    g_dw->CreateEllipsisTrimmingSign(p->Get(), sign.Put());
    (*p)->SetTrimming(&trim, sign.Get());
  }
  g_formats[key] = p;
  return p->Get();
}

ID2D1SolidColorBrush* B(uint32_t rgb, float a = 1.f) {
  g_brush->SetColor(Hex(rgb, a));
  return g_brush.Get();
}

float TextWidth(const std::wstring& s, float size, bool bold = false, bool mono = false) {
  Ptr<IDWriteTextLayout> lay;
  if (FAILED(g_dw->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), Fmt(size, bold, mono), 2000, 100,
                                    lay.Put())))
    return s.size() * size;
  DWRITE_TEXT_METRICS m;
  lay->GetMetrics(&m);
  return m.widthIncludingTrailingWhitespace;
}

enum Align { kLeft, kCenter, kRight };
void Text(const std::wstring& s, D2D1_RECT_F r, float size, uint32_t color, bool bold = false, Align al = kLeft,
          bool mono = false, float alpha = 1.f) {
  IDWriteTextFormat* f = Fmt(size, bold, mono);
  f->SetTextAlignment(al == kLeft ? DWRITE_TEXT_ALIGNMENT_LEADING
                                  : al == kCenter ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
  g_rt->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, r, B(color, alpha), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Fill(D2D1_RECT_F r, float rad, uint32_t c, float a = 1.f) {
  if (rad <= 0) g_rt->FillRectangle(r, B(c, a));
  else g_rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), B(c, a));
}
void Stroke(D2D1_RECT_F r, float rad, uint32_t c, float w = 1.f) {
  r.left += w / 2; r.top += w / 2; r.right -= w / 2; r.bottom -= w / 2;
  g_rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), B(c), w);
}
void Line(float x1, float y1, float x2, float y2, uint32_t c, float w = 1.f) {
  g_rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), B(c), w);
}

// 当前绘制区域的裁剪（滚动内容只在裁剪范围内记录点击区）
D2D1_RECT_F g_clip = {0, 0, kWinW, kWinH};
void AddHit(D2D1_RECT_F r, int kind, int id, int arg = 0) {
  D2D1_RECT_F c = {std::max(r.left, g_clip.left), std::max(r.top, g_clip.top),
                   std::min(r.right, g_clip.right), std::min(r.bottom, g_clip.bottom)};
  if (c.right <= c.left || c.bottom <= c.top) return;
  g_hits.push_back({c, kind, id, arg});
}
bool Hovered(int kind, int id, int arg = 0) { return g_hover_key == Key(kind, id, arg); }

// ---------------------------------------------------------------- 图标（16×16，1.5 线宽）

void IconPath(float x, float y, const std::function<void(ID2D1GeometrySink*)>& f, uint32_t c, bool fill = false) {
  Ptr<ID2D1PathGeometry> g;
  if (FAILED(g_d2d->CreatePathGeometry(g.Put()))) return;
  Ptr<ID2D1GeometrySink> s;
  g->Open(s.Put());
  f(s.Get());
  s->Close();
  g_rt->SetTransform(D2D1::Matrix3x2F::Translation(x, y));
  if (fill) g_rt->FillGeometry(g.Get(), B(c));
  else g_rt->DrawGeometry(g.Get(), B(c), 1.5f);
  g_rt->SetTransform(D2D1::Matrix3x2F::Identity());
}

void DrawIcon(int page, float x, float y, uint32_t c) {
  switch (page) {
    case kGeneral:
      g_rt->DrawRoundedRectangle(D2D1::RoundedRect(R(x + 2, y + 3, 12, 10), 2, 2), B(c), 1.5f);
      Line(x + 5, y + 7, x + 11, y + 7, c, 1.5f);
      Line(x + 5, y + 10, x + 9, y + 10, c, 1.5f);
      break;
    case kLook:
      g_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 8, y + 8), 5.5f, 5.5f), B(c), 1.5f);
      IconPath(x, y, [](ID2D1GeometrySink* s) {
        s->BeginFigure(D2D1::Point2F(8, 2.5f), D2D1_FIGURE_BEGIN_FILLED);
        s->AddArc(D2D1::ArcSegment(D2D1::Point2F(8, 13.5f), D2D1::SizeF(5.5f, 5.5f), 0,
                                   D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        s->EndFigure(D2D1_FIGURE_END_CLOSED);
      }, c, true);
      break;
    case kDict:
      IconPath(x, y, [](ID2D1GeometrySink* s) {
        s->BeginFigure(D2D1::Point2F(3, 13.5f), D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddLine(D2D1::Point2F(3, 3.5f));
        s->AddArc(D2D1::ArcSegment(D2D1::Point2F(4.5f, 2), D2D1::SizeF(1.5f, 1.5f), 0,
                                   D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        s->AddLine(D2D1::Point2F(13, 2));
        s->AddLine(D2D1::Point2F(13, 12));
        s->AddLine(D2D1::Point2F(4.5f, 12));
        s->AddArc(D2D1::ArcSegment(D2D1::Point2F(4.5f, 15), D2D1::SizeF(1.5f, 1.5f), 0,
                                   D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        s->AddLine(D2D1::Point2F(13, 15));
        s->EndFigure(D2D1_FIGURE_END_OPEN);
      }, c);
      break;
    case kKeys:
      g_rt->DrawRoundedRectangle(D2D1::RoundedRect(R(x + 1.5f, y + 4, 13, 8.5f), 2, 2), B(c), 1.5f);
      for (float kx : {4.f, 7.f, 10.f}) Line(x + kx, y + 7, x + kx + 1.5f, y + 7, c, 1.5f);
      Line(x + 5, y + 9.8f, x + 11, y + 9.8f, c, 1.5f);
      break;
    case kAbout:
      g_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 8, y + 8), 6, 6), B(c), 1.5f);
      Line(x + 8, y + 7, x + 8, y + 11, c, 1.5f);
      g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 8, y + 5), 0.9f, 0.9f), B(c));
      break;
    case 99:  // 搜索
      g_rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x + 7, y + 7), 4.5f, 4.5f), B(c), 1.5f);
      Line(x + 10.5f, y + 10.5f, x + 14, y + 14, c, 1.5f);
      break;
  }
}

// ---------------------------------------------------------------- 控件

void Toggle(float right, float cy, int field) {
  bool on = *BoolField(field);
  D2D1_RECT_F r = R(right - 40, cy - 11, 40, 22);
  Fill(r, 11, on ? P->mint : P->toggle_off);
  float kx = on ? r.left + 21 : r.left + 3;
  g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx + 8, cy + 0.6f), 8.4f, 8.4f), B(0x000000, 0.12f));
  g_rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx + 8, cy), 8, 8), B(on && g_dark ? P->on_mint : 0xFFFFFF));
  AddHit(R(r.left - 6, r.top - 6, 52, 34), kToggle, field);
}

// 分段按钮：返回宽度
float Seg(float right, float cy, int field, int value, const std::vector<std::wstring>& items) {
  std::vector<float> ws;
  float total = 6;
  for (auto& s : items) { ws.push_back(TextWidth(s, 12.5f, true) + 26); total += ws.back(); }
  D2D1_RECT_F box = R(right - total, cy - 16, total, 32);
  Fill(box, 8, P->paper);
  Stroke(box, 8, P->line);
  float x = box.left + 3;
  for (size_t i = 0; i < items.size(); ++i) {
    D2D1_RECT_F r = R(x, box.top + 3, ws[i], 26);
    bool on = static_cast<int>(i) == value;
    if (on) {
      if (!g_dark) Fill(R(r.left, r.top + 1, ws[i], 26), 6, 0x22313F, 0.08f);
      Fill(r, 6, g_dark ? P->soft : P->bg);
    } else if (Hovered(kSeg, field, static_cast<int>(i))) {
      Fill(r, 6, P->line, 0.6f);
    }
    Text(items[i], r, 12.5f, on ? P->deep : P->ink2, on, kCenter);
    AddHit(r, kSeg, field, static_cast<int>(i));
    x += ws[i];
  }
  return total;
}

void Stepper(float right, float cy, int field, int value) {
  D2D1_RECT_F box = R(right - 96, cy - 16, 96, 32);
  Fill(box, 8, P->bg);
  Stroke(box, 8, P->line);
  Line(box.left + 30, box.top + 1, box.left + 30, box.bottom - 1, P->line);
  Line(box.right - 30, box.top + 1, box.right - 30, box.bottom - 1, P->line);
  D2D1_RECT_F dn = R(box.left, box.top, 30, 32), up = R(box.right - 30, box.top, 30, 32);
  if (Hovered(kStepDown, field)) Fill(R(dn.left + 2, dn.top + 2, 26, 28), 6, P->soft);
  if (Hovered(kStepUp, field)) Fill(R(up.left + 2, up.top + 2, 26, 28), 6, P->soft);
  Line(dn.left + 10, cy, dn.left + 20, cy, P->ink2, 1.4f);
  Line(up.left + 10, cy, up.left + 20, cy, P->ink2, 1.4f);
  Line(up.left + 15, cy - 5, up.left + 15, cy + 5, P->ink2, 1.4f);
  Text(std::to_wstring(value), R(box.left + 30, box.top, 36, 32), 13, P->ink, true, kCenter);
  AddHit(dn, kStepDown, field);
  AddHit(up, kStepUp, field);
}

void Dropdown(float right, float cy, int field, const std::wstring& text) {
  D2D1_RECT_F box = R(right - 170, cy - 16, 170, 32);
  Fill(box, 8, P->bg);
  Stroke(box, 8, Hovered(kDrop, field) ? P->mint : P->line);
  Text(text, R(box.left + 12, box.top, 130, 32), 12.5f, P->ink);
  float ax = box.right - 18, ay = cy - 2;
  Line(ax - 4, ay - 2, ax, ay + 2, P->ink2, 1.5f);
  Line(ax, ay + 2, ax + 4, ay - 2, P->ink2, 1.5f);
  AddHit(box, kDrop, field);
}

void Button(D2D1_RECT_F r, int id, const std::wstring& t, bool primary) {
  bool hv = Hovered(kBtn, id);
  if (primary) {
    Fill(r, 8, P->mint, hv ? 0.88f : 1.f);
    Text(t, r, 13, P->on_mint, true, kCenter);
  } else {
    Fill(r, 8, hv ? P->paper : P->bg);
    Stroke(r, 8, P->line);
    Text(t, r, 13, P->ink, false, kCenter);
  }
  AddHit(r, kBtn, id);
}

void LinkButton(float x, float cy, int id, const std::wstring& t, uint32_t color) {
  float w = TextWidth(t, 12.5f);
  D2D1_RECT_F r = R(x, cy - 12, w, 24);
  Text(t, r, 12.5f, Hovered(kLinkBtn, id) ? P->deep : color);
  AddHit(r, kLinkBtn, id);
}

// ---------------------------------------------------------------- 卡片与设置行

float g_cx = 0, g_cw = 0;  // 卡片 x 与宽度
struct RowSpec {
  std::wstring title, desc;
  std::function<void(float right, float cy)> control;
};

float GroupTitle(float y, const std::wstring& t) {
  Text(t, R(g_cx + 4, y, 300, 16), 12, P->muted);
  return y + 23;
}

float Card(float y, const std::vector<RowSpec>& rows) {
  std::vector<float> hs;
  float total = 0;
  for (auto& r : rows) { hs.push_back(r.desc.empty() ? 52.f : 58.f); total += hs.back(); }
  D2D1_RECT_F card = R(g_cx, y, g_cw, total);
  Fill(card, 12, P->bg);
  Stroke(card, 12, P->line);
  float ry = y;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (i) Line(g_cx + 1, ry, g_cx + g_cw - 1, ry, P->line);
    const auto& r = rows[i];
    float cy = ry + hs[i] / 2;
    if (r.desc.empty()) {
      Text(r.title, R(g_cx + 16, ry, g_cw - 200, hs[i]), 13.5f, P->ink);
    } else {
      Text(r.title, R(g_cx + 16, cy - 19, g_cw - 200, 20), 13.5f, P->ink);
      Text(r.desc, R(g_cx + 16, cy + 1, g_cw - 220, 17), 11.5f, P->muted);
    }
    if (r.control) r.control(g_cx + g_cw - 16, cy);
    ry += hs[i];
  }
  return y + total + 14;
}

RowSpec Tg(const std::wstring& t, const std::wstring& d, int f) {
  return {t, d, [f](float r, float cy) { Toggle(r, cy, f); }};
}

float PageHeader(float y, const std::wstring& t, const std::wstring& d) {
  Text(t, R(g_cx, y, 400, 26), 18, P->ink, true);
  Text(d, R(g_cx, y + 28, 500, 18), 12.5f, P->ink2);
  return y + 60;
}

// ---------------------------------------------------------------- 各页

const wchar_t* kCharsets[] = {L"GB2312（常用字）", L"GBK（推荐）", L"全部（含生僻字）"};

float DrawGeneral(float y) {
  Settings& s = g_settings;
  y = PageHeader(y, L"常规", L"输入方式和候选规则");
  y = GroupTitle(y, L"输入");
  y = Card(y, {
      {L"输入模式", L"Ctrl+Shift+1 / 2 / 3 快速切换",
       [&](float r, float cy) { Seg(r, cy, fMode, static_cast<int>(s.mode), {L"纯五笔", L"五笔拼音混输", L"纯拼音"}); }},
      {L"候选字符集", L"GBK 覆盖绝大多数常用字和人名用字",
       [&](float r, float cy) { Dropdown(r, cy, fCharset, kCharsets[std::clamp(s.charset, 0, 2)]); }},
      {L"每页候选数", L"", [&](float r, float cy) { Stepper(r, cy, fPageSize, s.page_size); }},
      Tg(L"简入繁出", L"照常打简体编码，候选和上屏是繁体 · Ctrl+Shift+F", fTraditional),
  });
  y = GroupTitle(y, L"五笔");
  y = Card(y, {
      Tg(L"四码唯一时自动上屏", L"", fAutoCommit),
      Tg(L"五码顶字", L"打第五码时首选自动上屏", fFifth),
      Tg(L"四码空码自动清空", L"只在纯五笔模式下生效", fEmptyClear),
      Tg(L"逐码提示后续编码", L"", fPrefixHints),
      Tg(L"拼音候选后显示五笔编码", L"方便顺手记住五笔打法", fPinyinHint),
  });
  y = GroupTitle(y, L"智能");
  y = Card(y, {
      Tg(L"自动造词", L"拼音整句、分段选出的词加入用户词库", fLearn),
      Tg(L"拼音候选按使用次数排序", L"", fAdaptivePinyin),
      Tg(L"五笔候选按使用次数排序", L"默认关，保持固定码位", fAdaptiveWubi),
      Tg(L"密码、邮箱、数字框自动用英文", L"", fScope),
      Tg(L"网址栏也自动用英文", L"默认关，很多人在地址栏直接搜中文", fScopeUrl),
  });
  y = GroupTitle(y, L"标点与符号");
  y = Card(y, {
      Tg(L"默认中文标点", L"Ctrl+. 切换", fPunct),
      Tg(L"默认全角", L"Shift+Space 切换", fFullShape),
      Tg(L"数字后的 . , : 保持英文", L"3.14、1,000、12:30", fSmartPunct),
  });
  return y;
}

void DrawPreview(D2D1_RECT_F area) {
  // 背景：淡淡的薄荷渐变
  Ptr<ID2D1GradientStopCollection> stops;
  D2D1_GRADIENT_STOP gs[2] = {{0, g_dark ? Hex(0x274A44) : Hex(0xEAF3F0)}, {1, g_dark ? Hex(0x1A2A2E) : Hex(0xF7FAF9)}};
  g_rt->CreateGradientStopCollection(gs, 2, stops.Put());
  Ptr<ID2D1LinearGradientBrush> lg;
  if (stops) g_rt->CreateLinearGradientBrush(
      D2D1::LinearGradientBrushProperties(D2D1::Point2F(area.left, area.top), D2D1::Point2F(area.right, area.bottom)),
      stops.Get(), lg.Put());
  Ptr<ID2D1PathGeometry> geo;
  g_d2d->CreatePathGeometry(geo.Put());
  {
    Ptr<ID2D1GeometrySink> sk;
    geo->Open(sk.Put());
    float r = 12;
    sk->BeginFigure(D2D1::Point2F(area.left, area.bottom), D2D1_FIGURE_BEGIN_FILLED);
    sk->AddLine(D2D1::Point2F(area.left, area.top + r));
    sk->AddArc(D2D1::ArcSegment(D2D1::Point2F(area.left + r, area.top), D2D1::SizeF(r, r), 0,
                                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sk->AddLine(D2D1::Point2F(area.right - r, area.top));
    sk->AddArc(D2D1::ArcSegment(D2D1::Point2F(area.right, area.top + r), D2D1::SizeF(r, r), 0,
                                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sk->AddLine(D2D1::Point2F(area.right, area.bottom));
    sk->EndFigure(D2D1_FIGURE_END_CLOSED);
    sk->Close();
  }
  if (lg) g_rt->FillGeometry(geo.Get(), lg.Get());

  // 候选窗的配色跟随“颜色主题”设置
  bool dark = g_settings.theme == 2 || (g_settings.theme == 0 && SystemUsesDarkTheme());
  uint32_t bg = dark ? 0x1F2A30 : 0xFFFFFF, ink = dark ? 0xE7EEF0 : 0x22313F, muted = dark ? 0x6F858F : 0x9AA7B4,
           accent = dark ? 0x5FE0C6 : 0x2DB39E, hl = dark ? 0x1F4A43 : 0xE3F6F1, hlt = dark ? 0x7FE3CF : 0x127D6C,
           sep = dark ? 0x2F3D44 : 0xE8EEF2;
  const float fs = static_cast<float>(g_settings.font_size);
  const wchar_t* cands[] = {L"你", L"低", L"爷", L"伱", L"爸"};
  const wchar_t* hints[] = {L"", L"a", L"b", L"b", L"c"};
  const bool vert = g_settings.vertical;
  int n = std::clamp(g_settings.page_size, 3, 9);
  n = std::min(n, 5);
  float itemH = fs + 12, numW = 10, hintW = 9;
  std::vector<float> iw;
  float sumW = 0;
  for (int i = 0; i < n; ++i) {
    iw.push_back(numW + 4 + TextWidth(cands[i], fs) + (hints[i][0] ? 3 + hintW : 0) + 18);
    sumW += iw.back();
  }
  float maxW = *std::max_element(iw.begin(), iw.end());
  float w = vert ? std::max(maxW + 20, 110.f) : sumW + 20;
  float h = 26 + 8 + (vert ? itemH * n : itemH) + 10;
  float maxH = area.bottom - area.top - 24;
  if (h > maxH) h = maxH;
  D2D1_RECT_F win = R(area.left + 20, area.top + 18, w, h);
  Fill(R(win.left, win.top + 4, w, h), 12, 0x000000, dark ? 0.35f : 0.08f);
  Fill(win, 12, bg);
  g_rt->DrawRoundedRectangle(D2D1::RoundedRect(R(win.left + 0.5f, win.top + 0.5f, w - 1, h - 1), 12, 12),
                             dark ? B(0xFFFFFF, 0.10f) : B(0x22313F, 0.06f), 1.f);
  Text(L"wq", R(win.left + 16, win.top + 6, 60, 22), 13, ink);
  float cw = TextWidth(L"wq", 13);
  Line(win.left + 17 + cw, win.top + 10, win.left + 17 + cw, win.top + 24, accent, 1.5f);
  Line(win.left + 10, win.top + 32, win.right - 10, win.top + 32, sep);
  g_rt->PushAxisAlignedClip(win, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
  float x = win.left + 10, y = win.top + 38;
  for (int i = 0; i < n; ++i) {
    float iwid = vert ? w - 20 : iw[i];
    D2D1_RECT_F r = R(x, y, iwid, itemH);
    if (i == 0) Fill(r, 8, hl);
    float cx = r.left + 9;
    Text(std::to_wstring(i + 1), R(cx, r.top + 2, numW, itemH), 11, i == 0 ? accent : muted);
    cx += numW + 4;
    float tw = TextWidth(cands[i], fs);
    Text(cands[i], R(cx, r.top, tw + 4, itemH), fs, i == 0 ? hlt : ink);
    cx += tw + 3;
    if (hints[i][0]) Text(hints[i], R(cx, r.top + 3, hintW + 4, itemH), 11, accent);
    if (vert) y += itemH; else x += iwid;
  }
  g_rt->PopAxisAlignedClip();
}

float DrawLook(float y) {
  Settings& s = g_settings;
  y = PageHeader(y, L"外观", L"候选窗和状态条的样子");
  const float itemH = s.font_size + 12.f;
  const int shown = std::min(std::clamp(s.page_size, 3, 9), 5);
  float previewH = 18 + 26 + 8 + (s.vertical ? itemH * shown : itemH) + 10 + 22;
  std::vector<RowSpec> rows = {
      {L"候选排列", L"", [&](float r, float cy) { Seg(r, cy, fVertical, s.vertical ? 1 : 0, {L"横排", L"竖排"}); }},
      {L"颜色主题", L"", [&](float r, float cy) { Seg(r, cy, fTheme, s.theme, {L"跟随系统", L"浅色", L"深色"}); }},
      {L"候选字号", L"", [&](float r, float cy) { Stepper(r, cy, fFontSize, s.font_size); }},
  };
  float rowsH = 52 * 3;
  D2D1_RECT_F card = R(g_cx, y, g_cw, previewH + rowsH);
  Fill(card, 12, P->bg);
  Stroke(card, 12, P->line);
  DrawPreview(R(g_cx + 1, y + 1, g_cw - 2, previewH - 1));
  Line(g_cx + 1, y + previewH, g_cx + g_cw - 1, y + previewH, P->line);
  // 复用 Card 的行绘制：先画行，再把卡片边框补回去
  float ry = y + previewH;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (i) Line(g_cx + 1, ry, g_cx + g_cw - 1, ry, P->line);
    Text(rows[i].title, R(g_cx + 16, ry, 200, 52), 13.5f, P->ink);
    rows[i].control(g_cx + g_cw - 16, ry + 26);
    ry += 52;
  }
  y = ry + 14;
  y = Card(y, {
      Tg(L"悬浮状态条", L"可拖动，点击切换中英、全半角、标点、模式", fStatusBar),
      Tg(L"切换时在光标旁提示", L"切换中英、模式、标点、全半角时显示", fSwitchHint),
  });
  return y;
}

float DrawKeys(float y) {
  y = PageHeader(y, L"快捷键与快捷输入", L"常用按键和几个省事的小功能");
  y = GroupTitle(y, L"快捷输入");
  y = Card(y, {
      Tg(L"纯五笔下按 z 临时打拼音", L"候选后面带五笔编码，顺手学打法", fTempPinyin),
      Tg(L"日期、时间和符号", L"rq 日期 · sj 时间 · xq 星期 · zv 符号与中文数字", fShortcuts),
      Tg(L"用 , . 翻页", L"默认关，避免打标点时误翻页", fCommaPaging),
  });
  y = GroupTitle(y, L"快捷键");
  struct K { const wchar_t* k; const wchar_t* d; };
  const K keys[] = {
      {L"Shift", L"中英切换"},
      {L"Shift+Space", L"全角 / 半角"},
      {L"Ctrl+.", L"中文 / 英文标点"},
      {L"Ctrl+Shift+F", L"简入繁出"},
      {L"Ctrl+Shift+1/2/3", L"纯五笔 / 混输 / 纯拼音"},
      {L"- =  ↑ ↓  PgUp PgDn", L"翻页"},
      {L"; '", L"选第二、第三个候选"},
  };
  float rowH = 42, h = rowH * 6;
  D2D1_RECT_F card = R(g_cx, y, g_cw, h);
  Fill(card, 12, P->bg);
  Stroke(card, 12, P->line);
  float ry = y;
  for (int i = 0; i < 6; ++i) {
    if (i) Line(g_cx + 1, ry, g_cx + g_cw - 1, ry, P->line);
    float kw = TextWidth(keys[i].k, 12, false, true) + 16;
    D2D1_RECT_F kr = R(g_cx + 16, ry + 10, kw, 22);
    Fill(kr, 6, P->soft);
    Text(keys[i].k, kr, 12, P->deep, false, kCenter, true);
    Text(keys[i].d, R(g_cx + g_cw - 316, ry, 300, rowH), 13, P->ink2, false, kRight);
    ry += rowH;
  }
  return ry + 14;
}

float DrawAbout(float y) {
  y = PageHeader(y, L"关于", L"86 版五笔，支持五笔拼音混输、纯五笔、纯拼音");
  D2D1_RECT_F card = R(g_cx, y, g_cw, 120);
  Fill(card, 12, P->bg);
  Stroke(card, 12, P->line);
  Fill(R(g_cx + 20, y + 24, 56, 56), 14, P->mint);
  Text(L"五", R(g_cx + 20, y + 24, 56, 56), 28, P->on_mint, true, kCenter);
  Text(L"五笔拼音混输", R(g_cx + 92, y + 26, 300, 26), 17, P->ink, true);
  Text(L"版本 " + W(WUBI_VERSION_STR), R(g_cx + 92, y + 54, 300, 20), 12.5f, P->ink2);
  Text(L"github.com/BenjaminHernandez9794/wubi", R(g_cx + 92, y + 76, 400, 20), 12, P->muted, false, kLeft, true);
  y += 134;
  y = GroupTitle(y, L"软件更新");
  std::wstring last = L"还没有检查过";
  if (ULONGLONG t = ReadSettingQword(L"LastUpdateCheck")) {
    FILETIME ft = {static_cast<DWORD>(t), static_cast<DWORD>(t >> 32)}, lt;
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&ft, &lt);
    FileTimeToSystemTime(&lt, &st);
    wchar_t buf[64];
    swprintf(buf, 64, L"上次检查：%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    last = buf;
  }
  y = Card(y, {
      Tg(L"每天自动检查更新", L"有新版本时弹窗询问，确认后下载并安装", fAutoUpdate),
      {L"GitHub 镜像", L"访问 GitHub 慢时填写，留空为直连",
       [&](float r, float cy) {
         g_mirror_box = R(r - 236, cy - 17, 236, 34);
         bool focus = GetFocus() == g_mirror;
         Fill(g_mirror_box, 8, P->bg);
         Stroke(g_mirror_box, 8, focus ? P->mint : P->line, focus ? 1.5f : 1.f);
         g_mirror_drawn = true;
       }},
      {L"检查更新", last, [&](float r, float cy) { Button(R(r - 96, cy - 17, 96, 34), bCheckUpdate, L"立即检查", false); }},
  });
  // 在线词库：更新程序写 DictLabel（如 2026-12-17）和 DictDir
  const bool online = !OnlineDictDir().empty();
  std::wstring dict_label = ReadSettingString(L"DictLabel");
  std::wstring dict_sub = online && !dict_label.empty()
                              ? L"当前词库 " + dict_label + L"，后台下载后自动换上，不打扰"
                              : L"后台下载最新词库，下载完自动换上，不打扰";
  y = GroupTitle(y, L"词库更新");
  y = Card(y, {Tg(L"每天自动更新词库", dict_sub, fAutoDict)});
  y = GroupTitle(y, L"开源数据");
  std::vector<RowSpec> rows = {
      {L"五笔码表", L"极点五笔 86 版（MIT）", nullptr},
      {L"拼音词库", online ? L"白霜拼音 rime-frost（GPL-3.0，在线词库）" : L"rime pinyin_simp（Apache-2.0，内置）", nullptr},
      {L"繁简转换", L"OpenCC（Apache-2.0）", nullptr},
      {L"用户词库位置", L"%APPDATA%\\WubiIME\\user_dict.txt", nullptr},
  };
  return Card(y, rows);
}

// ---------------------------------------------------------------- 用户词库

void ReloadWords() {
  g_words.clear();
  if (g_engine) {
    g_engine->user_dict().ReloadIfChanged();
    for (const auto* e : g_engine->user_dict().Words()) g_words.push_back(*e);
  }
  std::sort(g_words.begin(), g_words.end(), [](const auto& a, const auto& b) {
    return a.count != b.count ? a.count > b.count : a.text < b.text;
  });
}

void FilterWords() {
  wchar_t buf[128] = {};
  if (g_search) GetWindowTextW(g_search, buf, 128);
  std::string q = U(buf);
  for (auto& c : q) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  g_view.clear();
  for (int i = 0; i < static_cast<int>(g_words.size()); ++i) {
    const auto& e = g_words[i];
    if (q.empty() || e.text.find(q) != std::string::npos || e.wubi.find(q) != std::string::npos ||
        e.pinyin.find(q) != std::string::npos)
      g_view.push_back(i);
  }
  g_table_scroll = 0;
  Invalidate();
}

void RefreshWords() {
  ReloadWords();
  FilterWords();
}

void AddWord() {
  wchar_t buf[256] = {};
  GetWindowTextW(g_new_word, buf, 256);
  std::wstring w = buf;
  w.erase(std::remove_if(w.begin(), w.end(), [](wchar_t c) { return c == L' ' || c == L'\t'; }), w.end());
  if (w.empty()) { SetFocus(g_new_word); return; }
  if (!g_engine_ok) { Toast(L"找不到词典文件，无法生成编码"); return; }
  std::string code = g_engine->AddUserWord(U(w));
  if (code.empty()) { Toast(L"“" + w + L"”里有码表没有的字，无法生成五笔编码"); return; }
  g_engine->user_dict().Flush();
  SetWindowTextW(g_new_word, L"");
  g_selected = w;
  RefreshWords();
  Toast(L"已添加：" + w + L"（" + W(code) + L"）");
}

void DeleteWord(const std::wstring& w) {
  if (!g_engine || w.empty()) return;
  g_engine->user_dict().Remove(U(w));
  g_engine->user_dict().Flush();
  if (g_selected == w) g_selected.clear();
  RefreshWords();
  Toast(L"已删除：" + w);
}

std::wstring FileDialog(bool save) {
  wchar_t file[MAX_PATH] = L"wubi_user_dict.txt";
  if (!save) file[0] = 0;
  OPENFILENAMEW ofn = {};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = g_main;
  ofn.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0所有文件\0*.*\0";
  ofn.lpstrFile = file;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrDefExt = L"txt";
  ofn.Flags = save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST;
  BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
  return ok ? std::wstring(file) : std::wstring();
}

void ImportWords() {
  if (!g_engine) return;
  std::wstring f = FileDialog(false);
  if (f.empty()) return;
  std::vector<wubi::UserEntry> needs;
  size_t n = g_engine->user_dict().Import(U(f), &needs);
  size_t coded = 0;
  for (const auto& e : needs)
    if (g_engine_ok && !g_engine->AddUserWord(e.text).empty()) ++coded;
  g_engine->user_dict().Flush();
  RefreshWords();
  std::wstring msg = L"导入 " + std::to_wstring(n + coded) + L" 个词";
  if (needs.size() > coded) msg += L"，" + std::to_wstring(needs.size() - coded) + L" 个无法生成编码已跳过";
  Toast(msg);
}

void ExportWords() {
  if (!g_engine) return;
  std::wstring f = FileDialog(true);
  if (f.empty()) return;
  Toast(g_engine->user_dict().Export(U(f)) ? L"已导出 " + std::to_wstring(g_words.size()) + L" 个词" : L"导出失败");
}

void ClearWords() {
  if (!g_engine) return;
  if (MessageBoxW(g_main, L"清空全部用户词和使用记录？此操作不能撤销。", L"五笔拼音混输",
                  MB_ICONWARNING | MB_OKCANCEL) != IDOK)
    return;
  g_engine->user_dict().Clear();
  g_engine->user_dict().Flush();
  g_selected.clear();
  RefreshWords();
  Toast(L"用户词库已清空");
}

// 词库页布局（DIP）：文本框位置也由这里决定
D2D1_RECT_F g_search_box, g_add_box;

void PlaceEdits() {
  auto place = [](HWND h, D2D1_RECT_F r) {
    int eh = static_cast<int>(std::round(20 * g_scale));
    int x = static_cast<int>(std::round(r.left * g_scale)), w = static_cast<int>(std::round((r.right - r.left) * g_scale));
    int y = static_cast<int>(std::round(((r.top + r.bottom) / 2) * g_scale)) - eh / 2;
    SetWindowPos(h, nullptr, x, y, w, eh, SWP_NOZORDER | SWP_NOACTIVATE);
  };
  place(g_search, R(g_search_box.left + 34, g_search_box.top, g_search_box.right - g_search_box.left - 44, 34));
  place(g_new_word, R(g_add_box.left + 10, g_add_box.top, 140, 34));
}

std::wstring Ellipsize(const std::wstring& s, size_t n) { return s.size() > n ? s.substr(0, n) + L"…" : s; }

void DrawDict() {
  float y = 20;
  y = PageHeader(y, L"用户词库", L"自动造的词和你手动加的词，所有程序共用");
  // 统计
  int autoN = 0;
  for (const auto& e : g_words) if (!e.pinyin.empty()) ++autoN;
  struct St { int n; const wchar_t* l; } st[3] = {{static_cast<int>(g_words.size()), L"个词"},
                                                  {autoN, L"自动造词"},
                                                  {static_cast<int>(g_words.size()) - autoN, L"手动添加 / 导入"}};
  float sw = (g_cw - 24) / 3;
  for (int i = 0; i < 3; ++i) {
    D2D1_RECT_F r = R(g_cx + i * (sw + 12), y, sw, 62);
    Fill(r, 12, P->bg);
    Stroke(r, 12, P->line);
    Text(std::to_wstring(st[i].n), R(r.left + 14, r.top + 8, sw - 20, 28), 20, P->deep, true);
    Text(st[i].l, R(r.left + 14, r.top + 36, sw - 20, 18), 11.5f, P->muted);
  }
  y += 74;
  // 工具行：搜索框 + 新词框
  float addW = 210;
  g_search_box = R(g_cx, y, g_cw - addW - 10, 34);
  g_add_box = R(g_cx + g_cw - addW, y, addW, 34);
  Fill(g_search_box, 8, P->bg);
  Stroke(g_search_box, 8, GetFocus() == g_search ? P->mint : P->line);
  DrawIcon(99, g_search_box.left + 11, g_search_box.top + 9, P->muted);
  Fill(g_add_box, 8, P->bg);
  Stroke(g_add_box, 8, P->mint, 1.5f);
  D2D1_RECT_F addBtn = R(g_add_box.right - 56, g_add_box.top, 56, 34);
  // 右侧圆角、左侧直角的“添加”块
  g_rt->PushAxisAlignedClip(addBtn, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
  Fill(R(addBtn.left - 10, addBtn.top, 66, 34), 8, P->mint, Hovered(kAddBtn, 0) ? 0.88f : 1.f);
  g_rt->PopAxisAlignedClip();
  Text(L"添加", addBtn, 12.5f, P->on_mint, true, kCenter);
  AddHit(addBtn, kAddBtn, 0);
  PlaceEdits();
  y += 46;

  // 表格
  float th = kScrollH - 14 - y;
  D2D1_RECT_F tbl = R(g_cx, y, g_cw, th);
  Fill(tbl, 12, P->bg);
  Stroke(tbl, 12, P->line);
  const float cols[] = {0, 0.34f, 0.53f, 0.83f, 0.93f};   // 词语、编码、拼音、次数、删除
  auto colx = [&](int i) { return g_cx + 14 + (g_cw - 28) * cols[i]; };
  // 表头
  g_rt->PushAxisAlignedClip(R(g_cx + 1, y + 1, g_cw - 2, 33), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
  Fill(R(g_cx + 1, y + 1, g_cw - 2, 40), 11, P->paper);
  g_rt->PopAxisAlignedClip();
  const wchar_t* heads[] = {L"词语", L"五笔编码", L"拼音", L"次数"};
  for (int i = 0; i < 4; ++i) Text(heads[i], R(colx(i), y, 120, 34), 11.5f, P->muted);
  Line(g_cx + 1, y + 34, g_cx + g_cw - 1, y + 34, P->line);
  g_table_rect = R(g_cx + 1, y + 35, g_cw - 2, th - 36);
  const float rowH = 40;
  g_table_content = rowH * g_view.size();
  float maxScroll = std::max(0.f, g_table_content - (g_table_rect.bottom - g_table_rect.top));
  g_table_scroll = std::clamp(g_table_scroll, 0.f, maxScroll);

  g_rt->PushAxisAlignedClip(g_table_rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
  D2D1_RECT_F oldClip = g_clip;
  g_clip = g_table_rect;
  if (g_view.empty()) {
    wchar_t buf[8] = {};
    GetWindowTextW(g_search, buf, 8);
    Text(buf[0] ? L"没有找到匹配的词" : L"还没有用户词。用拼音打出的新词会自动加入，也可以在上面手动添加。",
         g_table_rect, 12.5f, P->muted, false, kCenter);
  }
  float ry = g_table_rect.top - g_table_scroll;
  for (int idx : g_view) {
    if (ry + rowH < g_table_rect.top) { ry += rowH; continue; }
    if (ry > g_table_rect.bottom) break;
    const auto& e = g_words[idx];
    std::wstring text = W(e.text);
    D2D1_RECT_F rr = R(g_table_rect.left, ry, g_table_rect.right - g_table_rect.left, rowH);
    bool sel = text == g_selected;
    if (sel) Fill(rr, 0, P->soft);
    else if (Hovered(kRow, idx) || Hovered(kRowDel, idx)) Fill(rr, 0, P->paper);
    if (ry > g_table_rect.top + 1) Line(rr.left, ry, rr.right, ry, P->line);
    std::wstring shown = Ellipsize(text, 10);
    float tw = TextWidth(shown, 13);
    Text(shown, R(colx(0), ry, tw + 4, rowH), 13, P->ink);
    bool isAuto = !e.pinyin.empty();
    std::wstring chip = isAuto ? L"自动" : L"手动";
    D2D1_RECT_F cr = R(colx(0) + tw + 6, ry + 12, 30, 17);
    if (isAuto) Fill(cr, 4, P->soft);
    else { Fill(cr, 4, P->paper); Stroke(cr, 4, P->line); }
    Text(chip, cr, 10.5f, isAuto ? P->deep : P->muted, false, kCenter);
    Text(W(e.wubi), R(colx(1), ry, colx(2) - colx(1) - 8, rowH), 12.5f, P->deep, false, kLeft, true);
    Text(e.pinyin.empty() ? L"—" : W(e.pinyin), R(colx(2), ry, colx(3) - colx(2) - 10, rowH), 12, P->ink2);
    Text(std::to_wstring(e.count), R(colx(3), ry, 50, rowH), 12.5f, P->ink2);
    D2D1_RECT_F dr = R(colx(4), ry + 8, 24, 24);
    bool dh = Hovered(kRowDel, idx);
    if (dh) Fill(dr, 6, 0xE5484D, 0.12f);
    uint32_t xc = dh ? 0xE5484D : P->muted;
    float mx = dr.left + 12, my = dr.top + 12;
    Line(mx - 4, my - 4, mx + 4, my + 4, xc, 1.4f);
    Line(mx - 4, my + 4, mx + 4, my - 4, xc, 1.4f);
    AddHit(dr, kRowDel, idx);
    AddHit(rr, kRow, idx);
    ry += rowH;
  }
  g_clip = oldClip;
  // 滚动条
  float vh = g_table_rect.bottom - g_table_rect.top;
  if (g_table_content > vh) {
    float bh = std::max(24.f, vh * vh / g_table_content);
    float by = g_table_rect.top + (vh - bh) * (g_table_scroll / maxScroll);
    Fill(R(g_table_rect.right - 6, by + 2, 4, bh - 4), 2, P->muted, 0.5f);
  }
  g_rt->PopAxisAlignedClip();
}

// ---------------------------------------------------------------- 主绘制

void DrawSide() {
  Fill(R(0, 0, kSideW, kWinH), 0, P->side);
  Line(kSideW - 0.5f, 0, kSideW - 0.5f, kWinH, P->line);
  Fill(R(20, 20, 34, 34), 9, P->mint);
  Text(L"五", R(20, 20, 34, 34), 18, P->on_mint, true, kCenter);
  Text(L"五笔拼音混输", R(64, 19, 116, 20), 14, P->ink, true);
  Text(L"v" + W(WUBI_VERSION_STR), R(64, 39, 116, 16), 11.5f, P->muted);
  const wchar_t* names[] = {L"常规", L"外观", L"用户词库", L"快捷键与快捷输入", L"关于"};
  float y = 76;
  for (int i = 0; i < kPageCount; ++i) {
    D2D1_RECT_F r = R(12, y, kSideW - 24, 38);
    bool on = i == g_page;
    if (on) {
      Fill(r, 8, P->soft);
      Fill(R(12, y + 10, 3, 18), 1.5f, P->mint);
    } else if (Hovered(kNav, i)) {
      Fill(r, 8, P->soft, 0.5f);
    }
    uint32_t c = on ? P->deep : P->ink2;
    DrawIcon(i, 24, y + 11, c);
    Text(names[i], R(50, y, kSideW - 70, 38), 13.5f, c, on);
    AddHit(r, kNav, i);
    y += 40;
  }
  Text(L"设置改完立即生效", R(22, kWinH - 58, 150, 18), 11.5f, P->muted);
  Text(L"不用重启程序", R(22, kWinH - 38, 150, 18), 11.5f, P->muted);
}

void DrawBar() {
  float y = kWinH - kBarH;
  Fill(R(kMainX, y, kMainW, kBarH), 0, P->bg);
  Line(kMainX, y + 0.5f, kWinW, y + 0.5f, P->line);
  float cy = y + kBarH / 2;
  D2D1_RECT_F done = R(kWinW - kPad - 84, cy - 17, 84, 34);
  float tipRight = done.left - 12;
  if (g_page == kDict) {
    Button(R(kMainX + kPad, cy - 17, 80, 34), bImport, L"导入…", false);
    Button(R(kMainX + kPad + 90, cy - 17, 80, 34), bExport, L"导出…", false);
    LinkButton(kMainX + kPad + 186, cy, bClear, L"清空", P->ink2);
  } else {
    LinkButton(kMainX + kPad, cy, bDefaults, L"恢复默认", P->ink2);
  }
  std::wstring tip = !g_toast.empty() ? g_toast : (g_page == kDict ? L"" : L"所有改动已自动保存");
  Text(tip, R(tipRight - 330, y, 330, kBarH), 12, g_toast.empty() ? P->muted : P->deep, false, kRight);
  Button(done, bDone, L"完成", true);
}

void Paint() {
  if (!g_rt) {
    RECT rc;
    GetClientRect(g_main, &rc);
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties();
    rp.dpiX = rp.dpiY = 96.f * g_scale;
    if (FAILED(g_d2d->CreateHwndRenderTarget(
            rp, D2D1::HwndRenderTargetProperties(g_main, D2D1::SizeU(rc.right, rc.bottom)), g_rt.Put())))
      return;
    g_rt->CreateSolidColorBrush(Hex(0), g_brush.Put());
    g_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  }
  g_hits.clear();
  g_mirror_drawn = false;
  g_rt->BeginDraw();
  g_rt->Clear(Hex(P->paper));
  DrawSide();

  g_cx = kMainX + kPad;
  g_cw = kMainW - kPad * 2;
  if (g_page == kDict) {
    g_clip = R(kMainX, 0, kMainW, kScrollH);
    DrawDict();
  } else {
    g_clip = R(kMainX, 0, kMainW, kScrollH);
    g_rt->PushAxisAlignedClip(g_clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float y0 = 20 - g_scroll[g_page];
    float end = y0;
    g_rt->SetTransform(D2D1::Matrix3x2F::Identity());
    switch (g_page) {
      case kGeneral: end = DrawGeneral(y0); break;
      case kLook: end = DrawLook(y0); break;
      case kKeys: end = DrawKeys(y0); break;
      case kAbout: end = DrawAbout(y0); break;
    }
    g_content_h[g_page] = end + g_scroll[g_page] + 6;
    float vh = kScrollH, ch = g_content_h[g_page];
    if (ch > vh) {
      float maxS = ch - vh;
      float bh = std::max(30.f, vh * vh / ch);
      float by = (vh - bh) * (g_scroll[g_page] / maxS);
      Fill(R(kWinW - 8, by + 4, 4, bh - 8), 2, P->muted, 0.45f);
    }
    g_rt->PopAxisAlignedClip();
  }
  g_clip = R(0, 0, kWinW, kWinH);
  DrawBar();
  HRESULT hr = g_rt->EndDraw();
  if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) { g_brush.Reset(); g_rt.Reset(); }

  // 镜像输入框跟着滚动；滚出可视区就藏起来
  if (g_mirror) {
    bool vis = g_page == kAbout && g_mirror_drawn && g_mirror_box.top >= 0 && g_mirror_box.bottom <= kScrollH;
    if (vis) {
      D2D1_RECT_F r = g_mirror_box;
      int eh = static_cast<int>(std::round(20 * g_scale));
      int x = static_cast<int>(std::round((r.left + 10) * g_scale));
      int w = static_cast<int>(std::round((r.right - r.left - 20) * g_scale));
      int ey = static_cast<int>(std::round(((r.top + r.bottom) / 2) * g_scale)) - eh / 2;
      SetWindowPos(g_mirror, nullptr, x, ey, w, eh, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else if (IsWindowVisible(g_mirror)) {
      if (GetFocus() == g_mirror) SetFocus(g_main);
      ShowWindow(g_mirror, SW_HIDE);
    }
  }

  // 重绘后恢复悬停下标
  g_hover = -1;
  for (size_t i = 0; i < g_hits.size(); ++i)
    if (HitKey(g_hits[i]) == g_hover_key) g_hover = static_cast<int>(i);
}

// ---------------------------------------------------------------- 交互

const int kFontSizes[] = {14, 16, 18, 20, 22, 24, 28};

void ShowPage(int p) {
  g_page = p;
  g_toast.clear();
  bool dict = p == kDict;
  ShowWindow(g_search, dict ? SW_SHOW : SW_HIDE);
  ShowWindow(g_new_word, dict ? SW_SHOW : SW_HIDE);
  if (dict) RefreshWords();
  else SetFocus(g_main);
  Invalidate();
}

void OnClick(const Hit& h) {
  Settings& s = g_settings;
  bool changed = true;
  switch (h.kind) {
    case kNav: ShowPage(h.id); return;
    case kToggle: { bool* b = BoolField(h.id); *b = !*b; break; }
    case kSeg:
      if (h.id == fMode) s.mode = static_cast<wubi::InputMode>(h.arg);
      else if (h.id == fVertical) s.vertical = h.arg == 1;
      else if (h.id == fTheme) { s.theme = h.arg; Save(); UpdateTheme(); return; }
      break;
    case kStepDown:
    case kStepUp: {
      int d = h.kind == kStepUp ? 1 : -1;
      if (h.id == fPageSize) s.page_size = std::clamp(s.page_size + d, 3, 9);
      if (h.id == fFontSize) {
        int i = 2;
        for (int k = 0; k < 7; ++k) if (kFontSizes[k] <= s.font_size) i = k;
        s.font_size = kFontSizes[std::clamp(i + d, 0, 6)];
      }
      break;
    }
    case kDrop: {
      HMENU m = CreatePopupMenu();
      for (int i = 0; i < 3; ++i)
        AppendMenuW(m, MF_STRING | (s.charset == i ? MF_CHECKED : 0), 100 + i, kCharsets[i]);
      POINT pt = {static_cast<LONG>(h.r.left * g_scale), static_cast<LONG>(h.r.bottom * g_scale + 2)};
      ClientToScreen(g_main, &pt);
      int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, g_main, nullptr);
      DestroyMenu(m);
      if (cmd >= 100) s.charset = cmd - 100;
      else changed = false;
      break;
    }
    case kAddBtn: AddWord(); return;
    case kRowDel: DeleteWord(W(g_words[h.id].text)); return;
    case kRow: g_selected = W(g_words[h.id].text); SetFocus(g_main); Invalidate(); return;
    case kBtn:
    case kLinkBtn:
      changed = false;
      switch (h.id) {
        case bDone: DestroyWindow(g_main); return;
        case bDefaults:
          if (MessageBoxW(g_main, L"把所有设置恢复为默认值？用户词库不受影响。", L"五笔拼音混输",
                          MB_ICONQUESTION | MB_OKCANCEL) == IDOK) {
            Settings d;
            d.status_x = s.status_x;
            d.status_y = s.status_y;
            s = d;
            Save();
            SetWindowTextW(g_mirror, L"");
            UpdateTheme();
            Toast(L"已恢复默认设置");
          }
          return;
        case bImport: ImportWords(); return;
        case bExport: ExportWords(); return;
        case bClear: ClearWords(); return;
        case bCheckUpdate: {
          std::wstring exe = ExeDir() + L"\\wubi_update.exe";
          if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES ||
              reinterpret_cast<INT_PTR>(ShellExecuteW(g_main, L"open", exe.c_str(), L"--check", nullptr, SW_SHOWNORMAL)) <= 32)
            Toast(L"找不到更新程序 wubi_update.exe，请重新安装");
          else
            Toast(L"正在检查更新…");
          return;
        }
      }
      break;
  }
  if (changed) Save();
  Invalidate();
}

int HitAt(float x, float y) {
  for (int i = static_cast<int>(g_hits.size()) - 1; i >= 0; --i)
    if (In(g_hits[i].r, x, y)) {
      // 行内的删除按钮优先于整行
      if (g_hits[i].kind == kRow)
        for (int j = 0; j < static_cast<int>(g_hits.size()); ++j)
          if (g_hits[j].kind == kRowDel && In(g_hits[j].r, x, y)) return j;
      return i;
    }
  return -1;
}

void UpdateTheme() {
  g_dark = g_settings.theme == 2 || (g_settings.theme == 0 && SystemUsesDarkTheme());
  P = g_dark ? &kDark : &kLight;
  BOOL dark = g_dark;
  DwmSetWindowAttribute(g_main, 20, &dark, sizeof(dark));   // DWMWA_USE_IMMERSIVE_DARK_MODE
  COLORREF cap = Ref(P->side);
  DwmSetWindowAttribute(g_main, 35, &cap, sizeof(cap));      // DWMWA_CAPTION_COLOR（Win11）
  if (g_edit_brush) DeleteObject(g_edit_brush);
  g_edit_brush = CreateSolidBrush(Ref(P->bg));
  if (g_search) { InvalidateRect(g_search, nullptr, TRUE); InvalidateRect(g_new_word, nullptr, TRUE); }
  // 标题栏颜色在 Win10 上要重绘非客户区才更新
  SetWindowPos(g_main, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  if (IsWindowVisible(g_main)) {   // Win10 要重新激活一次标题栏才换色
    bool active = GetForegroundWindow() == g_main;
    SendMessageW(g_main, WM_NCACTIVATE, !active, 0);
    SendMessageW(g_main, WM_NCACTIVATE, active, 0);
  }
  Invalidate();
}

LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      BeginPaint(hwnd, &ps);
      Paint();
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: {
      float x = GET_X_LPARAM(lp) / g_scale, y = GET_Y_LPARAM(lp) / g_scale;
      int h = HitAt(x, y);
      long long key = h >= 0 ? HitKey(g_hits[h]) : -1;
      if (key != g_hover_key) { g_hover_key = key; g_hover = h; Invalidate(); }
      TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&t);
      return 0;
    }
    case WM_MOUSELEAVE:
      if (g_hover_key != -1) { g_hover_key = -1; g_hover = -1; Invalidate(); }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && g_hover >= 0 && g_hits[g_hover].kind != kRow) {
        SetCursor(LoadCursor(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    case WM_LBUTTONDOWN: {
      float x = GET_X_LPARAM(lp) / g_scale, y = GET_Y_LPARAM(lp) / g_scale;
      if (g_page == kDict) {
        if (In(g_search_box, x, y)) { SetFocus(g_search); return 0; }
        if (In(R(g_add_box.left, g_add_box.top, g_add_box.right - g_add_box.left - 56, 34), x, y)) {
          SetFocus(g_new_word);
          return 0;
        }
      }
      int h = HitAt(x, y);
      if (h >= 0) { Hit copy = g_hits[h]; OnClick(copy); }
      return 0;
    }
    case WM_MOUSEWHEEL: {
      float d = -GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 60.f;
      if (g_page == kDict) {
        g_table_scroll += d;   // 在 DrawDict 里夹紧
      } else {
        float maxS = std::max(0.f, g_content_h[g_page] - kScrollH);
        g_scroll[g_page] = std::clamp(g_scroll[g_page] + d, 0.f, maxS);
      }
      // 滚动后悬停目标变了
      POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ScreenToClient(hwnd, &pt);
      Paint();
      int h = HitAt(pt.x / g_scale, pt.y / g_scale);
      g_hover_key = h >= 0 ? HitKey(g_hits[h]) : -1;
      Invalidate();
      return 0;
    }
    case WM_KEYDOWN:
      if (g_page == kDict && wp == VK_DELETE && !g_selected.empty()) DeleteWord(g_selected);
      if (wp == VK_ESCAPE) DestroyWindow(hwnd);
      return 0;
    case WM_COMMAND:
      if (reinterpret_cast<HWND>(lp) == g_search && HIWORD(wp) == EN_CHANGE) FilterWords();
      if (reinterpret_cast<HWND>(lp) == g_mirror && HIWORD(wp) == EN_CHANGE) {
        wchar_t buf[512] = {};
        GetWindowTextW(g_mirror, buf, 512);
        if (g_settings.update_mirror != buf) {
          g_settings.update_mirror = buf;
          Save();
        }
      }
      if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) Invalidate();
      return 0;
    case WM_CTLCOLOREDIT: {
      HDC dc = reinterpret_cast<HDC>(wp);
      SetTextColor(dc, Ref(P->ink));
      SetBkColor(dc, Ref(P->bg));
      return reinterpret_cast<LRESULT>(g_edit_brush);
    }
    case WM_TIMER:
      if (wp == kToastTimer) { KillTimer(hwnd, kToastTimer); g_toast.clear(); Invalidate(); }
      return 0;
    case WM_SETTINGCHANGE:
      if (lp && lstrcmpiW(reinterpret_cast<LPCWSTR>(lp), L"ImmersiveColorSet") == 0 && g_settings.theme == 0)
        UpdateTheme();
      return 0;
    case WM_ACTIVATE:
      // 输入法可能在别处改了设置（托盘菜单切模式等），回到窗口时重新读取
      if (LOWORD(wp) != WA_INACTIVE) {
        g_settings.Load();
        if (g_page == kDict) RefreshWords();
        Invalidate();
      }
      break;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND MakeEdit(const wchar_t* cue) {
  HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, g_main, nullptr,
                           g_inst, nullptr);
  SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_edit_font), TRUE);
  SendMessageW(h, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
  SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
  return h;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
  g_inst = inst;
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"WubiImeSettingsSingleton");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    HWND w = FindWindowW(L"WubiImeSettings", nullptr);
    if (w) {
      ShowWindow(w, SW_RESTORE);
      SetForegroundWindow(w);
    }
    return 0;
  }
  SetProcessDPIAware();
  wubi_tsf::GrantAppContainerReadAccess();
  INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);
  CoInitialize(nullptr);

  HDC dc = GetDC(nullptr);
  g_scale = GetDeviceCaps(dc, LOGPIXELSY) / 96.f;
  ReleaseDC(nullptr, dc);
  g_edit_font = CreateFontW(-static_cast<int>(std::round(13 * g_scale)), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                            L"Microsoft YaHei UI");

  if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, g_d2d.Put())) ||
      FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(g_dw.Put())))) {
    MessageBoxW(nullptr, L"无法初始化 Direct2D。", L"五笔拼音混输", MB_ICONERROR);
    return 1;
  }

  g_settings.Load();
  g_engine = std::make_unique<wubi::Engine>();
  const std::wstring dir = ExeDir();
  for (const std::wstring& d : {OnlineDictDir(), dir + L"\\data", dir + L"\\..\\data"}) {
    if (!d.empty() && g_engine->Load(U(d), nullptr)) {
      g_engine_ok = true;
      break;
    }
  }
  g_engine->OpenUserDict(UserDictPath());
  ReloadWords();

  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = MainProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.lpszClassName = L"WubiImeSettings";
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  RegisterClassExW(&wc);

  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
  RECT r = {0, 0, static_cast<LONG>(std::round(kWinW * g_scale)), static_cast<LONG>(std::round(kWinH * g_scale))};
  AdjustWindowRect(&r, style, FALSE);
  int ww = r.right - r.left, wh = r.bottom - r.top;
  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  g_main = CreateWindowExW(0, wc.lpszClassName, L"五笔拼音混输 设置", style, wa.left + (wa.right - wa.left - ww) / 2,
                           wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh, nullptr, nullptr, inst, nullptr);
  g_search = MakeEdit(L"搜索词语或编码");
  g_new_word = MakeEdit(L"输入新词");
  g_mirror = MakeEdit(L"例如 https://ghfast.top/");
  SetWindowTextW(g_mirror, g_settings.update_mirror.c_str());
  UpdateTheme();
  ShowPage(kGeneral);
  ShowWindow(g_main, show);

  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0)) {
    if (m.message == WM_KEYDOWN && m.hwnd == g_new_word && m.wParam == VK_RETURN) { AddWord(); continue; }
    if (m.message == WM_KEYDOWN && (m.hwnd == g_new_word || m.hwnd == g_search || m.hwnd == g_mirror) &&
        (m.wParam == VK_ESCAPE || (m.hwnd == g_mirror && m.wParam == VK_RETURN))) {
      SetFocus(g_main);
      continue;
    }
    if (IsDialogMessageW(g_main, &m)) continue;
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  if (g_engine) g_engine->user_dict().Flush();
  for (auto& f : g_formats) delete f.second;
  CoUninitialize();
  if (mutex) CloseHandle(mutex);
  return 0;
}
