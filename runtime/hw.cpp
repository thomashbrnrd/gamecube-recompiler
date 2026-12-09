#include "hw.hpp"

#include <algorithm>
#include <cstring>

namespace {

constexpr uint64_t kFieldTicks = Hardware::kTicksPerSecond / 60;
constexpr uint32_t kLinesPerField = 263;
// Without an instruction count, time advances on timebase reads and on interrupt re-enables (every OS call).
constexpr uint64_t kTimebaseReadTicks = 100;
constexpr uint64_t kSafePointTicks = 100;

// PI interrupt cause bits (INTSR / INTMR).
enum : uint16_t { kPiDsp = 1 << 6, kPiVi = 1 << 8, kPiPeToken = 1 << 9, kPiPeFinish = 1 << 10 };

// PI CPU FIFO: base, end, write pointer (bit 26 is the wrap flag).
enum : uint32_t { kPiFifoBase = 0x0C, kPiFifoEnd = 0x10, kPiFifoWrite = 0x14 };

// VI display interrupt registers DI0..DI3, high halves: INT status, ENB enable.
constexpr uint32_t kViDi0 = 0x30;
constexpr uint16_t kDiInt = 0x8000, kDiEnable = 0x1000;

}  // namespace

// Hardware registers are 16-bit; a 32-bit access covers two of them, high half first.
uint32_t Hardware::read(uint32_t addr, int size) {
  if (size == 4) return (uint32_t(read16(addr)) << 16) | read16(addr + 2);
  const uint16_t v = read16(addr & ~1u);
  return size == 2 ? v : (addr & 1 ? v & 0xFF : v >> 8);
}

void Hardware::write(uint32_t addr, uint32_t value, int size) {
  if ((addr & 0xFFFFF000) == 0xCC008000) {
    gather_pipe(value, size);
  } else if (size == 4) {
    write16(addr, uint16_t(value >> 16));
    write16(addr + 2, uint16_t(value));
  } else if (size == 2) {
    write16(addr, uint16_t(value));
  }
}

uint16_t Hardware::read16(uint32_t addr) {
  const uint32_t off = addr & 0xFFE;
  switch (addr & 0xFFFFF000) {
    case 0xCC000000:
      return gx_.read_cp(off);
    case 0xCC001000:
      return gx_.read_pe(off);
    case 0xCC002000:
      if (off == 0x2C) {  // current line
        return uint16_t(1 + (now_ - field_start_) * kLinesPerField / kFieldTicks);
      }
      return off < sizeof vi_ ? vi_[off / 2] : 0;
    case 0xCC003000:
      if (off == 0x00) return 0x0001;  // reset switch released
      if (off == 0x02) return interrupt_cause();
      return off < sizeof pi_ ? pi_[off / 2] : 0;
    case 0xCC005000:
      return dsp_.read16(off);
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
      break;
  }
}

uint16_t Hardware::interrupt_cause() const {
  uint16_t cause = 0;
  if (dsp_.interrupt_pending()) cause |= kPiDsp;
  if (gx_.token_interrupt()) cause |= kPiPeToken;
  if (gx_.finish_interrupt()) cause |= kPiPeFinish;
  for (uint32_t i = 0; i < 4; ++i)
    if ((vi_[(kViDi0 + 4 * i) / 2] & (kDiInt | kDiEnable)) == (kDiInt | kDiEnable)) cause |= kPiVi;
  return cause;
}

void Hardware::gather_pipe(uint32_t value, int size) {
  for (int i = size - 1; i >= 0; --i) {
    pipe_[pipe_len_++] = uint8_t(value >> (8 * i));
    if (pipe_len_ == sizeof pipe_) flush_pipe();
  }
}

void Hardware::flush_pipe() {
  pipe_len_ = 0;
  auto reg32 = [&](uint32_t off) { return uint32_t(pi_[off / 2]) << 16 | pi_[off / 2 + 1]; };
  const uint32_t base = reg32(kPiFifoBase) & 0x03FFFFE0, end = reg32(kPiFifoEnd) & 0x03FFFFE0;
  uint32_t write = reg32(kPiFifoWrite);
  const uint32_t ptr = write & 0x03FFFFE0;
  if (ptr + sizeof pipe_ <= 0x01800000) std::memcpy(ram_ + ptr, pipe_, sizeof pipe_);
  write = ptr + sizeof pipe_ >= end ? base | 1u << 26 : (write & (1u << 26)) | (ptr + sizeof pipe_);
  pi_[kPiFifoWrite / 2] = uint16_t(write >> 16);
  pi_[kPiFifoWrite / 2 + 1] = uint16_t(write);
  gx_.fifo_written(pipe_, sizeof pipe_, ptr);
}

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

uint64_t Hardware::next_event() const { return std::min(field_start_ + kFieldTicks, decrementer_event()); }

void Hardware::run_events() {
  while (field_start_ + kFieldTicks <= now_) {
    field_start_ += kFieldTicks;
    // Both display interrupts the SDK programs fire once per field.
    for (uint32_t i = 0; i < 2; ++i) {
      uint16_t& hi = vi_[(kViDi0 + 4 * i) / 2];
      if (hi & kDiEnable) hi |= kDiInt;
    }
  }
  if (decrementer_event() <= now_) {
    dec_armed_ = false;
    dec_pending_ = true;
  }
}

uint32_t Hardware::pending_exception(const PPCState* s, bool idle) {
  now_ = idle ? std::max(now_, next_event()) : now_ + kSafePointTicks;
  run_events();
  if (!(s->msr & 0x8000)) return 0;  // MSR[EE]
  if (interrupt_cause() & pi_[0x06 / 2]) return 0x500;
  if (dec_pending_) {
    dec_pending_ = false;
    return 0x900;
  }
  return 0;
}
