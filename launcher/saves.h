#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

// One save per game, whoever runs it: Dolphin (its user folder) or our games (`ours`, where they save).
struct Saves {
  enum class Side { None, Dolphin, Ours };
  std::filesystem::path dolphin, ours, aside, known;  // aside: replaced saves, under their date; known: what both sides last had

  // Gives the newer save to the other side. False: each has its own, and the player has to say which one to keep.
  bool share(const std::string& id, bool wii, Side keep = Side::None) const;
  int64_t date(const std::string& id, bool wii, Side side) const;  // of the last change, in seconds since 1970
};
