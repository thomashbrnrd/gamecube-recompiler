#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ppc {

// The user's disc image: raw (ISO, GCM, NKit's .iso) or RVZ, Dolphin's compressed format. Wii discs only as RVZ
// or NKit, which hold their partitions deciphered: a plain raw image would take the console's key.
class Disc {
 public:
  Disc() = default;
  ~Disc();
  Disc(const Disc&) = delete;
  Disc& operator=(const Disc&) = delete;

  bool open(const std::string& path, std::string* error);
  // What the game sees: the whole disc on GameCube, the deciphered data of the game's partition on Wii. False past the
  // end, or on a damaged image.
  bool read(uint64_t offset, void* out, uint64_t size) const { return read(is_wii() ? partition_ : disc_, offset, out, size); }
  // The disc itself: on Wii, its table of partitions and their headers.
  bool read_disc(uint64_t offset, void* out, uint64_t size) const { return read(disc_, offset, out, size); }
  // The game's files, from its file system table.
  struct File {
    std::string path;
    uint64_t offset;
    uint32_t size;
  };
  std::vector<File> files() const;
  bool is_gamecube() const;
  bool is_wii() const { return !partition_.empty(); }
  // Offsets inside the game's file system: Wii headers store them divided by four.
  uint64_t offset(uint32_t stored) const { return is_wii() ? uint64_t(stored) << 2 : stored; }
  uint64_t partition_offset() const { return partition_offset_; }

 private:
  struct Group {
    uint64_t offset;
    uint32_t size, packed;  // packed: size once decompressed when junk was left out of it, else 0
    bool compressed;
  };

  // Consecutive groups, `chunk` bytes each, that hold [start, start + size).
  struct Range {
    uint64_t start, size;
    uint32_t group, chunk;
    bool hashed;  // Wii partition data: corrections to its hashes come first
  };

  bool open_rvz(std::string* error);
  bool find_game_partition(uint64_t* data);
  bool map_game_partition(const std::vector<uint8_t>& parts, uint32_t part_size);
  bool read(const std::vector<Range>& ranges, uint64_t offset, void* out, uint64_t size) const;
  bool load_group(const Range& range, uint32_t index) const;

  int fd_ = -1;
  uint64_t size_ = 0;
  uint32_t chunk_ = 0;  // RVZ only: bytes of disc per group
  uint64_t partition_offset_ = 0;
  uint64_t partition_data_ = 0;  // NKit only: where it is in the image, in one piece
  std::vector<Range> disc_, partition_;  // RVZ only, but for the size of an NKit partition
  std::vector<uint8_t> header_;
  std::vector<Group> groups_;
  mutable std::vector<uint8_t> data_;  // of the group read last
  mutable uint32_t loaded_ = UINT32_MAX;
};

}  // namespace ppc
