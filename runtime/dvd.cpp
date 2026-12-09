#include "dvd.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

#include "ppc_state.h"

namespace {

// Registers, as indices of 32-bit words.
enum : uint32_t { kSr = 0, kCvr = 1, kCmd0 = 2, kCmd1 = 3, kCmd2 = 4, kMar = 5, kLength = 6, kCr = 7, kImm = 8, kCfg = 9 };

// DISR: interrupt masks and their status bits, which writing 1 clears.
enum : uint32_t { kBrk = 1, kDeMask = 2, kDeInt = 4, kTcMask = 8, kTcInt = 16, kBrkMask = 32, kBrkInt = 64 };
// DICVR: cover state (0 closed), interrupt mask and status.
enum : uint32_t { kCvrMask = 2, kCvrInt = 4 };
// DICR: start, DMA (else immediate), write.
enum : uint32_t { kStart = 1, kDma = 2 };

constexpr uint64_t kCommandTicks = 40500;  // 1 ms

}  // namespace

Dvd::~Dvd() {
  if (fd_ >= 0) close(fd_);
}

bool Dvd::open(const std::string& path, std::string* error) {
  fd_ = ::open(path.c_str(), O_RDONLY);
  struct stat st;
  if (fd_ < 0 || fstat(fd_, &st) != 0) {
    *error = "cannot open " + path;
    return false;
  }
  size_ = uint64_t(st.st_size);
  return true;
}

bool Dvd::read(uint64_t offset, void* out, uint32_t size) const {
  if (fd_ < 0 || offset + size > size_) return false;
  return pread(fd_, out, size, off_t(offset)) == ssize_t(size);
}

uint16_t Dvd::read16(uint32_t off) const {
  const uint32_t r = off / 4;
  if (r >= sizeof regs_ / 4) return 0;
  return off & 2 ? uint16_t(regs_[r]) : uint16_t(regs_[r] >> 16);
}

void Dvd::write16(uint32_t off, uint16_t value, uint64_t now) {
  const uint32_t r = off / 4;
  if (r >= sizeof regs_ / 4) return;
  const uint32_t old = regs_[r];
  uint32_t v = off & 2 ? (old & 0xFFFF0000) | value : (old & 0xFFFF) | uint32_t(value) << 16;
  if (r == kSr) v = (v & (kBrk | kDeMask | kTcMask | kBrkMask)) | (old & (kDeInt | kTcInt | kBrkInt) & ~v);
  if (r == kCvr) v = (v & kCvrMask) | (old & kCvrInt & ~v);
  regs_[r] = v;
  // The low half of DICR, written last, holds the start bit.
  if (r == kCr && (off & 2) && (v & kStart) && done_at_ == UINT64_MAX) done_at_ = now + kCommandTicks;
}

void Dvd::run(uint64_t now) {
  if (done_at_ > now) return;
  done_at_ = UINT64_MAX;
  regs_[kSr] |= execute() ? kTcInt : kDeInt;
  regs_[kCr] &= ~kStart;
}

bool Dvd::interrupt_pending() const {
  const uint32_t sr = regs_[kSr], cvr = regs_[kCvr];
  return ((sr & kDeInt) && (sr & kDeMask)) || ((sr & kTcInt) && (sr & kTcMask)) ||
         ((sr & kBrkInt) && (sr & kBrkMask)) || ((cvr & kCvrInt) && (cvr & kCvrMask));
}

bool Dvd::execute() {
  const uint32_t cmd = regs_[kCmd0];
  const uint32_t mar = regs_[kMar] & 0x03FFFFE0, length = regs_[kLength];
  uint8_t* dst = mar + length <= PPC_RAM_SIZE ? ram_ + mar : nullptr;
  switch (cmd >> 24) {
    case 0xA8:  // read: disc offset / 4, length
      if (!(regs_[kCr] & kDma) || !dst || !read(uint64_t(regs_[kCmd1]) << 2, dst, length)) {
        std::fprintf(stderr, "dvd: read %08X+%X to %08X failed\n", regs_[kCmd1] << 2, length, mar);
        return false;
      }
      break;
    case 0x12:  // inquiry: drive revision, device code, release date
      if (dst && length >= 8) {
        static const uint8_t info[8] = {0x00, 0x02, 0x00, 0x00, 0x20, 0x02, 0x04, 0x02};
        std::memset(dst, 0, length);
        std::memcpy(dst, info, sizeof info);
      }
      break;
    case 0xAB:  // seek
    case 0xE0:  // request error: none
    case 0xE2:  // audio stream status: not streaming
    case 0xE3:  // stop motor
    case 0xE4:  // audio buffer configuration
      regs_[kImm] = 0;
      return true;
    default:
      std::fprintf(stderr, "dvd: unknown command %08X %08X %08X\n", cmd, regs_[kCmd1], regs_[kCmd2]);
      return false;
  }
  regs_[kMar] += length;
  regs_[kLength] = 0;
  return true;
}
