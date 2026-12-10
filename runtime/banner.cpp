#include "banner.hpp"

#include <algorithm>
#include <cstring>
#include <strings.h>

namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// Disc offset and size of a file in the root directory of the file system table.
bool find_root_file(const Dvd& dvd, const char* name, uint32_t* offset, uint32_t* size) {
  uint8_t header[12];
  if (!dvd.read(0x424, header, sizeof header)) return false;
  const uint32_t fst_offset = be32(header), fst_size = be32(header + 4);
  if (fst_size < 12 || fst_size > (16u << 20)) return false;
  std::vector<uint8_t> fst(fst_size + 1, 0);
  if (!dvd.read(fst_offset, fst.data(), fst_size)) return false;
  const uint32_t count = be32(&fst[8]);
  if (count == 0 || uint64_t(count) * 12 > fst_size) return false;
  const char* strings = reinterpret_cast<const char*>(&fst[count * 12]);
  const size_t strings_size = fst_size - count * 12;
  // Root entries follow each other; a directory's entry gives the index just past its contents.
  for (uint32_t i = 1; i < count;) {
    const uint8_t* e = &fst[i * 12];
    const uint32_t name_offset = be32(e) & 0xFFFFFF;
    if (e[0] != 0) {
      i = std::max(i + 1, be32(e + 8));
      continue;
    }
    if (name_offset < strings_size && !strcasecmp(strings + name_offset, name)) {
      *offset = be32(e + 4);
      *size = be32(e + 8);
      return true;
    }
    ++i;
  }
  return false;
}

// Banner text is Windows-1252 outside Japan; its accented letters match Latin-1.
std::string latin1_to_utf8(const uint8_t* text, size_t max) {
  std::string out;
  for (size_t i = 0; i < max && text[i]; ++i) {
    const uint8_t c = text[i];
    if (c < 0x80) {
      out += char(c);
    } else {
      out += char(0xC0 | c >> 6);
      out += char(0x80 | (c & 0x3F));
    }
  }
  return out;
}

}  // namespace

bool read_banner(const Dvd& dvd, Banner* banner) {
  constexpr uint32_t kImage = 0x20, kImageSize = Banner::kWidth * Banner::kHeight * 2, kText = kImage + kImageSize;
  constexpr uint32_t kTextSize = 0x140;  // short name, short maker, long name, long maker, description
  uint32_t offset = 0, size = 0;
  if (!find_root_file(dvd, "opening.bnr", &offset, &size) || size < kText + kTextSize) return false;
  std::vector<uint8_t> bnr(kText + kTextSize);
  if (!dvd.read(offset, bnr.data(), uint32_t(bnr.size())) ||
      (std::memcmp(bnr.data(), "BNR1", 4) && std::memcmp(bnr.data(), "BNR2", 4)))
    return false;

  // RGB5A3 in 4x4 tiles: opaque RGB555 when the top bit is set, otherwise ARGB3444.
  banner->rgba.assign(Banner::kWidth * Banner::kHeight, 0);
  const uint8_t* p = &bnr[kImage];
  for (int ty = 0; ty < Banner::kHeight; ty += 4)
    for (int tx = 0; tx < Banner::kWidth; tx += 4)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x, p += 2) {
          const uint16_t v = uint16_t(p[0] << 8 | p[1]);
          uint32_t r, g, b, a;
          if (v & 0x8000) {
            r = (v >> 10 & 31) * 255 / 31, g = (v >> 5 & 31) * 255 / 31, b = (v & 31) * 255 / 31, a = 255;
          } else {
            a = (v >> 12 & 7) * 255 / 7, r = (v >> 8 & 15) * 17, g = (v >> 4 & 15) * 17, b = (v & 15) * 17;
          }
          const uint8_t px[4] = {uint8_t(r), uint8_t(g), uint8_t(b), uint8_t(a)};
          std::memcpy(&banner->rgba[(ty + y) * Banner::kWidth + tx + x], px, 4);
        }

  const uint8_t* text = &bnr[kText];
  banner->title = latin1_to_utf8(text + 0x40, 0x40);  // long name
  if (banner->title.empty()) banner->title = latin1_to_utf8(text, 0x20);
  return true;
}
