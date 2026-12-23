// 只读二进制词典：内存映射加载，按 key 二分查找。
// 文件格式由 data/compile_dict.py 生成。
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wubi {

enum class DictKind : uint32_t { Wubi = 1, Pinyin = 2 };

// 字符集等级：0 = GB2312, 1 = GBK, 2 = 超出 GBK（扩展区等）
enum class Charset : uint8_t { Gb2312 = 0, Gbk = 1, All = 2 };

class MappedFile;

class Dict {
 public:
  Dict();
  ~Dict();
  Dict(const Dict&) = delete;
  Dict& operator=(const Dict&) = delete;

  bool Load(const std::string& path, std::string* error);
  bool loaded() const { return data_ != nullptr; }
  DictKind kind() const { return kind_; }

  uint32_t size() const { return count_; }
  std::string_view Key(uint32_t i) const;
  std::string_view Text(uint32_t i) const;
  std::string_view Aux(uint32_t i) const;   // 拼音：全拼（空格分隔）
  uint32_t Weight(uint32_t i) const;
  bool IsExtra(uint32_t i) const;  // 自动补充的词（排在码表原条目之后）
  // 整句里每个词的固定代价（文件头 reserved[0]/100）；0 表示词库没指定
  double WordCost() const { return word_cost_; }
  Charset CharsetOf(uint32_t i) const;

  // key 完全相等的记录区间 [first, second)
  std::pair<uint32_t, uint32_t> EqualRange(std::string_view key) const;
  // key 以 prefix 开头的记录区间 [first, second)
  std::pair<uint32_t, uint32_t> PrefixRange(std::string_view prefix) const;

  // 五笔反查：返回该字/词最长编码所在记录号，找不到返回 -1
  int64_t ReverseFind(std::string_view text) const;

  // 拼音音节表（仅拼音词典）
  const std::vector<std::string>& Syllables() const { return syllables_; }

 struct RawRecord;  // 文件中的定长记录，定义见 dict.cpp

 private:
  const RawRecord* Rec(uint32_t i) const;
  std::string_view Str(uint32_t off, uint32_t len) const;

  std::unique_ptr<MappedFile> file_;
  const uint8_t* data_ = nullptr;
  size_t data_size_ = 0;
  DictKind kind_ = DictKind::Wubi;
  uint32_t count_ = 0;
  uint32_t rec_offset_ = 0;
  uint32_t str_offset_ = 0;
  uint32_t str_size_ = 0;
  uint32_t rev_count_ = 0;
  uint32_t rev_offset_ = 0;
  double word_cost_ = 0;
  std::vector<std::string> syllables_;
};

}  // namespace wubi
