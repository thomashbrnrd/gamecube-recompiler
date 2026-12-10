#include "dac_mixer.hpp"

#include <algorithm>
#include <cstring>

namespace {

constexpr uint32_t kRamSize = 0x01800000, kAramMask = 0x00FFFFFF;
constexpr int kVoiceWords = 0xC0;

// Words of a voice block.
enum : int {
  kEnabled = 0x00, kDone = 0x01, kRatio = 0x02, kReset = 0x04, kEndReached = 0x05, kUseConstant = 0x06,
  kChannels = 0x08,  // 6 x {buffer id, target volume, current volume, unused}
  kDolbyPosition = 0x28, kDolbyReverb = 0x29, kDolbyCurrent = 0x2A, kDolbyTarget = 0x2B, kUseDolby = 0x2C,
  kPosFrac = 0x30, kAfcLeft = 0x32, kConstant = 0x33, kPosition = 0x34, kSamplesBeforeLoop = 0x36,
  kAramAddr = 0x38, kRemaining = 0x3A, kResampleHistory = 0x3C, kBiquadHistory = 0x54, kAfcSamples = 0x58,
  kLowPassY = 0x68, kLowPassX = 0x69,
  kSource = 0x80, kLooping = 0x81, kLoopYn1 = 0x82, kLoopYn2 = 0x83, kFilters = 0x84, kEndRequested = 0x85,
  kLoopAddress = 0x88, kLoopStart = 0x8A, kBaseAddress = 0x8C, kBiquad = 0xA4, kLowPassCoeff = 0xA8,
};

// Sample sources.
enum : uint16_t {
  kSquare = 0, kSaw = 1, kSquareQuarter = 3, kPattern1 = 4, kAfcLow = 5, kPattern0 = 7, kPcm8 = 8, kAfcHigh = 9,
  kPattern0Variable = 10, kPattern2 = 11, kPattern3 = 12, kPcm16 = 16, kPcm16Ram = 33,
};

int16_t clamp16(int64_t v) { return int16_t(std::clamp<int64_t>(v, -0x8000, 0x7FFF)); }

// dst += src * volume (1.15).
void add_scaled(int16_t* dst, const int16_t* src, int count, uint16_t volume) {
  for (int i = 0; i < count; ++i) dst[i] = clamp16(dst[i] + clamp16((int32_t(src[i]) * int32_t(volume)) >> 15));
}

// dst += src * volume, the volume (16.16) moving by `step` each sample; returns the final volume.
int32_t add_ramped(DacMixer::Buffer& dst, const DacMixer::Buffer& src, int32_t volume, int32_t step) {
  if (!volume && !step) return volume;
  for (int i = 0; i < DacMixer::kFrame; ++i) {
    dst[i] = clamp16(dst[i] + (((volume >> 16) * src[i]) >> 16));
    volume += step;
  }
  return volume;
}

void scale(DacMixer::Buffer& buf, uint16_t volume, int fraction_bits) {
  for (int16_t& s : buf) s = clamp16((int32_t(s) * int32_t(volume)) >> fraction_bits);
}

}  // namespace

struct DacMixer::Voice {
  int16_t w[kVoiceWords];
  uint16_t u(int i) const { return uint16_t(w[i]); }
  uint32_t u32(int i) const { return uint32_t(u(i)) << 16 | u(i + 1); }
  void set(int i, uint32_t v) { w[i] = int16_t(v); }
  void set32(int i, uint32_t v) { w[i] = int16_t(v >> 16), w[i + 1] = int16_t(v); }
};

uint16_t DacMixer::ram16(uint32_t addr) const {
  addr &= 0x01FFFFFE;
  return addr + 1 < kRamSize ? uint16_t(ram_[addr] << 8 | ram_[addr + 1]) : 0;
}

void DacMixer::load_table(int16_t* dst, uint32_t addr, int count) const {
  for (int i = 0; i < count; ++i) dst[i] = int16_t(ram16(addr + 2 * i));
}

