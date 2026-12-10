#include "gx.hpp"

#include <algorithm>

#include <cstdio>
#include <cstdlib>

namespace {

// CP registers (16-bit offsets).
enum : uint32_t {
  kCpStatus = 0x00, kCpControl = 0x02, kCpFifoEnd = 0x24, kCpDistance = 0x30, kCpWrite = 0x34, kCpRead = 0x38,
  kCpBreakpoint = 0x3C,
};
enum : uint16_t { kCpReadEnable = 0x01, kCpBreakEnable = 0x02, kCpLink = 0x10, kCpBreakIntEnable = 0x20 };
enum : uint16_t { kCpStatusIdle = 0x000C, kCpStatusBreak = 0x0010 };

// PE control: interrupt enables, and status bits that writing 1 clears.
enum : uint32_t { kPeControl = 0x0A, kPeToken = 0x0E };
enum : uint16_t { kPeTokenEnable = 0x1, kPeFinishEnable = 0x2, kPeTokenInt = 0x4, kPeFinishInt = 0x8 };

// BP registers that signal the CPU.
enum : uint32_t { kBpDrawDone = 0x45, kBpToken = 0x47, kBpTokenInt = 0x48 };

// LOAD_CP_REG registers: vertex descriptor (VCD) and attribute tables (VAT A/B/C, one per vertex format).
enum : uint32_t { kCpVcdLo = 0x50, kCpVcdHi = 0x60, kCpVatA = 0x70, kCpVatB = 0x80, kCpVatC = 0x90 };

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

uint32_t component_size(uint32_t format) { return format <= 1 ? 1 : format <= 3 ? 2 : 4; }

uint32_t color_size(uint32_t format) {
  static const uint8_t sizes[8] = {2, 3, 4, 2, 3, 4, 4, 4};  // RGB565, RGB888, RGBX8888, RGBA4444, RGBA6666, RGBA8888
  return sizes[format & 7];
}

}  // namespace

uint16_t Gx::read_cp(uint32_t off) const {
  // Read and command idle: the FIFO is always drained.
  if (off == kCpStatus) return kCpStatusIdle | (cp_break_ ? kCpStatusBreak : 0);
  return off < sizeof cp_ ? cp_[off / 2] : 0;
}

void Gx::write_cp(uint32_t off, uint16_t value) {
  if (off < sizeof cp_) cp_[off / 2] = value;
  if (off != kCpControl) return;
  if (!(value & kCpBreakEnable)) cp_break_ = false;
  drain();  // reading may have been enabled, or the breakpoint moved
}

uint32_t Gx::cp32(uint32_t off) const { return (uint32_t(cp_[off / 2 + 1]) << 16 | cp_[off / 2]) & 0x03FFFFE0; }

void Gx::set_cp32(uint32_t off, uint32_t value) {
  cp_[off / 2] = uint16_t(value);
  cp_[off / 2 + 1] = uint16_t(value >> 16);
}

uint32_t Gx::read_pointer() const {
  return pending_chunks_.empty() ? cp32(kCpWrite) : pending_chunks_.front() + uint32_t(chunk_offset_);
}

// Decodes what the CPU has written, while reading is enabled and linked, up to the FIFO breakpoint
// (GXEnableBreakPt): the CP stops there until the breakpoint is moved or disabled. Games use it to learn that the
// GPU has taken a whole frame (Mario Power Tennis frees its frame buffers from that interrupt, then moves the
// breakpoint to the end of the next frame, which must not have been read yet).
void Gx::drain() {
  const uint16_t control = cp_[kCpControl / 2];
  if (!(control & kCpReadEnable) || !(control & kCpLink)) return;
  const bool breaks = control & kCpBreakEnable;
  const uint32_t at = cp32(kCpBreakpoint);
  size_t limit = pending_.size();
  if (breaks)
    for (size_t k = 0; k < pending_chunks_.size(); ++k)
      if (pending_chunks_[k] == at && k * kChunk >= chunk_offset_) {
        limit = k * kChunk - chunk_offset_;
        break;
      }
  size_t done = 0;
  while (done < limit)
    if (size_t n = command(pending_.data() + done, limit - done)) done += n;
    else break;
  pending_.erase(pending_.begin(), pending_.begin() + done);
  chunk_offset_ += done;
  while (!pending_chunks_.empty() && chunk_offset_ >= kChunk) {
    pending_chunks_.pop_front();
    chunk_offset_ -= kChunk;
  }
  const uint32_t read = read_pointer();
  set_cp32(kCpRead, read);
  set_cp32(kCpDistance, uint32_t(pending_.size()));
  if (breaks && !cp_break_ && read == at) signal(Signal::kBreakpoint);
}

bool Gx::cp_interrupt() const { return cp_break_ && (cp_[kCpControl / 2] & kCpBreakIntEnable); }

