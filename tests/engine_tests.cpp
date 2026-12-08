// 引擎单元测试：engine_tests <词典目录>
#include <iostream>
#include <string>
#include <vector>

#include "wubi/engine.h"

using namespace wubi;

static int g_failed = 0;
static int g_passed = 0;

#define CHECK_EQ(a, b)                                                                  \
  do {                                                                                  \
    auto _a = (a);                                                                      \
    auto _b = (b);                                                                      \
    if (!(_a == _b)) {                                                                  \
      ++g_failed;                                                                       \
      std::cerr << __FILE__ << ":" << __LINE__ << ": " #a " == " #b "\n  实际: " << _a \
                << "\n  期望: " << _b << "\n";                                          \
    } else {                                                                            \
      ++g_passed;                                                                       \
    }                                                                                   \
  } while (0)

#define CHECK(x) CHECK_EQ(static_cast<bool>(x), true)

// 输入按键串（<sp> <bs> <esc> <cr> 为特殊键），返回上屏文本
static std::string Type(Engine& e, const std::string& keys) {
  std::string out;
  for (size_t i = 0; i < keys.size(); ++i) {
    KeyEvent k = KeyEvent::Of(keys[i]);
    if (keys[i] == '<') {
      size_t j = keys.find('>', i);
      std::string name = keys.substr(i + 1, j - i - 1);
      if (name == "sp") k = KeyEvent::Special(KeyEvent::Space);
      else if (name == "bs") k = KeyEvent::Special(KeyEvent::Backspace);
      else if (name == "esc") k = KeyEvent::Special(KeyEvent::Escape);
      else if (name == "cr") k = KeyEvent::Special(KeyEvent::Enter);
      i = j;
    }
    KeyResult r = e.ProcessKey(k);
    if (!r.handled && k.code == KeyEvent::Char) out.push_back(k.ch);
    out += r.commit;
  }
  return out;
}

static std::string First(const Engine& e, const std::string& in) {
  auto c = e.Query(in);
  return c.empty() ? std::string() : c[0].text;
}

static bool Contains(const Engine& e, const std::string& in, const std::string& text) {
  for (const auto& c : e.Query(in))
    if (c.text == text) return true;
  return false;
}