void DacMixer::setup(uint32_t voice_blocks, uint32_t tables, uint32_t afc_coefficients, uint32_t reverb_blocks) {
  voice_blocks_ = voice_blocks & 0x01FFFFFF;
  reverb_blocks_ = reverb_blocks & 0x01FFFFFF;
  load_table(resampling_.data(), tables, 0x100);
  load_table(patterns_.data(), tables + 0x200, 0x100);
  load_table(sine_.data(), tables + 0x400, 0x80);
  load_table(afc_.data(), afc_coefficients, 0x20);
}

DacMixer::Buffer* DacMixer::buffer_for(uint16_t id) {
  switch (id) {
    case 0x0D00: return &front_left_;
    case 0x0D60: return &front_right_;
    case 0x0F40: return &back_left_;
    case 0x0CA0: return &back_right_;
    case 0x0E80: return &reverb_front_left_;
    case 0x0EE0: return &reverb_front_right_;
    case 0x0C00: return &reverb_back_left_;
    case 0x0C50: return &reverb_back_right_;
    case 0x0DC0: return &reverb_a_;
    case 0x0E20: return &reverb_b_;
    case 0x09A0: return &extra_a_;
    case 0x0FA0: return &extra_b_;
    case 0x0B00: return &extra_c_;
    default: return nullptr;
  }
}

void DacMixer::begin_frame() {
  if (frame_open_) return;
  frame_open_ = true;
  front_left_.fill(0);
  front_right_.fill(0);
  scale(back_left_, 0x6784, 15);
  scale(back_right_, 0x6784, 15);
  reverb(false);
  add_scaled(reverb_front_left_.data(), reverb_back_left_.data(), kFrame, 0x7FFF);
  add_scaled(reverb_front_right_.data(), reverb_back_left_.data(), kFrame, 0xB820);
  add_scaled(reverb_front_left_.data(), reverb_back_right_.data() + 0x28, 0x28, 0xB820);
  add_scaled(reverb_front_right_.data(), reverb_back_right_.data() + 0x28, 0x28, 0x7FFF);
  reverb_back_left_.fill(0);
  reverb_back_right_.fill(0);

  // Patterns 2 and 3 evolve from frame to frame; 0 and 1 are fixed.
  int16_t* p2 = patterns_.data() + 0x80;
  int32_t yn2 = p2[0x3E], yn1 = p2[0x3F];
  for (int i = 0; i < 0x40; i += 2) {
    int32_t v = yn2 * yn1 - (p2[i] << 16);
    yn2 = yn1, yn1 = p2[i], p2[i] = int16_t(v >> 16);
    v = 2 * (yn2 * yn1 + (p2[i + 1] << 16));
    yn2 = yn1, yn1 = p2[i + 1], p2[i + 1] = int16_t(v >> 16);
  }
  int16_t* p3 = patterns_.data() + 0xC0;
  yn2 = p3[0x3E], yn1 = p3[0x3F];
  const int16_t base = int16_t(yn1);
  int16_t step = int16_t(p3[0] + ((yn1 * yn2 + ((yn2 << 16) + yn1)) >> 16));
  step = int16_t((step & 0x1FF) | 0x2000);
  for (int i = 0; i < 0x40; ++i) p3[i] = int16_t(base + (i + 1) * step);
}

void DacMixer::end_frame(uint32_t left, uint32_t right, uint16_t volume) {
  begin_frame();  // a frame without voices still plays the reverb tails
  scale(front_left_, volume, 12);
  scale(front_right_, volume, 12);
  for (auto [addr, buf] : {std::pair{left, &front_left_}, std::pair{right, &front_right_}}) {
    addr &= 0x01FFFFFE;
    if (addr + kFrame * 2 > kRamSize) continue;
    for (int i = 0; i < kFrame; ++i) {
      ram_[addr + 2 * i] = uint8_t(uint16_t((*buf)[i]) >> 8);
      ram_[addr + 2 * i + 1] = uint8_t((*buf)[i]);
    }
  }
  reverb(true);
  frame_open_ = false;
}

