#pragma once

#include <cstdint>

// High-level stand-in for the AX audio microcode: runs the command lists the AX library sends every 5 ms
// (160 samples at 32 kHz). Voice parameter blocks (PB) are read from and written back to main RAM, sample
// data comes from ARAM. Layout and commands were read off the game's own lists and PBs (docs/audio.md).
class AxMixer {
 public:
  AxMixer(uint8_t* ram, uint8_t* aram) : ram_(ram), aram_(aram) {}
  void run_list(uint32_t addr, uint32_t words);

  static constexpr int kSamples = 160;

 private:
  enum Bus { kMainL, kMainR, kMainS, kAuxAL, kAuxAR, kAuxAS, kAuxBL, kAuxBR, kAuxBS, kBuses };

  void process_voices();
  void process_voice(uint32_t pb);
  int16_t next_sample(uint16_t* pb);
  void write_buses(uint32_t addr, Bus first, int count);
  void mix_into(Bus first, uint32_t addr, int count);
  void load_surround(uint32_t addr, int left_sign);
  void output(uint32_t addr);

  uint8_t* ram_;
  uint8_t* aram_;
  uint32_t pb_list_ = 0;
  int32_t buses_[kBuses][kSamples] = {};
};
