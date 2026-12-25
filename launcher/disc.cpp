#include "disc.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>

#include "banner.hpp"

static uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

std::optional<DiscInfo> read_disc_info(const std::string& path) {
  DiscInfo info;
  uint8_t h[0x60] = {};
  std::ifstream file(path, std::ios::binary);
  file.read(reinterpret_cast<char*>(h), sizeof h);
  const bool wbfs = !std::memcmp(h, "WBFS", 4);
  Dvd dvd(nullptr);
  std::string error;
  info.native_readable = !wbfs && dvd.open(path, &error);
  if (info.native_readable) {
    if (!dvd.disc().read_disc(0, h, sizeof h)) return {};
  } else if (wbfs) {  // the disc's header follows the file's, one sector long
    file.seekg(std::streamoff(1) << std::min<int>(h[8], 16));
    file.read(reinterpret_cast<char*>(h), sizeof h);
  }
  if (!file) return {};
  info.wii = be32(h + 0x18) == 0x5D1C9EA3;
  if (!info.wii && be32(h + 0x1C) != 0xC2339F3D) return {};
  info.id.assign(h, h + 6);
  if (!std::all_of(info.id.begin(), info.id.end(), [](unsigned char c) { return std::isalnum(c); })) return {};  // it names files
  for (size_t i = 0x20; i < sizeof h && h[i]; i++) info.header += h[i] < 0x80 ? char(h[i]) : ' ';
  Banner banner;
  if (info.native_readable && read_banner(dvd, &banner)) {
    info.title = banner.title;
    info.banner.assign(banner.rgba.begin(), banner.rgba.end());
  }
  return info;
}
