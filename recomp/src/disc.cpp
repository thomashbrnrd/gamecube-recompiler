#include "disc.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <zstd.h>

#include <algorithm>
#include <cstring>

namespace ppc {

namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint64_t be64(const uint8_t* p) { return uint64_t(be32(p)) << 32 | be32(p + 4); }

#ifdef _WIN32
constexpr int kReadOnly = O_RDONLY | O_BINARY;
using Stat = struct _stat64;
int status(int fd, Stat* st) { return _fstat64(fd, st); }
bool read_at(int fd, uint64_t offset, void* out, uint64_t size) {
  OVERLAPPED at = {};
  at.Offset = DWORD(offset);
  at.OffsetHigh = DWORD(offset >> 32);
  DWORD done = 0;
  return ReadFile(HANDLE(_get_osfhandle(fd)), out, DWORD(size), &done, &at) && done == size;
}
#else
constexpr int kReadOnly = O_RDONLY;
using Stat = struct stat;
int status(int fd, Stat* st) { return fstat(fd, st); }
bool read_at(int fd, uint64_t offset, void* out, uint64_t size) { return pread(fd, out, size, off_t(offset)) == ssize_t(size); }
#endif

bool decompress(const std::vector<uint8_t>& in, std::vector<uint8_t>* out) {
  return ZSTD_decompress(out->data(), out->size(), in.data(), in.size()) == out->size();
}

constexpr uint32_t kWiiMagic = 0x5D1C9EA3;
constexpr uint32_t kHeader = 0x80;  // the disc's first bytes, kept in the RVZ header
constexpr uint32_t kSector = 0x8000, kSectorData = 0x7C00;  // Wii partitions: hashes, then data
constexpr uint32_t kHashGroup = 0x200000;
constexpr uint32_t kMaxExceptions = 0x10000;

}  // namespace

Disc::~Disc() {
  if (fd_ >= 0) close(fd_);
}

bool Disc::open(const std::string& path, std::string* error) {
  fd_ = ::open(path.c_str(), kReadOnly);
  Stat st;
  if (fd_ < 0 || status(fd_, &st) != 0) {
    *error = "cannot open " + path;
    return false;
  }
  size_ = uint64_t(st.st_size);
  uint8_t h[0x62] = {};
  read_at(fd_, 0, h, sizeof h);
  if (!std::memcmp(h, "RVZ\1", 4)) return open_rvz(error);
  if (be32(h + 0x18) != kWiiMagic) return true;
  if (!h[0x60] || !h[0x61]) {  // no hashes, not enciphered
    *error = "this Wii image is enciphered: convert it to RVZ with Dolphin";
    return false;
  }
  if (!find_game_partition(&partition_data_)) {
    *error = "damaged Wii image";
    return false;
  }
  partition_.push_back({0, size_ - partition_data_, 0, 0, false});
  return true;
}

// Layout: a file header (0x48 bytes), a disc header, then tables that say where each chunk of the disc is. Raw data covers
// what lies outside Wii partitions: on GameCube discs, everything after the disc's first 0x80 bytes.
bool Disc::open_rvz(std::string* error) {
  uint8_t h[0x48 + 0xDC];
  *error = "damaged RVZ image";
  if (!read_at(fd_, 0, h, sizeof h)) return false;
  const uint8_t* d = h + 0x48;
  if (be32(d + 4) != 5) {
    *error = "only RVZ images compressed with Zstandard are supported";
    return false;
  }
  const uint32_t part_count = be32(d + 0x90), part_size = be32(d + 0x94), raw_count = be32(d + 0xB4), count = be32(d + 0xC4);
  if (count > 1u << 20 || raw_count > 1u << 10 || part_count > 1u << 10 || part_size > 1u << 10) return false;
  auto read_table = [&](const uint8_t* offset, uint32_t packed_size, std::vector<uint8_t>* out) {
    std::vector<uint8_t> packed(packed_size);
    return read_at(fd_, be64(offset), packed.data(), packed.size()) && decompress(packed, out);
  };
  std::vector<uint8_t> parts(size_t(part_count) * part_size), raw(size_t(raw_count) * 24), table(size_t(count) * 12);
  if (!read_at(fd_, be64(d + 0x98), parts.data(), parts.size()) || !read_table(d + 0xB8, be32(d + 0xC0), &raw) ||
      !read_table(d + 0xC8, be32(d + 0xD0), &table))
    return false;
  for (const uint8_t* g = table.data(); g < table.data() + table.size(); g += 12)
    groups_.push_back({uint64_t(be32(g)) * 4, be32(g + 4) & 0x7FFFFFFF, be32(g + 8), be32(g + 4) >> 31 != 0});
  const uint32_t chunk = be32(d + 0x0C);
  if (chunk < kSector || chunk % kSector) return false;
  for (const uint8_t* r = raw.data(); r < raw.data() + raw.size(); r += 24) {
    const uint64_t start = be64(r) / kSector * kSector;  // groups start with a sector, whose first bytes may be elsewhere
    disc_.push_back({start, be64(r) + be64(r + 8) - start, be32(r + 16), chunk, false});
  }
  chunk_ = chunk;
  size_ = be64(h + 0x24);
  header_.assign(d + 0x10, d + 0x10 + kHeader);
  return be32(d) == 1 || map_game_partition(parts, part_size);
}

