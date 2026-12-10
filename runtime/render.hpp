#pragma once

#include <cstdint>
#include <memory>

#include "gx.hpp"
#include "si.hpp"

// Opens the game window and returns the sink that draws the GX command stream into it.
struct RenderOptions {
  float scale = 0;  // times the original resolution; 0 renders at the window's pixel size
  uint32_t width = 1280, height = 960;
  bool fullscreen = false;
};
std::unique_ptr<GxSink> start_renderer(uint8_t* ram, const RenderOptions& options, int argc, char** argv);

// Changes the internal resolution while playing (see RenderOptions::scale).
void set_render_scale(float scale);

// State of the host controller playing on `port` (SDL3 gamepads through Aurora's PAD module).
void read_controller(uint32_t port, PadInput& pad);

// Plays interleaved 16-bit stereo frames on the default output device.
void play_audio(const int16_t* frames, size_t count, uint32_t rate);
// Follows a sped-up game: audio plays `factor` times faster (pitch rises), vsync is off above 1.
void set_playback_speed(double factor);
