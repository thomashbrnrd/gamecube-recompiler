#include "hw.hpp"

#include <algorithm>
#include <thread>
#include <cstring>

namespace {

// The GPU signals draw done and tokens after it has drawn; 0.5 ms stands for that. Without a delay, a game can take
// the interrupt before it has queued the frame it waits for (Mario Power Tennis never shows its first frame).
constexpr uint64_t kGpuDelaysPerSecond = 2000;
constexpr uint32_t kHalfLinesPerField = 525;  // 60 Hz modes: 525 lines per frame of two fields
// Without an instruction count, time advances on timebase reads and on interrupt re-enables (every OS call).
constexpr uint64_t kTimebaseReadTicks = 100;
constexpr uint64_t kSafePointTicks = 20;  // dearer, the sound of a busy Wii game takes all the time there is
// Threads that wait by yielding to each other (Fire Emblem) must not spin more than on the console.
constexpr uint64_t kContextLoadTicks = 400;

// PI interrupt cause bits (INTSR / INTMR).
enum : uint16_t { kPiDi = 1 << 2, kPiSi = 1 << 3, kPiExi = 1 << 4, kPiAi = 1 << 5, kPiDsp = 1 << 6, kPiVi = 1 << 8, kPiPeToken = 1 << 9, kPiPeFinish = 1 << 10, kPiCp = 1 << 11, kPiIos = 1 << 14 };

// AI control: playing, 32 kHz stream rate (else 48 kHz), interrupt mask and status, counter reset.
enum : uint32_t { kAiPlay = 1, kAi32k = 2, kAiIntMask = 4, kAiInt = 8, kAiReset = 0x20 };

// PI CPU FIFO: base, end, write pointer (with its wrap flag).
enum : uint32_t { kPiFifoBase = 0x0C, kPiFifoEnd = 0x10, kPiFifoWrite = 0x14 };

// VI display interrupt registers DI0..DI3, high halves: INT status, ENB enable.
constexpr uint32_t kViDi0 = 0x30;
constexpr uint16_t kDiInt = 0x8000, kDiEnable = 0x1000;

}  // namespace

// Hardware registers are 16-bit; a 32-bit access covers two of them, high half first.
// The Wii has its own at 0xCD000000 (and 0xCD800000), and moved some of the GameCube's there, at the same offsets.
uint32_t Hardware::read(uint32_t addr, int size) {
  if (addr >> 24 == 0xCD) {
    if ((addr & 0xFFF000) == 0x006000) return read(addr - 0x01000000, size);
    return ios_ && size == 4 ? ios_->read32(addr & 0x7FFFFF) : 0;
  }
  if ((addr & 0xFFFFFF00) == 0xCC006400 && size == 4) return si_.read32(addr & 0xFF);  // 32-bit registers
  if ((addr & 0xFFFFFFC0) == 0xCC006800 && size == 4) return exi_.read32(addr & 0x3F);
  if (size == 4) return (uint32_t(read16(addr)) << 16) | read16(addr + 2);
  const uint16_t v = read16(addr & ~1u);
  return size == 2 ? v : (addr & 1 ? v & 0xFF : v >> 8);
}

void Hardware::write(uint32_t addr, uint32_t value, int size) {
  if (addr >> 24 == 0xCD) {
    if ((addr & 0xFFF000) == 0x006000) return write(addr - 0x01000000, value, size);
    if (ios_ && size == 4) ios_->write32(addr & 0x7FFFFF, value, now_);
    return;
  }
  if ((addr & 0xFFFFF000) == 0xCC008000) {
    ppc_pipe_store(&pipe_, value, size);
  } else if ((addr & 0xFFFFFF00) == 0xCC006400 && size == 4) {
    si_.write32(addr & 0xFF, value, now_);
  } else if ((addr & 0xFFFFFFC0) == 0xCC006800 && size == 4) {
    exi_.write32(addr & 0x3F, value);
  } else if (size == 4) {
    write16(addr, uint16_t(value >> 16));
    write16(addr + 2, uint16_t(value));
  } else if (size == 2) {
    write16(addr, uint16_t(value));
  }
}

