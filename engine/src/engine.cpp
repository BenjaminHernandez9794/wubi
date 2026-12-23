#include "wubi/engine.h"

#include "special.h"

#include <algorithm>
#include <unordered_set>

namespace wubi {

namespace {

std::string EncodeUtf8(uint32_t cp) {
  std::string s;
  if (cp < 0x80) {
    s.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    s.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
  return s;
}

bool IsLower(char c) { return c >= 'a' && c <= 'z'; }

bool WildcardMatch(std::string_view pattern, std::string_view key) {
  if (pattern.size() != key.size()) return false;
  for (size_t i = 0; i < key.size(); ++i)
    if (pattern[i] != 'z' && pattern[i] != key[i]) return false;
  return true;
}

}  // namespace

Engine::Engine() = default;
Engine::~Engine() = default;

bool Engine::Load(const std::string& data_dir, std::string* error) {
  std::string dir = data_dir;
  if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
  {
    // 先在临时对象里验证，失败时不动已加载的词库（在线词库热替换时用得上）
    Dict w, p;
    if (!w.Load(dir + "wubi86.bin", error)) return false;
    if (!p.Load(dir + "pinyin.bin", error)) return false;
    if (w.kind() != DictKind::Wubi || p.kind() != DictKind::Pinyin) {
      if (error) *error = "dictionary kind mismatch";
      return false;
    }
  }
  pinyin_.reset();
  encoder_.reset();
  if (!wubi_.Load(dir + "wubi86.bin", error)) return false;
  if (!pinyin_dict_.Load(dir + "pinyin.bin", error)) return false;
  pinyin_ = std::make_unique<Pinyin>(&pinyin_dict_);
  encoder_ = std::make_unique<WubiEncoder>(&wubi_);
  s2t_.Load(dir + "s2t.bin", nullptr);  // 可选：没有就不能简入繁出
  Reset();
  return true;
}

void Engine::Reset() {
  input_.clear();
  pending_.clear();
  history_.clear();
  candidates_.clear();
  page_index_ = 0;
  highlighted_ = 0;
  BuildContext();
}

// ---------------------------------------------------------------- 候选生成

size_t Engine::ExactWubiCount(const std::string& in) const {
  // 自动补充的词（在线词库从拼音词库生成编码）不挡码表原词的四码唯一上屏：
  // 有原词时只数原词，整个码位都是补充词时才数补充词
  auto range = wubi_.EqualRange(in);
  size_t n = 0, extra = 0;
  for (uint32_t r = range.first; r < range.second; ++r)
    if (wubi_.CharsetOf(r) <= config_.charset) ++(wubi_.IsExtra(r) ? extra : n);
  if (n == 0) n = extra;
  for (const UserEntry* e : user_.ByWubi(in)) {
    bool dup = false;
    for (uint32_t r = range.first; r < range.second && !dup; ++r) dup = wubi_.Text(r) == e->text;
    if (!dup) ++n;
  }
  return n;
}

std::vector<Candidate> Engine::WubiCandidates(const std::string& in, bool with_hints) const {
  std::vector<Candidate> out;
  if (in.empty() || in.size() > 4) return out;
  for (char c : in)
    if (!IsLower(c)) return out;

  size_t z = in.find('z');
  if (z != std::string::npos) {
    if (in == "z") return out;  // 单独的 z 留给拼音/学习键
    // z 万能键：z 代替任意一码
    auto range = wubi_.PrefixRange(std::string_view(in).substr(0, z));
    for (uint32_t r = range.first; r < range.second && out.size() < 60; ++r) {
      std::string_view key = wubi_.Key(r);
      if (wubi_.CharsetOf(r) > config_.charset || !WildcardMatch(in, key)) continue;
      out.push_back({std::string(wubi_.Text(r)), std::string(key), CandidateSource::Wubi, in.size()});
    }
    return out;
  }

  auto range = wubi_.EqualRange(in);
  for (uint32_t r = range.first; r < range.second; ++r) {
    if (wubi_.CharsetOf(r) > config_.charset) continue;
    out.push_back({std::string(wubi_.Text(r)), "", CandidateSource::Wubi, in.size()});
  }
  // 用户词：排在系统词之后（固定码位），开了五笔调频则按使用次数排
  for (const UserEntry* e : user_.ByWubi(in)) {
    bool dup = false;
    for (const auto& c : out) dup = dup || c.text == e->text;
    if (!dup) out.push_back({e->text, "", CandidateSource::Wubi, in.size()});
  }
  if (config_.adaptive_wubi && out.size() > 1) {
    std::stable_sort(out.begin(), out.end(), [this](const Candidate& a, const Candidate& b) {
      return user_.Count(a.text) > user_.Count(b.text);
    });
  }

  if (with_hints && config_.prefix_hints && in.size() < 4 && config_.max_prefix_hints > 0) {
    auto pr = wubi_.PrefixRange(in);
    std::vector<uint32_t> hints;
    for (uint32_t r = pr.first; r < pr.second; ++r)
      if (wubi_.Key(r).size() > in.size() && wubi_.CharsetOf(r) <= config_.charset) hints.push_back(r);
    // 先显示多一码的，再显示多两码的；同长度码表原条目在前、自动补充的词在后，其余保持码表顺序
    std::stable_sort(hints.begin(), hints.end(), [this](uint32_t a, uint32_t b) {
      if (wubi_.Key(a).size() != wubi_.Key(b).size()) return wubi_.Key(a).size() < wubi_.Key(b).size();
      return !wubi_.IsExtra(a) && wubi_.IsExtra(b);
    });
    const size_t limit = out.size() + static_cast<size_t>(config_.max_prefix_hints);
    for (uint32_t r : hints) {
      if (out.size() >= limit) break;
      out.push_back({std::string(wubi_.Text(r)), std::string(wubi_.Key(r).substr(in.size())),
                     CandidateSource::WubiHint, in.size()});
    }
  }
  return out;
}

bool Engine::PinyinEnabledFor(const std::string& in) const {
  switch (config_.mode) {
    case InputMode::Wubi: return false;
    case InputMode::Pinyin: return true;
    case InputMode::Mixed:
      // 混输：至少两码，且能切成“完整音节 + 可选的末尾音节前缀”才查拼音，
      // 避免 khlg 这类纯五笔编码混进一堆简拼候选
      // 超过四码一定不是五笔，直接按拼音（允许有简拼/错拼，仍能出整句）
      return in.size() > 4 || in.find('\'') != std::string::npos ||
             (in.size() >= 2 && pinyin_->IsPlausible(in));
  }
  return false;
}

std::vector<Candidate> Engine::PinyinCandidates(const std::string& in) const {
  std::vector<Candidate> out;
  auto res = pinyin_->Lookup(in, config_.charset);
  auto hint = [this](std::string_view text) -> std::string {
    if (!config_.pinyin_wubi_hint) return {};  // 纯拼音也显示，帮助记码
    int64_t r = wubi_.ReverseFind(text);
    if (r >= 0) return std::string(wubi_.Key(static_cast<uint32_t>(r)));
    const UserEntry* e = user_.Find(text);
    return e ? e->wubi : std::string();
  };
  // 有整串词时整句不出现；整句放在部分匹配之前
  size_t insert_sentence_at = 0;
  for (const auto& w : res.words) {
    if (w.consumed >= in.size()) ++insert_sentence_at;
  }
  for (size_t i = 0; i < res.words.size(); ++i) {
    if (i == insert_sentence_at && !res.sentence.empty())
      out.push_back({res.sentence, "", CandidateSource::Sentence, in.size()});
    std::string text(pinyin_dict_.Text(res.words[i].record));
    out.push_back({text, hint(text), CandidateSource::Pinyin, res.words[i].consumed});
  }
  if (res.words.size() == insert_sentence_at && !res.sentence.empty())
    out.push_back({res.sentence, "", CandidateSource::Sentence, in.size()});

  // 调频：覆盖整串的候选按使用次数排（只在整串候选之间调整，不打乱分段候选）
  if (config_.adaptive_pinyin) {
    size_t full_end = 0;
    while (full_end < out.size() && out[full_end].consumed >= in.size()) ++full_end;
    std::stable_sort(out.begin(), out.begin() + full_end, [this](const Candidate& a, const Candidate& b) {
      return user_.Count(a.text) > user_.Count(b.text);
    });
  }
  // 用户造的词放最前
  std::string key;
  for (char c : in)
    if (c != '\'') key.push_back(c);
  auto mine = user_.ByPinyin(key);
  if (!mine.empty()) {
    std::vector<Candidate> head;
    for (const UserEntry* e : mine) head.push_back({e->text, hint(e->text), CandidateSource::Pinyin, in.size()});
    out.insert(out.begin(), head.begin(), head.end());
  }
  return out;
}

std::vector<Candidate> Engine::Query(const std::string& in) const {
  std::vector<Candidate> all;
  if (in.empty()) return all;
  if (config_.shortcuts && in.rfind("zv", 0) == 0) return ZvCandidates(in);
  if (IsTempPinyin(in)) {
    // 纯五笔下 z 引导的临时拼音：候选都带五笔编码，消耗长度算上 z
    std::string rest = in.substr(1);
    std::vector<Candidate> py;
    if (!rest.empty() && rest[0] != '\'') py = PinyinCandidates(rest);
    for (auto& c : py) {
      c.consumed += 1;
      if (c.comment.empty() && c.source != CandidateSource::Sentence) {
        int64_t r = wubi_.ReverseFind(c.text);
        if (r >= 0) c.comment = std::string(wubi_.Key(static_cast<uint32_t>(r)));
      }
    }
    return py;
  }
  bool has_sep = in.find('\'') != std::string::npos;
  bool wubi_on = config_.mode != InputMode::Pinyin && !has_sep;

  std::vector<Candidate> exact, hints;
  if (wubi_on) {
    for (auto& c : WubiCandidates(in, true)) {
      (c.source == CandidateSource::WubiHint ? hints : exact).push_back(std::move(c));
    }
  }
  // 顺序：五笔精确 -> 快捷输入 -> 拼音 -> 五笔逐码提示
  all = std::move(exact);
  if (config_.shortcuts) {
    auto sc = DateTimeShortcut(in);
    if (config_.mode == InputMode::Pinyin && !sc.empty()) {
      auto py = PinyinCandidates(in);
      if (!py.empty()) all.push_back(py[0]);
    }
    all.insert(all.end(), sc.begin(), sc.end());
  }
  if (PinyinEnabledFor(in)) {
    auto py = PinyinCandidates(in);
    all.insert(all.end(), py.begin(), py.end());
  }
  all.insert(all.end(), hints.begin(), hints.end());

  // 同一文字只保留第一次出现（五笔码位优先）
  std::unordered_set<std::string> seen;
  std::vector<Candidate> out;
  out.reserve(all.size());
  for (auto& c : all) {
    if (seen.insert(c.text).second) out.push_back(std::move(c));
  }
  return out;
}

void Engine::Update() {
  candidates_ = Query(input_);
  if (config_.traditional && s2t_.loaded()) {
    // 简入繁出：后、後 都会显示成“後”，只留第一个
    std::unordered_set<std::string> seen;
    std::vector<Candidate> kept;
    for (auto& c : candidates_)
      if (c.source == CandidateSource::Completion || seen.insert(s2t_.Convert(c.text)).second) kept.push_back(std::move(c));
    candidates_ = std::move(kept);
  }
  page_index_ = 0;
  highlighted_ = 0;
  if (config_.mode == InputMode::Wubi && config_.empty_code_clear && input_.size() >= 4 &&
      candidates_.empty() && pending_.empty()) {
    input_.clear();  // 四码空码自动清屏
  }
  BuildContext();
}

void Engine::BuildContext() {
  ctx_ = Context();
  ctx_.composing = !input_.empty() || !pending_.empty();
  ctx_.input = input_;
  ctx_.preedit = Output(pending_) + input_;
  int ps = std::max(1, std::min(9, config_.page_size));
  int total = static_cast<int>(candidates_.size());
  int pages = (total + ps - 1) / ps;
  if (page_index_ >= pages) page_index_ = std::max(0, pages - 1);
  int start = page_index_ * ps;
  for (int i = start; i < std::min(total, start + ps); ++i) {
    ctx_.page.push_back(candidates_[i]);
    // 候选内部保持简体（造词、调频都按简体记），只在显示时转繁体
    if (candidates_[i].source != CandidateSource::Completion) ctx_.page.back().text = Output(candidates_[i].text);
  }
  if (highlighted_ >= static_cast<int>(ctx_.page.size())) highlighted_ = 0;
  ctx_.page_index = page_index_;
  ctx_.highlighted = highlighted_;
  ctx_.has_prev = page_index_ > 0;
  ctx_.has_next = start + ps < total;
}

// ---------------------------------------------------------------- 上屏

void Engine::CommitAll(const std::string& text, KeyResult* out) {
  out->commit += pending_ + text;
  Reset();
}

void Engine::LearnAndTouch(const Candidate& cand, const std::string& phrase, const std::string& full_input) {
  if (config_.adaptive_pinyin || config_.adaptive_wubi) user_.Touch(cand.text);
  const bool built = cand.source == CandidateSource::Sentence || phrase != cand.text;
  if (!config_.learn_words || !built || SplitUtf8(phrase).size() < 2) return;
  std::string key;
  for (char c : full_input)
    if (c != '\'') key.push_back(c);
  if (IsTempPinyin(full_input)) key.erase(0, 1);
  std::string code = encoder_ ? encoder_->EncodeWord(phrase) : std::string();
  // 系统码表里已经有这个词就不再记五笔编码
  if (!code.empty()) {
    auto r = wubi_.EqualRange(code);
    for (uint32_t i = r.first; i < r.second; ++i)
      if (wubi_.Text(i) == phrase) { code.clear(); break; }
  }
  user_.Learn(phrase, code, key);
}

bool Engine::OpenUserDict(const std::string& path) {
  if (path.empty()) {
    user_.OpenInMemory();
    return true;
  }
  return user_.Open(path);
}

std::string Engine::CodeFor(const std::string& text) const {
  if (!encoder_) return {};
  if (SplitUtf8(text).size() == 1) return encoder_->CharCode(text);
  return encoder_->EncodeWord(text);
}

std::string Engine::AddUserWord(const std::string& text) {
  std::string code = CodeFor(text);
  if (code.empty()) return {};
  user_.Learn(text, code, "");
  return code;
}

bool Engine::Select(size_t index, KeyResult* out) {
  if (index >= candidates_.size()) return false;
  Candidate cand = candidates_[index];
  if (cand.source == CandidateSource::Completion) {
    input_ = "zv" + cand.comment;
    Update();
    return true;
  }
  if (cand.consumed >= input_.size()) {
    const std::string full_input = history_.empty() ? input_ : history_.front().second;
    LearnAndTouch(cand, pending_ + cand.text, full_input);
    CommitAll(cand.text, out);
    return true;
  }
  // 拼音分段选择：已选部分暂存，剩余编码继续输入
  const bool temp = IsTempPinyin(input_);
  history_.push_back({pending_, input_});
  pending_ += cand.text;
  input_ = input_.substr(cand.consumed);
  while (!input_.empty() && input_[0] == '\'') input_.erase(0, 1);
  if (temp && !input_.empty()) input_.insert(0, 1, 'z');  // 剩余部分仍是临时拼音
  if (input_.empty()) {
    LearnAndTouch(cand, pending_, history_.front().second);
    CommitAll("", out);
  } else {
    Update();
  }
  return true;
}

void Engine::MaybeAutoCommit(KeyResult* out) {
  if (!config_.auto_commit_unique || config_.mode == InputMode::Pinyin) return;
  if (input_.size() != 4 || !pending_.empty()) return;
  if (input_.find('z') != std::string::npos) return;
  if (ExactWubiCount(input_) != 1) return;
  for (const auto& c : candidates_)
    if (c.source == CandidateSource::Pinyin || c.source == CandidateSource::Sentence) return;
  if (!candidates_.empty() && candidates_[0].source == CandidateSource::Wubi)
    CommitAll(candidates_[0].text, out);
}

std::string Engine::FullShape(char c) const {
  if (c == ' ') return EncodeUtf8(0x3000);
  if (c >= 0x21 && c <= 0x7E) return EncodeUtf8(0xFF01 + (c - 0x21));
  return {};
}

std::string Engine::PunctFor(char c) {
  if (!config_.chinese_punct) return config_.full_shape ? FullShape(c) : std::string();
  switch (c) {
    case ',': return "，";
    case '.': return "。";
    case '?': return "？";
    case '!': return "！";
    case ':': return "：";
    case ';': return "；";
    case '(': return "（";
    case ')': return "）";
    case '[': return "【";
    case ']': return "】";
    case '{': return "｛";
    case '}': return "｝";
    case '<': return "《";
    case '>': return "》";
    case '\\': return "、";
    case '^': return "……";
    case '_': return "——";
    case '~': return "～";
    case '$': return "￥";
    case '`': return "·";
    case '"':
      double_quote_open_ = !double_quote_open_;
      return double_quote_open_ ? "“" : "”";
    case '\'':
      single_quote_open_ = !single_quote_open_;
      return single_quote_open_ ? "‘" : "’";
    default:
      return config_.full_shape ? FullShape(c) : std::string();
  }
}

// ---------------------------------------------------------------- 按键

bool Engine::IsTempPinyin(const std::string& in) const {
  return config_.temp_pinyin && config_.mode == InputMode::Wubi && in.size() >= 2 && in[0] == 'z' &&
         in[1] != 'v';
}

bool Engine::SmartAscii(char c) const {
  return config_.smart_punct && (c == '.' || c == ',' || c == ':') && last_char_ >= '0' && last_char_ <= '9';
}

static bool IsPunctKey(char c) {
  return std::string(",.?!:;()[]{}<>\\^_~$`\"'").find(c) != std::string::npos;
}

bool Engine::AsciiFullShape(const KeyEvent& key) const {
  if (!ascii_mode_ || !config_.full_shape || key.ctrl || key.alt) return false;
  if (key.code == KeyEvent::Space) return true;
  return key.code == KeyEvent::Char && key.ch >= 0x21 && key.ch <= 0x7E;
}

bool Engine::WouldHandle(const KeyEvent& key) const {
  if (!wubi_.loaded()) return false;
  if (ascii_mode_) return AsciiFullShape(key);  // 英文状态：只在全角时把字符转成全角
  if (key.ctrl || key.alt) return false;
  if (composing()) {
    return true;
  }
  if (key.code == KeyEvent::Char) {
    char c = key.ch;
    if (c >= 'a' && c <= 'z') return true;
    if (SmartAscii(c) && !config_.full_shape) return false;  // 数字后的 . , : 交给应用
    if (config_.full_shape) return c >= 0x21 && c <= 0x7E;
    return config_.chinese_punct && IsPunctKey(c);
  }
  return key.code == KeyEvent::Space && config_.full_shape;
}

KeyResult Engine::SelectOnPage(int i) {
  KeyResult r;
  if (!composing() || i < 0 || i >= static_cast<int>(ctx_.page.size())) return r;
  r.handled = true;
  const int ps = std::max(1, std::min(9, config_.page_size));
  Select(static_cast<size_t>(page_index_) * ps + i, &r);
  r.commit = Output(r.commit);
  if (!r.commit.empty()) {
    unsigned char last = static_cast<unsigned char>(r.commit.back());
    last_char_ = last < 0x80 ? static_cast<char>(last) : 0;
  }
  return r;
}

std::string Engine::Output(const std::string& s) const {
  return config_.traditional && s2t_.loaded() ? s2t_.Convert(s) : s;
}

std::string Engine::TakeRawInput() {
  std::string s = Output(pending_) + input_;
  Reset();
  return s;
}

KeyResult Engine::ProcessKey(const KeyEvent& key) {
  KeyResult r = ProcessKeyInner(key);
  r.commit = Output(r.commit);
  if (r.handled && !r.commit.empty()) {
    unsigned char last = static_cast<unsigned char>(r.commit.back());
    last_char_ = last < 0x80 ? static_cast<char>(last) : 0;
  }
  return r;
}

KeyResult Engine::ProcessKeyInner(const KeyEvent& key) {
  KeyResult r;
  if (!wubi_.loaded()) return r;
  if (ascii_mode_) {
    if (AsciiFullShape(key)) {
      r.handled = true;
      r.commit = FullShape(key.code == KeyEvent::Space ? ' ' : key.ch);
    }
    return r;
  }
  const bool composing = !input_.empty() || !pending_.empty();

  if (key.ctrl || key.alt) return r;  // 组合键交给应用（前端可在此之前处理自己的快捷键）

  if (!composing) {
    if (key.code == KeyEvent::Char) {
      char c = key.ch;
      if (IsLower(c)) {
        r.handled = true;
        input_.push_back(c);
        Update();
        MaybeAutoCommit(&r);
        return r;
      }
      if (SmartAscii(c) && !config_.full_shape) {
        last_char_ = c;
        return r;
      }
      std::string p = PunctFor(c);
      if (!p.empty()) {
        r.handled = true;
        r.commit = p;
        last_char_ = 0;
      }
    } else if (key.code == KeyEvent::Space && config_.full_shape) {
      r.handled = true;
      r.commit = FullShape(' ');
    }
    return r;
  }

  r.handled = true;
  const int ps = std::max(1, std::min(9, config_.page_size));
  const size_t page_start = static_cast<size_t>(page_index_) * ps;

  switch (key.code) {
    case KeyEvent::Space:
      if (candidates_.empty()) CommitAll("", &r);  // 空码：丢弃编码
      else Select(page_start + highlighted_, &r);
      break;
    case KeyEvent::Enter:
      CommitAll(input_, &r);  // 回车上屏原始编码
      break;
    case KeyEvent::Escape:
      Reset();
      break;
    case KeyEvent::Backspace:
      if (!input_.empty()) {
        input_.pop_back();
        if (input_.empty() && !history_.empty()) {
          pending_ = history_.back().first;
          input_ = history_.back().second;
          history_.pop_back();
        }
        if (input_.empty() && pending_.empty()) Reset();
        else Update();
      } else if (!history_.empty()) {
        pending_ = history_.back().first;
        input_ = history_.back().second;
        history_.pop_back();
        Update();
      } else {
        Reset();
      }
      break;
    case KeyEvent::Up:
      if (highlighted_ > 0) --highlighted_;
      else if (page_index_ > 0) { --page_index_; highlighted_ = ps - 1; }
      BuildContext();
      break;
    case KeyEvent::Down:
      if (highlighted_ + 1 < static_cast<int>(ctx_.page.size())) ++highlighted_;
      else if (ctx_.has_next) { ++page_index_; highlighted_ = 0; }
      BuildContext();
      break;
    case KeyEvent::PageUp:
      if (page_index_ > 0) { --page_index_; highlighted_ = 0; }
      BuildContext();
      break;
    case KeyEvent::PageDown:
      if (ctx_.has_next) { ++page_index_; highlighted_ = 0; }
      BuildContext();
      break;
    case KeyEvent::Char: {
      char c = key.ch;
      if (config_.shortcuts && input_.rfind("zv", 0) == 0 && ((c >= '0' && c <= '9') || c == '.')) {
        bool numeric = input_.size() == 2 || (input_[2] >= '0' && input_[2] <= '9') || input_[2] == '.';
        if (numeric && (c != '.' || input_.find('.') == std::string::npos)) {
          input_.push_back(c);  // zv 后的数字是输入，不是选词
          Update();
          break;
        }
      }
      if (IsLower(c)) {
        const bool plain = pending_.empty() && input_.find('\'') == std::string::npos &&
                           !IsTempPinyin(input_ + c) && input_.rfind("zv", 0) != 0;
        if (config_.mode != InputMode::Pinyin && plain && input_.size() == 4) {
          bool pinyinish = config_.mode == InputMode::Mixed && pinyin_->IsPlausible(input_ + c);
          if (!pinyinish) {
            if (!config_.fifth_code_commit) break;  // 不顶字：忽略第五码
            // 五码顶字：首个五笔候选上屏，新码开始下一个字
            auto exact = WubiCandidates(input_, false);
            std::string top = exact.empty() ? std::string() : exact[0].text;
            CommitAll(top, &r);
            input_.push_back(c);
            Update();
            MaybeAutoCommit(&r);
            break;
          }
        }
        input_.push_back(c);
        Update();
        MaybeAutoCommit(&r);
        break;
      }
      if (c == '\'' && (config_.mode != InputMode::Wubi || IsTempPinyin(input_))) {
        if (!input_.empty() && input_.back() != '\'') {  // 拼音分隔符
          input_.push_back(c);
          Update();
        }
        break;
      }
      if (c == ';') { Select(page_start + 1, &r); break; }
      if (c == '\'') { Select(page_start + 2, &r); break; }
      if (c >= '1' && c <= '9') {
        int k = c - '1';
        if (k < static_cast<int>(ctx_.page.size())) Select(page_start + k, &r);
        break;
      }
      const bool paging_punct = config_.comma_period_paging && (c == ',' || c == '.');
      if (c == '-' || (paging_punct && c == ',')) {
        if (page_index_ > 0) { --page_index_; highlighted_ = 0; }
        BuildContext();
        break;
      }
      if (c == '=' || (paging_punct && c == '.')) {
        if (ctx_.has_next) { ++page_index_; highlighted_ = 0; }
        BuildContext();
        break;
      }
      // 其他可见字符：首选上屏，再输出该字符（中文标点或原字符）
      std::string text;
      if (!candidates_.empty()) {
        const Candidate& top = candidates_[0];
        text = top.text;
        if (top.consumed < input_.size()) text += input_.substr(top.consumed);
      } else {
        text = input_;
      }
      CommitAll(text, &r);
      std::string p = PunctFor(c);
      r.commit += p.empty() ? std::string(1, c) : p;
      break;
    }
  }
  return r;
}

}  // namespace wubi
