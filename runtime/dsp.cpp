#include "dsp.hpp"

#include <cstring>

namespace {

enum : uint32_t {
  kMailToDspHi = 0x00, kMailToDspLo = 0x02, kMailToCpuHi = 0x04, kMailToCpuLo = 0x06, kCsr = 0x0A,
  kArSize = 0x12, kArMode = 0x16, kArRefresh = 0x1A,
  kArDmaMmHi = 0x20, kArDmaMmLo = 0x22, kArDmaAramHi = 0x24, kArDmaAramLo = 0x26, kArDmaCntHi = 0x28, kArDmaCntLo = 0x2A,
};

// CSR bits (YAGCD "DSP Interface").
enum : uint16_t {
  kCsrReset = 0x0001, kCsrHalt = 0x0004, kCsrAidInt = 0x0008, kCsrAidMask = 0x0010, kCsrArInt = 0x0020,
  kCsrArMask = 0x0040, kCsrDspInt = 0x0080, kCsrDspMask = 0x0100, kCsrDmaBusy = 0x0200, kCsrInitBusy = 0x0400,
};
constexpr uint16_t kCsrWriteOneToClear = kCsrAidInt | kCsrArInt | kCsrDspInt;
constexpr uint16_t kCsrReadOnly = kCsrReset | kCsrDmaBusy | kCsrInitBusy;

// Mail the DSP boot ROM sends once it runs (YAGCD, "DSP_INIT").
constexpr uint32_t kMailDspInit = 0x8071FEED;

}  // namespace

Dsp::Dsp(uint8_t* ram) : ram_(ram), aram_(new uint8_t[kAramSize]()) {}

uint16_t Dsp::read16(uint32_t offset) {
  switch (offset) {
    case kMailToCpuHi: return uint16_t(mail_to_cpu_ >> 16);
    case kMailToCpuLo: {
      const uint16_t lo = uint16_t(mail_to_cpu_);
      mail_to_cpu_ &= 0x7FFFFFFF;  // reading the low half consumes the mail
      return lo;
    }
    case kCsr: return regs_[kCsr / 2];
    default: return offset < sizeof regs_ ? regs_[offset / 2] : 0;
  }
}

void Dsp::write16(uint32_t offset, uint16_t value) {
  if (offset >= sizeof regs_) return;
  if (offset == kCsr) {
    const uint16_t old = regs_[kCsr / 2];
    uint16_t csr = uint16_t((old & kCsrReadOnly) | (value & ~(kCsrReadOnly | kCsrWriteOneToClear)));
    csr |= old & kCsrWriteOneToClear & ~value;
    csr &= ~kCsrReset;  // reset completes at once
    regs_[kCsr / 2] = csr;
    if ((old & kCsrHalt) && !(csr & kCsrHalt)) send_mail(kMailDspInit);
    return;
  }
  regs_[offset / 2] = value;
  if (offset == kArDmaCntLo) start_aram_dma();
}

void Dsp::start_aram_dma() {
  const uint32_t mm = ((uint32_t(regs_[kArDmaMmHi / 2]) << 16) | regs_[kArDmaMmLo / 2]) & 0x01FFFFE0;
  const uint32_t ar = ((uint32_t(regs_[kArDmaAramHi / 2]) << 16) | regs_[kArDmaAramLo / 2]) & (kAramSize - 32);
  const uint32_t cnt = (uint32_t(regs_[kArDmaCntHi / 2]) << 16) | regs_[kArDmaCntLo / 2];
  uint32_t len = cnt & 0x00FFFFE0;
  if (mm + len > 0x01800000) len = mm < 0x01800000 ? 0x01800000 - mm : 0;
  if (ar + len > kAramSize) len = kAramSize - ar;
  if (cnt & 0x80000000) std::memcpy(ram_ + mm, aram_.get() + ar, len);
  else std::memcpy(aram_.get() + ar, ram_ + mm, len);
  // The transfer is instantaneous: the count reads back as done and the completion interrupt is raised.
  regs_[kArDmaCntHi / 2] &= 0x8000;
  regs_[kArDmaCntLo / 2] = 0;
  regs_[kCsr / 2] |= kCsrArInt;
}

void Dsp::send_mail(uint32_t mail) {
  mail_to_cpu_ = mail | 0x80000000;
}

bool Dsp::interrupt_pending() const {
  const uint16_t csr = regs_[kCsr / 2];
  return ((csr & kCsrAidInt) && (csr & kCsrAidMask)) || ((csr & kCsrArInt) && (csr & kCsrArMask)) ||
         ((csr & kCsrDspInt) && (csr & kCsrDspMask));
}