uint16_t Gx::read_pe(uint32_t off) const { return off < sizeof pe_ ? pe_[off / 2] : 0; }

void Gx::write_pe(uint32_t off, uint16_t value) {
  if (off >= sizeof pe_) return;
  if (off == kPeControl) {
    const uint16_t status = pe_[off / 2] & (kPeTokenInt | kPeFinishInt) & ~value;
    pe_[off / 2] = uint16_t((value & (kPeTokenEnable | kPeFinishEnable)) | status);
    return;
  }
  pe_[off / 2] = value;
}

bool Gx::token_interrupt() const {
  const uint16_t c = pe_[kPeControl / 2];
  return (c & kPeTokenInt) && (c & kPeTokenEnable);
}

bool Gx::finish_interrupt() const {
  const uint16_t c = pe_[kPeControl / 2];
  return (c & kPeFinishInt) && (c & kPeFinishEnable);
}

void Gx::signal(Signal what, uint16_t token) {
  const uint64_t due = events_.empty() ? fifo_done_ : std::max(fifo_done_, events_.back().due + kEventGap);
  events_.push_back({due, what, token});
}

// A token or draw done interrupt waits until the previous one has been acknowledged: the SDK's token handler writes
// back the PE control it read, which acknowledges any draw done already pending (lost frames, Mario Power Tennis).
bool Gx::held() const {
  if (events_.empty()) return false;
  const Signal next = events_.front().signal;
  if (next != Signal::kTokenInterrupt && next != Signal::kDrawDone) return false;
  const uint16_t c = pe_[kPeControl / 2];
  return ((c & kPeTokenInt) && (c & kPeTokenEnable)) || ((c & kPeFinishInt) && (c & kPeFinishEnable));
}

// Next time something changes: the front signal, or, while its interrupt is held back, the next token value (a
// game polling the token register with interrupts off must still see it arrive).
uint64_t Gx::event() const {
  if (events_.empty()) return UINT64_MAX;
  if (!held()) return events_.front().due;
  for (const GpuEvent& e : events_)
    if ((e.signal == Signal::kToken || e.signal == Signal::kTokenInterrupt) && !e.token_shown) return e.due;
  return UINT64_MAX;
}

void Gx::run(uint64_t now) {
  for (GpuEvent& e : events_) {
    if (e.due > now) break;
    if ((e.signal == Signal::kToken || e.signal == Signal::kTokenInterrupt) && !e.token_shown) {
      pe_[kPeToken / 2] = e.token;
      e.token_shown = true;
    }
  }
  if (events_.empty() || events_.front().due > now || held()) return;
  const GpuEvent e = events_.front();
  events_.pop_front();
  if (!events_.empty()) events_.front().due = std::max(events_.front().due, now + kEventGap);
  uint16_t& control = pe_[kPeControl / 2];
  switch (e.signal) {
    case Signal::kToken: break;
    case Signal::kTokenInterrupt: control |= kPeTokenInt; break;
    case Signal::kDrawDone: control |= kPeFinishInt; break;
    case Signal::kBreakpoint:
      // Still there: the game may have moved or disabled it since.
      if ((cp_[kCpControl / 2] & kCpBreakEnable) && read_pointer() == cp32(kCpBreakpoint)) cp_break_ = true;
      break;
  }
}

void Gx::fifo_written(const uint8_t* bytes, size_t count, uint32_t addr, uint64_t gpu_done) {
  fifo_done_ = gpu_done;
  if (!(cp_[kCpControl / 2] & kCpLink)) return;  // the CPU writes to a FIFO the CP does not read
  const uint32_t end = uint32_t(cp_[kCpFifoEnd / 2 + 1]) << 16 | cp_[kCpFifoEnd / 2];
  uint32_t next = addr + uint32_t(count);
  if (next >= (end & 0x03FFFFE0)) next = cp32(0x20);
  set_cp32(kCpWrite, next);
  pending_chunks_.push_back(addr & 0x03FFFFE0);
  pending_.insert(pending_.end(), bytes, bytes + count);
  drain();
}

void Gx::display_list(uint32_t addr, uint32_t size) {
  ++stats_.display_lists;
  addr &= 0x01FFFFFF;
  if (addr + size > 0x01800000) return;
  for (size_t done = 0; done < size;) {
    const size_t n = command(ram_ + addr + done, size - done);
    if (!n) break;
    done += n;
  }
}

void Gx::bp_write(uint32_t value) {
  const uint32_t reg = value >> 24;
  switch (reg) {
    case kBpDrawDone:
      signal(Signal::kDrawDone);
      break;
    case kBpToken:
      signal(Signal::kToken, uint16_t(value));
      break;
    case kBpTokenInt:
      signal(Signal::kTokenInterrupt, uint16_t(value));
      break;
  }
}

