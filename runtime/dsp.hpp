#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <utility>

#include "ax.hpp"
#include "dac.hpp"

// DSP interface registers (0xCC005000) and ARAM with its DMA, after YAGCD. The DSP itself is high-level:
// it only answers the mails the OS waits for.
class Dsp {
 public:
  static constexpr uint32_t kAramSize = 16 * 1024 * 1024;

  explicit Dsp(uint8_t* ram);

  // `offset` is relative to 0xCC005000 and 16-bit aligned.
  uint16_t read16(uint32_t offset);
  void write16(uint32_t offset, uint16_t value);

  // DSP and ARAM interrupt lines towards the processor interface (CSR interrupt bits and their masks).
  bool interrupt_pending() const;

  void set_wii() { ax_.set_wii(); }

  uint8_t* aram() { return aram_.get(); }

  // Audio DMA towards the AI: length in 32-byte blocks and enable bit at 0x36; each finished block raises AIDINT.
  bool aid_enabled() const { return regs_[0x36 / 2] & 0x8000; }
  uint32_t aid_bytes() const { return (regs_[0x36 / 2] & 0x7FFF) * 32; }
  uint32_t aid_address() const { return (uint32_t(regs_[0x30 / 2]) << 16 | regs_[0x32 / 2]) & 0x1FFFFFE0; }
  void aid_block_done();

 private:
  void start_aram_dma();
  // Mails to the processor wait in order; one flagged `interrupt` raises DSPINT when it becomes readable.
  void send_mail(uint32_t mail, bool interrupt);
  void receive_mail(uint32_t mail);
  void start_microcode();

  uint8_t* ram_;
  std::unique_ptr<uint8_t[]> aram_;
  uint16_t regs_[0x20] = {};  // 16-bit registers by offset / 2
  uint32_t mail_to_cpu_ = 0;  // bit 31: unread
  std::deque<std::pair<uint32_t, bool>> mails_;  // after mail_to_cpu_
  uint32_t boot_command_ = 0;  // task boot mail awaiting its value
  uint32_t ucode_address_ = 0, ucode_size_ = 0;  // microcode being booted, in RAM
  bool dac_running_ = false;
  bool ax_list_next_ = false;  // the next mail is the address of an AX command list
  uint32_t ax_list_size_ = 0;
  AxMixer ax_;
  DacMicrocode dac_;
};
