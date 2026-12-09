#pragma once

#include <cstdint>
#include <memory>

#include "gx.hpp"

// Opens the game window and returns the sink that draws the GX command stream into it.
std::unique_ptr<GxSink> start_renderer(uint8_t* ram, int argc, char** argv);
