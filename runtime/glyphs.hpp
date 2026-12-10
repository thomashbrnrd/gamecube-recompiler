#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Button prompts that follow the connected controller. By default the game's own icons are shown; while a
// PlayStation controller is connected, the controller icons (face buttons, shoulders, sticks, D-pad) are redrawn
// as the PlayStation controls they are mapped to, through a texture replacement of the game's icon atlas.
// The glyphs are drawn here; the game's atlas is only decoded from emulated RAM, never stored.
class Glyphs {
 public:
  explicit Glyphs(const std::string& game_id);

  // Every texture bind: recognises the icon atlas the first time it is seen (cheap until then).
  void texture_bound(const uint8_t* data, uint32_t width, uint32_t height, uint32_t format, const uint8_t* tlut,
                     uint32_t tlut_format);
  // Once per frame: follows controller connections.
  void update();
  // Automatic (PlayStation glyphs while a PlayStation controller is connected), or forced either way.
  enum class Mode { kAuto, kPlayStation, kOriginal };
  void set_mode(Mode mode) {
    mode_ = mode;
    frames_ = 0;  // apply at the next frame
  }

  struct Atlas;

 private:
  void apply(bool playstation);

  const Atlas* atlas_ = nullptr;  // this game's icon atlas, if known
  bool decoded_ = false;
  std::vector<uint8_t> playstation_;  // the atlas with PlayStation glyphs, RGBA
  uint64_t registration_ = 0;         // Aurora replacement id while active
  bool playstation_shown_ = false;
  uint32_t frames_ = 0;
  Mode mode_ = Mode::kAuto;
};
