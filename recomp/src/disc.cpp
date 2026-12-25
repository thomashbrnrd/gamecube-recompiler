#include "disc.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zstd.h>

#include <algorithm>
#include <cstring>

namespace ppc {

namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint64_t be64(const uint8_t* p) { return uint64_t(be32(p)) << 32 | be32(p + 4); }

bool read_at(int fd, uint64_t offset, void* out, uint64_t size) { return pread(fd, out, size, off_t(offset)) == ssize_t(size); }

bool decompress(const std::vector<uint8_t>& in, std::vector<uint8_t>* out) {
  return ZSTD_decompress(out->data(), out->size(), in.data(), in.size()) == out->size();
}

constexpr uint32_t kHeader = 0x80;  // the disc's first bytes, kept in the RVZ header

}  // namespace

Disc::~Disc() {
  if (fd_ >= 0) close(fd_);
}

bool Disc::open(const std::string& path, std::string* error) {
  fd_ = ::open(path.c_str(), O_RDONLY);
  struct stat st;
  if (fd_ < 0 || fstat(fd_, &st) != 0) {
    *error = "cannot open " + path;
    return false;
  }
  size_ = uint64_t(st.st_size);
  char magic[4] = {};
  read_at(fd_, 0, magic, 4);
  return std::memcmp(magic, "RVZ\1", 4) || open_rvz(error);
}

// Layout: a file header (0x48 bytes), a disc header, then tables that say where each chunk of the disc is. GameCube
// discs have no partitions: one range of raw data covers everything after the disc's first 0x80 bytes.
bool Disc::open_rvz(std::string* error) {
  uint8_t h[0x48 + 0xDC];
  *error = "damaged RVZ image";
  if (!read_at(fd_, 0, h, sizeof h)) return false;
  const uint8_t* d = h + 0x48;
  if (be32(d + 4) != 5 || be32(d + 0x90) != 0 || be32(d + 0xB4) != 1) {
    *error = "only RVZ images of GameCube discs, compressed with Zstandard, are supported";
    return false;
  }
  const uint32_t count = be32(d + 0xC4);
  std::vector<uint8_t> packed(be32(d + 0xD0)), table(size_t(count) * 12);
  if (count > 1u << 20 || !read_at(fd_, be64(d + 0xC8), packed.data(), packed.size()) || !decompress(packed, &table)) return false;
  for (const uint8_t* g = table.data(); g < table.data() + table.size(); g += 12)
    groups_.push_back({uint64_t(be32(g)) * 4, be32(g + 4) & 0x7FFFFFFF, be32(g + 8), be32(g + 4) >> 31 != 0});
  chunk_ = be32(d + 0x0C);
  size_ = be64(h + 0x24);
  header_.assign(d + 0x10, d + 0x10 + kHeader);
  return chunk_ != 0 && size_ <= uint64_t(count) * chunk_;
}

bool Disc::load_group(uint32_t index) const {
  if (loaded_ == index) return true;
  loaded_ = UINT32_MAX;
  const Group& g = groups_[index];
  const uint32_t length = uint32_t(std::min<uint64_t>(chunk_, size_ - uint64_t(index) * chunk_));
  data_.assign(length, 0);
  if (g.size == 0) return loaded_ = index, true;  // all zeros
  std::vector<uint8_t> in(g.size);
  if (!read_at(fd_, g.offset, in.data(), in.size())) return false;
  if (g.compressed) {
    std::vector<uint8_t> out(g.packed ? g.packed : length);
    if (!decompress(in, &out)) return false;
    in = std::move(out);
  }
  if (!g.packed) {
    if (in.size() < length) return false;
    std::copy_n(in.begin(), length, data_.begin());
    return loaded_ = index, true;
  }
  // Runs of bytes, each after its length; the top bit marks junk that is only described by a 68-byte seed. Games never
  // read that padding: it stays zero.
  for (size_t from = 0, to = 0; from + 4 <= in.size() && to < length;) {
    const uint32_t word = be32(&in[from]), n = word & 0x7FFFFFFF;
    const bool junk = word >> 31;
    from += 4;
    if (n > length - to || (junk ? 68 : n) > in.size() - from) return false;
    if (!junk) std::memcpy(&data_[to], &in[from], n);
    from += junk ? 68 : n;
    to += n;
  }
  return loaded_ = index, true;
}

bool Disc::read(uint64_t offset, void* out, uint64_t size) const {
  if (fd_ < 0 || offset > size_ || size > size_ - offset) return false;
  if (!chunk_) return read_at(fd_, offset, out, size);
  for (auto* to = static_cast<uint8_t*>(out); size;) {
    const uint32_t in_chunk = uint32_t(offset % chunk_);
    uint64_t n = std::min<uint64_t>(size, chunk_ - in_chunk);
    if (offset < kHeader) {
      n = std::min<uint64_t>(n, kHeader - offset);
      std::memcpy(to, &header_[offset], n);
    } else {
      if (!load_group(uint32_t(offset / chunk_))) return false;
      std::memcpy(to, &data_[in_chunk], n);
    }
    to += n, offset += n, size -= n;
  }
  return true;
}

bool Disc::is_gamecube() const {
  uint8_t magic[4];
  return read(0x1C, magic, 4) && be32(magic) == 0xC2339F3D;
}

}  // namespace ppc
