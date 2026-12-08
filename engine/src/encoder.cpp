#include "wubi/encoder.h"

namespace wubi {

std::vector<std::string> SplitUtf8(std::string_view s) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
    if (i + len > s.size()) len = s.size() - i;
    out.emplace_back(s.substr(i, len));
    i += len;
  }
  return out;
}

std::string WubiEncoder::CharCode(std::string_view ch) const {
  int64_t rec = dict_->ReverseFind(ch);
  if (rec < 0) return {};
  return std::string(dict_->Key(static_cast<uint32_t>(rec)));
}

std::string WubiEncoder::EncodeWord(std::string_view word) const {
  auto chars = SplitUtf8(word);
  if (chars.size() < 2) return {};
  std::vector<std::string> codes;
  for (const auto& c : chars) {
    std::string code = CharCode(c);
    if (code.empty()) return {};
    codes.push_back(code);
  }
  auto at = [&](size_t ci, size_t k) -> char {
    return k < codes[ci].size() ? codes[ci][k] : '\0';
  };
  std::string out;
  if (chars.size() == 2) {
    out = {at(0, 0), at(0, 1), at(1, 0), at(1, 1)};
  } else if (chars.size() == 3) {
    out = {at(0, 0), at(1, 0), at(2, 0), at(2, 1)};
  } else {
    out = {at(0, 0), at(1, 0), at(2, 0), at(chars.size() - 1, 0)};
  }
  if (out.find('\0') != std::string::npos) return {};
  return out;
}

}  // namespace wubi
