// 悬浮状态条（可拖动，点击切换中英/全半角/标点/模式）和切换提示（光标旁短暂显示“中”“英”等）。
// 用 GDI 画在分层窗口上，跟候选窗一样挂在文档窗口下面。
#pragma once

#include <functional>
#include <string>

#include "globals.h"
#include "settings.h"

namespace wubi_tsf {

struct StatusInfo {
  bool ascii = false;
  bool full_shape = false;
  bool chinese_punct = true;
  wubi::InputMode mode = wubi::InputMode::Mixed;
  bool dark = false;
};

class StatusBar {
 public:
  enum Action { kToggleAscii = 1, kToggleShape, kTogglePunct, kNextMode, kMenu, kMoved };
  using Handler = std::function<void(int action, POINT screen_pt)>;

  ~StatusBar() { Destroy(); }
  void Create(Handler h);
  void Destroy();
  void Show(const StatusInfo& s, int x, int y, HWND owner);  // x/y = -1 时放在右下角
  void Update(const StatusInfo& s);
  void Hide();
  bool visible() const { return visible_; }
  POINT position() const;

 private:
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
  void Paint(HDC dc);
  int HitSegment(int x) const;
  void EnsureWindow(HWND owner);

  HWND hwnd_ = nullptr;
  HWND owner_ = nullptr;
  Handler handler_;
  StatusInfo info_;
  bool visible_ = false;
  float scale_ = 1;
  bool dragging_ = false, moved_ = false;
  POINT drag_start_{}, win_start_{};
  int hot_ = -1;
};

class HintWindow {
 public:
  ~HintWindow() { Destroy(); }
  void Show(const std::wstring& text, const RECT& caret, HWND owner, bool dark);
  void Hide();
  void Destroy();

 private:
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  HWND hwnd_ = nullptr;
  HWND owner_ = nullptr;
  std::wstring text_;
  bool dark_ = false;
  float scale_ = 1;
};

float ScaleAt(POINT pt);

}  // namespace wubi_tsf
