#pragma once

#include <cstdint>
#include <memory>

#include "gx.hpp"
#include "si.hpp"

// Opens the game window and returns the sink that draws the GX command stream into it.
std::unique_ptr<GxSink> start_renderer(uint8_t* ram, int argc, char** argv);

// State of the host controller playing on `port` (SDL3 gamepads through Aurora's PAD module).
void read_controller(uint32_t port, PadInput& pad);

// Plays interleaved 16-bit stereo frames on the default output device.
void play_audio(const int16_t* frames, size_t count, uint32_t rate);
// Follows a sped-up game: audio plays `factor` times faster (pitch rises), vsync is off above 1.
void set_playback_speed(double factor);
