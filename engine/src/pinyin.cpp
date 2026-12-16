#include "wubi/pinyin.h"

#include <cmath>
#include <cstdlib>

#include <algorithm>
#include <unordered_set>

namespace wubi {

// 每个词的固定代价：词典权重是出现次数，单字权重远大于词，代价要足够大才会选多字词。
// 16 是用一组常用句子比较后选的值（见 docs/design-v1.md）。
static double DefaultWordCost() { return 16.0; }

namespace {

std::vector<std::string_view> SplitSpaces(std::string_view s) {
  std::vector<std::string_view> out;
  size_t i = 0;
  while (i < s.size()) {
    size_t j = s.find(' ', i);
    if (j == std::string_view::npos) j = s.size();
    if (j > i) out.push_back(s.substr(i, j - i));
    i = j + 1;
  }
  return out;
}

bool StartsWith(std::string_view s, std::string_view p) {
  return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

}  // namespace

Pinyin::Pinyin(const Dict* dict) : dict_(dict) {
  max_syllable_len_ = 1;
  // m/n/ng/hm/hng（呒、嗯）作为完整音节会把 wom、xin 之类切坏，只当前缀用
  static const std::unordered_set<std::string> kWeak = {"m", "n", "ng", "hm", "hng"};
  for (const auto& s : dict_->Syllables()) {
    if (!kWeak.count(s)) syllables_.insert(s);
    max_syllable_len_ = std::max(max_syllable_len_, s.size());
    for (size_t n = 1; n <= s.size(); ++n) prefixes_.insert(s.substr(0, n));
  }
}

bool Pinyin::IsSyllable(std::string_view s) const {
  return syllables_.count(std::string(s)) > 0;
}

bool Pinyin::IsSyllablePrefix(std::string_view s) const {
  return prefixes_.count(std::string(s)) > 0;
}

std::vector<Segmentation> Pinyin::Segment(std::string_view input, size_t max_results) const {
  const size_t n = input.size();
  const size_t beam = std::max<size_t>(max_results, 8);
  // dp[i]：input[0, i) 的若干种最优切分
  std::vector<std::vector<Segmentation>> dp(n + 1);
  dp[0].push_back({});
  for (size_t i = 0; i < n; ++i) {
    if (dp[i].empty()) continue;
    if (input[i] == '\'') {  // 显式分隔符：原样传到下一位置
      for (auto seg : dp[i]) dp[i + 1].push_back(std::move(seg));
      continue;
    }
    for (size_t len = 1; len <= max_syllable_len_ && i + len <= n; ++len) {
      std::string_view piece = input.substr(i, len);
      if (piece.find('\'') != std::string_view::npos) break;
      bool full = IsSyllable(piece);
      if (!full && !IsSyllablePrefix(piece)) continue;
      for (const auto& prev : dp[i]) {
        Segmentation s = prev;
        s.tokens.push_back({std::string(piece), full, i + len});
        if (!full) ++s.partials;
        dp[i + len].push_back(std::move(s));
      }
    }
    // 剪枝：每个位置只保留代价最低的 beam 个
    for (size_t j = i + 1; j <= std::min(n, i + max_syllable_len_); ++j) {
      auto& v = dp[j];
      if (v.size() > beam * 2) {
        std::stable_sort(v.begin(), v.end(),
                         [](const Segmentation& a, const Segmentation& b) { return a.Cost() < b.Cost(); });
        v.resize(beam);
      }
    }
  }
  auto result = std::move(dp[n]);
  result.erase(std::remove_if(result.begin(), result.end(),
                              [](const Segmentation& s) { return s.tokens.empty(); }),
               result.end());
  std::stable_sort(result.begin(), result.end(), [](const Segmentation& a, const Segmentation& b) {
    if (a.Cost() != b.Cost()) return a.Cost() < b.Cost();
    return false;
  });
  if (result.size() > max_results) result.resize(max_results);
  return result;
}

bool Pinyin::IsPlausible(std::string_view input) const {
  const size_t n = input.size();
  if (n == 0 || input[0] == '\'') return false;
  // reach[i]：input[0, i) 能被完整音节（及分隔符）完全切开
  std::vector<char> reach(n + 1, 0);
  reach[0] = 1;
  for (size_t i = 0; i < n; ++i) {
    if (!reach[i]) continue;
    if (input[i] == '\'') {
      reach[i + 1] = 1;
      continue;
    }
    for (size_t len = 1; len <= max_syllable_len_ && i + len <= n; ++len) {
      if (IsSyllable(input.substr(i, len))) reach[i + len] = 1;
    }
  }
  if (reach[n]) return true;
  for (size_t i = 0; i < n; ++i) {
    if (!reach[i] || input[i] == '\'') continue;
    std::string_view rest = input.substr(i);
    if (rest.size() <= max_syllable_len_ && rest.find('\'') == std::string_view::npos &&
        IsSyllablePrefix(rest))
      return true;
  }
  return false;
}

std::vector<uint32_t> Pinyin::Match(const std::vector<PinyinToken>& tokens, size_t from, size_t n,
                                    Charset charset, size_t limit, bool last_prefix) const {
  std::string acronym;
  for (size_t k = from; k < from + n; ++k) acronym.push_back(tokens[k].text[0]);
  auto range = dict_->EqualRange(acronym);
  std::vector<uint32_t> out;
  // 词典内同 key 已按权重降序，顺序扫描即可得到权重序
  for (uint32_t r = range.first; r < range.second && out.size() < limit; ++r) {
    if (dict_->CharsetOf(r) > charset) continue;
    auto syls = SplitSpaces(dict_->Aux(r));
    if (syls.size() != n) continue;
    bool ok = true;
    for (size_t k = 0; k < n && ok; ++k) {
      const auto& t = tokens[from + k];
      bool prefix = !t.full || (last_prefix && from + k + 1 == tokens.size());
      ok = prefix ? StartsWith(syls[k], t.text) : syls[k] == t.text;
    }
    if (ok) out.push_back(r);
  }
  return out;
}

Pinyin::Result Pinyin::Lookup(std::string_view input, Charset charset, size_t limit) const {
  Result res;
  auto segs = Segment(input, 6);
  if (segs.empty()) return res;

  std::unordered_set<std::string_view> seen;
  auto add = [&](uint32_t rec, const Segmentation& seg, size_t ntok) {
    std::string_view text = dict_->Text(rec);
    if (!seen.insert(text).second) return;
    size_t consumed = seg.tokens[ntok - 1].end;
    if (ntok == seg.tokens.size()) consumed = input.size();  // 吃掉末尾的分隔符
    res.words.push_back({rec, consumed, static_cast<int>(ntok)});
  };

  // 1. 整串匹配：按切分代价依次取
  bool has_full_match = false;
  for (const auto& seg : segs) {
    // 多音节词：最后一个音节允许是前缀；单字：只要完整音节
    bool last_prefix = seg.tokens.size() >= 2;
    for (uint32_t r : Match(seg.tokens, 0, seg.tokens.size(), charset, limit, last_prefix)) {
      add(r, seg, seg.tokens.size());
      has_full_match = true;
    }
    if (res.words.size() >= limit) return res;
  }

  const Segmentation& best = segs.front();
  const size_t n = best.tokens.size();

  // 2. 整句：无整串词时，用动态规划找总分最高的分词（词频对数 - 每个词的固定代价，
  //    倾向于更少、更常用的词），取代原来的“从左到右最长词”
  if (!has_full_match && n >= 2) {
    // 不同词库的权重尺度不同，词库文件头可带自己的代价（白霜拼音用 compile_dict.py --word-cost）
    const double kWordCost = dict_->WordCost() > 0 ? dict_->WordCost() : DefaultWordCost();
    std::vector<double> score(n + 1, -1e18);
    std::vector<size_t> from(n + 1, 0);
    std::vector<uint32_t> pick(n + 1, 0);
    score[0] = 0;
    for (size_t end = 1; end <= n; ++end) {
      for (size_t k = 1; k <= std::min<size_t>(end, 8); ++k) {
        size_t start = end - k;
        if (score[start] <= -1e17) continue;
        // 只有最后一个词允许末音节是前缀
        auto m = Match(best.tokens, start, k, charset, 1, k >= 2 && end == n);
        if (m.empty()) continue;
        double s = score[start] + std::log(static_cast<double>(dict_->Weight(m[0])) + 1.0) - kWordCost;
        if (s > score[end]) {
          score[end] = s;
          from[end] = start;
          pick[end] = m[0];
        }
      }
    }
    if (score[n] > -1e17) {
      std::vector<uint32_t> words;
      for (size_t pos = n; pos > 0; pos = from[pos]) words.push_back(pick[pos]);
      std::string sentence;
      for (auto it = words.rbegin(); it != words.rend(); ++it) sentence += dict_->Text(*it);
      res.sentence = sentence;
    }
  }

  // 3. 首部若干音节的词，最后是首音节单字（选中后剩余部分继续输入）
  for (size_t k = n - 1; k >= 1 && res.words.size() < limit; --k) {
    for (uint32_t r : Match(best.tokens, 0, k, charset, k == 1 ? limit : 20, false)) {
      add(r, best, k);
      if (res.words.size() >= limit) break;
    }
  }
  return res;
}

}  // namespace wubi
