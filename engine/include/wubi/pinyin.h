// 拼音：音节切分 + 词语查询（全拼、简拼、混合简拼）。
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "wubi/dict.h"

namespace wubi {

struct PinyinToken {
  std::string text;      // 音节或音节前缀
  bool full = false;     // true = 完整音节，false = 前缀（简拼）
  size_t end = 0;        // 该音节在输入串中的结束位置（不含）
};

struct Segmentation {
  std::vector<PinyinToken> tokens;
  int partials = 0;      // 简拼音节数量
  int Cost() const { return partials * 10 + static_cast<int>(tokens.size()); }
};

struct PinyinWord {
  uint32_t record = 0;
  size_t consumed = 0;   // 消耗的输入长度
  int tokens = 0;        // 覆盖的音节数
};

class Pinyin {
 public:
  explicit Pinyin(const Dict* dict);

  // 返回代价最低的若干种切分（输入可含 ' 分隔符）
  std::vector<Segmentation> Segment(std::string_view input, size_t max_results = 8) const;

  // 严格判断：除最后一段外都是完整音节，最后一段可以是音节前缀。
  // 用于混输时判断“这串字母像不像在打拼音”。
  bool IsPlausible(std::string_view input) const;

  // 查询候选：先整串匹配，再整句（贪心组句），再首部若干音节的词和单字
  struct Result {
    std::vector<PinyinWord> words;
    std::string sentence;          // 整句候选（无整串词时）
  };
  Result Lookup(std::string_view input, Charset charset, size_t limit = 120) const;

  bool IsSyllable(std::string_view s) const;
  bool IsSyllablePrefix(std::string_view s) const;

 private:
  // tokens[from, from+n) 匹配的记录（按权重降序），最多 limit 条
  // last_prefix：最后一个音节按前缀匹配（wome -> 我们）
  std::vector<uint32_t> Match(const std::vector<PinyinToken>& tokens, size_t from, size_t n,
                              Charset charset, size_t limit, bool last_prefix) const;

  const Dict* dict_;
  std::unordered_set<std::string> syllables_;
  std::unordered_set<std::string> prefixes_;
  size_t max_syllable_len_ = 6;
};

}  // namespace wubi