// Four reverb lines, each a circular buffer of frames in RAM: before mixing, the oldest frame is read back
// (optionally filtered) and sent to its destinations; after mixing, the line's buffer is stored in its place.
void DacMixer::reverb(bool after_mixing) {
  if (!reverb_blocks_) return;
  Buffer* lines[4] = {&reverb_a_, &reverb_b_, &reverb_front_left_, &reverb_front_right_};
  for (int n = 0; n < 4; ++n) {
    const uint32_t block = reverb_blocks_ + n * 0x20;
    const uint16_t enabled = ram16(block), frames = ram16(block + 2);
    if (!enabled) continue;
    const uint32_t base = (uint32_t(ram16(block + 4)) << 16 | ram16(block + 6)) & 0x01FFFFFF;
    const uint32_t addr = base + reverb_frame_[n] * kFrame * 2;
    if (after_mixing) {
      if (addr + kFrame * 2 <= kRamSize)
        for (int i = 0; i < kFrame; ++i) {
          ram_[addr + 2 * i] = uint8_t(uint16_t((*lines[n])[i]) >> 8);
          ram_[addr + 2 * i + 1] = uint8_t((*lines[n])[i]);
        }
      reverb_frame_[n] = frames ? uint16_t((reverb_frame_[n] + 1) % frames) : 0;
      continue;
    }
    int16_t buf[kFrame + 8];
    std::memcpy(buf, reverb_history_[n].data(), sizeof reverb_history_[n]);
    load_table(buf + 8, addr, kFrame);
    std::memcpy(reverb_history_[n].data(), buf + kFrame, sizeof reverb_history_[n]);
    int16_t coeffs[8];
    load_table(coeffs, block + 0x10, 8);
    auto filter = [&] {
      for (int i = 0; i < kFrame; ++i) {
        int32_t acc = 0;
        for (int j = 0; j < 8; ++j) acc += int32_t(buf[i + j]) * coeffs[j];
        buf[i] = clamp16(acc >> 15);
      }
    };
    if (enabled & 1) filter();
    for (int d = 0; d < 2; ++d) {
      const uint16_t id = ram16(block + 8 + 4 * d), volume = ram16(block + 10 + 4 * d);
      if (Buffer* dst = id ? buffer_for(id) : nullptr) add_scaled(dst->data(), buf, kFrame, volume);
    }
    if (enabled & 2) filter();
    std::copy(buf, buf + kFrame, lines[n]->begin());
  }
}

