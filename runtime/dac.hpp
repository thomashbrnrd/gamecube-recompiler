#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "dac_mixer.hpp"

// The sound microcode of Nintendo's JSystem games (Mario Kart: Double Dash!!, Pikmin 2, Zelda: Four Swords
// Adventures…), which Dolphin calls "Zelda". High-level: commands arrive by mail and frames are rendered at
// once into the output buffers the game gives.
class DacMicrocode {
 public:
  // Sends a mail to the processor; `interrupt` raises the DSP interrupt when the mail becomes readable.
  using SendMail = std::function<void(uint32_t mail, bool interrupt)>;

  DacMicrocode(uint8_t* ram, uint8_t* aram, SendMail send);

  // Fingerprint of the microcodes that speak this protocol (sum of rotated bytes, as Dolphin computes it).
  static bool recognizes(uint32_t hash);

  void start();
  void receive(uint32_t mail);

 private:
  enum class State { kWaiting, kCommand, kSync, kHalted };

  void run_commands();
  void ack(uint16_t sync);
  void render();

  DacMixer mixer_;
  SendMail send_;
  State state_ = State::kWaiting;

  std::array<uint32_t, 64> commands_{};  // ring of command words
  uint32_t read_ = 0, write_ = 0, pending_ = 0, expected_words_ = 0;
  bool can_run_ = true;  // false between the end of a render and the game's "continue" mail

  // Rendering: frames of 0x50 samples, voices released 16 at a time by sync mails.
  uint16_t voices_per_frame_ = 0;
  uint32_t frames_requested_ = 0, frame_ = 0, voice_ = 0, voices_released_ = 0;
  std::array<uint16_t, 16> voice_enable_{};  // one bit per voice, MSB first
  uint16_t output_volume_ = 0;
  uint32_t out_left_ = 0, out_right_ = 0;
};
