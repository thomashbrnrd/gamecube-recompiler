#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ppc {

// The user's disc image: raw (ISO, GCM, NKit's .iso) or RVZ, Dolphin's compressed format.
class Disc {
 public:
  Disc() = default;
  ~Disc();
  Disc(const Disc&) = delete;
  Disc& operator=(const Disc&) = delete;

  bool open(const std::string& path, std::string* error);
  // False past the end of the disc, or on a damaged image.
  bool read(uint64_t offset, void* out, uint64_t size) const;
  bool is_gamecube() const;

 private:
  struct Group {
    uint64_t offset;
    uint32_t size, packed;  // packed: size once decompressed when junk was left out of it, else 0
    bool compressed;
  };

  bool open_rvz(std::string* error);
  bool load_group(uint32_t index) const;

  int fd_ = -1;
  uint64_t size_ = 0;
  uint32_t chunk_ = 0;  // RVZ only: bytes of disc per group
  std::vector<uint8_t> header_;
  std::vector<Group> groups_;
  mutable std::vector<uint8_t> data_;  // of the group read last
  mutable uint32_t loaded_ = UINT32_MAX;
};

}  // namespace ppc
