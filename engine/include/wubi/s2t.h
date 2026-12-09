// 简入繁出：用 OpenCC 词典（data/s2t.bin）把简体文字转成繁体。词组优先（正向最长匹配），查不到的字原样输出。
#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace wubi {

class MappedFile;

class S2T {
 public:
  S2T();
  ~S2T();
  bool Load(const std::string& utf8_path, std::string* error);
  bool loaded() const { return count_ != 0; }
  std::string Convert(const std::string& utf8) const;

 private:
  bool Find(const char* key, size_t len, std::string* value) const;
  std::unique_ptr<MappedFile> file_;
  const uint8_t* recs_ = nullptr;
  const char* pool_ = nullptr;
  uint32_t count_ = 0;
  uint32_t max_chars_ = 0;
  uint32_t pool_size_ = 0;
};

}  // namespace wubi
