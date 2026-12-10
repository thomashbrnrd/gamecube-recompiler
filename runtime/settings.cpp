#include "settings.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>

std::string Settings::default_path() {
  const char* home = std::getenv("HOME");
  return home ? std::string(home) + "/Library/Application Support/ppcrecomp/settings.ini" : "settings.ini";
}

void Settings::load(const std::string& path) {
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    if (key == "scale") scale = std::strtof(value.c_str(), nullptr);
    if (key == "fullscreen") fullscreen = value == "1";
    if (key == "keep_aspect") keep_aspect = value == "1";
    if (key == "disc") disc = value;
    if (key == "glyphs")
      glyphs = value == "playstation" ? Glyphs::kPlayStation : value == "original" ? Glyphs::kOriginal : Glyphs::kAuto;
  }
}

void Settings::save(const std::string& path) const {
  std::filesystem::create_directories(std::filesystem::path(path).parent_path());
  std::ofstream out(path);
  out << "scale=" << scale << "\n"
      << "fullscreen=" << (fullscreen ? 1 : 0) << "\n"
      << "keep_aspect=" << (keep_aspect ? 1 : 0) << "\n"
      << "glyphs="
      << (glyphs == Glyphs::kPlayStation ? "playstation" : glyphs == Glyphs::kOriginal ? "original" : "auto") << "\n";
  if (!disc.empty()) out << "disc=" << disc << "\n";
}
