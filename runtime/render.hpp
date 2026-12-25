#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "gx.hpp"
#include "settings.hpp"
#include "si.hpp"

// Opens the game window and returns the sink that draws the GX command stream into it.
struct RenderOptions {
  Settings settings;  // resolution, fullscreen, glyphs
  std::string title;  // window title, the game ID when empty
  bool widescreen = false;  // a 16:9 screen, as Wii games are told they have
  const char* frame_times = nullptr;  // file: the milliseconds since the previous frame, one line per frame
  uint32_t width = 0, height = 0;  // the window: 0 = 1280 wide in the shape of the screen
};
std::unique_ptr<GxSink> start_renderer(uint8_t* ram, const RenderOptions& options, int argc, char** argv);

// While playing (see Settings).
void set_render_scale(float scale);
void set_fullscreen(bool on);
void set_keep_aspect(bool on);
void set_glyph_mode(Settings::Glyphs mode);

// State of the host controller playing on `port` (SDL3 gamepads through Aurora's PAD module).
void read_controller(uint32_t port, PadInput& pad);
// Whether a host controller plays that port (Aurora gives each new controller the next free port).
bool controller_present(uint32_t port);

// Plays interleaved 16-bit stereo frames on the default output device.
void play_audio(const int16_t* frames, size_t count, uint32_t rate);
// Follows a sped-up game: audio plays `factor` times faster (pitch rises), vsync is off above 1.
void set_playback_speed(double factor);
// Silent output; the sound is still mixed and queued, so timing and cost do not change.
void mute_playback();
