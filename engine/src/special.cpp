// 快捷输入：rq / sj / xq（日期、时间、星期），zv 引导的符号、数字大写。
#include "special.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace wubi {

namespace {

const char* kDigits[] = {"零", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
const char* kUpper[] = {"零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"};

struct Category {
  const char* code;
  const char* name;
  const char* symbols;  // 空格分隔
};

const Category kCategories[] = {
    {"bd", "标点", "「 」 『 』 〈 〉 《 》 〔 〕 【 】 … — · ～ ‖ ¨ 〃 ＃ ＆ ＠"},
    {"dw", "单位", "℃ ℉ ￥ $ € £ ¥ ¢ ㎡ ㎥ ㎎ ㎏ ㎞ ㎝ ㎜ ㏄ ‰ ° ′ ″"},
    {"jt", "箭头", "← ↑ → ↓ ↖ ↗ ↘ ↙ ↔ ↕ ⇐ ⇒ ⇔ ⇑ ⇓"},
    {"py", "拼音", "ā á ǎ à ō ó ǒ ò ē é ě è ī í ǐ ì ū ú ǔ ù ǖ ǘ ǚ ǜ ü ê"},
    {"ss", "上下标", "⁰ ¹ ² ³ ⁴ ⁵ ⁶ ⁷ ⁸ ⁹ ⁺ ⁻ ₀ ₁ ₂ ₃ ₄ ₅ ₆ ₇ ₈ ₉"},
    {"sx", "数学", "± × ÷ ≈ ≠ ≤ ≥ ∞ √ ∑ ∏ ∫ ∠ ⊥ ∥ ∵ ∴ ∈ ∩ ∪ ⊂ ⊃ ≡ π"},
    {"tx", "图形", "■ □ ▲ △ ▼ ▽ ● ○ ◆ ◇ ★ ☆ ◎ ※ √ × ♀ ♂ ♠ ♥ ♣ ♦"},
    {"xh", "序号", "① ② ③ ④ ⑤ ⑥ ⑦ ⑧ ⑨ ⑩ ⑴ ⑵ ⑶ ⑷ ⑸ ⒈ ⒉ ⒊ Ⅰ Ⅱ Ⅲ Ⅳ Ⅴ Ⅵ Ⅶ Ⅷ Ⅸ Ⅹ"},
    {"xl", "希腊", "α β γ δ ε ζ η θ ι κ λ μ ν ξ ο π ρ σ τ υ φ χ ψ ω Γ Δ Θ Λ Π Σ Φ Ψ Ω"},
};

std::vector<std::string> SplitSpaces(const char* s) {
  std::vector<std::string> out;
  std::string cur;
  for (; *s; ++s) {
    if (*s == ' ') {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(*s);
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

// 四位以内的整数读法（不含单位“万/亿”）
std::string Section(int n, const char* const* digits, const char* const* units, bool* need_zero) {
  std::string s;
  bool zero = false;
  for (int pos = 3; pos >= 0; --pos) {
    int p10 = pos == 3 ? 1000 : pos == 2 ? 100 : pos == 1 ? 10 : 1;
    int d = (n / p10) % 10;
    if (d == 0) {
      if (!s.empty() || *need_zero) zero = true;
      continue;
    }
    if (zero) s += digits[0];
    zero = false;
    s += digits[d];
    s += units[pos];
  }
  *need_zero = n < 1000;
  return s;
}

std::string IntegerToChinese(unsigned long long n, bool upper) {
  const char* const* digits = upper ? kUpper : kDigits;
  static const char* small_units[] = {"", "十", "百", "千"};
  static const char* upper_units[] = {"", "拾", "佰", "仟"};
  const char* const* units = upper ? upper_units : small_units;
  static const char* big_units[] = {"", "万", "亿", "万亿"};
  if (n == 0) return digits[0];
  int sections[4] = {0, 0, 0, 0};
  int count = 0;
  while (n > 0 && count < 4) {
    sections[count++] = static_cast<int>(n % 10000);
    n /= 10000;
  }
  std::string s;
  bool need_zero = false;
  bool started = false;
  for (int i = count - 1; i >= 0; --i) {
    if (sections[i] == 0) {
      if (started) need_zero = true;
      continue;
    }
    bool nz = started && (need_zero || sections[i] < 1000);
    if (nz) s += digits[0];
    bool dummy = false;
    s += Section(sections[i], digits, units, &dummy);
    s += big_units[i];
    started = true;
    need_zero = false;
  }
  // 口语习惯：一十 -> 十（只对小写、以“一十”开头）
  if (!upper && s.rfind("一十", 0) == 0) s = s.substr(3);
  return s;
}

}  // namespace

std::vector<Candidate> DateTimeShortcut(const std::string& in) {
  std::vector<Candidate> out;
  if (in != "rq" && in != "sj" && in != "xq") return out;
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[64];
  auto add = [&](const char* s) { out.push_back({s, "", CandidateSource::Sentence, in.size()}); };
  static const char* week[] = {"日", "一", "二", "三", "四", "五", "六"};
  if (in == "rq") {
    std::snprintf(buf, sizeof(buf), "%04d年%d月%d日", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    add(buf);
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    add(buf);
    std::snprintf(buf, sizeof(buf), "%04d/%02d/%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    add(buf);
    std::string cn = IntegerToChinese(tm.tm_mon + 1, false) + "月" + IntegerToChinese(tm.tm_mday, false) + "日";
    add(cn.c_str());
  } else if (in == "sj") {
    std::snprintf(buf, sizeof(buf), "%02d:%02d", tm.tm_hour, tm.tm_min);
    add(buf);
    std::snprintf(buf, sizeof(buf), "%d时%d分", tm.tm_hour, tm.tm_min);
    add(buf);
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1,
                  tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    add(buf);
  } else {
    std::string w = std::string("星期") + week[tm.tm_wday];
    add(w.c_str());
    w = std::string("周") + week[tm.tm_wday];
    add(w.c_str());
  }
  return out;
}

std::string NumberToChinese(const std::string& digits, bool upper_money) {
  // digits：只含 0-9 和最多一个 .
  size_t dot = digits.find('.');
  std::string ip = digits.substr(0, dot);
  std::string fp = dot == std::string::npos ? "" : digits.substr(dot + 1);
  if (ip.empty()) ip = "0";
  if (ip.size() > 16) return {};
  unsigned long long n = std::strtoull(ip.c_str(), nullptr, 10);
  if (!upper_money) {
    std::string s = IntegerToChinese(n, false);
    if (!fp.empty()) {
      s += "点";
      for (char c : fp) s += kDigits[c - '0'];
    }
    return s;
  }
  // 大写金额：元角分
  std::string s = IntegerToChinese(n, true) + "元";
  int jiao = fp.size() > 0 ? fp[0] - '0' : 0;
  int fen = fp.size() > 1 ? fp[1] - '0' : 0;
  if (jiao == 0 && fen == 0) return s + "整";
  if (jiao > 0) s += std::string(kUpper[jiao]) + "角";
  else if (n > 0) s += kUpper[0];
  if (fen > 0) s += std::string(kUpper[fen]) + "分";
  return s;
}

std::vector<Candidate> ZvCandidates(const std::string& in) {
  std::vector<Candidate> out;
  if (in.rfind("zv", 0) != 0) return out;
  std::string rest = in.substr(2);
  auto add = [&](const std::string& text, const std::string& comment) {
    out.push_back({text, comment, CandidateSource::Sentence, in.size()});
  };
  if (rest.empty()) {
    for (const auto& c : kCategories)
      out.push_back({SplitSpaces(c.symbols)[0] + " " + c.name, c.code, CandidateSource::Completion, in.size()});
    return out;
  }
  bool numeric = true;
  int dots = 0;
  for (char c : rest) {
    if (c == '.') ++dots;
    else if (c < '0' || c > '9') numeric = false;
  }
  if (numeric && dots <= 1 && rest != ".") {
    std::string a = NumberToChinese(rest, false);
    std::string b = NumberToChinese(rest, true);
    if (!a.empty()) add(a, "");
    if (!b.empty()) add(b, "");
    // 千分位
    size_t dot = rest.find('.');
    std::string ip = rest.substr(0, dot), grouped;
    for (size_t i = 0; i < ip.size(); ++i) {
      if (i > 0 && (ip.size() - i) % 3 == 0) grouped += ',';
      grouped += ip[i];
    }
    if (dot != std::string::npos) grouped += rest.substr(dot);
    if (grouped != rest) add(grouped, "");
    return out;
  }
  for (const auto& c : kCategories) {
    if (rest == c.code) {
      for (const auto& s : SplitSpaces(c.symbols)) add(s, "");
      return out;
    }
  }
  for (const auto& c : kCategories) {
    if (std::string(c.code).rfind(rest, 0) == 0)
      out.push_back({SplitSpaces(c.symbols)[0] + " " + c.name, c.code, CandidateSource::Completion, in.size()});
  }
  return out;
}

}  // namespace wubi
