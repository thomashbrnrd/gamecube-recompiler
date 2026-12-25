#include "ax.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "dsp.hpp"
#include "ppc_state.h"

namespace {

// PB fields, in 16-bit words (see docs/audio.md).
enum : uint32_t {
  kNext = 0, kSrcSelect = 4, kState = 7, kType = 8,
  kMix = 9,          // 9 buses: volume, then per-sample delta
  kUpdNum = 34,      // updates per millisecond (5), then their list address
  kUpdData = 39,
  kVeVolume = 50,    // then its change per sample
  kLoopFlag = 55, kFormat = 56, kLoopAddr = 57, kEndAddr = 59, kCurAddr = 61,
  kCoefs = 63, kPredScale = 80, kYn1 = 81, kYn2 = 82,
  kRatio = 83, kFrac = 85, kLast = 86,
  kLoopPredScale = 90, kLoopYn1 = 91, kLoopYn2 = 92,
  kWords = 96,
  // On Wii the control of the mixer takes two words, which moves what follows up to the addresses of the samples.
  kWiiState = 8, kWiiType = 9, kWiiMix = 10, kWiiVeVolume = 53,
};
enum : uint16_t { kFormatAdpcm = 0x00, kFormatPcm16 = 0x0A, kFormatPcm8 = 0x19 };

uint32_t phys(uint32_t addr) { return ppc_physical(addr); }

uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
void put16(uint8_t* p, uint16_t v) {
  p[0] = uint8_t(v >> 8);
  p[1] = uint8_t(v);
}
void put32(uint8_t* p, uint32_t v) {
  put16(p, uint16_t(v >> 16));
  put16(p + 2, uint16_t(v));
}

uint32_t get32(const uint16_t* pb, uint32_t at) { return uint32_t(pb[at]) << 16 | pb[at + 1]; }
void set32(uint16_t* pb, uint32_t at, uint32_t v) {
  pb[at] = uint16_t(v >> 16);
  pb[at + 1] = uint16_t(v);
}

int16_t clamp16(int32_t v) { return int16_t(std::clamp(v, -32768, 32767)); }

}  // namespace

// `words`: the list's length in 16-bit words, as the BABExxxx mail gives it.
void AxMixer::run_list(uint32_t addr, uint32_t words) {
  if (!ppc_is_ram(phys(addr), 2 * words)) return;
  const uint8_t* p = ram_ + phys(addr);
  const uint8_t* end = p + 2 * words;
  if (wii_) return run_wii_list(p, end);
  auto arg32 = [&] {
    const uint32_t v = be32(p);
    p += 4;
    return v;
  };
  while (p + 2 <= end) {
    const uint16_t cmd = be16(p);
    p += 2;
    // Arguments past the list's end would send the mixer's output anywhere in RAM.
    const size_t args = cmd == 0x13 ? 24
                        : cmd == 0x04 || cmd == 0x05 || cmd == 0x10 || cmd == 0x0E || cmd == 0x12 ? 8
                        : cmd == 0x03 || cmd == 0x0F ? 0 : 4;
    if (p + args > end) return;
    switch (cmd) {
      case 0x00:  // setup: buses start silent (the game's initial values seen so far are all zero)
        arg32();
        std::memset(buses_, 0, sizeof buses_);
        break;
      case 0x02:  // voice list
        pb_list_ = arg32();
        break;
      case 0x03:  // process the voice list
        process_voices();
        break;
      case 0x04: {  // aux A: send to the CPU's effect callback, return its previous output into the main mix
        const uint32_t write = arg32(), read = arg32();
        aux(kAuxAL, write, read, 0x8000);
        break;
      }
      case 0x05:
      case 0x10: {  // aux B, the same
        const uint32_t write = arg32(), read = arg32();
        aux(kAuxBL, write, read, 0x8000);
        break;
      }
      case 0x06:  // main mix to RAM for the CPU
        write_buses(arg32(), kMainL, 3);
        break;
      case 0x07:  // start the main mix from the previous surround: the same in both speakers
        load_surround(arg32(), 1);
        break;
      case 0x11:  // the same, in opposite phase
        load_surround(arg32(), -1);
        break;
      case 0x09:  // main mix back from RAM (where 0x06 put it)
        mix_into(kMainL, arg32(), 3);
        break;
      case 0x12:  // compressor (threshold, frames, table): not done, only peaks would tell
        p += 8;
        break;
      case 0x13:  // Pro Logic II: aux A and the surround of aux B to the CPU; what comes back goes left and right
        write_buses(arg32(), kAuxAL, 3);
        write_buses(arg32(), kAuxBS, 1);
        for (Bus bus : {kMainL, kMainR, kAuxBL, kAuxBR}) mix_into(bus, arg32(), 1);
        break;
      case 0x0E: {  // output: surround buffer, for the next list, then the 16-bit stereo block the audio DMA plays
        write_buses(arg32(), kMainS, 1);
        output(arg32());
        break;
      }
      case 0x0F:
        return;
      default:
        std::fprintf(stderr, "ax: unknown command %04X, list dropped\n", cmd);
        return;
    }
  }
}

