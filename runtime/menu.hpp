#pragma once

#include <functional>

#include "settings.hpp"

// Settings in the macOS menu bar: "Affichage" (resolution, fullscreen) and "Jeu" (speed, button glyphs).
// Each choice calls its action; the menus show the current choice with a check mark.
struct MenuActions {
  std::function<void(float)> scale;
  std::function<void(bool)> fullscreen;
  std::function<void(double)> speed;
  std::function<void(Settings::Glyphs)> glyphs;
};

void install_menus(const Settings& current, double speed, MenuActions actions);
