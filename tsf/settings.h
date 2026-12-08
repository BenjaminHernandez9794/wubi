// 用户设置：保存在 HKCU\Software\WubiIME。TSF 前端和设置程序（wubi_settings.exe）读写同一位置。
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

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
  int charset = 1;            // 0 GB2312，1 GBK，2 全部
  bool auto_commit_unique = true;
  bool fifth_code_commit = true;
  bool empty_code_clear = false;
  bool prefix_hints = true;
  bool pinyin_wubi_hint = true;
  bool comma_period_paging = false;
  bool learn_words = true;
  bool adaptive_pinyin = true;
  bool adaptive_wubi = false;
  bool show_status_bar = false;  // 悬浮状态条
  bool switch_hint = true;       // 切换中英/模式时在光标旁提示
  int status_x = -1, status_y = -1;  // 状态条位置（-1 = 默认右下角）

  void Load();
  void Save() const;
  void SaveStatusPos() const;
  void ApplyTo(wubi::Config* c) const;
};

// 注册表键最后修改时间（设置程序改过设置后，各进程据此重新读取）
ULONGLONG SettingsStamp();

// 系统是否处于深色模式（应用主题）
bool SystemUsesDarkTheme();

// 用户词库文件：%APPDATA%\WubiIME\user_dict.txt（UTF-8 路径）
std::string UserDictPath();

}  // namespace wubi_tsf
