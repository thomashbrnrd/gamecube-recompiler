#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

// The Wii's Bluetooth adapter, through which games look for Wii Remotes, as its host controller interface shows it: each
// command gets the event the specification asks for. No remote is ever in range.
class Bluetooth {
 public:
  void command(const uint8_t* data, size_t size);
  // The oldest event not read yet; empty when there is none.
  std::vector<uint8_t> next_event();

 private:
  void complete(uint16_t opcode, const std::vector<uint8_t>& result);

  std::deque<std::vector<uint8_t>> events_;
};