// The CPU polling the PE token waits for the GPU: the clock jumps to the GPU's next signal, as it does in other
// busy-wait loops, or the token would never come. Not on other registers: the SDK reads and writes back the PE
// control, and a draw done landing between the two would be acknowledged before its interrupt is taken.
void Hardware::wait_for_gpu() {
  if (gx_.event() == UINT64_MAX) return;
  now_ = std::max(now_, gx_.event());
  run_events();
}

uint16_t Hardware::read16(uint32_t addr) {
  const uint32_t off = addr & 0xFFE;
  switch (addr & 0xFFFFF000) {
    case 0xCC000000:
      return gx_.read_cp(off);
    case 0xCC001000:
      if (off == 0x0E) wait_for_gpu();  // token: polled until the GPU gets there
      return gx_.read_pe(off);
    case 0xCC002000:
      // Beam position: the line counts through both fields of a frame and the horizontal count says which half
      // of it, as VIGetNextField reads them (a video player starts interlaced movies on a given field).
      if (off == 0x2C || off == 0x2E) {
        const uint64_t half_line = (field_count_ & 1) * kHalfLinesPerField +
                                   (now_ - field_start_) * kHalfLinesPerField / field_ticks_;
        const uint16_t half_width = vi_[0x06 / 2] & 0x1FF;
        return off == 0x2C ? uint16_t(1 + half_line / 2) : uint16_t(1 + (half_line & 1) * half_width);
      }
      return off < sizeof vi_ ? vi_[off / 2] : 0;
    case 0xCC003000:
      if (off == 0x00) return 0x0001;  // reset switch released
      if (off == 0x02) return interrupt_cause();
      return off < sizeof pi_ ? pi_[off / 2] : 0;
    case 0xCC005000:
      return dsp_.read16(off);
    case 0xCC006000:
      if (off >= 0xC00) {
        const uint32_t r = (off - 0xC00) / 4, v = r == 2 ? ai_samples() : r < 4 ? ai_[r] : 0;
        if (r == 2) ai_polled_ = true;
        return off & 2 ? uint16_t(v) : uint16_t(v >> 16);
      }
      return dvd_.read16(off);
    default:
      return 0;
  }
}

void Hardware::write16(uint32_t addr, uint16_t value) {
  const uint32_t off = addr & 0xFFE;
  switch (addr & 0xFFFFF000) {
    case 0xCC000000:
      gx_.write_cp(off, value);
      break;
    case 0xCC001000:
      gx_.write_pe(off, value);
      break;
    case 0xCC002000:
      if (off < sizeof vi_) vi_[off / 2] = value;
      break;
    case 0xCC003000:
      if (off >= 4 && off < sizeof pi_) pi_[off / 2] = value;
      break;
    case 0xCC005000:
      dsp_.write16(off, value);
      if (off == 0x36) {
        if (!dsp_.aid_enabled()) aid_end_ = UINT64_MAX;
        else if (aid_end_ == UINT64_MAX) {
          aid_end_ = now_ + aid_block_ticks();
          aid_block_start();
        }
      }
      break;
    case 0xCC006000:
      if (off >= 0xC00) {
        const uint32_t r = (off - 0xC00) / 4;
        if (r >= 4) break;
        // 32-bit registers: act once the low half, written last, arrives.
        const uint32_t v = off & 2 ? (ai_[r] & 0xFFFF0000) | value : (ai_[r] & 0xFFFF) | uint32_t(value) << 16;
        if (off & 2) write_ai(r, v);
        else if (r != 0) ai_[r] = v;
        break;
      }
      dvd_.write16(off, value, now_);
      break;
  }
}

