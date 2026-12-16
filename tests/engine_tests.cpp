// 引擎单元测试：engine_tests <词典目录>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "wubi/engine.h"
#include "../tools/update_core.h"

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
  e.config().adaptive_pinyin = false;  // 基础排序测试不受调频影响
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

  // ---- 整句（动态规划）----
  {
    Engine p;
    CHECK(p.Load(dir, nullptr));
    p.config().mode = InputMode::Pinyin;
    auto has = [&](const std::string& in, const std::string& want) {
      for (auto& x : p.Query(in))
        if (x.source == CandidateSource::Sentence) return x.text == want;
      return false;
    };
    CHECK(has("wojintianhenmang", "我今天很忙"));
    CHECK(has("zhegewentihennanjiejue", "这个问题很难解决"));
    CHECK(has("mingtianxiayu", "明天下雨"));
    CHECK(has("wozaixuexizhongwen", "我在学习中文"));
  }

  // ---- 第二批：临时拼音 / 智能标点 / 快捷输入 ----
  {
    Engine t;
    CHECK(t.Load(dir, nullptr));
    t.config().mode = InputMode::Wubi;
    t.config().adaptive_pinyin = false;
    // z 临时拼音：候选带五笔编码
    auto c = t.Query("zwo");
    CHECK(!c.empty());
    CHECK_EQ(c[0].text, std::string("我"));
    CHECK_EQ(c[0].comment, std::string("trnt"));
    CHECK_EQ(Type(t, "zwo<sp>"), std::string("我"));
    CHECK_EQ(Type(t, "znihao<sp>"), std::string("你好"));       // 超过四码也不顶字
    // 分段：zzhongguoren 选“中国”后剩余仍是拼音
    Type(t, "zzhongguoren");
    CHECK_EQ(t.context().page[0].text, std::string("中国人"));
    CHECK_EQ(Type(t, "<sp>"), std::string("中国人"));
    // 智能标点：数字后的 . 交给应用
    t.NotePassthrough('3');
    CHECK(!t.WouldHandle(KeyEvent::Of('.')));
    t.NotePassthrough('.');
    t.NotePassthrough('1');
    t.Reset();
    t.ResetPunctState();
    CHECK(t.WouldHandle(KeyEvent::Of('.')));
    CHECK_EQ(Type(t, "."), std::string("。"));
    CHECK_EQ(Type(t, "ggtt,"), std::string("五笔，"));
    // 快捷输入
    auto rq = t.Query("rq");
    bool has_date = false;
    for (auto& x : rq) has_date = has_date || x.text.find("年") != std::string::npos;
    CHECK(has_date);
    auto xq = t.Query("xq");
    bool has_week = false;
    for (auto& x : xq) has_week = has_week || x.text.rfind("星期", 0) == 0;
    CHECK(has_week);
    // zv 数字
    auto n = t.Query("zv1234.5");
    CHECK_EQ(n[0].text, std::string("一千二百三十四点五"));
    CHECK_EQ(n[1].text, std::string("壹仟贰佰叁拾肆元伍角"));
    CHECK_EQ(n[2].text, std::string("1,234.5"));
    CHECK_EQ(Type(t, "zv100010<sp>"), std::string("十万零一十"));
    CHECK_EQ(Type(t, "zv2005.06<sp>"), std::string("二千零五点零六"));
    CHECK_EQ(t.Query("zv100")[1].text, std::string("壹佰元整"));
    Type(t, "zv12");
    CHECK_EQ(t.SelectOnPage(1).commit, std::string("壹拾贰元整"));   // 鼠标/UIless 选词不受数字输入影响
    // zv 符号：类别补全
    CHECK(!t.Query("zv").empty());
    Type(t, "zvj");
    CHECK(t.composing());
    Type(t, "1");                                              // 选中“箭头”类别：补全为 zvjt
    CHECK_EQ(t.context().input, std::string("zvjt"));
    CHECK_EQ(Type(t, "3"), std::string("→"));
  }

  // ---- 用户词库 ----
  {
    Engine u;
    CHECK(u.Load(dir, nullptr));
    std::string path = std::string("/tmp/wubi_user_test.txt");
    std::remove(path.c_str());
    CHECK(u.OpenUserDict(path));
    u.config().mode = InputMode::Pinyin;
    // 分段选词后自动造词：xi'huan + ni -> 喜欢你
    Type(u, "jintianqihenhao");
    std::string out;
    {
      const auto& ctx = u.context();
      for (size_t j = 0; j < ctx.page.size(); ++j)
        if (ctx.page[j].source == CandidateSource::Sentence) { out = Type(u, std::string(1, char('1' + j))); break; }
      if (out.empty()) out = Type(u, "1");   // 首选是整串词时分段选完
      while (u.composing()) out += Type(u, "1");
    }
    std::cout << "  learned: " << out << " wubi=" << u.user_dict().Find(out)->wubi << " py=" << u.user_dict().Find(out)->pinyin << "\n";
    CHECK(!out.empty());
    CHECK(u.user_dict().Find(out) != nullptr);
    CHECK_EQ(u.Query("jintianqihenhao")[0].text, out);          // 下次直接排第一
    // 造出来的词也有五笔编码
    std::string code = u.CodeFor(out);
    CHECK_EQ(code.size(), size_t(4));
    u.config().mode = InputMode::Mixed;
    bool found = false;
    for (auto& x : u.Query(code)) found = found || x.text == out;
    CHECK(found);
    // 手动造词 + 持久化
    CHECK_EQ(u.AddUserWord("五笔输入法"), u.CodeFor("五笔输入法"));
    Engine v;
    CHECK(v.Load(dir, nullptr));
    CHECK(v.OpenUserDict(path));
    CHECK(v.user_dict().Find("五笔输入法") != nullptr);
    CHECK(v.user_dict().Find(out) != nullptr);
    // 删除
    CHECK(v.user_dict().Remove("五笔输入法"));
    Engine w;
    CHECK(w.Load(dir, nullptr));
    CHECK(w.OpenUserDict(path));
    CHECK(w.user_dict().Find("五笔输入法") == nullptr);
    // 拼音调频：选第 2 个候选几次后它排到前面
    w.config().mode = InputMode::Pinyin;
    auto before = w.Query("shi");
    std::string second = before[1].text;
    for (int i = 0; i < 3; ++i) Type(w, "shi2");
    CHECK_EQ(w.Query("shi")[0].text, second);
    // 五笔默认不调频
    w.config().mode = InputMode::Wubi;
    auto aa = w.Query("aa");
    if (aa.size() > 1) {
      for (int i = 0; i < 3; ++i) Type(w, "aa2");
      CHECK_EQ(w.Query("aa")[0].text, aa[0].text);
      w.config().adaptive_wubi = true;
      CHECK_EQ(w.Query("aa")[0].text, aa[1].text);
      w.config().adaptive_wubi = false;
    }
    std::remove(path.c_str());
  }

  // ---- 简入繁出
  {
    S2T t;
    CHECK(t.Load(dir + "/s2t.bin", nullptr));
    CHECK_EQ(t.Convert("头发"), std::string("頭髮"));
    CHECK_EQ(t.Convert("发展"), std::string("發展"));
    CHECK_EQ(t.Convert("中国人民"), std::string("中國人民"));
    CHECK_EQ(t.Convert("皇后和后来"), std::string("皇后和後來"));
    CHECK_EQ(t.Convert("abc，123。"), std::string("abc，123。"));
    CHECK_EQ(t.Convert(""), std::string());
    Engine f;
    CHECK(f.Load(dir, nullptr));
    CHECK(f.traditional_available());
    f.config().mode = InputMode::Mixed;
    f.config().traditional = true;
    CHECK_EQ(Type(f, "zhongguo<sp>"), std::string("中國"));
    f.config().mode = InputMode::Wubi;
    CHECK_EQ(Type(f, "lgyi"), std::string("國"));           // 四码唯一自动上屏也转繁体
    CHECK_EQ(Type(f, "lgy"), std::string());
    CHECK(!f.context().page.empty());
    CHECK_EQ(f.context().page[0].text, std::string("國"));  // 候选显示繁体
    CHECK_EQ(Type(f, "<sp>"), std::string("國"));
    CHECK_EQ(First(f, "lgyi"), std::string("国"));         // 内部仍是简体
    f.config().mode = InputMode::Mixed;
    Type(f, "houlai");                                      // 后/後 转繁后重复的候选只留一个
    int hou = 0;
    for (auto& c : f.context().page) hou += c.text == "後";
    CHECK_EQ(hou, 1);
    Type(f, "<esc>");
    f.config().traditional = false;
    CHECK_EQ(Type(f, "zhongguo<sp>"), std::string("中国"));
  }

  // ---- 在线更新：版本比较、镜像、解析
  {
    using namespace wubi_update;
    CHECK(CompareVersions("0.5.0", "0.4.1") > 0);
    CHECK(CompareVersions("v0.10.0", "0.9.9") > 0);
    CHECK(CompareVersions("0.4.1", "v0.4.1") == 0);
    CHECK(CompareVersions("0.4", "0.4.0") == 0);
    CHECK(CompareVersions("0.4.1", "1.0") < 0);
    CHECK_EQ(ApplyMirror("", "https://github.com/a"), std::string("https://github.com/a"));
    CHECK_EQ(ApplyMirror(" ghfast.top ", "https://github.com/a"), std::string("https://ghfast.top/https://github.com/a"));
    CHECK_EQ(ApplyMirror("https://gh.example.com/", "https://github.com/a"), std::string("https://gh.example.com/https://github.com/a"));
    ReleaseInfo r;
    CHECK(ParseLatestJson(R"({"version": "0.5.0", "url": "https://github.com/x/releases/download/v0.5.0/wubi-ime-setup-0.5.0.exe",
      "size": 2452298, "sha256": "abc", "notes": "## T\n\n### 下载\n- **x.exe**：安装\n\n### 新功能\n- 自动\u66f4\u65b0 \"好\""})", &r));
    CHECK_EQ(r.version, std::string("0.5.0"));
    CHECK_EQ(r.size, uint64_t(2452298));
    CHECK_EQ(r.notes, std::string("新功能\n• 自动更新 \"好\""));
    ReleaseInfo a;
    CHECK(ParseApiRelease(R"({"tag_name":"v0.4.1","name":"五笔 v0.4.1","assets":[
      {"url":"u1","name":"wubi-ime-windows-v0.4.1.zip","size":3,"digest":"sha256:zz","browser_download_url":"https://g/z.zip"},
      {"url":"u2","name":"wubi-ime-setup-0.4.1.exe","uploader":{"login":"b"},"size":2452298,"digest":"sha256:6681",
       "browser_download_url":"https://g/s.exe"}],"body":"### 改动\r\n- 一"})", &a));
    CHECK_EQ(a.version, std::string("0.4.1"));
    CHECK_EQ(a.url, std::string("https://g/s.exe"));
    CHECK_EQ(a.sha256, std::string("6681"));
    CHECK_EQ(a.size, uint64_t(2452298));
    CHECK_EQ(a.notes, std::string("改动\n• 一"));
  }

  {  // 在线词库清单、gzip 解压
    using namespace wubi_update;
    CHECK(CompareDictVersions("202612170300", "202612100300") > 0);
    CHECK(CompareDictVersions("202612170300", "99") > 0);
    CHECK(CompareDictVersions("", "1") < 0);
    CHECK(CompareDictVersions("0042", "42") == 0);
    const std::string h(64, 'a');
    std::string f = "{\"name\":\"%s\",\"url\":\"https://github.com/x/%s.gz\",\"size\":10,\"sha256\":\"" + h +
                    "\",\"raw_size\":20,\"raw_sha256\":\"" + h + "\"}";
    auto file = [&](const char* n) {
      std::string s = f;
      s.replace(s.find("%s"), 2, n);
      s.replace(s.find("%s"), 2, n);
      return s;
    };
    std::string j = "{\"version\":\"202612170300\",\"format\":1,\"label\":\"2026-12-17\",\"files\":[" +
                    file("pinyin.bin") + "," + file("wubi86.bin") + "," + file("s2t.bin") + "]}";
    DictManifest m;
    CHECK(ParseDictManifest(j, &m));
    CHECK_EQ(m.format, 1);
    CHECK_EQ(m.label, std::string("2026-12-17"));
    CHECK_EQ(m.files.size(), size_t(3));
    CHECK_EQ(m.files[0].raw_size, uint64_t(20));
    DictManifest bad;
    std::string j2 = j;
    j2.replace(j2.find("s2t.bin"), 7, "../x.dll");
    CHECK(!ParseDictManifest(j2, &bad));               // 只认三个固定文件名
    DictManifest bad2;
    CHECK(!ParseDictManifest("{\"version\":\"20261217\",\"format\":1,\"files\":[" + file("pinyin.bin") + "]}", &bad2));
    const char gzdata[] = "\x1f\x8b\x08\x08\x00\x00\x00\x00\x02\xff\x78\x2e\x62\x69\x6e\x00\x7b\xb2\x6b\xca\xf3\x35\x53\x9e\x75\xef\x79\x39\x7f\xb3\x42\x46\x6a\x4e\x4e\x3e\x16\xf2\xc5\xfa\xde\xa7\xbb\x26\x73\x3d\x19\x55\x3b\xaa\x76\x54\x2d\x45\x6a\x01\x7b\x36\x12\xbb\x70\x03\x00\x00";
    std::string gz(gzdata, sizeof(gzdata) - 1), raw;
    CHECK(Gunzip(gz, &raw));
    CHECK_EQ(raw.size(), size_t(880));
    CHECK(raw.compare(0, 12, "五笔拼音") == 0);
    std::string broken = gz;
    broken[broken.size() - 12] ^= 0x55;               // 改坏数据：CRC 或 deflate 报错
    CHECK(!Gunzip(broken, &raw));
    CHECK(!Gunzip("not gzip at all, really", &raw));
  }

  {  // 词库热替换：新目录加载失败时保留原来的词库
    Engine r;
    CHECK(r.Load(dir, &err));
    CHECK(!r.Load(dir + "/no-such-dir", &err));
    CHECK(!r.Query("zg").empty());
    CHECK(r.Load(dir, &err));                        // 同一目录重新加载
    CHECK(!r.Query("zg").empty());
  }
  std::cout << g_passed << " passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}
