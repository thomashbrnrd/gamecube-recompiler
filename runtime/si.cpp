#include "si.hpp"

#include <cstring>

namespace {

// SICOMCSR: transfer and read-status interrupts with their masks, error, lengths (0 means 128), port, start.
enum : uint32_t {
  kTcInt = 1u << 31, kTcMask = 1u << 30, kComErr = 1u << 29, kRdstInt = 1u << 28, kRdstMask = 1u << 27, kStart = 1,
};
// SISR, per port (port 0 in the top byte): new data, no response.
constexpr uint32_t rdst(uint32_t port) { return 0x20000000u >> (8 * port); }
constexpr uint32_t norep(uint32_t port) { return 0x08000000u >> (8 * port); }
constexpr uint32_t kSrErrors = 0x0F0F0F0F;
// SIPOLL: polling enable per port (port 0 at bit 7).
constexpr uint32_t poll_enabled(uint32_t poll, uint32_t port) { return poll & (0x80u >> port); }

constexpr uint64_t kTransferTicks = 4050;  // 100 us

// Standard controller: device type reply, and its origin (neutral sticks).
constexpr uint8_t kTypeController[3] = {0x09, 0x00, 0x00};

}  // namespace

uint32_t Si::read32(uint32_t off) {
  if (off >= 0x80) {
    const uint8_t* p = buffer_ + ((off - 0x80) & 0x7C);
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  }
  if (off < 0x30) {
    const uint32_t port = off / 12, reg = off % 12;
    if (reg == 0) return out_[port];
    if (reg == 4) {
      // Reading the high word takes the report: the port's new-data bit clears.
      sr_ &= ~rdst(port);
      if (!(sr_ & (rdst(0) | rdst(1) | rdst(2) | rdst(3)))) csr_ &= ~kRdstInt;
      return in_hi_[port];
    }
    return in_lo_[port];
  }
  switch (off) {
    case 0x30: return poll_;
    case 0x34: return csr_;
    case 0x38: return sr_;
    case 0x3C: return exilk_;
    default: return 0;
  }
}

void Si::write32(uint32_t off, uint32_t value, uint64_t now) {
  if (off >= 0x80) {
    uint8_t* p = buffer_ + ((off - 0x80) & 0x7C);
    for (int i = 0; i < 4; ++i) p[i] = uint8_t(value >> (24 - 8 * i));
    return;
  }
  if (off < 0x30) {
    if (off % 12 == 0) out_[off / 12] = value;
    return;
  }
  switch (off) {
    case 0x30:
      poll_ = value;
      break;
    case 0x34:
      csr_ = (value & ~(kTcInt | kComErr | kRdstInt)) | (csr_ & (kComErr | kRdstInt)) | (csr_ & kTcInt & ~value);
      if ((value & kStart) && done_at_ == UINT64_MAX) done_at_ = now + kTransferTicks;
      break;
    case 0x38:
      sr_ &= ~(value & kSrErrors);
      break;
    case 0x3C:
      exilk_ = value;
      break;
  }
}

void Si::run(uint64_t now) {
  if (done_at_ > now) return;
  done_at_ = UINT64_MAX;
  const bool ok = transfer();
  csr_ = (csr_ & ~(kStart | kComErr)) | kTcInt | (ok ? 0 : kComErr);
}

bool Si::transfer() {
  const uint32_t port = (csr_ >> 1) & 3;
  const uint32_t in_len = ((csr_ >> 8) & 0x7F) ? (csr_ >> 8) & 0x7F : 128;
  if (!connected(port)) {
    sr_ |= norep(port);
    return false;
  }
  uint8_t reply[128] = {};
  switch (buffer_[0]) {
    case 0x00:  // device type
    case 0xFF:  // reset
      std::memcpy(reply, kTypeController, sizeof kTypeController);
      break;
    case 0x41:  // origin
    case 0x42:  // recalibrate
      reply[1] = 0x80;  // origin present
      reply[2] = reply[3] = reply[4] = reply[5] = 0x80;
      break;
    case 0x40:  // direct poll
      read_pad(port, reply);
      break;
  }
  std::memcpy(buffer_, reply, in_len);
  return true;
}

void Si::read_pad(uint32_t port, uint8_t out[8]) {
  PadInput pad;
  if (source_) source_(port, pad);
  out[0] = uint8_t(pad.buttons >> 8);
  out[1] = uint8_t(pad.buttons | 0x80);  // a standard controller always sets "use origin"
  out[2] = pad.stick_x;
  out[3] = pad.stick_y;
  out[4] = pad.c_x;
  out[5] = pad.c_y;
  out[6] = pad.l;
  out[7] = pad.r;
}

void Si::poll() {
  for (uint32_t port = 0; port < 4; ++port) {
    if (!poll_enabled(poll_, port)) continue;
    if (!connected(port)) {
      sr_ |= norep(port);
      continue;
    }
    uint8_t s[8];
    read_pad(port, s);
    in_hi_[port] = uint32_t(s[0]) << 24 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 8 | s[3];
    in_lo_[port] = uint32_t(s[4]) << 24 | uint32_t(s[5]) << 16 | uint32_t(s[6]) << 8 | s[7];
    sr_ |= rdst(port);
    csr_ |= kRdstInt;
  }
}

bool Si::interrupt_pending() const {
  return ((csr_ & kTcInt) && (csr_ & kTcMask)) || ((csr_ & kRdstInt) && (csr_ & kRdstMask));
}