uint16_t Hardware::interrupt_cause() const {
  uint16_t cause = 0;
  if (dvd_.interrupt_pending()) cause |= kPiDi;
  if (si_.interrupt_pending()) cause |= kPiSi;
  if (exi_.interrupt_pending()) cause |= kPiExi;
  if ((ai_[0] & kAiInt) && (ai_[0] & kAiIntMask)) cause |= kPiAi;
  if (dsp_.interrupt_pending()) cause |= kPiDsp;
  if (gx_.token_interrupt()) cause |= kPiPeToken;
  if (gx_.cp_interrupt()) cause |= kPiCp;
  if (gx_.finish_interrupt()) cause |= kPiPeFinish;
  for (uint32_t i = 0; i < 4; ++i)
    if ((vi_[(kViDi0 + 4 * i) / 2] & (kDiInt | kDiEnable)) == (kDiInt | kDiEnable)) cause |= kPiVi;
  if (ios_ && ios_->interrupt_pending()) cause |= kPiIos;
  return cause;
}

uint32_t Hardware::ai_samples() const {
  if (!(ai_[0] & kAiPlay)) return ai_base_;
  const uint64_t rate = ai_[0] & kAi32k ? 32000 : 48000;
  return ai_base_ + uint32_t((now_ - ai_start_) * rate / ticks_per_second_);
}

// Time at which the sample counter reaches the interrupt timing register.
// Stereo 16-bit samples at the DSP rate: AICR bit 6 selects 32 kHz (AX frames: 160 samples per 5 ms), else 48 kHz.
uint64_t Hardware::aid_block_ticks() const {
  const uint64_t rate = ai_[0] & 0x40 ? 32000 : 48000;
  return std::max<uint64_t>(dsp_.aid_bytes(), 32) / 4 * ticks_per_second_ / rate;
}

// The block is read from RAM when it starts, as the DMA latches its address then.
void Hardware::aid_block_start() {
  if (!audio_sink_) return;
  const uint32_t addr = dsp_.aid_address(), bytes = dsp_.aid_bytes();
  if (!bytes || !ppc_is_ram(addr, bytes)) return;
  int16_t frames[2 * 4096];
  const uint32_t count = std::min<uint32_t>(bytes / 2, sizeof frames / 2);
  for (uint32_t i = 0; i < count; ++i) frames[i] = int16_t(ram_[addr + 2 * i] << 8 | ram_[addr + 2 * i + 1]);
  audio_sink_(frames, count / 2, ai_[0] & 0x40 ? 32000 : 48000);
}

uint64_t Hardware::ai_event() const {
  if (!(ai_[0] & kAiPlay) || (ai_[0] & kAiInt) || ai_[3] <= ai_samples()) return UINT64_MAX;
  const uint64_t rate = ai_[0] & kAi32k ? 32000 : 48000;
  return ai_start_ + ((ai_[3] - ai_base_) * ticks_per_second_ + rate - 1) / rate;
}

void Hardware::write_ai(uint32_t reg, uint32_t value) {
  if (reg == 2) return;  // the counter is read-only
  if (reg == 3) {
    ai_[3] = value;
    return;
  }
  if (reg == 1) {
    ai_[1] = value;
    return;
  }
  ai_base_ = value & kAiReset ? 0 : ai_samples();
  ai_start_ = now_;
  ai_[0] = (value & ~(kAiReset | kAiInt)) | (ai_[0] & kAiInt & ~value);
}

void Hardware::flush_pipe() {
  auto reg32 = [&](uint32_t off) { return uint32_t(pi_[off / 2]) << 16 | pi_[off / 2 + 1]; };
  const uint32_t base = reg32(kPiFifoBase) & 0x1FFFFFE0, end = reg32(kPiFifoEnd) & 0x1FFFFFE0;
  uint32_t write = reg32(kPiFifoWrite);
  const uint32_t ptr = write & (fifo_wrap_ - 32);
  if (ppc_is_ram(ptr, kBurst)) std::memcpy(ram_ + ptr, pipe_.data, kBurst);
  write = ptr == end ? base | fifo_wrap_ : (write & fifo_wrap_) | (ptr + kBurst);
  pi_[kPiFifoWrite / 2] = uint16_t(write >> 16);
  pi_[kPiFifoWrite / 2 + 1] = uint16_t(write);
  gx_.fifo_written(pipe_.data, kBurst, ptr, now_ + ticks_per_second_ / kGpuDelaysPerSecond);
}

