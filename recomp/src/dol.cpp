#include "dol.hpp"

#include <algorithm>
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
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    *error = "cannot open " + path;
    return std::nullopt;
  }
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return parse(data, error);
}

std::optional<Dol> Dol::load_from_disc(const std::string& path, std::string* error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    *error = "cannot open " + path;
    return std::nullopt;
  }
  std::vector<uint8_t> header(0x430);
  if (!in.read(reinterpret_cast<char*>(header.data()), std::streamsize(header.size()))) {
    *error = path + " is too small for a disc image";
    return std::nullopt;
  }
  const uint32_t offset = be32(header, 0x420);
  std::vector<uint8_t> dol(0x100);
  in.seekg(offset);
  if (!in.read(reinterpret_cast<char*>(dol.data()), std::streamsize(dol.size()))) {
    *error = "no executable at the offset the disc header gives";
    return std::nullopt;
  }
  uint32_t end = 0x100;  // the DOL ends with its furthest section
  for (int i = 0; i < 18; ++i) end = std::max(end, be32(dol, i * 4) + be32(dol, 0x90 + i * 4));
  dol.resize(end);
  in.seekg(offset);
  if (end > 64u << 20 || !in.read(reinterpret_cast<char*>(dol.data()), std::streamsize(end))) {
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
