#include "dsp.hpp"

#include <cstdio>
#include <cstdlib>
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

Dsp::Dsp(uint8_t* ram) : ram_(ram), aram_(new uint8_t[kAramSize]()), ax_(ram, aram_.get()) {}

uint16_t Dsp::read16(uint32_t offset) {
  switch (offset) {
    case kMailToCpuHi: return uint16_t(mail_to_cpu_ >> 16);
    case kMailToCpuLo: {
      const uint16_t lo = uint16_t(mail_to_cpu_);
      mail_to_cpu_ &= 0x7FFFFFFF;  // reading the low half consumes the mail
      return lo;
    }
    case kCsr: return regs_[kCsr / 2];
    case kArMode: return 1;  // ARAM controller initialized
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
  if (offset == kMailToDspLo) {
    // The DSP takes the mail at once: the unread bit clears.
    regs_[kMailToDspHi / 2] &= 0x7FFF;
    receive_mail(uint32_t(regs_[kMailToDspHi / 2] | 0x8000) << 16 | value);
  }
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

// Boot ROM task protocol (YAGCD): 0x80F3xxxx commands, each followed by a value, describe the microcode to load;
// the last one gives its entry point. The microcode then reports itself running.
void Dsp::receive_mail(uint32_t mail) {
  if (boot_command_) {
    const uint32_t command = boot_command_;
    boot_command_ = 0;
    if (command == 0x80F3D001) {
      send_mail(0xDCD10000);
      regs_[kCsr / 2] |= kCsrDspInt;
    }
    return;
  }
  if ((mail >> 16) == 0x80F3) {
    boot_command_ = mail;
    return;
  }
  // AX microcode: 0xBABE0000 | list size, then the list address. The list runs at once; the microcode's
  // "resume" mail then tells the AX library the frame is processed.
  if ((mail >> 16) == 0xBABE) {
    ax_list_next_ = true;
    ax_list_size_ = mail & 0xFFFF;
    return;
  }
  if (ax_list_next_) {
    ax_list_next_ = false;
    static const bool trace = std::getenv("PPC_TRACE_AX") != nullptr;
    if (trace) {
      const uint32_t addr = mail & 0x01FFFFFF;
      std::fprintf(stderr, "ax list %08X:", mail);
      for (uint32_t i = 0; i < ax_list_size_ && addr + i + 1 < 0x01800000; i += 2)
        std::fprintf(stderr, " %04X", ram_[addr + i] << 8 | ram_[addr + i + 1]);
      std::fprintf(stderr, "\n");
    }
    ax_.run_list(mail, ax_list_size_);
    send_mail(0xDCD10001);
    regs_[kCsr / 2] |= kCsrDspInt;
    return;
  }
  std::fprintf(stderr, "dsp: mail %08X\n", mail);
}

void Dsp::aid_block_done() { regs_[kCsr / 2] |= kCsrAidInt; }

bool Dsp::interrupt_pending() const {
  const uint16_t csr = regs_[kCsr / 2];
  return ((csr & kCsrAidInt) && (csr & kCsrAidMask)) || ((csr & kCsrArInt) && (csr & kCsrArMask)) ||
         ((csr & kCsrDspInt) && (csr & kCsrDspMask));
}
