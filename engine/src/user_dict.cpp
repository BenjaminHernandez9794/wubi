#include "wubi/user_dict.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace wubi {

namespace fs = std::filesystem;

namespace {

fs::path U8Path(const std::string& s) {
#if defined(__cpp_char8_t)
  return fs::path(std::u8string(s.begin(), s.end()));
#else
  return fs::u8path(s);
#endif
}

std::vector<std::string> SplitTabs(const std::string& line) {
  std::vector<std::string> out;
  size_t start = 0;
  for (;;) {
    size_t t = line.find('\t', start);
    out.push_back(line.substr(start, t == std::string::npos ? std::string::npos : t - start));
    if (t == std::string::npos) break;
    start = t + 1;
  }
  return out;
}

void Trim(std::string* s) {
  while (!s->empty() && (s->back() == '\r' || s->back() == '\n' || s->back() == ' ')) s->pop_back();
  size_t i = 0;
  while (i < s->size() && (*s)[i] == ' ') ++i;
  s->erase(0, i);
  if (s->size() >= 3 && static_cast<unsigned char>((*s)[0]) == 0xEF &&
      static_cast<unsigned char>((*s)[1]) == 0xBB && static_cast<unsigned char>((*s)[2]) == 0xBF)
    s->erase(0, 3);  // UTF-8 BOM
}

bool IsCode(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s)
    if (!(c >= 'a' && c <= 'z')) return false;
  return true;
}

void Merge(UserEntry* dst, const UserEntry& src) {
  if (dst->wubi.empty()) dst->wubi = src.wubi;
  if (dst->pinyin.empty()) dst->pinyin = src.pinyin;
  dst->count = std::max(dst->count, src.count);
}

}  // namespace

int64_t UserDict::FileStamp() const {
  if (path_.empty()) return -1;
  std::error_code ec;
  auto p = U8Path(path_);
  auto t = fs::last_write_time(p, ec);
  if (ec) return -1;
  auto sz = fs::file_size(p, ec);
  return static_cast<int64_t>(t.time_since_epoch().count()) ^ (static_cast<int64_t>(sz) << 40);
}

bool UserDict::ReadFile(const std::string& path, std::map<std::string, UserEntry>* out) {
  std::ifstream in(U8Path(path), std::ios::binary);
  if (!in) return false;
  std::string line;
  while (std::getline(in, line)) {
    Trim(&line);
    if (line.empty() || line[0] == '#') continue;
    auto cols = SplitTabs(line);
    UserEntry e;
    e.text = cols[0];
    if (e.text.empty()) continue;
    if (cols.size() > 1 && IsCode(cols[1])) e.wubi = cols[1];
    if (cols.size() > 2 && IsCode(cols[2])) e.pinyin = cols[2];
    if (cols.size() > 3) e.count = static_cast<uint32_t>(std::strtoul(cols[3].c_str(), nullptr, 10));
    auto it = out->find(e.text);
    if (it == out->end()) (*out)[e.text] = e;
    else Merge(&it->second, e);
  }
  return true;
}

bool UserDict::WriteFile(const std::string& path, const std::map<std::string, UserEntry>& m) const {
  std::error_code ec;
  fs::path p = U8Path(path);
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  fs::path tmp = p;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "# WubiIME user dict v1\n# 文字\t五笔编码\t拼音输入\t次数\n";
    for (const auto& [text, e] : m)
      out << e.text << '\t' << e.wubi << '\t' << e.pinyin << '\t' << e.count << '\n';
    if (!out) return false;
  }
  fs::rename(tmp, p, ec);
  if (ec) {
    fs::remove(p, ec);
    fs::rename(tmp, p, ec);
  }
  return !ec;
}

bool UserDict::Open(const std::string& path) {
  path_ = path;
  entries_.clear();
  dirty_ = false;
  pending_touches_ = 0;
  ReadFile(path_, &entries_);
  stamp_ = FileStamp();
  return true;
}

bool UserDict::ReloadIfChanged() {
  if (path_.empty()) return false;
  int64_t s = FileStamp();
  if (s == stamp_) return false;
  std::map<std::string, UserEntry> disk;
  ReadFile(path_, &disk);
  if (dirty_) {
    // 保留本进程未保存的改动
    for (const auto& [text, e] : entries_) {
      auto it = disk.find(text);
      if (it == disk.end()) disk[text] = e;
      else Merge(&it->second, e);
    }
  }
  entries_ = std::move(disk);
  stamp_ = s;
  return true;
}

bool UserDict::Save() {
  if (path_.empty()) {
    dirty_ = false;
    return true;
  }
  std::map<std::string, UserEntry> disk;
  ReadFile(path_, &disk);
  for (const auto& [text, e] : entries_) {
    auto it = disk.find(text);
    if (it == disk.end()) disk[text] = e;
    else Merge(&it->second, e);
  }
  bool ok = WriteFile(path_, disk);
  if (ok) {
    entries_ = std::move(disk);
    dirty_ = false;
    pending_touches_ = 0;
    stamp_ = FileStamp();
  }
  return ok;
}

