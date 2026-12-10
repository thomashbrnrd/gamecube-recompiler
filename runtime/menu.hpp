#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "settings.hpp"

// Settings in the macOS menu bar: "View" (resolution, full screen) and "Game" (speed, button icons). English
// for now; other languages later.
// Each choice calls its action; the menus show the current choice with a check mark.
struct MenuActions {
  std::function<void(float)> scale;
  std::function<void(bool)> fullscreen;
  std::function<void(bool)> keep_aspect;
  std::function<void(double)> speed;
  std::function<void(Settings::Glyphs)> glyphs;
};

void install_menus(const Settings& current, double speed, MenuActions actions);

// Asks for a disc image (raw .iso); empty if cancelled.
std::string choose_disc();
// Tells the player something went wrong, when there is no terminal to read.
void show_error(const std::string& message);
// Shows the game's banner (RGBA, see Banner) as the Dock icon while it runs.
void set_app_icon(const uint32_t* rgba, int width, int height);
// Writes the same icon as a 1024x1024 PNG (for the app bundle built from the player's disc).
bool write_app_icon(const uint32_t* rgba, int width, int height, const std::string& png_path);
