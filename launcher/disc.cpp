#include "disc.h"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "banner.hpp"

static uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

bool read_disc_info(const char* path, DiscInfo* info, uint8_t* picture) {
  *info = {};
  uint8_t h[0x60] = {};
  std::ifstream file(path, std::ios::binary);
  file.read(reinterpret_cast<char*>(h), sizeof h);
  const bool wbfs = !std::memcmp(h, "WBFS", 4);
  Dvd dvd(nullptr);
  std::string error;
  info->native_readable = !wbfs && dvd.open(path, &error);
  if (info->native_readable) {
    if (!dvd.disc().read_disc(0, h, sizeof h)) return false;
  } else if (wbfs) {  // the disc's header follows the file's, one sector long
    file.seekg(std::streamoff(1) << std::min<int>(h[8], 16));
    file.read(reinterpret_cast<char*>(h), sizeof h);
  }
  if (!file) return false;
  info->wii = be32(h + 0x18) == 0x5D1C9EA3;
  if (!info->wii && be32(h + 0x1C) != 0xC2339F3D) return false;
  std::memcpy(info->id, h, 6);
  std::memcpy(info->header_title, h + 0x20, sizeof h - 0x20);
  Banner banner;
  if (info->native_readable && read_banner(dvd, &banner)) {
    strlcpy(info->title, banner.title.c_str(), sizeof info->title);
    info->has_banner = !banner.rgba.empty();
    if (info->has_banner) std::memcpy(picture, banner.rgba.data(), banner.rgba.size() * 4);
  }
  return true;
}