bool UserDict::Learn(const std::string& text, const std::string& wubi, const std::string& pinyin) {
  if (text.empty() || (wubi.empty() && pinyin.empty())) return false;
  auto it = entries_.find(text);
  bool added = false;
  if (it == entries_.end()) {
    UserEntry e;
    e.text = text;
    e.wubi = wubi;
    e.pinyin = pinyin;
    e.count = 1;
    entries_[text] = e;
    added = true;
  } else {
    added = it->second.wubi.empty() && it->second.pinyin.empty();
    if (it->second.wubi.empty()) it->second.wubi = wubi;
    if (it->second.pinyin.empty()) it->second.pinyin = pinyin;
  }
  dirty_ = true;
  Save();
  return added;
}

void UserDict::Touch(const std::string& text) {
  if (text.empty()) return;
  auto& e = entries_[text];
  e.text = text;
  ++e.count;
  dirty_ = true;
  if (++pending_touches_ >= 10) Save();
}

bool UserDict::Remove(const std::string& text) {
  if (entries_.erase(text) == 0) return false;
  // 合并保存会把磁盘上的旧条目带回来，所以删除要直接改写文件
  if (!path_.empty()) {
    std::map<std::string, UserEntry> disk;
    ReadFile(path_, &disk);
    disk.erase(text);
    for (const auto& [t, e] : entries_) {
      auto it = disk.find(t);
      if (it == disk.end()) disk[t] = e;
      else Merge(&it->second, e);
    }
    if (WriteFile(path_, disk)) {
      entries_ = std::move(disk);
      stamp_ = FileStamp();
      dirty_ = false;
    }
  }
  return true;
}

void UserDict::Clear() {
  entries_.clear();
  dirty_ = false;
  if (!path_.empty()) {
    WriteFile(path_, entries_);
    stamp_ = FileStamp();
  }
}

uint32_t UserDict::Count(std::string_view text) const {
  auto it = entries_.find(std::string(text));
  return it == entries_.end() ? 0 : it->second.count;
}

const UserEntry* UserDict::Find(std::string_view text) const {
  auto it = entries_.find(std::string(text));
  return it == entries_.end() ? nullptr : &it->second;
}

std::vector<const UserEntry*> UserDict::ByWubi(std::string_view code) const {
  std::vector<const UserEntry*> out;
  for (const auto& [t, e] : entries_)
    if (!e.wubi.empty() && e.wubi == code) out.push_back(&e);
  std::stable_sort(out.begin(), out.end(), [](auto a, auto b) { return a->count > b->count; });
  return out;
}

std::vector<const UserEntry*> UserDict::ByPinyin(std::string_view key) const {
  std::vector<const UserEntry*> out;
  for (const auto& [t, e] : entries_)
    if (!e.pinyin.empty() && e.pinyin == key) out.push_back(&e);
  std::stable_sort(out.begin(), out.end(), [](auto a, auto b) { return a->count > b->count; });
  return out;
}

std::vector<const UserEntry*> UserDict::Words() const {
  std::vector<const UserEntry*> out;
  for (const auto& [t, e] : entries_)
    if (!e.wubi.empty() || !e.pinyin.empty()) out.push_back(&e);
  return out;
}

size_t UserDict::word_count() const { return Words().size(); }

size_t UserDict::Import(const std::string& path, std::vector<UserEntry>* out_needs_code) {
  std::ifstream in(U8Path(path), std::ios::binary);
  if (!in) return 0;
  size_t n = 0;
  std::string line;
  while (std::getline(in, line)) {
    Trim(&line);
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> cols;
    if (line.find('\t') != std::string::npos) {
      cols = SplitTabs(line);
    } else {
      std::istringstream ss(line);
      std::string w;
      while (ss >> w) cols.push_back(w);
    }
    if (cols.empty()) continue;
    UserEntry e;
    // 兼容“编码 文字”和“文字 编码”两种顺序
    if (cols.size() >= 2 && IsCode(cols[0]) && !IsCode(cols[1])) std::swap(cols[0], cols[1]);
    e.text = cols[0];
    if (cols.size() > 1 && IsCode(cols[1])) e.wubi = cols[1];
    if (cols.size() > 2 && IsCode(cols[2])) e.pinyin = cols[2];
    if (cols.size() > 3) e.count = static_cast<uint32_t>(std::strtoul(cols[3].c_str(), nullptr, 10));
    if (e.text.empty() || IsCode(e.text)) continue;
    if (e.wubi.empty() && e.pinyin.empty()) {
      if (out_needs_code) out_needs_code->push_back(e);
      continue;
    }
    auto it = entries_.find(e.text);
    if (it == entries_.end()) entries_[e.text] = e;
    else Merge(&it->second, e);
    ++n;
  }
  dirty_ = true;
  Save();
  return n;
}

bool UserDict::Export(const std::string& path) const {
  std::map<std::string, UserEntry> words;
  for (const auto& [t, e] : entries_)
    if (!e.wubi.empty() || !e.pinyin.empty()) words[t] = e;
  return WriteFile(path, words);
}

}  // namespace wubi
