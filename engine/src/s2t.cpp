#include "wubi/s2t.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include "mapped_file.h"

namespace wubi {

namespace {
uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint16_t U16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
constexpr size_t kHeader = 24, kRecord = 16;

size_t Utf8Len(unsigned char c) {
  if (c < 0x80) return 1;
  if ((c >> 5) == 0x6) return 2;
  if ((c >> 4) == 0xE) return 3;
  if ((c >> 3) == 0x1E) return 4;
  return 1;
}
}  // namespace

S2T::S2T() = default;
S2T::~S2T() = default;

bool S2T::Load(const std::string& path, std::string* error) {
  auto f = std::make_unique<MappedFile>();
  if (!f->Open(path)) {
    if (error) *error = "cannot open " + path;
    return false;
  }
  const uint8_t* d = f->data();
  size_t n = f->size();
  if (n < kHeader || std::memcmp(d, "WBS2", 4) != 0 || U32(d + 4) != 1) {
    if (error) *error = "bad s2t file " + path;
    return false;
  }
  uint32_t count = U32(d + 8), max_chars = U32(d + 12), str_off = U32(d + 16), str_size = U32(d + 20);
  if (kHeader + static_cast<size_t>(count) * kRecord > str_off || static_cast<size_t>(str_off) + str_size > n) {
    if (error) *error = "corrupt s2t file " + path;
    return false;
  }
  recs_ = d + kHeader;
  pool_ = reinterpret_cast<const char*>(d + str_off);
  pool_size_ = str_size;
  max_chars_ = max_chars;
  count_ = count;
  file_ = std::move(f);
  return true;
}

bool S2T::Find(const char* key, size_t len, std::string* value) const {
  size_t lo = 0, hi = count_;
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    const uint8_t* r = recs_ + mid * kRecord;
    uint32_t ko = U32(r);
    uint16_t kl = U16(r + 8);
    if (static_cast<size_t>(ko) + kl > pool_size_) return false;
    int c = std::memcmp(pool_ + ko, key, kl < len ? kl : len);
    if (c == 0) c = kl < len ? -1 : (kl > len ? 1 : 0);
    if (c == 0) {
      uint32_t vo = U32(r + 4);
      uint16_t vl = U16(r + 10);
      if (static_cast<size_t>(vo) + vl > pool_size_) return false;
      value->assign(pool_ + vo, vl);
      return true;
    }
    if (c < 0) lo = mid + 1; else hi = mid;
  }
  return false;
}

std::string S2T::Convert(const std::string& s) const {
  if (!count_ || s.empty()) return s;
  std::string out;
  out.reserve(s.size() + 8);
  size_t i = 0;
  std::vector<size_t> ends;  // 从 i 起每个字的结束位置
  std::string v;
  while (i < s.size()) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) { out += s[i++]; continue; }
    ends.clear();
    for (size_t p = i; p < s.size() && ends.size() < max_chars_;) {
      unsigned char b = static_cast<unsigned char>(s[p]);
      if (b < 0x80) break;
      p += Utf8Len(b);
      if (p > s.size()) break;
      ends.push_back(p);
    }
    bool hit = false;
    for (size_t k = ends.size(); k > 0; --k) {
      if (Find(s.data() + i, ends[k - 1] - i, &v)) {
        out += v;
        i = ends[k - 1];
        hit = true;
        break;
      }
    }
    if (!hit) {
      size_t len = ends.empty() ? 1 : ends[0] - i;
      out.append(s, i, len);
      i += len;
    }
  }
  return out;
}

}  // namespace wubi
