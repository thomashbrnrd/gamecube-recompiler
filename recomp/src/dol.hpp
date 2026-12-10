#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ppc {

struct Section {
  bool is_text;
  int index;
  uint32_t address;
  uint32_t size;
  std::vector<uint8_t> bytes;

  bool contains(uint32_t addr) const { return addr >= address && addr - address < size; }
};

struct Dol {
  std::vector<Section> sections;
  uint32_t entry = 0;
  uint32_t bss_address = 0;
  uint32_t bss_size = 0;

  static std::optional<Dol> load(const std::string& path, std::string* error);
  // The main executable of a raw GameCube disc image (DOL offset at 0x420 of the disc header).
  static std::optional<Dol> load_from_disc(const std::string& path, std::string* error);
  static std::optional<Dol> parse(const std::vector<uint8_t>& data, std::string* error);

  const Section* section_at(uint32_t addr) const;
  bool is_text(uint32_t addr) const;
  // Big-endian word at a guest address; nullopt outside any loaded section.
  std::optional<uint32_t> read32(uint32_t addr) const;
};

}  // namespace ppc
