// Tells the games which controller is player 1, 2, 3 and 4, and Dolphin which screen to open on.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "shell.hpp"

struct Player {
  std::string name, guid, serial;  // as SDL gives them, in the games too
  uint16_t vendor, product;
  int twin;      // how many controllers of the same name were plugged in before
  bool letters;  // A on the right and B at the bottom, as Nintendo has them
};

// In the file our games read their ports from. Without players, each controller takes the next free port.
void set_native_players(const std::filesystem::path& file, const std::vector<Player>& players);

// Makes `ours`, a user folder for Dolphin: the player's own (`theirs`) through links, but for a copy of its settings, where the
// controllers follow the players and the windows are on that screen. Returns the options to start Dolphin with.
std::vector<std::string> prepare_dolphin(const std::filesystem::path& ours, const std::filesystem::path& theirs,
                                         const std::vector<Player>& players, const shell::Screen& screen);
