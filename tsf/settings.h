// 用户设置：保存在 HKCU\Software\WubiIME。第三阶段的设置程序读写同一位置。
#pragma once

#include "globals.h"
#include "wubi/engine.h"

namespace wubi_tsf {

struct Settings {
  wubi::InputMode mode = wubi::InputMode::Mixed;
  bool chinese_punct = true;
  bool full_shape = false;
  bool vertical = false;      // 候选竖排
  int page_size = 5;
  int font_size = 18;         // 候选字号（100% 缩放下的像素）
  int theme = 0;              // 0 跟随系统，1 浅色，2 深色

  void Load();
  void Save() const;
  void ApplyTo(wubi::Config* c) const;
};

// 系统是否处于深色模式（应用主题）
bool SystemUsesDarkTheme();

}  // namespace wubi_tsf
