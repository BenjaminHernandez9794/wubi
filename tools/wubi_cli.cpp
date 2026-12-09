// 命令行测试工具：不用装输入法就能验证引擎。
//
//   wubi_cli [--data DIR] [--mode wubi|mixed|pinyin] [--page N] [-c 命令]...
//
// 命令（交互模式下每行一条）：
//   q <编码>      列出该编码的全部候选（不改变状态）
//   k <按键串>    逐键输入并显示上屏结果和当前候选。特殊键：
//                 <sp> 空格  <cr> 回车  <bs> 退格  <esc>  <up> <down> <pgup> <pgdn>
//   enc <词>      计算词组的 86 五笔编码
//   rev <字或词>  反查五笔编码
//   mode wubi|mixed|pinyin
//   reset
//   不带命令的一行等同于 k
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "wubi/engine.h"

using namespace wubi;

namespace {

const char* SourceName(CandidateSource s) {
  switch (s) {
    case CandidateSource::Wubi: return "五";
    case CandidateSource::WubiHint: return "提";
    case CandidateSource::Pinyin: return "拼";
    case CandidateSource::Sentence: return "句";
    case CandidateSource::Completion: return "补";
  }
  return "?";
}

void PrintContext(const Engine& e) {
  const Context& c = e.context();
  if (!c.composing) {
    std::cout << "  (空闲)\n";
    return;
  }
  std::cout << "  组字: [" << c.preedit << "]  第" << (c.page_index + 1) << "页"
            << (c.has_prev ? " <" : "") << (c.has_next ? " >" : "") << "\n  ";
  for (size_t i = 0; i < c.page.size(); ++i) {
    const auto& cand = c.page[i];
    std::cout << (static_cast<int>(i) == c.highlighted ? "*" : "") << (i + 1) << "." << cand.text;
    if (!cand.comment.empty()) std::cout << "(" << cand.comment << ")";
    std::cout << " ";
  }
  std::cout << "\n";
}

std::vector<KeyEvent> ParseKeys(const std::string& s) {
  std::vector<KeyEvent> keys;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '<') {
      size_t j = s.find('>', i);
      if (j != std::string::npos) {
        std::string name = s.substr(i + 1, j - i - 1);
        KeyEvent::Code code = KeyEvent::Char;
        if (name == "sp") code = KeyEvent::Space;
        else if (name == "cr") code = KeyEvent::Enter;
        else if (name == "bs") code = KeyEvent::Backspace;
        else if (name == "esc") code = KeyEvent::Escape;
        else if (name == "up") code = KeyEvent::Up;
        else if (name == "down") code = KeyEvent::Down;
        else if (name == "pgup") code = KeyEvent::PageUp;
        else if (name == "pgdn") code = KeyEvent::PageDown;
        if (code != KeyEvent::Char) {
          keys.push_back(KeyEvent::Special(code));
          i = j;
          continue;
        }
      }
    }
    keys.push_back(KeyEvent::Of(s[i]));
  }
  return keys;
}

bool SetMode(Engine& e, const std::string& m) {
  if (m == "wubi") e.config().mode = InputMode::Wubi;
  else if (m == "mixed") e.config().mode = InputMode::Mixed;
  else if (m == "pinyin") e.config().mode = InputMode::Pinyin;
  else return false;
  e.Reset();
  return true;
}

void Run(Engine& e, const std::string& line) {
  std::string cmd, arg;
  size_t sp = line.find(' ');
  cmd = line.substr(0, sp);
  arg = sp == std::string::npos ? "" : line.substr(sp + 1);
  if (cmd == "q") {
    auto t0 = std::chrono::steady_clock::now();
    auto cands = e.Query(arg);
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "  " << arg << " -> " << cands.size() << " 个候选 (" << us << " µs)\n  ";
    for (size_t i = 0; i < cands.size() && i < 30; ++i) {
      std::cout << SourceName(cands[i].source) << ":" << cands[i].text;
      if (!cands[i].comment.empty()) std::cout << "(" << cands[i].comment << ")";
      std::cout << (i % 10 == 9 ? "\n  " : " ");
    }
    std::cout << "\n";
  } else if (cmd == "enc") {
    std::cout << "  " << arg << " = " << e.encoder().EncodeWord(arg) << "\n";
  } else if (cmd == "rev") {
    int64_t r = e.wubi_dict().ReverseFind(arg);
    std::cout << "  " << arg << " = " << (r < 0 ? "(无)" : std::string(e.wubi_dict().Key((uint32_t)r))) << "\n";
  } else if (cmd == "mode") {
    if (!SetMode(e, arg)) std::cout << "  未知模式\n";
  } else if (cmd == "reset") {
    e.Reset();
  } else {
    std::string keys = cmd == "k" ? arg : line;
    std::string committed;
    for (const auto& k : ParseKeys(keys)) {
      KeyResult r = e.ProcessKey(k);
      if (!r.handled && k.code == KeyEvent::Char) committed.push_back(k.ch);  // 模拟应用直接收到
      committed += r.commit;
    }
    std::cout << "  上屏: " << committed << "\n";
    PrintContext(e);
  }
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
#endif
  std::string data = "data/out";
  std::vector<std::string> cmds;
  Engine engine;
  std::string mode;
  int page = 0;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--data" && i + 1 < argc) data = argv[++i];
    else if (a == "--mode" && i + 1 < argc) mode = argv[++i];
    else if (a == "--page" && i + 1 < argc) page = std::atoi(argv[++i]);
    else if (a == "-c" && i + 1 < argc) cmds.push_back(argv[++i]);
    else {
      std::cerr << "用法: wubi_cli [--data DIR] [--mode wubi|mixed|pinyin] [--page N] [-c 命令]...\n";
      return 2;
    }
  }
  std::string err;
  auto t0 = std::chrono::steady_clock::now();
  if (!engine.Load(data, &err)) {
    std::cerr << "加载词典失败: " << err << "\n";
    return 1;
  }
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  if (!mode.empty() && !SetMode(engine, mode)) {
    std::cerr << "未知模式: " << mode << "\n";
    return 2;
  }
  if (page > 0) engine.config().page_size = page;

  if (!cmds.empty()) {
    for (const auto& c : cmds) {
      std::cout << "> " << c << "\n";
      Run(engine, c);
    }
    return 0;
  }
  std::cout << "词典已加载 (" << ms << " ms)。输入命令，q 查询 / k 按键 / enc 编码 / rev 反查，Ctrl+D 退出。\n";
  std::string line;
  while (std::cout << "> " && std::getline(std::cin, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    Run(engine, line);
  }
  return 0;
}
