// 86 五笔词组编码规则（用于造词）：
//   二字词：第一字前两码 + 第二字前两码        (AaAbBaBb)
//   三字词：前两字各取首码 + 第三字前两码      (AaBaCaCb)
//   四字及以上：前三字首码 + 最后一字首码      (AaBaCaZa)
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "wubi/dict.h"

namespace wubi {

std::vector<std::string> SplitUtf8(std::string_view s);

class WubiEncoder {
 public:
  explicit WubiEncoder(const Dict* wubi) : dict_(wubi) {}
  // 单字全码（码表中该字最长的编码），找不到返回空
  std::string CharCode(std::string_view ch) const;
  // 词组编码，无法编码返回空
  std::string EncodeWord(std::string_view word) const;

 private:
  const Dict* dict_;
};

}  // namespace wubi
