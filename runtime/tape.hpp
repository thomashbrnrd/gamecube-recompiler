#pragma once

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>

#include "si.hpp"

// Records what the four controllers do, or plays it back: with the same starting save and the same build, the game
// then runs exactly the same. One text line per change: field, port, then "-" (unplugged) or the pad in hexadecimal.
class Tape {
 public:
  bool record(const std::string& path);
  bool replay(const std::string& path);
  explicit operator bool() const { return out_ || in_.is_open(); }

  // The controllers' state during a video field, read once from `source` and `presence` or from the tape.
  void update(uint64_t field, const Si::Source& source, const std::function<bool(uint32_t)>& presence);
  const PadInput& pad(uint32_t port) const { return ports_[port].pad; }
  bool present(uint32_t port) const { return ports_[port].present; }

 private:
  struct Port {
    PadInput pad;
    bool present = false;
    bool operator==(const Port&) const = default;
  };
  void next_change();

  std::FILE* out_ = nullptr;
  std::ifstream in_;
  Port ports_[4], change_;
  uint32_t change_port_ = 0;
  uint64_t field_ = UINT64_MAX, change_field_ = UINT64_MAX;
};
