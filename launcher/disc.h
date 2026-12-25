// What the launcher shows of a disc image, for Swift (C interface over the project's own disc reader).
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { kBannerWidth = 96, kBannerHeight = 32 };

typedef struct {
  char id[7];
  char title[256];         // UTF-8, from the banner; empty when it cannot be read (enciphered Wii image)
  char header_title[65];   // from the disc's header, often in capitals
  bool wii;
  bool native_readable;    // false: only Dolphin opens this image
  bool has_banner;         // GameCube only: Wii banners are animated scenes, not read yet
} DiscInfo;

#ifdef __cplusplus
extern "C"
#endif
// False if it is not a GameCube or Wii disc. banner: kBannerWidth * kBannerHeight pixels, RGBA.
bool read_disc_info(const char* path, DiscInfo* info, uint8_t* banner);