void AxMixer::run_wii_list(const uint8_t* p, const uint8_t* end) {
  auto arg16 = [&] { return p += 2, be16(p - 2); };
  auto arg32 = [&] { return p += 4, be32(p - 4); };
  while (p + 2 <= end) {
    const uint16_t cmd = arg16();
    constexpr uint8_t kArguments[] = {4, 4, 4, 4, 4, 10, 10, 10, 26, 26, 8, 10, 10, 16, 0};  // bytes
    if (cmd >= std::size(kArguments) || p + kArguments[cmd] > end) {
      std::fprintf(stderr, "ax: unknown command %04X, list dropped\n", cmd);
      return;
    }
    const uint8_t* const next = p + kArguments[cmd];
    switch (cmd) {
      case 0x00: std::memset(buses_, 0, sizeof buses_); break;  // setup
      case 0x01: load_surround(arg32(), 1); break;   // from the previous surround: the same in both speakers
      case 0x02: load_surround(arg32(), -1); break;  // the same, in opposite phase
      case 0x04:  // voices
        pb_list_ = arg32();
        process_voices();
        break;
      case 0x05: case 0x06: case 0x07: {  // aux A, B, C: to the CPU's effects and back, with a volume
        const int32_t volume = arg16();
        const uint32_t write = arg32(), read = arg32();
        aux(cmd == 0x05 ? kAuxAL : cmd == 0x06 ? kAuxBL : kAuxCL, write, read, volume);
        break;
      }
      case 0x0B: case 0x0C: {  // output (0x0C: for Pro Logic II): surround for the next list, then stereo
        const int32_t volume = arg16();
        write_buses(arg32(), kMainS, 1);
        output(arg32(), volume);
        break;
      }
      case 0x0E: return;
      default: break;  // compressor, Wii Remote speakers
    }
    p = next;
  }
}

void AxMixer::aux(Bus first, uint32_t write, uint32_t read, int32_t volume) {
  write_buses(write, first, 3);
  mix_into(kMainL, read, 3, volume);
}

void AxMixer::process_voices() {
  for (uint32_t pb = phys(pb_list_), n = 0; pb && ppc_is_ram(pb, 2 * kWords) && n < 256; ++n) {
    process_voice(pb);
    pb = phys(be32(ram_ + pb + 2 * kNext));
  }
}

uint8_t AxMixer::sample_byte(uint32_t address) const {
  if (!wii_) return aram_[address & (Dsp::kAramSize - 1)];
  return ppc_is_ram(address, 1) ? ram_[address] : 0;
}

// One sample at the voice's current address, advancing it; loops or stops at the end address.
int16_t AxMixer::next_sample(uint16_t* pb) {
  uint32_t cur = get32(pb, kCurAddr);
  int16_t sample = 0;
  switch (pb[kFormat]) {
    case kFormatAdpcm: {
      // 8-byte frames: a header byte (predictor, scale) then 14 four-bit samples; addresses count nibbles.
      if ((cur & 15) == 0) {
        pb[kPredScale] = sample_byte(cur >> 1);
        cur += 2;
      }
      const uint8_t byte = sample_byte(cur >> 1);
      int32_t nibble = cur & 1 ? byte & 0xF : byte >> 4;
      if (nibble >= 8) nibble -= 16;
      const uint32_t pred = (pb[kPredScale] >> 4) & 7, scale = pb[kPredScale] & 0xF;
      const int32_t c1 = int16_t(pb[kCoefs + 2 * pred]), c2 = int16_t(pb[kCoefs + 2 * pred + 1]);
      const int32_t yn1 = int16_t(pb[kYn1]), yn2 = int16_t(pb[kYn2]);
      sample = clamp16(((nibble * (1 << scale)) * 2048 + c1 * yn1 + c2 * yn2 + 1024) >> 11);
      pb[kYn2] = pb[kYn1];
      pb[kYn1] = uint16_t(sample);
      break;
    }
    case kFormatPcm16: sample = int16_t(sample_byte(cur * 2) << 8 | sample_byte(cur * 2 + 1)); break;
    case kFormatPcm8:
      sample = int16_t(int8_t(sample_byte(cur)) * 256);
      break;
    default:
      return 0;
  }
  if (cur >= get32(pb, kEndAddr)) {
    if (pb[kLoopFlag]) {
      cur = get32(pb, kLoopAddr);
      if (pb[kFormat] == kFormatAdpcm) {
        pb[kPredScale] = pb[kLoopPredScale];
        if (pb[wii_ ? kWiiType : kType] == 0) {  // streams keep their history across the loop
          pb[kYn1] = pb[kLoopYn1];
          pb[kYn2] = pb[kLoopYn2];
        }
      }
    } else {
      pb[wii_ ? kWiiState : kState] = 0;  // played to the end: the voice stops
    }
  } else {
    ++cur;
  }
  set32(pb, kCurAddr, cur);
  return sample;
}

