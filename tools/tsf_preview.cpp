// 调试工具：不经过 TSF，直接用引擎 + 候选窗渲染几种状态，保存为 BMP，便于检查 UI 是否符合设计稿。
// 用法：tsf_preview.exe <data 目录> <输出目录>
#include <cstdio>

#include "candidate_window.h"

using namespace wubi_tsf;

int wmain(int argc, wchar_t** argv) {
  if (argc < 3) {
    fwprintf(stderr, L"usage: tsf_preview <data dir> <out dir>\n");
    return 2;
  }
  g_module = GetModuleHandleW(nullptr);
  CoInitialize(nullptr);
  wubi::Engine engine;
  std::string err;
  if (!engine.Load(WideToUtf8(argv[1]), &err)) {
    fprintf(stderr, "load failed: %s\n", err.c_str());
    return 1;
  }
  CandidateWindow win;
  if (!win.Create([](int) {})) return 1;

  struct Case { const char* name; const char* keys; wubi::InputMode mode; bool vertical; int theme; };
  const Case cases[] = {
      {"mixed_women", "women", wubi::InputMode::Mixed, false, 1},
      {"wubi_kh", "kh", wubi::InputMode::Wubi, false, 1},
      {"mixed_zhongguo", "zhongguo", wubi::InputMode::Mixed, false, 1},
      {"vertical_wqvb", "wqv", wubi::InputMode::Mixed, true, 1},
      {"dark_women", "women", wubi::InputMode::Mixed, false, 2},
  };
  RECT caret = {200, 200, 202, 222};
  for (const auto& c : cases) {
    engine.Reset();
    engine.config().mode = c.mode;
    for (const char* k = c.keys; *k; ++k) engine.ProcessKey(wubi::KeyEvent::Of(*k));
    Settings s;
    s.mode = c.mode;
    s.vertical = c.vertical;
    s.theme = c.theme;
    win.Show(engine.context(), s, caret);
    std::wstring out = std::wstring(argv[2]) + L"\\" + Utf8ToWide(c.name) + L".bmp";
    win.SaveSnapshot(out);
    wprintf(L"%ls\n", out.c_str());
  }
  win.Destroy();
  return 0;
}
