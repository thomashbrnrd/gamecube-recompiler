#include "dol.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace ppc {

namespace {

uint32_t be32(const std::vector<uint8_t>& d, size_t off) {
  return (uint32_t(d[off]) << 24) | (uint32_t(d[off + 1]) << 16) | (uint32_t(d[off + 2]) << 8) |
         uint32_t(d[off + 3]);
}

}  // namespace

std::optional<Dol> Dol::load(const std::string& path, std::string* error) {
  Disc disc;
  if (!disc.open(path, error)) return std::nullopt;
  if (disc.is_gamecube() || disc.is_wii()) return load(disc, error);
  std::ifstream in(path, std::ios::binary);
  return parse({std::istreambuf_iterator<char>(in), {}}, error);
}

std::optional<Dol> Dol::load(const Disc& disc, std::string* error) {
  std::vector<uint8_t> offset(4), dol(0x100);
  if (!disc.read(0x420, offset.data(), 4) || !disc.read(disc.offset(be32(offset, 0)), dol.data(), dol.size())) {
    *error = "no executable at the offset the disc header gives";
    return std::nullopt;
  }
  uint32_t end = 0x100;  // the DOL ends with its furthest section
  for (int i = 0; i < 18; ++i) end = std::max(end, be32(dol, i * 4) + be32(dol, 0x90 + i * 4));
  if (end <= 64u << 20) dol.resize(end);
  if (end > 64u << 20 || !disc.read(disc.offset(be32(offset, 0)), dol.data(), end)) {
    *error = "cannot read the executable from the disc";
    return std::nullopt;
  }
  return parse(dol, error);
}

std::optional<Dol> Dol::parse(const std::vector<uint8_t>& data, std::string* error) {
  if (data.size() < 0x100) {
    *error = "file too small for a DOL header";
    return std::nullopt;
  }

  Dol dol;
  for (int i = 0; i < 18; ++i) {
    const uint32_t offset = be32(data, 0x00 + i * 4);
    const uint32_t address = be32(data, 0x48 + i * 4);
    const uint32_t size = be32(data, 0x90 + i * 4);
    if (size == 0) continue;
    if (size_t(offset) + size > data.size()) {
      *error = "section " + std::to_string(i) + " extends past end of file";
      return std::nullopt;
    }
    Section s{i < 7, i < 7 ? i : i - 7, address, size,
              std::vector<uint8_t>(data.begin() + offset, data.begin() + offset + size)};
    dol.sections.push_back(std::move(s));
  }
  dol.bss_address = be32(data, 0xD8);
  dol.bss_size = be32(data, 0xDC);
  dol.entry = be32(data, 0xE0);
  return dol;
}

// A module: a header, sections whose offsets are from its start (bit 0: code), and for each module it refers to, a list of
// relocations: distance from the previous one, type, target section and offset. Module 0 is the DOL, by address.
bool Dol::add_module(const Disc& disc, const std::string& where, std::string* error) {
  const size_t at = where.rfind('@'), comma = where.rfind(',');
  *error = "cannot read module " + where;
  if (at == std::string::npos || comma == std::string::npos || comma < at) return false;
  const uint32_t base = uint32_t(std::strtoul(where.c_str() + at + 1, nullptr, 16));
  const uint32_t bss = uint32_t(std::strtoul(where.c_str() + comma + 1, nullptr, 16));
  std::vector<uint8_t> d;
  for (const auto& f : disc.files())
    if (f.path == where.substr(0, at)) {
      d.resize(f.size);
      if (!disc.read(f.offset, d.data(), d.size())) return false;
    }
  if (d.size() < 0x48) return false;
  const uint32_t id = be32(d, 0), count = be32(d, 0x0C), table = be32(d, 0x10), imports = be32(d, 0x28), imports_size = be32(d, 0x2C);
  if (table + 8ull * count > d.size() || imports + uint64_t(imports_size) > d.size()) return false;
  auto address = [&](uint32_t section) {
    const uint32_t offset = section < count ? be32(d, table + 8 * section) & ~1u : 0;
    return offset ? base + offset : bss;
  };
  enum : uint8_t { kAddr32 = 1, kAddr24, kAddr16, kLow, kHigh, kHighAdjusted, kAddr14, kRel24 = 10, kRel14, kNone = 201, kSection, kEnd = 203 };
  for (uint32_t i = imports; i < imports + imports_size; i += 8) {
    const uint32_t module = be32(d, i);
    const bool known = module == 0 || module == id;
    bool text = false;
    uint32_t place = 0;
    for (uint32_t r = be32(d, i + 4); r + 8 <= d.size(); r += 8) {
      const uint8_t type = d[r + 2];
      if (type == kEnd) break;
      if (type == kSection) {
        place = be32(d, table + 8 * d[r + 3]);
        text = place & 1;
        place &= ~1u;
        continue;
      }
      place += uint32_t(d[r]) << 8 | d[r + 1];
      if (place + 4 > d.size()) return false;
      if (!known) {  // linked at run time: an invalid word leaves that instruction to the interpreter, which reads RAM
        if (text && type != kNone) std::fill_n(d.begin() + (place & ~3u), 4, uint8_t(0));
        continue;
      }
      const uint32_t target = be32(d, r + 4) + (module ? address(d[r + 3]) : 0);
      auto put = [&](uint32_t mask, uint32_t value) {
        const uint32_t word = (be32(d, place) & ~mask) | (value & mask);
        for (int b = 0; b < 4; ++b) d[place + b] = uint8_t(word >> (24 - 8 * b));
      };
      switch (type) {
        case kAddr32: put(0xFFFFFFFF, target); break;
        case kAddr24: put(0x03FFFFFC, target); break;
        case kAddr16: case kLow: put(0xFFFF0000, target << 16); break;
        case kHigh: put(0xFFFF0000, target); break;
        case kHighAdjusted: put(0xFFFF0000, target + 0x8000); break;
        case kRel24: put(0x03FFFFFC, target - (base + place)); break;
        case kAddr14: put(0x0000FFFC, target); break;
        case kRel14: put(0x0000FFFC, target - (base + place)); break;
        default: break;  // kNone, or a mark
      }
    }
  }
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t offset = be32(d, table + 8 * i), start = offset & ~1u, size = be32(d, table + 8 * i + 4);
    if (!start || !size) continue;
    if (start + uint64_t(size) > d.size()) return false;
    sections.push_back({(offset & 1) != 0, int(i), base + start, size, {d.begin() + start, d.begin() + start + size}});
  }
  return true;
}

const Section* Dol::section_at(uint32_t addr) const {
  for (const auto& s : sections)
    if (s.contains(addr)) return &s;
  return nullptr;
}

bool Dol::is_text(uint32_t addr) const {
  const Section* s = section_at(addr);
  return s && s->is_text;
}

std::optional<uint32_t> Dol::read32(uint32_t addr) const {
  const Section* s = section_at(addr);
  if (!s || addr - s->address + 4 > s->size) return std::nullopt;
  return be32(s->bytes, addr - s->address);
}

}  // namespace ppc
