#pragma once

#include <cstdint>

#include <SDL3/SDL_gamepad.h>
#include <dolphin/gx.h>  // GXTexObj, used by aurora/texture.hpp
#include <aurora/texture.hpp>
#include <string>
#include <vector>

bool is_playstation(SDL_GamepadType type);

// Button prompts that follow the connected controller. By default the game's own icons are shown; while a
// PlayStation controller is connected, the controller icons (face buttons, shoulders, sticks, D-pad) are redrawn
// as the PlayStation controls they are mapped to, through texture replacements: the game's icon atlas (decoded
// from RAM, cells redrawn) and icons that are textures of their own (replaced whole).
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
  // A texture of the game and the RGBA image shown instead with a PlayStation controller.
  struct Replacement {
    aurora::texture::TextureSourceKey key;
    std::vector<uint8_t> rgba;
    uint64_t registration = 0;  // Aurora replacement id while shown
  };
  void show(Replacement& r);

  const Atlas* atlas_ = nullptr;  // this game's icon atlas, if known
  bool decoded_ = false;
  uint8_t min_index_ = 0, max_index_ = 0;  // palette entries the atlas uses
  std::vector<Replacement> replacements_;  // icons of their own, then the atlas once seen
  bool playstation_shown_ = false;
  uint32_t frames_ = 0;
  Mode mode_ = Mode::kAuto;
};
