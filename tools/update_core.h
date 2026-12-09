// 在线更新里与平台无关的部分：版本比较、镜像地址拼接、解析 latest.json / GitHub Releases API。
// 只用标准库，单元测试（tests/engine_tests.cpp）直接包含。
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace wubi_update {

constexpr const char* kRepo = "BenjaminHernandez9794/wubi";
// CI 每次发版都会上传 latest.json；releases/latest/download/ 会跳转到最新一版，镜像也能转发
inline std::string LatestJsonUrl() {
  return std::string("https://github.com/") + kRepo + "/releases/latest/download/latest.json";
}
inline std::string ApiLatestUrl() { return std::string("https://api.github.com/repos/") + kRepo + "/releases/latest"; }

// "v0.4.1" / "0.4.1" -> {0,4,1}
inline std::vector<int> ParseVersion(const std::string& s) {
  std::vector<int> v;
  size_t i = (!s.empty() && (s[0] == 'v' || s[0] == 'V')) ? 1 : 0;
  while (i < s.size()) {
    if (s[i] < '0' || s[i] > '9') break;
    int n = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') n = n * 10 + (s[i++] - '0');
    v.push_back(n);
    if (i < s.size() && s[i] == '.') ++i; else break;
  }
  return v;
}

// a < b 返回负数，相等 0，a > b 正数
inline int CompareVersions(const std::string& a, const std::string& b) {
  auto x = ParseVersion(a), y = ParseVersion(b);
  size_t n = x.size() > y.size() ? x.size() : y.size();
  for (size_t i = 0; i < n; ++i) {
    int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
    if (p != q) return p < q ? -1 : 1;
  }
  return 0;
}

// 镜像前缀：空串表示直连；没写协议补 https://，结尾补 /
inline std::string NormalizeMirror(std::string m) {
  while (!m.empty() && (m.back() == ' ' || m.back() == '\t')) m.pop_back();
  size_t i = 0;
  while (i < m.size() && (m[i] == ' ' || m[i] == '\t')) ++i;
  m = m.substr(i);
  if (m.empty()) return m;
  if (m.compare(0, 7, "http://") != 0 && m.compare(0, 8, "https://") != 0) m = "https://" + m;
  if (m.back() != '/') m += '/';
  return m;
}

inline std::string ApplyMirror(const std::string& mirror, const std::string& url) {
  std::string m = NormalizeMirror(mirror);
  return m.empty() ? url : m + url;
}

// ---- 极简 JSON 取值（只认我们需要的字段）

inline void AppendUtf8(std::string* out, uint32_t cp) {
  if (cp < 0x80) out->push_back(static_cast<char>(cp));
  else if (cp < 0x800) { out->push_back(static_cast<char>(0xC0 | cp >> 6)); out->push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
  else if (cp < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | cp >> 12));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | cp >> 18));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

// 在 json[from, to) 里找 "key": 后面的值。字符串返回解码后的内容，数字原样返回。找不到返回 false。
inline bool JsonValue(const std::string& json, const std::string& key, std::string* out, size_t from = 0,
                      size_t to = std::string::npos, size_t* end_pos = nullptr) {
  if (to > json.size()) to = json.size();
  std::string pat = "\"" + key + "\"";
  size_t p = from;
  while (true) {
    p = json.find(pat, p);
    if (p == std::string::npos || p >= to) return false;
    size_t q = p + pat.size();
    while (q < to && (json[q] == ' ' || json[q] == '\n' || json[q] == '\r' || json[q] == '\t')) ++q;
    if (q < to && json[q] == ':') { p = q + 1; break; }
    p = q;
  }
  while (p < to && (json[p] == ' ' || json[p] == '\n' || json[p] == '\r' || json[p] == '\t')) ++p;
  if (p >= to) return false;
  out->clear();
  if (json[p] != '"') {
    while (p < to && json[p] != ',' && json[p] != '}' && json[p] != ']' && json[p] != ' ' && json[p] != '\n')
      out->push_back(json[p++]);
    if (end_pos) *end_pos = p;
    return !out->empty() && *out != "null";
  }
  ++p;
  while (p < to && json[p] != '"') {
    char c = json[p++];
    if (c != '\\') { out->push_back(c); continue; }
    if (p >= to) break;
    char e = json[p++];
    switch (e) {
      case 'n': out->push_back('\n'); break;
      case 'r': break;
      case 't': out->push_back('\t'); break;
      case 'b': case 'f': break;
      case 'u': {
        if (p + 4 > to) return false;
        uint32_t cp = static_cast<uint32_t>(std::strtoul(json.substr(p, 4).c_str(), nullptr, 16));
        p += 4;
        if (cp >= 0xD800 && cp < 0xDC00 && p + 6 <= to && json[p] == '\\' && json[p + 1] == 'u') {
          uint32_t lo = static_cast<uint32_t>(std::strtoul(json.substr(p + 2, 4).c_str(), nullptr, 16));
          if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
        }
        AppendUtf8(out, cp);
        break;
      }
      default: out->push_back(e); break;  // \" \\ \/
    }
  }
  if (end_pos) *end_pos = p + 1;
  return true;
}

