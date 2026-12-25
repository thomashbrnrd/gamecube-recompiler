#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "si.hpp"

// Remote control through a named pipe, read once per video field, so a script or an agent can play:
//   press a+start [fields]   hold buttons (default 6 fields), then release them for 2 fields
//   stick X Y [fields] [a+b] main stick, -128..127, with buttons held
//   wait fields              do nothing
//   speed N                  run N times faster than real time (1 = normal)
//   scale N                  render at N times the original resolution (0 = the window's pixels)
//   mark TEXT                print "control: mark TEXT" on stderr when reached (tools/drive.py waits for it)
//   peek BASE [OFFSET ...]   print the 4 words the pointers lead to (hexadecimal): each offset is added, after
//                            reading the pointer at the address so far
// Commands run one after the other; buttons: a b x y start z l r up down left right.
// A command may start with p2, p3 or p4 to play that controller port instead of the first (each port has its own
// queue, so players act together); a port the pipe has played counts as plugged in.
class Control {
 public:
  using Setting = std::function<void(double)>;

  bool open(const std::string& path, const uint8_t* ram, Setting speed, Setting scale);
  // Advances one field on `port` and adds its current command's input to `pad`.
  void apply(uint32_t port, PadInput& pad);
  bool drives(uint32_t port) const { return port < 4 && (driven_ >> port & 1); }

 private:
  struct Step {
    PadInput pad;
    bool has_stick = false;
    uint32_t fields = 0;
    std::string mark;
    std::vector<uint32_t> peek;
  };
  void read_commands();
  void parse(const std::string& line);
  void peek(const std::vector<uint32_t>& path) const;

  const uint8_t* ram_ = nullptr;

  int fd_ = -1;
  std::string partial_;
  std::deque<Step> steps_[4];
  uint32_t driven_ = 0;
  Setting speed_, scale_;
};
