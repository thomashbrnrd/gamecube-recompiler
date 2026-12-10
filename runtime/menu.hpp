#pragma once

#include <functional>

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