struct ReleaseInfo {
  std::string version;   // 0.5.0
  std::string url;       // 安装包下载地址（未加镜像）
  std::string sha256;    // 小写十六进制，可能为空
  uint64_t size = 0;
  std::string notes;     // 更新说明（纯文本）
};

// 把 Release 说明的 Markdown 变成适合弹窗的纯文本：去掉标题行、“下载”一节和加粗符号
inline std::string CleanNotes(const std::string& md) {
  std::string out, line;
  bool skip = false;
  size_t i = 0;
  while (i <= md.size()) {
    size_t j = md.find('\n', i);
    if (j == std::string::npos) j = md.size();
    line = md.substr(i, j - i);
    i = j + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.compare(0, 3, "## ") == 0) continue;
    if (line.compare(0, 4, "### ") == 0) {
      std::string h = line.substr(4);
      skip = h.find("下载") != std::string::npos;
      if (!skip) { if (!out.empty()) out += "\n"; out += h + "\n"; }
      continue;
    }
    if (skip || line == "---") continue;
    if (line.find("SmartScreen") != std::string::npos) continue;
    std::string t;
    for (size_t k = 0; k < line.size(); ++k) {
      if (line[k] == '*' && k + 1 < line.size() && line[k + 1] == '*') { ++k; continue; }
      if (line[k] == '`') continue;
      t.push_back(line[k]);
    }
    if (t.compare(0, 2, "- ") == 0) t = "• " + t.substr(2);
    bool blank = t.find_first_not_of(" \t") == std::string::npos;
    if (blank && (out.empty() || out.back() == '\n')) continue;
    out += t + "\n";
  }
  while (!out.empty() && out.back() == '\n') out.pop_back();
  return out;
}

// CI 生成的 latest.json：{"version","url","sha256","size","notes"}
inline bool ParseLatestJson(const std::string& json, ReleaseInfo* r) {
  std::string size;
  if (!JsonValue(json, "version", &r->version) || !JsonValue(json, "url", &r->url)) return false;
  JsonValue(json, "sha256", &r->sha256);
  if (JsonValue(json, "size", &size)) r->size = std::strtoull(size.c_str(), nullptr, 10);
  if (JsonValue(json, "notes", &r->notes)) r->notes = CleanNotes(r->notes);
  return !ParseVersion(r->version).empty() && r->url.compare(0, 8, "https://") == 0;
}

// GitHub API /releases/latest：tag_name、body，assets 里找 wubi-ime-setup-*.exe
inline bool ParseApiRelease(const std::string& json, ReleaseInfo* r) {
  std::string tag;
  if (!JsonValue(json, "tag_name", &tag)) return false;
  r->version = tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
  std::string body;
  if (JsonValue(json, "body", &body)) r->notes = CleanNotes(body);
  size_t pos = 0;
  std::string name;
  size_t end = 0;
  while (JsonValue(json, "name", &name, pos, std::string::npos, &end)) {
    if (name.compare(0, 15, "wubi-ime-setup-") == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0) {
      // 这个 asset 对象的范围：往回找 '{'，往后找下一个 asset 的 "url" 之前都算
      size_t obj = json.rfind('{', end);
      size_t next = json.find("\"browser_download_url\"", end);
      size_t stop = next == std::string::npos ? json.size() : json.find('}', next);
      if (stop == std::string::npos) stop = json.size();
      std::string size, digest;
      JsonValue(json, "browser_download_url", &r->url, obj, stop + 1);
      if (JsonValue(json, "size", &size, obj, stop + 1)) r->size = std::strtoull(size.c_str(), nullptr, 10);
      if (JsonValue(json, "digest", &digest, obj, stop + 1) && digest.compare(0, 7, "sha256:") == 0)
        r->sha256 = digest.substr(7);
      break;
    }
    pos = end;
  }
  return !ParseVersion(r->version).empty() && r->url.compare(0, 8, "https://") == 0;
}

}  // namespace wubi_update