uint32_t vertex_layout(const uint32_t* r, uint32_t vat, VertexAttribute* attrs, uint32_t* count) {
  const uint32_t lo = r[kCpVcdLo], hi = r[kCpVcdHi];
  const uint32_t a = r[kCpVatA + vat], b = r[kCpVatB + vat], c = r[kCpVatC + vat];
  uint32_t size = 0, n = 0;
  // Mode: 0 absent, 1 direct, 2 8-bit index, 3 16-bit index.
  auto add = [&](uint32_t mode, uint32_t array, uint32_t direct, uint32_t indices = 1) {
    if (!mode) return;
    VertexAttribute v{0xFF, 0, 0, uint8_t(direct)};
    if (mode >= 2) v = {uint8_t(array), uint8_t(mode - 1), uint8_t(indices), uint8_t((mode - 1) * indices)};
    if (attrs) attrs[n] = v;
    ++n;
    size += v.size;
  };
  for (uint32_t bit = 0; bit < 9; ++bit) add((lo >> bit) & 1, 0xFF, 1);  // position/normal and texture matrix indices
  add((lo >> 9) & 3, 0, ((a & 1) ? 3 : 2) * component_size((a >> 1) & 7));
  const bool nbt = (a >> 9) & 1;
  add((lo >> 11) & 3, 1, (nbt ? 9 : 3) * component_size((a >> 10) & 7), nbt && (a >> 31) ? 3 : 1);
  add((lo >> 13) & 3, 2, color_size((a >> 14) & 7));
  add((lo >> 15) & 3, 3, color_size((a >> 18) & 7));
  // Texture coordinates: (count bit, format) per coordinate, spread over the three attribute tables.
  const uint32_t tex[8][2] = {{(a >> 21) & 1, (a >> 22) & 7}, {b & 1, (b >> 1) & 7},
                              {(b >> 9) & 1, (b >> 10) & 7},  {(b >> 18) & 1, (b >> 19) & 7},
                              {(b >> 27) & 1, (b >> 28) & 7}, {(c >> 5) & 1, (c >> 6) & 7},
                              {(c >> 14) & 1, (c >> 15) & 7}, {(c >> 23) & 1, (c >> 24) & 7}};
  for (uint32_t i = 0; i < 8; ++i) add((hi >> (2 * i)) & 3, 4 + i, (tex[i][0] ? 2 : 1) * component_size(tex[i][1]));
  if (count) *count = n;
  return size;
}

uint32_t Gx::vertex_size(uint32_t vat) const { return vertex_layout(cp_regs_, vat, nullptr, nullptr); }

size_t Gx::command(const uint8_t* p, size_t n) {
  if (!n || desynced_) return 0;
  const uint8_t op = p[0];
  size_t size;
  switch (op) {
    case 0x00:  // NOP
    case 0x44:
    case 0x48:  // invalidate vertex cache
      size = 1;
      break;
    case 0x08:  // LOAD_CP_REG: register byte, 32-bit value
      size = 6;
      if (n >= size) cp_regs_[p[1]] = be32(p + 2);
      break;
    case 0x10:  // LOAD_XF_REG: (count - 1) << 16 | address, then the values
      if (n < 5) return 0;
      size = 5 + 4 * ((be32(p + 1) >> 16) + 1);
      break;
    case 0x20: case 0x28: case 0x30: case 0x38:  // indexed XF loads
      size = 5;
      break;
    case 0x40:  // CALL_DL: address, size
      size = 9;
      if (n >= size) display_list(be32(p + 1), be32(p + 5));
      break;
    case 0x61:  // LOAD_BP_REG
      size = 5;
      if (n >= size) bp_write(be32(p + 1));
      break;
    default:
      if (op >= 0x80 && op < 0xC0) {  // draw: primitive | vertex format, 16-bit count, vertices
        if (n < 3) return 0;
        const uint32_t count = uint32_t(p[1]) << 8 | p[2];
        size = 3 + size_t(count) * vertex_size(op & 7);
        if (n >= size) {
          ++stats_.draws;
          stats_.vertices += count;
        }
        break;
      }
      // An unknown opcode means the decoder lost track of command boundaries: stop decoding.
      std::fprintf(stderr, "gx: unknown command %02X, decoding stopped\n", op);
      ++stats_.unknown;
      desynced_ = true;
      return 0;
  }
  if (n < size) return 0;
  static const bool trace = std::getenv("PPC_TRACE_GX") != nullptr;  // read once: this runs per command
  if (trace) {
    std::fprintf(stderr, "gx %02X", op);
    for (size_t i = 1; i < size && i < 64; ++i) std::fprintf(stderr, " %02X", p[i]);
    std::fprintf(stderr, size > 64 ? " ... (%zu)\n" : "\n", size);
  }
  ++stats_.commands;
  if (sink_ && op != 0x40) sink_->command(p, size);
  return size;
}