void DacMixer::add_voice(uint32_t voice) {
  begin_frame();
  Voice v;
  const uint32_t addr = voice_blocks_ + voice * kVoiceWords * 2;
  if (addr + kVoiceWords * 2 > kRamSize) return;
  for (int i = 0; i < kVoiceWords; ++i) v.w[i] = int16_t(ram16(addr + 2 * i));
  if (!v.w[kEnabled] || v.w[kDone]) return;

  Buffer input;
  load_input(v, input);

  // One-pole low-pass, then an optional biquad.
  if (const int32_t coeff = v.u(kLowPassCoeff)) {
    int32_t yn1 = v.w[kReset] ? 0 : v.w[kLowPassY], xn1 = v.w[kReset] ? 0 : v.w[kLowPassX];
    for (int16_t& s : input) {
      const int32_t xn0 = s;
      s = clamp16(((int64_t(xn0 - xn1) * coeff) >> 7) + yn1);
      yn1 = s, xn1 = xn0;
    }
    v.set(kLowPassY, uint32_t(yn1)), v.set(kLowPassX, uint32_t(xn1));
  }
  const int16_t* bq = &v.w[kBiquad];
  if ((v.u(kFilters) & 0x20) && (bq[0] != 0x7FFF || bq[1] || bq[2] || bq[3])) {
    int32_t xn1 = v.w[kBiquadHistory], xn2 = v.w[kBiquadHistory + 1];
    int32_t yn1 = v.w[kBiquadHistory + 2], yn2 = v.w[kBiquadHistory + 3];
    for (int16_t& s : input) {
      const int32_t xn0 = s;
      s = clamp16((int64_t(bq[0]) * xn1 + int64_t(bq[1]) * xn2 + int64_t(bq[2]) * yn1 + int64_t(bq[3]) * yn2) >> 15);
      xn2 = xn1, xn1 = xn0, yn2 = yn1, yn1 = s;
    }
    v.set(kBiquadHistory, uint32_t(xn1)), v.set(kBiquadHistory + 1, uint32_t(xn2));
    v.set(kBiquadHistory + 2, uint32_t(yn1)), v.set(kBiquadHistory + 3, uint32_t(yn2));
  }

  if (v.w[kUseDolby]) {
    // Positional mixing over four speakers, plus the matching reverb sends; this microcode doubles the gains.
    if (v.w[kEndRequested]) {
      v.w[kDolbyTarget] = int16_t(v.w[kDolbyCurrent] / 2);
      if (!v.w[kDolbyTarget]) v.w[kDone] = 1;
    }
    const uint16_t pos = v.u(kDolbyPosition);
    const int x = (pos >> 8) & 0x7F, y = pos & 0x7F;
    const int32_t right = sine_[x], back = sine_[y], left = sine_[x ^ 0x7F], front = sine_[y ^ 0x7F];
    int16_t quadrant[4] = {int16_t((left * front) >> 15), int16_t((left * back) >> 15),
                           int16_t((right * front) >> 15), int16_t((right * back) >> 15)};
    const int16_t delta = int16_t(v.w[kDolbyTarget] - v.w[kDolbyCurrent]);
    int16_t deltas[4], reverb_volumes[4], reverb_deltas[4];
    for (int i = 0; i < 4; ++i) deltas[i] = int16_t((int32_t(uint16_t(quadrant[i])) * delta) >> 15);
    for (int16_t& q : quadrant) q = int16_t((int32_t(q) * v.w[kDolbyCurrent]) >> 15);
    for (int i = 0; i < 4; ++i) {
      reverb_volumes[i] = int16_t((int32_t(quadrant[i]) * v.w[kDolbyReverb]) >> 15);
      reverb_deltas[i] = int16_t((int32_t(deltas[i]) * v.w[kDolbyReverb]) >> 15);
    }
    Buffer* dry[4] = {&front_left_, &back_left_, &front_right_, &back_right_};
    Buffer* wet[4] = {&reverb_front_left_, &reverb_back_left_, &reverb_front_right_, &reverb_back_right_};
    for (int i = 0; i < 4; ++i) {
      add_ramped(*dry[i], input, quadrant[i] << 16, (deltas[i] << 16) / kFrame);
      add_ramped(*wet[i], input, reverb_volumes[i] << 16, (reverb_deltas[i] << 16) / kFrame);
    }
    v.w[kDolbyCurrent] = v.w[kDolbyTarget];
  } else {
    // Six channels, each to a mixing buffer, the volume ramping from current to target over the frame.
    if (v.w[kEndRequested]) {
      bool silent = true;
      for (int c = 0; c < 6; ++c) {
        int16_t& target = v.w[kChannels + 4 * c + 1];
        target = int16_t(v.w[kChannels + 4 * c + 2] / 2);
        silent &= target == 0;
      }
      if (silent) v.w[kDone] = 1;
    }
    for (int c = 0; c < 6; ++c) {
      const uint16_t id = v.u(kChannels + 4 * c);
      if (!id) continue;
      int16_t& current = v.w[kChannels + 4 * c + 2];
      const int16_t delta = int16_t(v.w[kChannels + 4 * c + 1] - current);
      const int32_t step = (int32_t(delta) << 16) / kFrame;
      if (!current && !step) continue;
      if (Buffer* dst = buffer_for(id)) current = int16_t(add_ramped(*dst, input, int32_t(current) << 16, step) >> 16);
    }
  }
  if (!v.w[kUseConstant]) v.w[kReset] = 0;

  for (int i = 0; i < 0x80; ++i) {  // the last 0x40 words belong to the game
    ram_[addr + 2 * i] = uint8_t(v.u(i) >> 8);
    ram_[addr + 2 * i + 1] = uint8_t(v.u(i));
  }
}

