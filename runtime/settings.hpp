#pragma once

#include <string>

// Player settings kept between sessions (key=value file next to the memory card). Speed is not kept: a game
// that starts sped up would be a surprise.
struct Settings {
  enum class Glyphs { kAuto, kPlayStation, kOriginal };

  float scale = 0;  // times the original resolution; 0 = the window's pixels
  bool fullscreen = false;
  bool keep_aspect = true;  // 4:3 (Wii: 16:9) with black bars, rather than stretched to the window
  Glyphs glyphs = Glyphs::kAuto;
  std::string disc;  // the disc image chosen when launched without arguments

  // ~/Library/Application Support/ppcrecomp/settings.ini
  static std::string default_path();
  void load(const std::string& path);
  void save(const std::string& path) const;
};
