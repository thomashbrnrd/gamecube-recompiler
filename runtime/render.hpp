#pragma once

#include <cstdint>
#include <memory>

#include "gx.hpp"
#include "si.hpp"

// Opens the game window and returns the sink that draws the GX command stream into it.
std::unique_ptr<GxSink> start_renderer(uint8_t* ram, int argc, char** argv);

// State of the host controller playing on `port` (SDL3 gamepads through Aurora's PAD module).
void read_controller(uint32_t port, PadInput& pad);
