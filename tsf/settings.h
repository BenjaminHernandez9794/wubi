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
  bool scope_ascii = true;       // 密码、邮箱、数字等输入框自动用英文
  bool scope_ascii_url = false;  // 网址栏也自动用英文（默认关：很多人在地址栏直接搜中文）
  bool temp_pinyin = true;       // 纯五笔下 z 键临时拼音
  bool smart_punct = true;       // 数字后的 . , : 保持英文
  bool shortcuts = true;         // rq/sj/xq 日期时间、zv 符号与数字
  bool traditional = false;      // 简入繁出（Ctrl+Shift+F）
  bool auto_update = true;       // 每天自动检查更新（wubi_update.exe）
  bool auto_dict_update = true;  // 每天后台更新在线词库（白霜拼音、极点五笔、OpenCC），静默替换
  std::wstring update_mirror;    // GitHub 镜像前缀，如 https://ghfast.top/（空 = 直连）
  int status_x = -1, status_y = -1;  // 状态条位置（-1 = 默认右下角）

  void Load();
  void Save() const;
  void SaveStatusPos() const;
  void ApplyTo(wubi::Config* c) const;
};

// HKCU\Software\WubiIME 下的其他值（更新程序用：LastUpdateCheck、SkipVersion、UpdatePending）
std::wstring ReadSettingString(const wchar_t* name);
void WriteSettingString(const wchar_t* name, const std::wstring& v);
ULONGLONG ReadSettingQword(const wchar_t* name);
void WriteSettingQword(const wchar_t* name, ULONGLONG v);

// 在线词库目录（更新程序下载到 %LOCALAPPDATA%\WubiIME\dicts\<版本>，写 HKCU DictDir）。
// 三个 .bin 都在才返回，否则返回空串（用安装目录自带的词库）。
std::wstring OnlineDictDir();

// 给 ALL APPLICATION PACKAGES 读权限：HKCU\Software\WubiIME（含子键）和 %APPDATA%\WubiIME。
// 开始菜单、搜索框、商店应用在应用容器里，默认读不到它们，会退回安装目录的旧词库和默认设置。
// 已有授权时不改动。由更新程序（每次登录）和设置程序启动时调用。
void GrantAppContainerReadAccess();

// 注册表键最后修改时间（设置程序改过设置后，各进程据此重新读取）
ULONGLONG SettingsStamp();

// 系统是否处于深色模式（应用主题）
bool SystemUsesDarkTheme();

// 用户词库文件：%APPDATA%\WubiIME\user_dict.txt（UTF-8 路径）
std::string UserDictPath();

}  // namespace wubi_tsf
