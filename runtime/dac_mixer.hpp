#pragma once

#include <array>
#include <cstdint>

// Audio rendering of the JSystem sound microcode (see DacMicrocode): voices described by 0xC0-word blocks in
// RAM are decoded (AFC ADPCM, PCM, synthetic waves), resampled, filtered and mixed into frames of 0x50
// samples, with up to four reverb lines kept in RAM. Layout and arithmetic follow the microcode's observed
// behaviour (documented by Dolphin's HLE, used here as a reference).
class DacMixer {
 public:
  static constexpr int kFrame = 0x50;
  using Buffer = std::array<int16_t, kFrame>;

  DacMixer(uint8_t* ram, uint8_t* aram) : ram_(ram), aram_(aram) {}

  // Command 01: voice blocks, then the tables the game uploads (resampling, patterns, sine, AFC), reverb blocks.
  void setup(uint32_t voice_blocks, uint32_t tables, uint32_t afc_coefficients, uint32_t reverb_blocks);

  void begin_frame();
  void add_voice(uint32_t voice);
  // Writes the frame (big-endian 16-bit samples) at `left` and `right`, scaled by `volume` (4.12).
  void end_frame(uint32_t left, uint32_t right, uint16_t volume);

 private:
  struct Voice;

  void load_input(Voice& v, Buffer& out);
  int raw_samples_needed(const Voice& v) const;
  void resample(Voice& v, const int16_t* raw, Buffer& out);
  void read_pcm(Voice& v, int16_t* dst, int count, int bytes_per_sample);
  void read_afc(Voice& v, int16_t* dst, int count);
  void decode_afc(Voice& v, int16_t* dst, int blocks);
  void read_ram_pcm(Voice& v, int16_t* dst, int count);
  void reverb(bool after_mixing);
  Buffer* buffer_for(uint16_t id);

  uint16_t ram16(uint32_t addr) const;
  void load_table(int16_t* dst, uint32_t addr, int count) const;

  uint8_t* ram_;
  uint8_t* aram_;
  uint32_t voice_blocks_ = 0, reverb_blocks_ = 0;
  std::array<int16_t, 0x100> resampling_{};
  std::array<int16_t, 0x100> patterns_{};
  std::array<int16_t, 0x80> sine_{};
  std::array<int16_t, 0x20> afc_{};

  // Mixing buffers, named by the DSP memory address the voice blocks use as their identifier.
  Buffer front_left_{}, front_right_{}, back_left_{}, back_right_{};
  Buffer reverb_front_left_{}, reverb_front_right_{}, reverb_back_left_{}, reverb_back_right_{};
  Buffer reverb_a_{}, reverb_b_{}, extra_a_{}, extra_b_{}, extra_c_{};
  std::array<uint16_t, 4> reverb_frame_{};
  std::array<std::array<int16_t, 8>, 4> reverb_history_{};
  bool frame_open_ = false;
};
