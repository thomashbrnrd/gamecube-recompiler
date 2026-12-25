#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

#include "dsp.hpp"
#include "dvd.hpp"
#include "exi.hpp"
#include "gx.hpp"
#include "ios.hpp"
#include "si.hpp"
#include "ppc_runtime.h"
#include "ppc_state.h"

// Safe points: heads of the loops that wait for an interrupt (ppc::WaitLoops), where pending ones are taken and, when
// the loop is idle, the clock may jump ahead.
enum class Wait { kNo = PPC_WAIT_NO, kWorking = PPC_WAIT_WORKING, kEndless = PPC_WAIT_ENDLESS, kIdle = PPC_WAIT_IDLE };

// Hardware registers, interrupts and the clock (registers after YAGCD).
// The clock is deterministic: it advances a little on every timebase read and jumps to the next event when
// the CPU busy-waits, so runs are reproducible and waiting costs no host CPU.
class Hardware {
 public:
  explicit Hardware(uint8_t* ram) : ram_(ram), dsp_(ram), dvd_(ram), exi_(ram), gx_(ram) {
    exi_.attach(0, 1, std::make_unique<IplDevice>());
  }

  uint32_t read(uint32_t addr, int size);
  void write(uint32_t addr, uint32_t value, int size);

  uint64_t read_timebase();
  void context_loaded();  // switch to another thread, or return from an interrupt
  uint64_t now() const { return now_; }
  uint32_t decrementer() const;
  Gx& gx() { return gx_; }
  // Playing: each video field waits for real time (scaled by `factor`, 0 = as fast as possible).
  void set_speed(double factor) {
    speed_ = factor;
    host_start_ticks_ = 0;  // restart pacing from the next field
  }
  // Receives each audio DMA block as it starts playing: interleaved 16-bit stereo frames at `rate` Hz.
  using AudioSink = std::function<void(const int16_t* frames, size_t count, uint32_t rate)>;
  void wait_for_gpu();
  void set_audio_sink(AudioSink sink) { audio_sink_ = std::move(sink); }
  // As the IPL leaves the video interface: display on in the console's format (VIInit keeps it, and an off
  // display would be reset to NTSC) and both display interrupts enabled.
  void set_pal(bool pal) {
    vi_[0x02 / 2] = uint16_t((pal ? 1 << 8 : 0) | 1);
    vi_[0x30 / 2] = 0x1107;
    vi_[0x34 / 2] = 0x1001;
  }
  // Turns the GameCube into a Wii, whose storage is in the folder `nand`: a faster clock, and IOS.
  void set_wii(std::filesystem::path nand) {
    ticks_per_second_ = 60750000;
    field_ticks_ = ticks_per_second_ / 60;
    fifo_wrap_ = 1u << 29;
    dsp_.set_wii();
    ios_ = std::make_unique<Ios>(ram_, dvd_.disc(), std::move(nand), ticks_per_second_);
  }
  Ios* ios() { return ios_.get(); }
  Dvd& dvd() { return dvd_; }
  uint64_t field_count() const { return field_count_; }  // video fields since the start
  Si& si() { return si_; }
  Exi& exi() { return exi_; }
  void set_decrementer(uint32_t value);
  PPCPipe* pipe() { return &pipe_; }

  // Exception vector to take now (0x500 external interrupt, 0x900 decrementer) or 0. In a wait
  // loop that is idle, or whose last pass met no other safe point (it found no work), the clock first jumps to the next
  // event. A returned decrementer exception is acknowledged.
  uint32_t pending_exception(const PPCState* s, Wait wait);

 private:
  uint16_t read16(uint32_t addr);
  void write16(uint32_t addr, uint16_t value);
  void run_events();
  void pace();
  uint64_t next_event() const;
  uint64_t decrementer_event() const;
  uint16_t interrupt_cause() const;
  uint32_t ai_samples() const;
  uint64_t ai_event() const;
  uint64_t aid_block_ticks() const;
  void write_ai(uint32_t reg, uint32_t value);
  void flush_pipe();

  uint8_t* ram_;
  uint64_t ticks_per_second_ = 40500000;  // timebase: bus clock / 4
  uint64_t field_ticks_ = ticks_per_second_ / 60;
  uint32_t fifo_wrap_ = 1u << 26;  // flag of the FIFO's write pointer, above its address
  Dsp dsp_;
  Dvd dvd_;
  Exi exi_;
  Si si_;
  Gx gx_;
  std::unique_ptr<Ios> ios_;  // Wii only
  static constexpr uint32_t kBurst = 32;
  PPCPipe pipe_ = {.data = {}, .len = 0, .burst = [](void* hw) { static_cast<Hardware*>(hw)->flush_pipe(); }, .user = this};
  uint16_t vi_[0x40] = {};  // 0xCC002000, 16-bit registers
  uint16_t pi_[0x40] = {};  // 0xCC003000
  uint32_t ai_[4] = {};  // 0xCC006C00, 32-bit: control, volume, sample counter, interrupt timing
  uint32_t ai_base_ = 0;  // sample counter when ai_start_ was taken
  uint64_t ai_start_ = 0;
  bool ai_polled_ = false;
  bool found_no_work_ = false;  // the last safe point was the head of an endless loop
  uint64_t aid_end_ = UINT64_MAX;  // end of the audio DMA block being played
  AudioSink audio_sink_;
  void aid_block_start();  // the sample counter was read since the last safe point
  uint64_t now_ = 0;
  double speed_ = 0;
  std::chrono::steady_clock::time_point host_start_{};
  uint64_t host_start_ticks_ = 0;
  uint64_t field_start_ = 0;
  uint64_t field_count_ = 0;
  uint32_t dec_value_ = 0;
  uint64_t dec_base_ = 0;
  bool dec_armed_ = false;
  bool dec_pending_ = false;
};
