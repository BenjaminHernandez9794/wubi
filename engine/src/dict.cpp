#include "wubi/dict.h"

#include <algorithm>
#include <cstring>

#include "mapped_file.h"

namespace wubi {

namespace {

#pragma pack(push, 1)
struct FileHeader {
  char magic[4];
  uint32_t version;
  uint32_t kind;
  uint32_t rec_count;
  uint32_t rec_offset;
  uint32_t str_offset;
  uint32_t str_size;
  uint32_t rev_count;
  uint32_t rev_offset;
  uint32_t syl_offset;
  uint32_t syl_size;
  uint32_t reserved[5];
};
#pragma pack(pop)
static_assert(sizeof(FileHeader) == 64, "header size");

constexpr uint32_t kVersion = 1;

uint32_t ReadU32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return v;
}

}  // namespace

#pragma pack(push, 1)
struct Dict::RawRecord {
  uint32_t key_off;
  uint32_t text_off;
  uint32_t aux_off;
  uint32_t weight;
  uint16_t text_len;
  uint8_t key_len;
  uint8_t aux_len;
  uint8_t charset;
  uint8_t flags;  // bit0：自动补充的词（五笔：从拼音词库生成编码）
  uint8_t pad[2];
};
#pragma pack(pop)
static_assert(sizeof(Dict::RawRecord) == 24, "record size");

Dict::Dict() = default;
Dict::~Dict() = default;

bool Dict::Load(const std::string& path, std::string* error) {
  auto file = std::make_unique<MappedFile>();
  if (!file->Open(path)) {
    if (error) *error = "cannot open " + path;
    return false;
  }
  const uint8_t* d = file->data();
  size_t n = file->size();
  if (n < sizeof(FileHeader)) {
    if (error) *error = "file too small: " + path;
    return false;
  }
  FileHeader h;
  std::memcpy(&h, d, sizeof(h));
  if (std::memcmp(h.magic, "WBIM", 4) != 0 || h.version != kVersion) {
    if (error) *error = "bad magic/version: " + path;
    return false;
  }
  auto in_range = [n](uint64_t off, uint64_t len) { return off + len <= n; };
  if (!in_range(h.rec_offset, uint64_t(h.rec_count) * sizeof(RawRecord)) ||
      !in_range(h.str_offset, h.str_size) ||
      !in_range(h.rev_offset, uint64_t(h.rev_count) * 4) ||
      !in_range(h.syl_offset, h.syl_size)) {
    if (error) *error = "corrupt sections: " + path;
    return false;
  }

  file_ = std::move(file);
  data_ = d;
  data_size_ = n;
  kind_ = static_cast<DictKind>(h.kind);
  count_ = h.rec_count;
  rec_offset_ = h.rec_offset;
  str_offset_ = h.str_offset;
  str_size_ = h.str_size;
  rev_count_ = h.rev_count;
  rev_offset_ = h.rev_offset;
  word_cost_ = h.reserved[0] / 100.0;  // 0 = 用引擎默认值

  syllables_.clear();
  std::string_view syl(reinterpret_cast<const char*>(d + h.syl_offset), h.syl_size);
  size_t start = 0;
  while (start < syl.size()) {
    size_t end = syl.find('\n', start);
    if (end == std::string_view::npos) end = syl.size();
    if (end > start) syllables_.emplace_back(syl.substr(start, end - start));
    start = end + 1;
  }
  return true;
}

const Dict::RawRecord* Dict::Rec(uint32_t i) const {
  return reinterpret_cast<const RawRecord*>(data_ + rec_offset_) + i;
}

std::string_view Dict::Str(uint32_t off, uint32_t len) const {
  if (len == 0 || uint64_t(off) + len > str_size_) return {};
  return std::string_view(reinterpret_cast<const char*>(data_ + str_offset_ + off), len);
}

std::string_view Dict::Key(uint32_t i) const {
  const RawRecord* r = Rec(i);
  return Str(r->key_off, r->key_len);
}
std::string_view Dict::Text(uint32_t i) const {
  const RawRecord* r = Rec(i);
  return Str(r->text_off, r->text_len);
}
std::string_view Dict::Aux(uint32_t i) const {
  const RawRecord* r = Rec(i);
  return Str(r->aux_off, r->aux_len);
}
uint32_t Dict::Weight(uint32_t i) const { return Rec(i)->weight; }
bool Dict::IsExtra(uint32_t i) const { return (Rec(i)->flags & 1) != 0; }
Charset Dict::CharsetOf(uint32_t i) const { return static_cast<Charset>(Rec(i)->charset); }

std::pair<uint32_t, uint32_t> Dict::EqualRange(std::string_view key) const {
  uint32_t lo = 0, hi = count_;
  while (lo < hi) {  // lower_bound
    uint32_t mid = lo + (hi - lo) / 2;
    if (Key(mid) < key) lo = mid + 1; else hi = mid;
  }
  uint32_t first = lo;
  hi = count_;
  while (lo < hi) {  // upper_bound
    uint32_t mid = lo + (hi - lo) / 2;
    if (Key(mid) <= key) lo = mid + 1; else hi = mid;
  }
  return {first, lo};
}

std::pair<uint32_t, uint32_t> Dict::PrefixRange(std::string_view prefix) const {
  uint32_t lo = 0, hi = count_;
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2;
    if (Key(mid) < prefix) lo = mid + 1; else hi = mid;
  }
  uint32_t first = lo;
  hi = count_;
  while (lo < hi) {  // 第一个 key.substr(0, n) > prefix 的位置
    uint32_t mid = lo + (hi - lo) / 2;
    if (Key(mid).substr(0, prefix.size()) <= prefix) lo = mid + 1; else hi = mid;
  }
  return {first, lo};
}

int64_t Dict::ReverseFind(std::string_view text) const {
  if (rev_count_ == 0) return -1;
  const uint8_t* base = data_ + rev_offset_;
  uint32_t lo = 0, hi = rev_count_;
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2;
    uint32_t rec = ReadU32(base + mid * 4);
    if (Text(rec) < text) lo = mid + 1; else hi = mid;
  }
  if (lo < rev_count_) {
    uint32_t rec = ReadU32(base + lo * 4);
    if (rec < count_ && Text(rec) == text) return rec;
  }
  return -1;
}

}  // namespace wubi