void Hardware::pace() {
  using namespace std::chrono;
  const auto host_now = steady_clock::now();
  const auto due = host_start_ + duration_cast<steady_clock::duration>(duration<double>(
                                     double(field_start_ - host_start_ticks_) / ticks_per_second_ / speed_));
  // Too far behind (loading, a slow frame): restart from here rather than rush to catch up.
  if (host_start_ticks_ == 0 || host_now - due > milliseconds(100)) {
    host_start_ = host_now;
    host_start_ticks_ = field_start_;
    return;
  }
  std::this_thread::sleep_until(due);
}

void Hardware::context_loaded() { now_ += kContextLoadTicks; }

uint64_t Hardware::read_timebase() {
  now_ += kTimebaseReadTicks;
  run_events();
  return now_;
}

uint32_t Hardware::decrementer() const { return dec_value_ - uint32_t(now_ - dec_base_); }

void Hardware::set_decrementer(uint32_t value) {
  dec_value_ = value;
  dec_base_ = now_;
  dec_armed_ = !(value & 0x80000000);
}

uint64_t Hardware::decrementer_event() const { return dec_armed_ ? dec_base_ + dec_value_ + 1 : UINT64_MAX; }

uint64_t Hardware::next_event() const {
  return std::min({field_start_ + field_ticks_, ios_ ? ios_->event() : UINT64_MAX, gx_.event(), decrementer_event(), dvd_.event(), ai_event(), si_.event(), aid_end_});
}

void Hardware::run_events() {
  while (field_start_ + field_ticks_ <= now_) {
    field_start_ += field_ticks_;
    ++field_count_;
    // Both display interrupts the SDK programs fire once per field.
    for (uint32_t i = 0; i < 2; ++i) {
      uint16_t& hi = vi_[(kViDi0 + 4 * i) / 2];
      if (hi & kDiEnable) hi |= kDiInt;
    }
    si_.poll();  // controllers report once per field
    if (speed_ > 0) pace();
  }
  while (aid_end_ <= now_) {
    dsp_.aid_block_done();
    aid_end_ = dsp_.aid_enabled() ? aid_end_ + aid_block_ticks() : UINT64_MAX;
    if (aid_end_ != UINT64_MAX) aid_block_start();
  }
  if (ios_) ios_->run(now_);
  dvd_.run(now_);
  gx_.run(now_);
  si_.run(now_);
  if (ai_event() <= now_) ai_[0] |= kAiInt;
  if (decrementer_event() <= now_) {
    dec_armed_ = false;
    dec_pending_ = true;
  }
}

uint32_t Hardware::pending_exception(const PPCState* s, Wait loop) {
  const bool idle = loop == Wait::kIdle || (loop == Wait::kEndless && found_no_work_);
  found_no_work_ = loop == Wait::kEndless;
  // An interrupt already pending is taken before any time passes.
  const bool wait = idle && !((s->msr & 0x8000) && ((interrupt_cause() & pi_[0x06 / 2]) || dec_pending_));
  if (wait) {
    uint64_t next = next_event();
    // A busy wait on the audio sample counter waits for its next sample, not for the next event.
    if (ai_polled_ && (ai_[0] & kAiPlay)) {
      const uint64_t rate = ai_[0] & kAi32k ? 32000 : 48000;
      next = std::min(next, ai_start_ + (uint64_t(ai_samples() - ai_base_ + 1) * ticks_per_second_ + rate - 1) / rate);
    }
    now_ = std::max(now_, next);
  } else if (!idle) {
    now_ += kSafePointTicks;
  }
  ai_polled_ = false;
  run_events();
  if (!(s->msr & 0x8000)) return 0;  // MSR[EE]
  if (interrupt_cause() & pi_[0x06 / 2]) return 0x500;
  if (dec_pending_) {
    dec_pending_ = false;
    return 0x900;
  }
  return 0;
}