int DacMixer::raw_samples_needed(const Voice& v) const {
  return (v.u(kPosFrac) + kFrame * v.u(kRatio)) >> 12;  // both 4.12
}

void DacMixer::load_input(Voice& v, Buffer& out) {
  if (v.w[kUseConstant]) {
    out.fill(v.w[kConstant]);
    return;
  }
  const uint32_t ratio = v.u(kRatio);
  int16_t raw[4 + 0x500 + 0x20];
  std::copy(&v.w[kResampleHistory], &v.w[kResampleHistory] + 4, raw);
  switch (v.u(kSource)) {
    case kSquare:
    case kSquareQuarter: {
      const int shift = v.u(kSource) == kSquare ? 1 : 2;
      const uint32_t mask = (1u << shift) - 1, step = ratio << (shift - 1);
      uint32_t pos = uint32_t(v.u(kPosFrac)) << shift;
      for (int16_t& s : out) {
        s = ((pos >> 16) & mask) ? int16_t(-0x4000) : int16_t(0x4000);
        pos += step;
      }
      v.set(kPosFrac, pos >> shift);
      return;
    }
    case kSaw: {
      uint32_t pos = v.u(kPosFrac);
      for (int16_t& s : out) {
        s = int16_t(pos);
        pos += ratio >> 1;
      }
      v.set(kPosFrac, pos);
      return;
    }
    case kPattern0: case kPattern0Variable: case kPattern1: case kPattern2: case kPattern3: {
      const uint16_t src = v.u(kSource);
      const int index = src == kPattern1 ? 1 : src == kPattern2 ? 2 : src == kPattern3 ? 3 : 0;
      const int16_t* pattern = patterns_.data() + index * 0x40;
      uint32_t pos = uint32_t(v.u(kPosFrac)) << 6;
      for (int i = 0; i < kFrame; ++i) {
        out[i] = pattern[(pos >> 16) & 0x3F];
        pos = (pos + (ratio << 5)) % (0x40u << 16);
        if (src == kPattern0Variable) pos = uint32_t((int64_t(pos) << 10) + back_right_[i] * int64_t(ratio)) >> 10;
      }
      v.set(kPosFrac, pos >> 6);
      return;
    }
    case kPcm8: read_pcm(v, raw + 4, raw_samples_needed(v), 1); break;
    case kPcm16: read_pcm(v, raw + 4, raw_samples_needed(v), 2); break;
    case kAfcLow: case kAfcHigh: read_afc(v, raw + 4, raw_samples_needed(v)); break;
    case kPcm16Ram: read_ram_pcm(v, raw + 4, raw_samples_needed(v)); break;
    default: out.fill(0); return;
  }
  resample(v, raw, out);
}

// 4.12 position; below a 4:1 ratio, 4-tap interpolation with the game's 64 phases of coefficients.
void DacMixer::resample(Voice& v, const int16_t* raw, Buffer& out) {
  const uint32_t ratio = v.u(kRatio);
  uint32_t pos = v.u(kPosFrac);
  if ((ratio >> 12) >= 4) {
    for (int16_t& s : out) {
      pos += ratio;
      s = raw[pos >> 12];
    }
  } else {
    for (int16_t& s : out) {
      const int16_t* c = &resampling_[((pos & 0xFFF) >> 6) * 4];
      const int16_t* in = &raw[pos >> 12];
      int64_t acc = 0;
      for (int i = 0; i < 4; ++i) acc += int64_t(2) * c[i] * in[i];
      s = clamp16(acc >> 16);
      pos += ratio;
    }
  }
  for (int i = 0; i < 4; ++i) v.w[kResampleHistory + i] = raw[(pos >> 12) + i];
  v.w[kConstant] = out[kFrame - 1];
  v.set(kPosFrac, pos & 0xFFF);
}

