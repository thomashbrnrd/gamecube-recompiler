#include "banner.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace {

// Wii: the names are in UTF-16, 42 characters for each language, Japanese then English.
std::string wii_title(const uint8_t* text) {
  std::string out;
  for (int i = 0; i < 42; ++i) {
    const uint32_t c = uint32_t(text[2 * i]) << 8 | text[2 * i + 1];
    if (c == 0) break;
    if (c < 0x80) {
      out += char(c);
    } else if (c < 0x800) {
      out += {char(0xC0 | c >> 6), char(0x80 | (c & 0x3F))};
    } else {
      out += {char(0xE0 | c >> 12), char(0x80 | (c >> 6 & 0x3F)), char(0x80 | (c & 0x3F))};
    }
  }
  return out;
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
  const auto files = dvd.disc().files();
  const auto file = std::find_if(files.begin(), files.end(), [](const ppc::Disc::File& f) {
    const std::string_view name = "opening.bnr";
    return std::equal(f.path.begin(), f.path.end(), name.begin(), name.end(), [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
  });
  std::vector<uint8_t> bnr(kText + kTextSize);
  if (file == files.end() || file->size < bnr.size() || !dvd.read(file->offset, bnr.data(), uint32_t(bnr.size()))) return false;
  if (!std::memcmp(&bnr[0x40], "IMET", 4)) {
    banner->title = wii_title(&bnr[0x5C + 84]);
    return true;
  }
  if (std::memcmp(bnr.data(), "BNR1", 4) && std::memcmp(bnr.data(), "BNR2", 4)) return false;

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