// The disc's table of partitions: four lists, each a count and where its entries (offset and type) are, all offsets
// divided by four. The game is type 0. Gives where its data starts on the disc.
bool Disc::find_game_partition(uint64_t* data) {
  uint8_t lists[32], entry[8], header[4];
  if (!read_disc(0x40000, lists, sizeof lists)) return false;
  for (const uint8_t* list = lists; list < lists + sizeof lists; list += 8)
    for (uint32_t i = 0; i < std::min(be32(list), 16u); ++i) {
      if (!read_disc((uint64_t(be32(list + 4)) << 2) + 8 * i, entry, sizeof entry)) return false;
      if (be32(entry + 4) != 0) continue;
      partition_offset_ = uint64_t(be32(entry)) << 2;
      if (!read_disc(partition_offset_ + 0x2B8, header, sizeof header)) return false;
      *data = partition_offset_ + (uint64_t(be32(header)) << 2);
      return true;
    }
  return false;
}

bool Disc::map_game_partition(const std::vector<uint8_t>& parts, uint32_t part_size) {
  uint64_t data;
  if (part_size < 48 || !find_game_partition(&data)) return false;
  const uint64_t first = data / kSector;
  for (const uint8_t* p = parts.data(); p < parts.data() + parts.size(); p += part_size) {
    if (be32(p + 16) != first) continue;
    for (const uint8_t* r : {p + 16, p + 32})  // after its key: first sector, sectors, first group
      partition_.push_back({(be32(r) - first) * kSectorData, uint64_t(be32(r + 4)) * kSectorData, be32(r + 8),
                            chunk_ / kSector * kSectorData, true});
    return true;
  }
  return false;
}

bool Disc::load_group(const Range& range, uint32_t index) const {
  const uint32_t number = range.group + index;
  if (loaded_ == number) return true;
  if (number >= groups_.size()) return false;
  loaded_ = UINT32_MAX;
  const Group& g = groups_[number];
  const uint32_t length = uint32_t(std::min<uint64_t>(range.chunk, range.size - uint64_t(index) * range.chunk));
  data_.assign(length, 0);
  if (g.size == 0) return loaded_ = number, true;  // all zeros
  std::vector<uint8_t> in(g.size);
  if (!read_at(fd_, g.offset, in.data(), in.size())) return false;
  if (g.compressed) {
    std::vector<uint8_t> out(range.chunk + kMaxExceptions);
    const size_t size = ZSTD_decompress(out.data(), out.size(), in.data(), in.size());
    if (ZSTD_isError(size)) return false;
    out.resize(size);
    in = std::move(out);
  }
  if (range.hashed) {  // one list of corrections per 2 MiB of disc: a count, then 22 bytes each
    size_t skip = 0;
    for (uint32_t i = 0; i < std::max(chunk_ / kHashGroup, 1u); ++i) {
      if (skip + 2 > in.size()) return false;
      skip += 2 + 22 * size_t(in[skip] << 8 | in[skip + 1]);
    }
    if (!g.compressed) skip = (skip + 3) & ~size_t(3);
    if (skip > in.size()) return false;
    in.erase(in.begin(), in.begin() + ptrdiff_t(skip));
  }
  if (!g.packed) {
    if (in.size() < length) return false;
    std::copy_n(in.begin(), length, data_.begin());
    return loaded_ = number, true;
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
  return loaded_ = number, true;
}

bool Disc::read(const std::vector<Range>& ranges, uint64_t offset, void* out, uint64_t size) const {
  if (fd_ < 0) return false;
  if (!chunk_) {
    if (&ranges == &partition_) offset += partition_data_;
    return offset <= size_ && size <= size_ - offset && read_at(fd_, offset, out, size);
  }
  for (auto* to = static_cast<uint8_t*>(out); size;) {
    uint64_t n;
    if (&ranges == &disc_ && offset < kHeader) {
      n = std::min<uint64_t>(size, kHeader - offset);
      std::memcpy(to, &header_[offset], n);
    } else {
      const auto range = std::find_if(ranges.begin(), ranges.end(), [&](const Range& r) { return offset - r.start < r.size; });
      if (range == ranges.end()) return false;
      const uint64_t at = offset - range->start;
      if (!load_group(*range, uint32_t(at / range->chunk))) return false;
      n = std::min<uint64_t>(size, data_.size() - at % range->chunk);
      std::memcpy(to, &data_[at % range->chunk], n);
    }
    to += n, offset += n, size -= n;
  }
  return true;
}

bool Disc::is_gamecube() const {
  uint8_t magic[4];
  return read_disc(0x1C, magic, 4) && be32(magic) == 0xC2339F3D;
}

// Entries of 12 bytes: a flag for directories and where the name is, then offset and size, or for a directory its
// parent and the entry after its last one.
std::vector<Disc::File> Disc::files() const {
  uint8_t place[8];
  if (!read(0x424, place, sizeof place)) return {};
  std::vector<uint8_t> fst(std::min<uint64_t>(offset(be32(place + 4)), 32u << 20));
  if (fst.size() < 12 || !read(offset(be32(place)), fst.data(), fst.size())) return {};
  fst.push_back(0);
  const uint32_t count = be32(&fst[8]);
  if (count > fst.size() / 12) return {};
  std::vector<File> out;
  std::vector<std::pair<uint32_t, size_t>> open_dirs;  // where each ends, and the length of the path before it
  std::string dir;
  for (uint32_t i = 1; i < count; ++i) {
    while (!open_dirs.empty() && open_dirs.back().first <= i) {
      dir.resize(open_dirs.back().second);
      open_dirs.pop_back();
    }
    const uint8_t* e = &fst[12 * i];
    const uint64_t name_at = 12ull * count + (be32(e) & 0xFFFFFF);
    if (name_at >= fst.size()) return {};
    const std::string name = reinterpret_cast<const char*>(&fst[name_at]);
    if (e[0]) {
      open_dirs.push_back({be32(e + 8), dir.size()});
      dir += name + "/";
    } else {
      out.push_back({dir + name, offset(be32(e + 4)), be32(e + 8)});
    }
  }
  return out;
}

}  // namespace ppc