void DacMixer::read_pcm(Voice& v, int16_t* dst, int count, int bytes) {
  if (v.w[kDone]) {
    std::fill(dst, dst + count, 0);
    return;
  }
  auto rewind = [&] {
    v.set32(kRemaining, v.u32(kLoopStart) - v.u32(kPosition));
    v.set32(kAramAddr, v.u32(kBaseAddress) + v.u32(kPosition) * bytes);
  };
  if (v.w[kReset]) rewind();
  v.w[kEndReached] = 0;
  while (count > 0) {
    if (v.w[kEndReached]) {
      v.w[kEndReached] = 0;
      if (!v.w[kLooping]) {
        std::fill(dst, dst + count, 0);
        v.w[kDone] = 1;
        break;
      }
      v.set32(kPosition, v.u32(kLoopAddress));
      rewind();
      if (!v.u32(kRemaining)) {  // an empty loop would never end
        std::fill(dst, dst + count, 0);
        break;
      }
    }
    const int n = int(std::min<uint32_t>(v.u32(kRemaining), uint32_t(count)));
    uint32_t a = v.u32(kAramAddr);
    for (int i = 0; i < n; ++i, a += bytes)
      dst[i] = bytes == 1 ? int16_t(aram_[a & kAramMask] << 8)
                          : int16_t(aram_[a & kAramMask] << 8 | aram_[(a + 1) & kAramMask]);
    dst += n;
    count -= n;
    v.set32(kAramAddr, a);
    v.set32(kRemaining, v.u32(kRemaining) - n);
    if (!v.u32(kRemaining)) v.w[kEndReached] = 1;
  }
}

// AFC: blocks of 16 samples, 9 bytes (4-bit) or 5 bytes (2-bit), each with a scale and one of 16 predictors.
// Decoded samples left over from a block wait in the voice block.
void DacMixer::read_afc(Voice& v, int16_t* dst, int count) {
  int16_t* cache = &v.w[kAfcSamples];
  if (v.w[kReset]) {
    cache[15] = cache[14] = 0;
    v.w[kAfcLeft] = 0;
    v.set32(kRemaining, v.u32(kLoopStart));
    v.set32(kAramAddr, v.u32(kBaseAddress));
  }
  if (v.w[kDone]) {
    std::fill(dst, dst + count, 0);
    return;
  }
  if (v.u(kAfcLeft) > 16) v.w[kAfcLeft] = 16;
  for (;;) {
    const int left = v.u(kAfcLeft), n = std::min(left, count);
    std::copy(cache + 16 - left, cache + 16 - left + n, dst);
    dst += n;
    count -= n;
    v.w[kAfcLeft] = int16_t(left - n);
    if (!count) return;
    const uint32_t remaining = v.u32(kRemaining);
    if (uint32_t(count) <= remaining) {
      const int blocks = (count + 15) >> 4, decoded = blocks << 4;
      if (uint32_t(decoded) < remaining) {
        v.w[kAfcLeft] = int16_t(decoded - count);
        v.set32(kRemaining, remaining - decoded);
      } else {
        v.w[kAfcLeft] = int16_t(remaining - count);
        v.set32(kRemaining, 0);
      }
      decode_afc(v, dst, blocks);
      if (v.w[kAfcLeft]) {
        std::copy(dst + decoded - 16, dst + decoded, cache);
        if (!v.u32(kRemaining) && v.u32(kLoopStart)) {
          const int16_t* src = cache + ((v.u32(kLoopStart) + 15) & 15);
          for (int i = 0; i < v.u(kAfcLeft); ++i) cache[15 - i] = *src--;
        }
      }
      return;
    }
    if (remaining) {
      count -= int(remaining);
      decode_afc(v, dst, int((remaining + 15) >> 4));
      dst += remaining;
    }
    if (!v.w[kLooping]) {
      v.w[kDone] = 1;
      std::fill(dst, dst + count, 0);
      return;
    }
    // Loop: restart from the block holding the loop point, with the predictor history the game saved.
    const uint32_t loop = v.u32(kLoopAddress);
    v.set32(kAramAddr, v.u32(kBaseAddress) + (loop >> 4) * v.u(kSource));
    cache[14] = v.w[kLoopYn2];
    cache[15] = v.w[kLoopYn1];
    decode_afc(v, cache, 1);
    v.w[kAfcLeft] = int16_t(16 - (loop & 15));
    v.set32(kRemaining, v.u32(kLoopStart) - v.u(kAfcLeft) - loop);
    if (!v.u32(kRemaining) && !v.w[kAfcLeft]) {  // degenerate loop
      std::fill(dst, dst + count, 0);
      return;
    }
  }
}

