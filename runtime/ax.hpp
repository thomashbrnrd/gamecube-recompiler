#pragma once

#include <cstdint>

// High-level stand-in for the AX audio microcode: runs the command lists the AX library sends every 5 ms
// (160 samples at 32 kHz; 3 ms and 96 on Wii). Voice parameter blocks (PB) are read from and written back to main RAM,
// sample data comes from ARAM (from main RAM on Wii). Layout and commands were read off the games' own lists and PBs
// (docs/audio.md).
class AxMixer {
 public:
  AxMixer(uint8_t* ram, uint8_t* aram) : ram_(ram), aram_(aram) {}
  void run_list(uint32_t addr, uint32_t words);

  void set_wii() { wii_ = true, samples_ = 96; }

 private:
  enum Bus { kMainL, kMainR, kMainS, kAuxAL, kAuxAR, kAuxAS, kAuxBL, kAuxBR, kAuxBS, kAuxCL, kAuxCR, kAuxCS, kBuses };

  void run_wii_list(const uint8_t* p, const uint8_t* end);
  void aux(Bus first, uint32_t write, uint32_t read, int32_t volume);
  void process_voices();
  void process_voice(uint32_t pb);
  uint8_t sample_byte(uint32_t address) const;
  int16_t next_sample(uint16_t* pb);
  void write_buses(uint32_t addr, Bus first, int count);
  void mix_into(Bus first, uint32_t addr, int count, int32_t volume = 0x8000);
  void load_surround(uint32_t addr, int left_sign);
  void output(uint32_t addr, int32_t volume = 0x8000);

  uint8_t* ram_;
  uint8_t* aram_;
  uint32_t pb_list_ = 0;
  static constexpr int kMaxSamples = 160;
  int samples_ = kMaxSamples;
  bool wii_ = false;
  int32_t buses_[kBuses][kMaxSamples] = {};
};
