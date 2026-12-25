#pragma once

#include <filesystem>
#include <string>

// The saves of the player's own Dolphin, for our games. `dolphin` is its user folder, `ours` the one where our games save.
struct Saves {
  std::filesystem::path dolphin, ours, aside;  // aside: where a replaced save is kept, under its date

  bool in_dolphin(const std::string& id, bool wii) const;
  // Copies Dolphin's save, which stays as it is. Returns what went wrong, or nothing.
  std::string bring(const std::string& id, bool wii) const;
};
