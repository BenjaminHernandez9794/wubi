// 输入引擎：按键 -> 组字串 / 候选 / 上屏文本。与 Windows 无关，TSF 前端只负责转发按键和显示。
#pragma once

#include <memory>
#include <utility>
#include <string>
#include <vector>

#include "wubi/dict.h"
#include "wubi/encoder.h"
#include "wubi/pinyin.h"
#include "wubi/s2t.h"
#include "wubi/user_dict.h"

namespace wubi {

enum class InputMode { Wubi, Mixed, Pinyin };

struct Config {
  InputMode mode = InputMode::Mixed;
  int page_size = 5;                 // 每页候选数 1-9
  Charset charset = Charset::Gbk;    // 候选字符集过滤
  bool auto_commit_unique = true;    // 四码唯一自动上屏
  bool fifth_code_commit = true;     // 五码顶字（混输时只在输入不像拼音时顶字）
  bool empty_code_clear = false;     // 纯五笔：四码空码自动清屏
  bool prefix_hints = true;          // 逐码提示（显示后续编码）
  int max_prefix_hints = 10;
  bool pinyin_wubi_hint = true;      // 拼音候选后显示五笔编码
  bool comma_period_paging = false;  // , . 翻页（默认关：组字时打 , . 直接首选上屏并输出标点）
  bool chinese_punct = true;         // 中文标点
  bool full_shape = false;           // 全角
  bool learn_words = true;           // 拼音整句/分段选出的词自动造词
  bool adaptive_pinyin = true;       // 拼音候选按使用次数调频
  bool adaptive_wubi = false;        // 五笔候选调频（默认关：保持固定码位）
  bool temp_pinyin = true;           // 纯五笔下 z 引导临时拼音
  bool smart_punct = true;           // 数字后的 . , : 保持英文
  bool shortcuts = true;             // rq/sj/xq 日期时间，zv 符号与数字
  bool traditional = false;          // 简入繁出：候选和上屏转成繁体（需要 s2t.bin）
};

// Completion：选中后不上屏，而是把输入补全为 zv+comment（符号类别）
enum class CandidateSource { Wubi, WubiHint, Pinyin, Sentence, Completion };

struct Candidate {
  std::string text;
  std::string comment;               // 逐码提示的剩余编码 / 拼音候选的五笔编码
  CandidateSource source = CandidateSource::Wubi;
  size_t consumed = 0;               // 选中后消耗的输入长度
};

struct KeyEvent {
  enum Code { Char, Space, Enter, Backspace, Escape, Up, Down, PageUp, PageDown };
  Code code = Char;
  char ch = 0;                       // Code == Char 时的 ASCII 字符（已含 Shift 结果）
  bool ctrl = false;
  bool alt = false;

  static KeyEvent Of(char c) { KeyEvent k; k.ch = c; return k; }
  static KeyEvent Special(Code c) { KeyEvent k; k.code = c; return k; }
};

struct KeyResult {
  bool handled = false;              // false：交给应用程序处理
  std::string commit;                // 需要上屏的文本（UTF-8）
};

struct Context {
  bool composing = false;
  std::string preedit;               // 已选未上屏的文字 + 当前编码
  std::string input;                 // 当前编码
  std::vector<Candidate> page;       // 当前页候选
  int page_index = 0;
  int highlighted = 0;               // 页内高亮序号
  bool has_prev = false;
  bool has_next = false;
};

class Engine {
 public:
  Engine();
  ~Engine();

  // data_dir 下需要 wubi86.bin 和 pinyin.bin；s2t.bin（简入繁出）可选
  bool Load(const std::string& data_dir, std::string* error);

  KeyResult ProcessKey(const KeyEvent& key);

  // 不改变状态地判断 ProcessKey 是否会处理这个键（TSF 的 OnTestKeyDown 用）
  bool WouldHandle(const KeyEvent& key) const;
  bool composing() const { return !input_.empty() || !pending_.empty(); }
  // 放弃组字并返回“已选文字 + 原始编码”，用于 Shift 切英文时把编码原样上屏
  std::string TakeRawInput();
  // 选当前页第 i 个候选（鼠标点击、UIless 程序选词用；不受 zv 数字输入影响）
  KeyResult SelectOnPage(int i);
  const Context& context() const { return ctx_; }

  void Reset();
  // 应用自己处理了的可见字符（例如中文状态下直接输入的数字），用于智能标点
  void NotePassthrough(char c) { last_char_ = c; }
  // 换输入框时清掉引号配对、智能标点的状态
  void ResetPunctState() { last_char_ = 0; single_quote_open_ = double_quote_open_ = false; }
  Config& config() { return config_; }
  void set_ascii_mode(bool v) { ascii_mode_ = v; Reset(); }
  bool ascii_mode() const { return ascii_mode_; }

  // 供测试和命令行工具：不改变状态，直接查询某串输入的全部候选
  std::vector<Candidate> Query(const std::string& input) const;

  // 用户词库（path 为 UTF-8；空串表示只在内存里）
  bool OpenUserDict(const std::string& path);
  UserDict& user_dict() { return user_; }
  const UserDict& user_dict() const { return user_; }
  // 手动造词：返回生成的五笔编码（无法编码返回空串）
  std::string AddUserWord(const std::string& text);
  std::string CodeFor(const std::string& text) const;

  // 简入繁出是否可用（s2t.bin 已加载）
  bool traditional_available() const { return s2t_.loaded(); }
  // 按当前设置输出：开了简入繁出就转繁体
  std::string Output(const std::string& s) const;

  const Dict& wubi_dict() const { return wubi_; }
  const WubiEncoder& encoder() const { return *encoder_; }

 private:
  void Update();                               // 由 input_ 重新生成候选
  std::vector<Candidate> WubiCandidates(const std::string& in, bool with_hints) const;
  std::vector<Candidate> PinyinCandidates(const std::string& in) const;
  size_t ExactWubiCount(const std::string& in) const;
  bool Select(size_t index, KeyResult* out);   // 选中全局序号 index 的候选
  void MaybeAutoCommit(KeyResult* out);
  void BuildContext();
  void CommitAll(const std::string& text, KeyResult* out);
  std::string PunctFor(char c);
  std::string FullShape(char c) const;
  bool AsciiFullShape(const KeyEvent& key) const;
  bool PinyinEnabledFor(const std::string& in) const;

  void LearnAndTouch(const Candidate& cand, const std::string& phrase, const std::string& full_input);

  Config config_;
  UserDict user_;
  Dict wubi_;
  Dict pinyin_dict_;
  std::unique_ptr<Pinyin> pinyin_;
  std::unique_ptr<WubiEncoder> encoder_;
  S2T s2t_;

  bool ascii_mode_ = false;
  std::string input_;                          // 当前编码
  std::string pending_;                        // 拼音分段选择时已选的文字
  std::vector<std::pair<std::string, std::string>> history_;  // 分段选择前的 (pending, input)
  std::vector<Candidate> candidates_;
  int page_index_ = 0;
  int highlighted_ = 0;
  KeyResult ProcessKeyInner(const KeyEvent& key);
  bool IsTempPinyin(const std::string& in) const;
  bool SmartAscii(char c) const;
  char last_char_ = 0;
  bool single_quote_open_ = false;
  bool double_quote_open_ = false;
  Context ctx_;
};

}  // namespace wubi
