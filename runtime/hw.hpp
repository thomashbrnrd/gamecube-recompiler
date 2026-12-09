#pragma once

#include <cstdint>

#include "dsp.hpp"
#include "gx.hpp"
#include "ppc_state.h"

// Hardware registers, interrupts and the clock (registers after YAGCD).
// The clock is deterministic: it advances a little on every timebase read and jumps to the next event when
// the CPU busy-waits, so runs are reproducible and waiting costs no host CPU.
class Hardware {
 public:
  static constexpr uint64_t kTicksPerSecond = 40500000;  // timebase: bus clock / 4

  explicit Hardware(uint8_t* ram) : ram_(ram), dsp_(ram), gx_(ram) {}

  uint32_t read(uint32_t addr, int size);
  void write(uint32_t addr, uint32_t value, int size);

  uint64_t read_timebase();
  uint64_t now() const { return now_; }
  uint32_t decrementer() const;
  const Gx& gx() const { return gx_; }
  void set_decrementer(uint32_t value);

  // Exception vector to take now (0x500 external interrupt, 0x900 decrementer) or 0. When `idle`, the CPU is
  // busy-waiting and the clock first jumps to the next event. A returned decrementer exception is acknowledged.
  uint32_t pending_exception(const PPCState* s, bool idle);

 private:
  uint16_t read16(uint32_t addr);
  void write16(uint32_t addr, uint16_t value);
  void run_events();
  uint64_t next_event() const;
  uint64_t decrementer_event() const;
  uint16_t interrupt_cause() const;
  void gather_pipe(uint32_t value, int size);
  void flush_pipe();

  uint8_t* ram_;
  Dsp dsp_;
  Gx gx_;
  uint8_t pipe_[32] = {};  // gather pipe: stores to 0xCC008000 reach the FIFO in 32-byte bursts
  uint32_t pipe_len_ = 0;
  uint16_t vi_[0x40] = {};  // 0xCC002000, 16-bit registers
  uint16_t pi_[0x40] = {};  // 0xCC003000
  uint64_t now_ = 0;
  uint64_t field_start_ = 0;
  uint32_t dec_value_ = 0;
  uint64_t dec_base_ = 0;
  bool dec_armed_ = false;
  bool dec_pending_ = false;
};
