// 五笔拼音混输 设置程序：常规 / 外观 / 用户词库 / 关于。
// 设置写到 HKCU\Software\WubiIME，输入法在下次按键或切换输入框时自动读取，不用重启程序。
#ifndef UNICODE
#define UNICODE
#endif
#include "settings.h"

#include <objbase.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "wubi/engine.h"

using namespace wubi_tsf;

namespace {

HINSTANCE g_inst;
HWND g_main, g_tab, g_list, g_new_word, g_count_label;
HFONT g_font;
float g_scale = 1;
Settings g_settings;
std::unique_ptr<wubi::Engine> g_engine;
bool g_engine_ok = false;

enum Ctl {
  kTab = 100,
  kMode, kCharset, kPageSize,
  kAutoCommit, kFifth, kEmptyClear, kPrefixHints, kPinyinHint, kCommaPaging, kPunct, kFullShape,
  kLearn, kAdaptivePinyin, kAdaptiveWubi, kTempPinyin, kSmartPunct, kShortcuts, kScope, kScopeUrl,
  kVertical, kTheme, kFontSize, kStatusBar, kSwitchHint,
  kList, kNewWord, kAdd, kDelete, kImport, kExport, kClear, kCountLabel,
  kOk, kCancel, kApply, kDefaults,
};

std::vector<HWND> g_pages[4];

int S(int v) { return static_cast<int>(v * g_scale + 0.5f); }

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

HWND Make(int page, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h,
          int id, DWORD ex = 0) {
  HWND hw = CreateWindowExW(ex, cls, text, WS_CHILD | style, S(x), S(y), S(w), S(h), g_main,
                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_inst, nullptr);
  SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
  if (page >= 0) g_pages[page].push_back(hw);
  else ShowWindow(hw, SW_SHOW);
  return hw;
}

HWND Label(int page, const wchar_t* text, int x, int y, int w) {
  return Make(page, L"STATIC", text, SS_LEFT, x, y + 4, w, 22, 0);
}

HWND Combo(int page, int id, int x, int y, int w, std::initializer_list<const wchar_t*> items) {
  HWND c = Make(page, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, x, y, w, 300, id);
  for (auto* s : items) SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
  return c;
}

HWND Check(int page, int id, const wchar_t* text, int x, int y, int w = 300) {
  return Make(page, L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, w, 24, id);
}

HWND Item(int id) { return GetDlgItem(g_main, id); }
void SetCheck(int id, bool on) { SendMessageW(Item(id), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
bool GetCheck(int id) { return SendMessageW(Item(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
void SetSel(int id, int i) { SendMessageW(Item(id), CB_SETCURSEL, i, 0); }
int GetSel(int id) { return static_cast<int>(SendMessageW(Item(id), CB_GETCURSEL, 0, 0)); }

const int kFontSizes[] = {14, 16, 18, 20, 22, 24, 28};

void LoadToUi(const Settings& s) {
  SetSel(kMode, static_cast<int>(s.mode));
  SetSel(kCharset, s.charset);
  SetSel(kPageSize, std::clamp(s.page_size, 3, 9) - 3);
  SetCheck(kAutoCommit, s.auto_commit_unique);
  SetCheck(kFifth, s.fifth_code_commit);
  SetCheck(kEmptyClear, s.empty_code_clear);
  SetCheck(kPrefixHints, s.prefix_hints);
  SetCheck(kPinyinHint, s.pinyin_wubi_hint);
  SetCheck(kCommaPaging, s.comma_period_paging);
  SetCheck(kPunct, s.chinese_punct);
  SetCheck(kFullShape, s.full_shape);
  SetCheck(kLearn, s.learn_words);
  SetCheck(kAdaptivePinyin, s.adaptive_pinyin);
  SetCheck(kAdaptiveWubi, s.adaptive_wubi);
  SetCheck(kTempPinyin, s.temp_pinyin);
  SetCheck(kSmartPunct, s.smart_punct);
  SetCheck(kShortcuts, s.shortcuts);
  SetCheck(kScope, s.scope_ascii);
  SetCheck(kScopeUrl, s.scope_ascii_url);
  SetSel(kVertical, s.vertical ? 1 : 0);
  SetSel(kTheme, s.theme);
  int fi = 2;
  for (int i = 0; i < 7; ++i)
    if (kFontSizes[i] == s.font_size) fi = i;
  SetSel(kFontSize, fi);
  SetCheck(kStatusBar, s.show_status_bar);
  SetCheck(kSwitchHint, s.switch_hint);
}

void SaveFromUi() {
  Settings s = g_settings;
  s.mode = static_cast<wubi::InputMode>(std::max(0, GetSel(kMode)));
  s.charset = std::max(0, GetSel(kCharset));
  s.page_size = std::max(0, GetSel(kPageSize)) + 3;
  s.auto_commit_unique = GetCheck(kAutoCommit);
  s.fifth_code_commit = GetCheck(kFifth);
  s.empty_code_clear = GetCheck(kEmptyClear);
  s.prefix_hints = GetCheck(kPrefixHints);
  s.pinyin_wubi_hint = GetCheck(kPinyinHint);
  s.comma_period_paging = GetCheck(kCommaPaging);
  s.chinese_punct = GetCheck(kPunct);
  s.full_shape = GetCheck(kFullShape);
  s.learn_words = GetCheck(kLearn);
  s.adaptive_pinyin = GetCheck(kAdaptivePinyin);
  s.adaptive_wubi = GetCheck(kAdaptiveWubi);
  s.temp_pinyin = GetCheck(kTempPinyin);
  s.smart_punct = GetCheck(kSmartPunct);
  s.shortcuts = GetCheck(kShortcuts);
  s.scope_ascii = GetCheck(kScope);
  s.scope_ascii_url = GetCheck(kScopeUrl);
  s.vertical = GetSel(kVertical) == 1;
  s.theme = std::max(0, GetSel(kTheme));
  s.font_size = kFontSizes[std::clamp(GetSel(kFontSize), 0, 6)];
  s.show_status_bar = GetCheck(kStatusBar);
  s.switch_hint = GetCheck(kSwitchHint);
  s.Save();
  g_settings = s;
}

// ---------------------------------------------------------------- 词库

void RefreshList() {
  ListView_DeleteAllItems(g_list);
  if (!g_engine) return;
  g_engine->user_dict().ReloadIfChanged();
  auto words = g_engine->user_dict().Words();
  std::sort(words.begin(), words.end(), [](auto a, auto b) { return a->count > b->count; });
  int row = 0;
  for (const auto* e : words) {
    std::wstring t = W(e->text), wb = W(e->wubi), py = W(e->pinyin), c = std::to_wstring(e->count);
    LVITEMW it = {};
    it.mask = LVIF_TEXT;
    it.iItem = row;
    it.pszText = &t[0];
    ListView_InsertItem(g_list, &it);
    ListView_SetItemText(g_list, row, 1, wb.empty() ? const_cast<wchar_t*>(L"") : &wb[0]);
    ListView_SetItemText(g_list, row, 2, py.empty() ? const_cast<wchar_t*>(L"") : &py[0]);
    ListView_SetItemText(g_list, row, 3, &c[0]);
    ++row;
  }
  std::wstring label = L"共 " + std::to_wstring(row) + L" 个词。拼音整句或分段选出的词会自动加入；五笔编码按 86 版造词规则生成。";
  SetWindowTextW(g_count_label, label.c_str());
}

void AddWord() {
  wchar_t buf[256] = {};
  GetWindowTextW(g_new_word, buf, 256);
  std::wstring w = buf;
  w.erase(std::remove_if(w.begin(), w.end(), [](wchar_t c) { return c == L' ' || c == L'\t'; }), w.end());
  if (w.empty()) return;
  if (!g_engine_ok) {
    MessageBoxW(g_main, L"找不到词典文件（data\\wubi86.bin），无法生成编码。", L"五笔拼音混输", MB_ICONWARNING);
    return;
  }
  std::string code = g_engine->AddUserWord(U(w));
  if (code.empty()) {
    MessageBoxW(g_main, L"这个词里有码表没有的字，无法生成五笔编码。", L"五笔拼音混输", MB_ICONWARNING);
    return;
  }
  SetWindowTextW(g_new_word, L"");
  RefreshList();
  std::wstring msg = L"已添加：" + w + L"（" + W(code) + L"）";
  SetWindowTextW(g_count_label, msg.c_str());
}

void DeleteSelected() {
  if (!g_engine) return;
  std::vector<std::string> del;
  int i = -1;
  while ((i = ListView_GetNextItem(g_list, i, LVNI_SELECTED)) >= 0) {
    wchar_t buf[256] = {};
    ListView_GetItemText(g_list, i, 0, buf, 256);
    del.push_back(U(buf));
  }
  for (const auto& t : del) g_engine->user_dict().Remove(t);
  RefreshList();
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
  RefreshList();
  std::wstring msg = L"导入 " + std::to_wstring(n + coded) + L" 个词";
  if (needs.size() > coded) msg += L"，" + std::to_wstring(needs.size() - coded) + L" 个无法生成编码已跳过";
  MessageBoxW(g_main, msg.c_str(), L"五笔拼音混输", MB_ICONINFORMATION);
}

void ExportWords() {
  if (!g_engine) return;
  std::wstring f = FileDialog(true);
  if (f.empty()) return;
  bool ok = g_engine->user_dict().Export(U(f));
  MessageBoxW(g_main, ok ? L"已导出。" : L"导出失败。", L"五笔拼音混输", ok ? MB_ICONINFORMATION : MB_ICONERROR);
}

void ClearWords() {
  if (!g_engine) return;
  if (MessageBoxW(g_main, L"清空全部用户词和使用记录？此操作不能撤销。", L"五笔拼音混输",
                  MB_ICONWARNING | MB_OKCANCEL) != IDOK)
    return;
  g_engine->user_dict().Clear();
  RefreshList();
}

// ---------------------------------------------------------------- 界面

void ShowPage(int page) {
  for (int p = 0; p < 4; ++p)
    for (HWND h : g_pages[p]) ShowWindow(h, p == page ? SW_SHOW : SW_HIDE);
  if (page == 2) RefreshList();
}

void BuildUi() {
  g_tab = Make(-1, WC_TABCONTROLW, L"", WS_CLIPSIBLINGS | WS_TABSTOP, 12, 12, 676, 500, kTab);
  const wchar_t* tabs[] = {L"常规", L"外观", L"用户词库", L"关于"};
  for (int i = 0; i < 4; ++i) {
    TCITEMW t = {};
    t.mask = TCIF_TEXT;
    t.pszText = const_cast<wchar_t*>(tabs[i]);
    TabCtrl_InsertItem(g_tab, i, &t);
  }

  // 常规
  int x = 36, y = 56;
  Label(0, L"输入模式", x, y, 110);
  Combo(0, kMode, x + 120, y, 200, {L"纯五笔", L"五笔拼音混输", L"纯拼音"});
  y += 36;
  Label(0, L"候选字符集", x, y, 110);
  Combo(0, kCharset, x + 120, y, 200, {L"GB2312（常用字）", L"GBK（推荐）", L"全部（含生僻字）"});
  y += 36;
  Label(0, L"每页候选数", x, y, 110);
  Combo(0, kPageSize, x + 120, y, 200, {L"3", L"4", L"5", L"6", L"7", L"8", L"9"});
  y += 48;
  int y0 = y;
  Check(0, kAutoCommit, L"四码唯一时自动上屏", x, y); y += 30;
  Check(0, kFifth, L"五码顶字（第五码自动上屏首选）", x, y); y += 30;
  Check(0, kEmptyClear, L"纯五笔时四码空码自动清空", x, y); y += 30;
  Check(0, kPrefixHints, L"逐码提示后续编码", x, y); y += 30;
  Check(0, kPinyinHint, L"拼音候选后显示五笔编码", x, y); y += 30;
  Check(0, kCommaPaging, L"用 , . 翻页", x, y); y += 30;
  Check(0, kTempPinyin, L"纯五笔下按 z 临时打拼音", x, y); y += 30;
  Check(0, kShortcuts, L"快捷输入（rq 日期、sj 时间、zv 符号）", x, y);
  y = y0;
  Check(0, kPunct, L"默认中文标点", x + 330, y); y += 30;
  Check(0, kFullShape, L"默认全角", x + 330, y); y += 30;
  Check(0, kLearn, L"自动造词（拼音整句、分段选词）", x + 330, y); y += 30;
  Check(0, kAdaptivePinyin, L"拼音候选按使用次数调整顺序", x + 330, y); y += 30;
  Check(0, kAdaptiveWubi, L"五笔候选按使用次数调整顺序", x + 330, y); y += 30;
  Check(0, kSmartPunct, L"数字后的 . , : 保持英文", x + 330, y); y += 30;
  Check(0, kScope, L"密码、邮箱、数字框自动用英文", x + 330, y); y += 30;
  Check(0, kScopeUrl, L"网址栏也自动用英文", x + 330, y);

  // 外观
  x = 36; y = 56;
  Label(1, L"候选排列", x, y, 110);
  Combo(1, kVertical, x + 120, y, 200, {L"横排", L"竖排"});
  y += 36;
  Label(1, L"颜色主题", x, y, 110);
  Combo(1, kTheme, x + 120, y, 200, {L"跟随系统", L"浅色", L"深色"});
  y += 36;
  Label(1, L"候选字号", x, y, 110);
  Combo(1, kFontSize, x + 120, y, 200, {L"14", L"16", L"18（默认）", L"20", L"22", L"24", L"28"});
  y += 48;
  Check(1, kStatusBar, L"显示悬浮状态条（可拖动；点击切换中英、全半角、标点、模式）", x, y, 600); y += 30;
  Check(1, kSwitchHint, L"切换中英、模式、标点、全半角时在光标旁提示", x, y, 600);

  // 用户词库
  g_list = Make(2, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP, 30, 52,
                640, 330, kList);
  ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
  const wchar_t* cols[] = {L"词语", L"五笔编码", L"拼音", L"次数"};
  const int widths[] = {230, 110, 210, 70};
  for (int i = 0; i < 4; ++i) {
    LVCOLUMNW c = {};
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = const_cast<wchar_t*>(cols[i]);
    c.cx = S(widths[i]);
    ListView_InsertColumn(g_list, i, &c);
  }
  g_count_label = Make(2, L"STATIC", L"", SS_LEFT, 30, 388, 640, 22, kCountLabel);
  y = 418;
  g_new_word = Make(2, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 30, y, 200, 28, kNewWord);
  SendMessageW(g_new_word, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"输入新词"));
  Make(2, L"BUTTON", L"添加", BS_PUSHBUTTON | WS_TABSTOP, 236, y, 70, 28, kAdd);
  Make(2, L"BUTTON", L"删除选中", BS_PUSHBUTTON | WS_TABSTOP, 330, y, 84, 28, kDelete);
  Make(2, L"BUTTON", L"导入…", BS_PUSHBUTTON | WS_TABSTOP, 420, y, 76, 28, kImport);
  Make(2, L"BUTTON", L"导出…", BS_PUSHBUTTON | WS_TABSTOP, 502, y, 76, 28, kExport);
  Make(2, L"BUTTON", L"清空", BS_PUSHBUTTON | WS_TABSTOP, 584, y, 70, 28, kClear);

  // 关于
  Make(3, L"STATIC",
       L"五笔拼音混输 v0.3\r\n\r\n"
       L"86 版五笔，支持五笔拼音混输、纯五笔、纯拼音。\r\n\r\n"
       L"常用快捷键：\r\n"
       L"  Shift　　　　　　中英切换\r\n"
       L"  Shift+Space　　　全角/半角\r\n"
       L"  Ctrl+.　　　　　 中文/英文标点\r\n"
       L"  Ctrl+Shift+1/2/3　纯五笔 / 混输 / 纯拼音\r\n"
       L"  - =、↑↓、PgUp/PgDn　翻页；; ' 选第二、三个候选\r\n\r\n"
       L"快捷输入：z+拼音（纯五笔下临时拼音）　rq 日期　sj 时间　xq 星期\r\n"
       L"　　　　　zv 符号类别（jt 箭头、sx 数学、xh 序号…）　zv+数字 中文数字/大写金额\r\n\r\n"
       L"码表：极点五笔（MIT）；拼音词库：rime pinyin_simp（Apache-2.0）\r\n"
       L"项目主页：github.com/BenjaminHernandez9794/wubi",
       SS_LEFT, 36, 60, 620, 400, 0);

  // 底部按钮
  Make(-1, L"BUTTON", L"恢复默认", BS_PUSHBUTTON | WS_TABSTOP, 12, 526, 100, 30, kDefaults);
  Make(-1, L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 412, 526, 86, 30, kOk);
  Make(-1, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 506, 526, 86, 30, kCancel);
  Make(-1, L"BUTTON", L"应用", BS_PUSHBUTTON | WS_TABSTOP, 600, 526, 86, 30, kApply);

  LoadToUi(g_settings);
  ShowPage(0);
}

LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_NOTIFY: {
      auto* nm = reinterpret_cast<NMHDR*>(lp);
      if (nm->idFrom == kTab && nm->code == TCN_SELCHANGE) ShowPage(TabCtrl_GetCurSel(g_tab));
      if (nm->idFrom == kList && nm->code == LVN_KEYDOWN &&
          reinterpret_cast<NMLVKEYDOWN*>(lp)->wVKey == VK_DELETE)
        DeleteSelected();
      return 0;
    }
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case kOk: SaveFromUi(); DestroyWindow(hwnd); return 0;
        case kCancel: DestroyWindow(hwnd); return 0;
        case kApply: SaveFromUi(); return 0;
        case kDefaults: {
          Settings d;
          d.status_x = g_settings.status_x;
          d.status_y = g_settings.status_y;
          LoadToUi(d);
          return 0;
        }
        case kAdd: AddWord(); return 0;
        case kDelete: DeleteSelected(); return 0;
        case kImport: ImportWords(); return 0;
        case kExport: ExportWords(); return 0;
        case kClear: ClearWords(); return 0;
      }
      break;
    case WM_CTLCOLORSTATIC:
      SetBkMode(reinterpret_cast<HDC>(wp), TRANSPARENT);
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
  g_inst = inst;
  // 只允许一个设置窗口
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
  INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);
  CoInitialize(nullptr);

  HDC dc = GetDC(nullptr);
  g_scale = GetDeviceCaps(dc, LOGPIXELSY) / 96.f;
  ReleaseDC(nullptr, dc);
  g_font = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");

  g_settings.Load();
  g_engine = std::make_unique<wubi::Engine>();
  const std::wstring dir = ExeDir();
  for (const std::wstring& d : {dir + L"\\data", dir + L"\\..\\data"}) {
    if (g_engine->Load(U(d), nullptr)) {
      g_engine_ok = true;
      break;
    }
  }
  g_engine->OpenUserDict(UserDictPath());

  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = MainProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
  wc.lpszClassName = L"WubiImeSettings";
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  RegisterClassExW(&wc);

  RECT r = {0, 0, S(700), S(570)};
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  AdjustWindowRect(&r, style, FALSE);
  g_main = CreateWindowExW(0, wc.lpszClassName, L"五笔拼音混输 设置", style, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
  BuildUi();
  ShowWindow(g_main, show);

  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0)) {
    if (IsDialogMessageW(g_main, &m)) continue;
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
  if (g_engine) g_engine->user_dict().Flush();
  CoUninitialize();
  if (mutex) CloseHandle(mutex);
  return 0;
}
