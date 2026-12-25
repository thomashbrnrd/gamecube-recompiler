// What the launcher shows of a disc image.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct DiscInfo {
  std::string id;
  std::string title;   // from the banner; empty when it cannot be read (enciphered Wii image)
  std::string header;  // the title in the disc's header, often in capitals
  bool wii = false;
  bool native_readable = false;  // false: only Dolphin opens this image
  std::vector<uint32_t> banner;  // 96 x 32, RGBA; GameCube only: Wii banners are animated scenes, not read yet
};

// Nothing if it is not a GameCube or Wii disc.
std::optional<DiscInfo> read_disc_info(const std::string& path);
