#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dvd.hpp"

// The disc's opening.bnr (after YAGCD): a 96x32 picture and the game's name, as the console menu shows them.
struct Banner {
  static constexpr int kWidth = 96, kHeight = 32;
  std::vector<uint32_t> rgba;  // kWidth * kHeight pixels, bytes R, G, B, A in memory order; none on Wii
  std::string title;           // UTF-8, first language of the banner (English on Wii)
};

// Reads the banner from the disc's root directory; false if the disc has none.
bool read_banner(const Dvd& dvd, Banner* banner);