int main(int argc, char** argv) {
  std::string dir = argc > 1 ? argv[1] : "data/out";
  Engine e;
  std::string err;
  if (!e.Load(dir, &err)) {
    std::cerr << "load failed: " << err << "\n";
    return 1;
  }

  // ---- 码表 / 反查 / 造词 ----
  CHECK_EQ(First(e, "g"), std::string("一"));          // 一级简码
  CHECK_EQ(First(e, "khlg"), std::string("中国"));
  CHECK_EQ(std::string(e.wubi_dict().Key(e.wubi_dict().ReverseFind("中"))), std::string("khk"));
  CHECK_EQ(e.encoder().EncodeWord("五笔"), std::string("ggtt"));
  CHECK_EQ(e.encoder().EncodeWord("输入法"), std::string("ltif"));
  CHECK_EQ(e.encoder().EncodeWord("中华人民共和国"), std::string("kwwl"));
  CHECK(Contains(e, "kzlg", "中国"));                  // z 万能键

  // ---- 纯五笔 ----
  e.config().mode = InputMode::Wubi;
  e.Reset();
  CHECK_EQ(Type(e, "khlg<sp>"), std::string("中国"));
  CHECK_EQ(Type(e, "khlgkhk<sp>"), std::string("中国中"));  // 五码顶字
  CHECK_EQ(Type(e, "g<sp>"), std::string("一"));
  CHECK_EQ(Type(e, "ltif"), std::string("输入法"));         // 四码唯一自动上屏
  CHECK_EQ(Type(e, "wqiy<sp>"), std::string("你"));         // 四码重码不自动上屏
  CHECK_EQ(Type(e, "khlg<esc>"), std::string(""));
  CHECK_EQ(Type(e, "khlg<cr>"), std::string("khlg"));       // 回车上屏编码
  CHECK_EQ(Type(e, "khl<bs>g<sp>"), std::string(First(e, "khg")));
  CHECK(e.Query("women").empty());                          // 纯五笔不出拼音
  CHECK_EQ(Type(e, "g,"), std::string("一，"));              // 标点顶屏

  // ---- 混输 ----
  e.config().mode = InputMode::Mixed;
  e.Reset();
  CHECK_EQ(First(e, "khlg"), std::string("中国"));           // 五笔编码不受拼音干扰
  CHECK_EQ(First(e, "women"), std::string("我们"));
  CHECK_EQ(First(e, "wome"), std::string("我们"));           // 末音节前缀
  CHECK_EQ(First(e, "zhongguoren"), std::string("中国人"));
  CHECK_EQ(First(e, "xi'an"), std::string("西安"));          // 分隔符
  CHECK_EQ(First(e, "jintiantianqibucuo"), std::string("今天天气不错"));  // 整句
  CHECK_EQ(Type(e, "women<sp>"), std::string("我们"));       // 4 码不像五笔时不顶字
  CHECK_EQ(Type(e, "nihao,shijie."), std::string("你好，世界。"));
  CHECK_EQ(Type(e, "khlgkhk<sp>"), std::string("中国中"));   // 混输下五码顶字仍有效
  CHECK_EQ(Type(e, "zhong2"), std::string("种"));
  CHECK_EQ(Type(e, "trwu"), std::string("我们"));           // 混输下四码唯一也自动上屏
  // 分段选择：先选“中”，剩下 guo 再选
  CHECK_EQ(Type(e, "zhongguo"), std::string(""));
  {
    auto c = e.context();
    size_t idx = 0;
    for (; idx < c.page.size() && c.page[idx].text != "中"; ++idx) {}
    CHECK(idx < c.page.size());
    std::string out = Type(e, std::string(1, char('1' + idx)));
    CHECK_EQ(out, std::string(""));
    CHECK_EQ(e.context().preedit, std::string("中guo"));
    auto c2 = e.context();
    size_t j = 0;
    for (; j < c2.page.size() && c2.page[j].text != "国"; ++j) {}
    CHECK(j < c2.page.size());
    CHECK_EQ(Type(e, std::string(1, char('1' + j))), std::string("中国"));
  }
  // 拼音候选带五笔编码提示
  {
    auto c = e.Query("women");
    CHECK_EQ(c[0].comment, std::string("trwu"));
  }

  // ---- 纯拼音 ----
  e.config().mode = InputMode::Pinyin;
  e.Reset();
  CHECK(Contains(e, "zg", "中国"));                          // 简拼
  CHECK_EQ(First(e, "zhongg"), std::string("中国"));          // 混合简拼
  CHECK_EQ(Type(e, "nihao<sp>"), std::string("你好"));
  {
    auto c = e.Query("women");
    CHECK_EQ(c[0].comment, std::string("trwu"));            // 纯拼音也带五笔编码
  }

  // ---- 中英 / 标点 / 全角 ----
  e.config().mode = InputMode::Mixed;
  e.set_ascii_mode(true);
  CHECK_EQ(Type(e, "abc"), std::string("abc"));
  e.set_ascii_mode(false);
  CHECK_EQ(Type(e, "\"\""), std::string("“”"));
  e.config().chinese_punct = false;
  e.config().full_shape = true;
  CHECK_EQ(Type(e, "1"), std::string("１"));
  // 英文状态 + 全角：字母、数字、空格都转全角
  e.set_ascii_mode(true);
  CHECK(e.WouldHandle(KeyEvent::Of('a')));
  CHECK(e.WouldHandle(KeyEvent::Special(KeyEvent::Space)));
  CHECK(!e.WouldHandle(KeyEvent::Special(KeyEvent::Backspace)));
  CHECK_EQ(Type(e, "aB1<sp>"), std::string("ａＢ１　"));
  e.set_ascii_mode(false);


  // ---- WouldHandle / TakeRawInput（TSF 前端用）----
  e.config().chinese_punct = true;
  e.config().full_shape = false;
  e.Reset();
  CHECK(e.WouldHandle(KeyEvent::Of('a')));
  CHECK(e.WouldHandle(KeyEvent::Of(',')));
  CHECK(!e.WouldHandle(KeyEvent::Of('1')));
  CHECK(!e.WouldHandle(KeyEvent::Of('A')));
  CHECK(!e.WouldHandle(KeyEvent::Special(KeyEvent::Space)));
  CHECK(!e.WouldHandle(KeyEvent::Special(KeyEvent::Backspace)));
  {
    KeyEvent k = KeyEvent::Of('c'); k.ctrl = true;
    CHECK(!e.WouldHandle(k));
  }
  e.ProcessKey(KeyEvent::Of('w'));
  e.ProcessKey(KeyEvent::Of('o'));
  CHECK(e.composing());
  CHECK(e.WouldHandle(KeyEvent::Of('1')));
  CHECK(e.WouldHandle(KeyEvent::Special(KeyEvent::Backspace)));
  CHECK_EQ(e.TakeRawInput(), std::string("wo"));
  CHECK(!e.composing());
  e.set_ascii_mode(true);
  CHECK(!e.WouldHandle(KeyEvent::Of('a')));
  e.set_ascii_mode(false);

  std::cout << g_passed << " passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}
