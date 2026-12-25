#include "dac.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

// Task mails of the DSP library (YAGCD, Dolphin's UCodes.h): towards the processor, then towards the DSP.
enum : uint32_t {
  kDspInit = 0xDCD10000, kDspSync = 0xDCD10004, kDspFrameEnd = 0xDCD10005,
  kMailResume = 0xCDD10000, kMailNewUcode = 0xCDD10001, kMailReset = 0xCDD10002, kMailContinue = 0xCDD10003,
};

constexpr uint32_t kFrameSamples = 0x50;

const bool g_trace = std::getenv("PPC_TRACE_DAC") != nullptr;

}  // namespace

DacMicrocode::DacMicrocode(uint8_t* ram, uint8_t* aram, SendMail send) : mixer_(ram, aram), send_(std::move(send)) {}

bool DacMicrocode::recognizes(uint32_t hash) {
  return hash == 0x2FCDF1EC ||  // Mario Kart: Double Dash!!, Pikmin 2, Zelda: Four Swords Adventures
         hash == 0x6CA33A6D;    // Zelda: Twilight Princess
}

void DacMicrocode::start() {
  send_(kDspInit, true);
  send_(0xF3551111, false);  // ready for commands
}

void DacMicrocode::receive(uint32_t mail) {
  if (g_trace) std::fprintf(stderr, "dac < %08X state %d\n", mail, int(state_));
  switch (state_) {
    case State::kWaiting:
      if (mail & 0x80000000) {
        // End of a render: what the game wants next.
        switch ((mail & 0xFFFF) | 0xCDD10000) {  // the prefix is not checked
          case kMailContinue:
            can_run_ = true;
            run_commands();
            break;
          case kMailNewUcode:
          case kMailReset:
          case kMailResume:
          default:
            std::fprintf(stderr, "dac: halted by mail %08X\n", mail);
            state_ = State::kHalted;
            break;
        }
      } else if ((mail & 0xFFFF) == 0) {
        state_ = frames_requested_ > frame_ ? State::kSync : State::kHalted;
      } else {
        expected_words_ = mail & 0xFFFF;
        state_ = State::kCommand;
      }
      break;
    case State::kCommand:
      commands_[write_++ % commands_.size()] = mail;
      if (--expected_words_ == 0) {
        ++pending_;
        state_ = State::kWaiting;
        run_commands();
      }
      break;
    case State::kSync:
      // Releases voices up to the next multiple of 16, with the enable bits of that group.
      voices_released_ = (((mail >> 16) & 0xF) + 1) << 4;
      voice_enable_[(mail >> 16) & 0xF] = uint16_t(mail);
      state_ = State::kWaiting;
      render();
      break;
    case State::kHalted:
      break;
  }
}

void DacMicrocode::ack(uint16_t sync) {
  if (g_trace) std::fprintf(stderr, "dac > ack %04X\n", sync);
  send_(kDspSync, true);
  send_(0xF3550000 | sync, false);
}

void DacMicrocode::run_commands() {
  auto next = [this] { return read_ != write_ ? commands_[read_++ % commands_.size()] : 0u; };
  while (pending_ && can_run_ && frames_requested_ <= frame_) {
    const uint32_t mail = next();
    if (!(mail & 0x80000000)) continue;
    --pending_;
    const uint32_t command = (mail >> 24) & 0x7F;
    const uint16_t sync = uint16_t(mail >> 16);
    switch (command) {
      case 0x01: {  // setup: voice blocks, mixing tables, ADPCM coefficients, reverb blocks
        voices_per_frame_ = uint16_t(mail);
        const uint32_t voice_blocks = next(), tables = next(), afc = next(), reverb = next();
        mixer_.setup(voice_blocks, tables, afc, reverb);
        ack(sync);
        break;
      }
      case 0x02:  // render frames into the left and right output buffers
        frames_requested_ = (mail >> 16) & 0xFF;
        frame_ = 0;
        voice_ = 0;
        voices_released_ = 0;
        output_volume_ = uint16_t(mail);
        out_left_ = next() & 0x01FFFFFF;
        out_right_ = next() & 0x01FFFFFF;
        render();
        return;
      case 0x00: case 0x03: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x0F:
        ack(sync);
        break;
      default:
        std::fprintf(stderr, "dac: unknown command %08X, halted\n", mail);
        state_ = State::kHalted;
        return;
    }
  }
}

void DacMicrocode::render() {
  while (frame_ < frames_requested_) {
    const uint32_t voices = voices_per_frame_ < 256 ? voices_per_frame_ : 256;
    if (voice_ == 0) mixer_.begin_frame();
    for (; voice_ < voices; ++voice_) {
      if (voice_ >= voices_released_) return;  // wait for the next sync mail
      if (voice_enable_[voice_ >> 4] & (0x8000 >> (voice_ & 15))) mixer_.add_voice(voice_);
    }
    ack(uint16_t(0xFF00 | frame_));
    mixer_.end_frame(out_left_, out_right_, output_volume_);
    out_left_ += kFrameSamples * 2;
    out_right_ += kFrameSamples * 2;
    voice_ = 0;
    voices_released_ = 0;
    ++frame_;
  }
  send_(kDspFrameEnd, true);
  can_run_ = false;  // until the game's "continue" mail
}