void AxMixer::process_voice(uint32_t addr) {
  uint8_t* raw = ram_ + addr;
  uint16_t pb[kWords];
  for (uint32_t i = 0; i < kWords; ++i) pb[i] = be16(raw + 2 * i);
  uint16_t& state = pb[wii_ ? kWiiState : kState];
  if (state != 1) return;
  uint16_t* const envelope = &pb[wii_ ? kWiiVeVolume : kVeVolume];  // volume, then its change per sample
  uint16_t* const mix = &pb[wii_ ? kWiiMix : kMix];
  constexpr Bus kOrder[] = {kMainL, kMainR, kMainS, kAuxAL, kAuxAR, kAuxAS, kAuxBL, kAuxBR, kAuxBS};
  constexpr Bus kWiiOrder[] = {kMainL, kMainR, kAuxAL, kAuxAR, kAuxBL, kAuxBR,
                               kAuxCL, kAuxCR, kMainS, kAuxAS, kAuxBS, kAuxCS};
  const Bus* const order = wii_ ? kWiiOrder : kOrder;
  const int bus_count = int(wii_ ? std::size(kWiiOrder) : std::size(kOrder));

  // Parameter updates the CPU queued for each millisecond (32 samples): (word offset, value) pairs.
  const uint8_t* updates = ram_ + phys(get32(pb, kUpdData));
  const uint32_t ratio = get32(pb, kRatio);
  uint32_t frac = pb[kFrac];
  int32_t prev = int16_t(pb[kLast + 2]), next = int16_t(pb[kLast + 3]);

  for (int ms = 0; ms < samples_ / 32; ++ms) {
    for (uint32_t u = 0; !wii_ && u < pb[kUpdNum + ms] && phys(get32(pb, kUpdData)); ++u, updates += 4) {
      const uint16_t at = be16(updates);
      if (at < kWords) pb[at] = be16(updates + 2);
    }
    for (int i = ms * 32; i < ms * 32 + 32; ++i) {
      if (state != 1) break;
      // Linear resampling: the ratio is 16.16 input samples per output sample.
      frac += pb[kSrcSelect] == 2 ? 0x10000 : ratio;
      while (frac >= 0x10000) {
        frac -= 0x10000;
        prev = next;
        next = next_sample(pb);
      }
      int32_t s = prev + (((next - prev) * int32_t(frac)) >> 16);
      s = (s * int32_t(envelope[0])) >> 15;
      envelope[0] = uint16_t(std::clamp<int32_t>(envelope[0] + int16_t(envelope[1]), 0, 0x7FFF));
      for (int bus = 0; bus < bus_count; ++bus) {
        uint16_t& volume = mix[2 * bus];
        if (!volume && !mix[2 * bus + 1]) continue;
        buses_[order[bus]][i] += (s * int32_t(volume)) >> 15;
        volume = uint16_t(std::clamp<int32_t>(volume + int16_t(mix[2 * bus + 1]), 0, 0x7FFF));
      }
    }
  }
  pb[kFrac] = uint16_t(frac);
  pb[kLast + 2] = uint16_t(prev);
  pb[kLast + 3] = uint16_t(next);
  for (uint32_t i = 0; i < kWords; ++i) put16(raw + 2 * i, pb[i]);
}

void AxMixer::write_buses(uint32_t addr, Bus first, int count) {
  uint8_t* p = ram_ + phys(addr);
  if (!ppc_is_ram(phys(addr), uint32_t(count) * samples_ * 4)) return;
  for (int b = 0; b < count; ++b)
    for (int i = 0; i < samples_; ++i, p += 4) put32(p, uint32_t(buses_[first + b][i]));
}

// Effect returns (left, right, surround) are added to the main mix.
void AxMixer::mix_into(Bus first, uint32_t addr, int count, int32_t volume) {
  const uint8_t* p = ram_ + phys(addr);
  if (!ppc_is_ram(phys(addr), uint32_t(count) * samples_ * 4)) return;
  for (int b = 0; b < count; ++b)
    for (int i = 0; i < samples_; ++i, p += 4) buses_[first + b][i] += int32_t((int64_t(int32_t(be32(p))) * volume) >> 15);
}

void AxMixer::load_surround(uint32_t addr, int left_sign) {
  const uint8_t* p = ram_ + phys(addr);
  if (!ppc_is_ram(phys(addr), samples_ * 4)) return;
  for (int i = 0; i < samples_; ++i, p += 4) {
    const int32_t v = int32_t(be32(p));
    buses_[kMainL][i] = left_sign * v;
    buses_[kMainR][i] = v;
    buses_[kMainS][i] = 0;
  }
}

void AxMixer::output(uint32_t addr, int32_t volume) {
  uint8_t* p = ram_ + phys(addr);
  if (!ppc_is_ram(phys(addr), samples_ * 4)) return;
  for (int i = 0; i < samples_; ++i, p += 4) {
    put16(p, uint16_t(clamp16(int32_t((int64_t(buses_[kMainL][i]) * volume) >> 15))));
    put16(p + 2, uint16_t(clamp16(int32_t((int64_t(buses_[kMainR][i]) * volume) >> 15))));
  }
}
