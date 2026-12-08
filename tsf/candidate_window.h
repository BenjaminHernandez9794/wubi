// 候选窗：分层窗口 + Direct2D/DirectWrite 绘制，样式见 design/ui-v1（清新薄荷风）。
// 不抢焦点；点击候选或翻页箭头通过回调通知文本服务。
#pragma once

#include <d2d1.h>
#include <dwrite.h>

#include <functional>
#include <string>
#include <vector>

#include "globals.h"
#include "settings.h"
#include "wubi/engine.h"

namespace wubi_tsf {

class CandidateWindow {
 public:
  // 点击回调：0-8 选择页内第 n 个候选；kPrevPage / kNextPage 翻页
  static constexpr int kPrevPage = -1;
  static constexpr int kNextPage = -2;
  using ClickHandler = std::function<void(int action)>;

  CandidateWindow();
  ~CandidateWindow();

  bool Create(ClickHandler on_click);
  void Destroy();

  // 用引擎当前上下文刷新内容并显示在 caret（屏幕坐标）附近
  void Show(const wubi::Context& ctx, const Settings& settings, const RECT& caret);
  void SetOwner(HWND owner);  // 换文档窗口时重建，保证和应用在同一层级
  void Hide();
  // 调试：把当前画面另存为 32 位 BMP（tools/tsf_preview 用）
  bool SaveSnapshot(const std::wstring& bmp_path);
  bool visible() const { return visible_; }

 private:
  struct Theme {
    D2D1_COLOR_F bg, border, ink, ink2, muted, hint, hl_bg, hl_ink, line, pager_bg, pager_off;
    float shadow_alpha;
  };
  struct Item {
    std::wstring index, text, comment;
    bool comment_is_hint = false;
    D2D1_RECT_F rect{};       // 整个候选（高亮底）的区域，窗口坐标（DIP）
    float x_index = 0, x_text = 0, x_comment = 0;
    float y_index = 0, y_text = 0, y_comment = 0;
  };

  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
  LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

  bool EnsureFactories();
  void ReleaseFormats();
  bool EnsureFormats(float scale);
  void Layout(float scale);
  void Render(float scale, const std::wstring* save_path = nullptr);
  void Place(const RECT& caret, float scale);
  float Measure(IDWriteTextFormat* fmt, const std::wstring& s, float* height, float* baseline);
  void DrawText(ID2D1RenderTarget* rt, IDWriteTextFormat* fmt, const std::wstring& s, float x,
                float y, ID2D1Brush* brush);

  HWND hwnd_ = nullptr;
  HWND owner_ = nullptr;
  bool CreateHwnd(HWND owner);
  bool visible_ = false;
  ClickHandler on_click_;

  ComPtr<ID2D1Factory> d2d_;
  ComPtr<IDWriteFactory> dwrite_;
  ComPtr<IDWriteTextFormat> fmt_text_, fmt_small_, fmt_code_, fmt_preedit_;
  float formats_scale_ = 0;
  int formats_font_size_ = 0;

  // 当前内容与布局（DIP，未乘缩放）
  Settings settings_;
  Theme theme_{};
  std::wstring preedit_;
  std::vector<Item> items_;
  bool has_prev_ = false, has_next_ = false;
  int page_index_ = 0;
  int highlighted_index_ = 0;
  D2D1_RECT_F panel_{}, prev_rect_{}, next_rect_{};
  float preedit_y_ = 0, separator_y_ = 0, footer_y_ = 0;
  float pager_line_x_ = 0;
  float width_ = 0, height_ = 0;  // 含阴影边距的窗口尺寸
  float scale_ = 1;
};

}  // namespace wubi_tsf
