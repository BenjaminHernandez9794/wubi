// 用户词库：自动造词、手动造词、使用频率。存成 UTF-8 文本，多个进程共享同一文件。
//
// 文件格式（每行一条，Tab 分隔）：
//   # WubiIME user dict v1
//   文字<TAB>五笔编码<TAB>拼音输入<TAB>次数
// 五笔编码/拼音输入可以为空：两者都空的行只记录使用次数（调频用）。
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace wubi {

struct UserEntry {
  std::string text;
  std::string wubi;     // 五笔编码（造词得到），空 = 不是五笔用户词
  std::string pinyin;   // 拼音输入串（去掉分隔符），空 = 不是拼音用户词
  uint32_t count = 0;   // 上屏次数
};

class UserDict {
 public:
  // path 为 UTF-8；文件不存在时视为空词库
  bool Open(const std::string& path);
  const std::string& path() const { return path_; }
  bool Save();                       // 与磁盘上的内容合并后写回
  bool ReloadIfChanged();            // 其他进程改过文件时重新读取
  void Flush() { if (dirty_) Save(); }

  // 造词：新增或补全一条（已存在则只补全编码），返回是否新增
  bool Learn(const std::string& text, const std::string& wubi, const std::string& pinyin);
  void Touch(const std::string& text);   // 记一次使用
  bool Remove(const std::string& text);
  void Clear();

  uint32_t Count(std::string_view text) const;
  const UserEntry* Find(std::string_view text) const;
  std::vector<const UserEntry*> ByWubi(std::string_view code) const;
  std::vector<const UserEntry*> ByPinyin(std::string_view key) const;
  // 只含有编码的条目（不含只记次数的），按文字排序
  std::vector<const UserEntry*> Words() const;
  size_t word_count() const;

  // 导入：每行“文字<TAB或空格>编码”或本文件格式；编码为空时由调用方补全。返回导入条数
  size_t Import(const std::string& path, std::vector<UserEntry>* out_needs_code = nullptr);
  bool Export(const std::string& path) const;

  // 纯内存使用（测试）
  void OpenInMemory() { path_.clear(); entries_.clear(); }

 private:
  static bool ReadFile(const std::string& path, std::map<std::string, UserEntry>* out);
  bool WriteFile(const std::string& path, const std::map<std::string, UserEntry>& m) const;
  int64_t FileStamp() const;

  std::string path_;
  std::map<std::string, UserEntry> entries_;   // 以文字为键
  int64_t stamp_ = -1;
  bool dirty_ = false;
  int pending_touches_ = 0;
};

}  // namespace wubi