void DacMixer::decode_afc(Voice& v, int16_t* dst, int blocks) {
  const int bytes = v.u(kSource);  // 9 or 5 bytes per block
  uint32_t a = v.u32(kAramAddr);
  v.set32(kAramAddr, a + uint32_t(blocks * bytes));
  int32_t yn1 = v.w[kAfcSamples + 15], yn2 = v.w[kAfcSamples + 14];
  for (int b = 0; b < blocks; ++b) {
    const uint8_t header = aram_[a++ & kAramMask];
    const int32_t delta = int16_t(1 << ((header >> 4) & 0xF));
    const int predictor = header & 0xF;
    int16_t codes[16];
    if (bytes == 9) {
      for (int i = 0; i < 16; i += 2) {
        const uint8_t byte = aram_[a++ & kAramMask];
        codes[i] = int16_t(int16_t(uint16_t(byte >> 4) << 12) >> 1);
        codes[i + 1] = int16_t(int16_t(uint16_t(byte & 0xF) << 12) >> 1);
      }
    } else {
      for (int i = 0; i < 16; i += 4) {
        const uint8_t byte = aram_[a++ & kAramMask];
        for (int k = 0; k < 4; ++k) codes[i + k] = int16_t(int16_t(uint16_t((byte >> (6 - 2 * k)) & 3) << 14) >> 1);
      }
    }
    for (int16_t code : codes) {
      const int32_t s = clamp16((delta * code + yn1 * afc_[predictor * 2] + yn2 * afc_[predictor * 2 + 1]) >> 11);
      *dst++ = int16_t(s);
      yn2 = yn1, yn1 = s;
    }
  }
  v.w[kAfcSamples + 14] = int16_t(yn2);
  v.w[kAfcSamples + 15] = int16_t(yn1);
}

// 16-bit samples straight from RAM (streams), the position counting samples from the base address.
void DacMixer::read_ram_pcm(Voice& v, int16_t* dst, int count) {
  uint32_t addr = v.u32(kBaseAddress) + uint32_t(v.u(kPosition)) * 2;
  const uint32_t remaining = v.u32(kRemaining);
  if (uint32_t(count) > remaining) {
    int16_t last = 0;
    for (uint32_t i = 0; i < remaining; ++i) last = dst[i] = int16_t(ram16(addr + 2 * i));
    std::fill(dst + remaining, dst + count, last);
    v.set(kPosition, v.u(kPosition) + remaining);
    v.set32(kRemaining, 0);
    v.w[kDone] = 1;
    return;
  }
  v.set32(kRemaining, remaining - count);
  const int before_loop = uint16_t(v.u(kLoopStart) - v.u(kPosition));
  v.set(kSamplesBeforeLoop, uint32_t(before_loop));
  if (count <= before_loop) {
    for (int i = 0; i < count; ++i) dst[i] = int16_t(ram16(addr + 2 * i));
    v.set(kPosition, v.u(kPosition) + count);
  } else {
    for (int i = 0; i < before_loop; ++i) dst[i] = int16_t(ram16(addr + 2 * i));
    v.set32(kBaseAddress, v.u32(kLoopAddress));
    addr = v.u32(kLoopAddress);
    for (int i = before_loop; i < count; ++i) dst[i] = int16_t(ram16(addr + 2 * (i - before_loop)));
    v.set(kPosition, uint32_t(count - before_loop));
  }
}
