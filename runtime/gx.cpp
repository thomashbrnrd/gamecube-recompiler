#include "gx.hpp"

#include <algorithm>
#include <bit>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ppc_state.h"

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

uint32_t Gx::cp32(uint32_t off) const { return (uint32_t(cp_[off / 2 + 1]) << 16 | cp_[off / 2]) & 0x1FFFFFE0; }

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
  size_t limit = tail_ - head_;
  if (breaks)
    for (size_t k = 0; k < pending_chunks_.size(); ++k)
      if (pending_chunks_[k] == at && k * kChunk >= chunk_offset_) {
        limit = k * kChunk - chunk_offset_;
        break;
      }
  size_t done = 0;
  while (done < limit && limit - done >= need_) {
    const size_t n = command(pending_.data() + head_ + done, limit - done);
    if (!n) break;
    need_ = 0;
    done += n;
  }
  head_ += done;
  // The leftover moves to the front once it is the smaller part, so each byte moves at most once or so.
  if (head_ * 2 >= tail_) {
    std::memmove(pending_.data(), pending_.data() + head_, tail_ - head_);
    tail_ -= head_;
    head_ = 0;
  }
  chunk_offset_ += done;
  while (!pending_chunks_.empty() && chunk_offset_ >= kChunk) {
    pending_chunks_.pop_front();
    chunk_offset_ -= kChunk;
  }
  const uint32_t read = read_pointer();
  set_cp32(kCpRead, read);
  set_cp32(kCpDistance, uint32_t(tail_ - head_));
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
  if (next >= (end & 0x1FFFFFE0)) next = cp32(0x20);
  set_cp32(kCpWrite, next);
  pending_chunks_.push_back(addr & 0x1FFFFFE0);
  if (tail_ + count > pending_.size()) pending_.resize(pending_.size() * 2 + count);
  std::memcpy(pending_.data() + tail_, bytes, count);
  tail_ += count;
  if (tail_ - head_ < need_ && !(cp_[kCpControl / 2] & kCpBreakEnable)) {
    set_cp32(kCpDistance, uint32_t(tail_ - head_));  // the command at the front is still incomplete
    return;
  }
  drain();
}

namespace {

// Folded 64x64-bit products, 16 bytes at a time: a few microseconds for all the lists of a frame.
uint64_t hash_bytes(const uint8_t* p, size_t n) {
  auto mix = [](uint64_t a, uint64_t b) {
    const auto m = static_cast<unsigned __int128>(a) * b;
    return uint64_t(m) ^ uint64_t(m >> 64);
  };
  uint64_t h = 0x9E3779B97F4A7C15ull ^ n, w[2];
  for (; n >= 16; p += 16, n -= 16) {
    std::memcpy(w, p, 16);
    h = mix(w[0] ^ 0xA0761D6478BD642Full, w[1] ^ h);
  }
  w[0] = w[1] = 0;
  std::memcpy(w, p, n);
  return mix(w[0] ^ 0xE7037ED1A0B428DBull, w[1] ^ h);
}

const bool g_trace = std::getenv("PPC_TRACE_GX") != nullptr;

}  // namespace

void scan_indices(const uint8_t* vertices, uint32_t count, const VertexAttribute* attrs, uint32_t attr_count,
                  uint32_t vertex_size, DrawList* list) {
  const uint8_t* at = vertices;
  for (uint32_t a = 0; a < attr_count; at += attrs[a].size, ++a) {
    const VertexAttribute& attr = attrs[a];
    if (attr.array >= 12) continue;
    uint32_t top = list->highest[attr.array];
    for (uint32_t k = 0; k < attr.indices; ++k) {
      const uint8_t* v = at + k * attr.index_bytes;
      if (attr.index_bytes == 1)
        for (uint32_t i = 0; i < count; ++i, v += vertex_size) top = std::max<uint32_t>(top, v[0]);
      else
        for (uint32_t i = 0; i < count; ++i, v += vertex_size) top = std::max(top, uint32_t(v[0]) << 8 | v[1]);
    }
    list->highest[attr.array] = top;
    list->arrays |= 1u << attr.array;
  }
}

namespace {

bool is_triangle_draw(uint8_t op) { return op >= 0x80 && op < 0xA8; }

// The triangles of a quad list, triangle list, strip or fan, their winding kept.
void add_triangles(uint8_t primitive, uint32_t first, uint32_t count, std::vector<uint16_t>* out) {
  auto add = [&](uint32_t a, uint32_t b, uint32_t c) {
    for (uint32_t v : {a, b, c}) out->push_back(uint16_t(first + v));
  };
  switch (primitive) {
    case 0x80: case 0x88:
      for (uint32_t v = 0; v + 4 <= count; v += 4) add(v, v + 1, v + 2), add(v + 2, v + 3, v);
      break;
    case 0x90:
      for (uint32_t v = 0; v + 3 <= count; v += 3) add(v, v + 1, v + 2);
      break;
    case 0x98:
      for (uint32_t v = 2; v < count; ++v) v & 1 ? add(v - 1, v - 2, v) : add(v - 2, v - 1, v);
      break;
    case 0xA0:
      for (uint32_t v = 2; v < count; ++v) add(0, v - 1, v);
      break;
  }
}

}  // namespace

void Gx::read_format(uint32_t vat, uint32_t (&format)[5]) const {
  const uint32_t now[5] = {cp_regs_[kCpVcdLo], cp_regs_[kCpVcdHi], cp_regs_[kCpVatA + vat], cp_regs_[kCpVatB + vat],
                           cp_regs_[kCpVatC + vat]};
  std::memcpy(format, now, sizeof now);
}

bool Gx::same_format(const Run& run) const {
  uint32_t now[5];
  read_format(run.draws.vat, now);
  return !std::memcmp(now, run.format, sizeof now);
}

// Appends the vertices a draw shows to `out` and returns their number: the console skips one whose position index is
// all ones (padding in fixed-size strips).
uint32_t Gx::copy_shown(const uint8_t* vertices, uint32_t count, uint32_t vertex_size, std::vector<uint8_t>* out) const {
  const uint8_t* end = vertices + size_t(count) * vertex_size;
  const uint32_t lo = cp_regs_[kCpVcdLo], mode = (lo >> 9) & 3, at = uint32_t(std::popcount(lo & 0x1FF));
  auto skipped = [&](const uint8_t* v) { return v[at] == 0xFF && (mode == 2 || v[at + 1] == 0xFF); };
  uint32_t shown = 0;
  for (const uint8_t* v = vertices; v < end;) {
    const uint8_t* run = v;
    while (v < end && (mode < 2 || !skipped(v))) v += vertex_size;
    out->insert(out->end(), run, v);
    shown += uint32_t((v - run) / vertex_size);
    while (v < end && skipped(v)) v += vertex_size;
  }
  return shown;
}

// The draws from `start` to the next change of state.
Gx::Run Gx::read_run(const uint8_t* list, uint32_t start, uint32_t size) const {
  Run run;
  run.start = start;
  run.draws.vat = list[start] & 7;
  read_format(run.draws.vat, run.format);
  VertexAttribute attrs[kMaxVertexAttributes];
  uint32_t attr_count = 0;
  const uint32_t vertex = vertex_layout(cp_regs_, run.draws.vat, attrs, &attr_count);
  for (uint32_t at = start; at < size;) {
    const uint8_t op = list[at];
    if (op == 0x00) {
      ++at;
      continue;
    }
    if (!is_triangle_draw(op) || (op & 7) != run.draws.vat || size - at < 3) break;
    const uint32_t count = uint32_t(list[at + 1]) << 8 | list[at + 2];
    if (size - at < 3 + size_t(count) * vertex || run.draws.vertices + count > 0xFFFF) break;  // 16-bit indices
    const size_t first = run.draws.vertex_data.size();
    const uint32_t shown = copy_shown(list + at + 3, count, vertex, &run.draws.vertex_data);
    scan_indices(run.draws.vertex_data.data() + first, shown, attrs, attr_count, vertex, &run.draws);
    add_triangles(op & 0xF8, run.draws.vertices, shown, &run.draws.triangles);
    ++run.draws.draws;
    run.draws.vertices += shown;
    at += 3 + count * vertex;
    run.bytes = at - start;
  }
  return run;
}

void Gx::display_list(uint32_t addr, uint32_t size) {
  ++stats_.display_lists;
  addr = ppc_physical(addr);
  if (!ppc_is_ram(addr, size)) return;
  const uint8_t* list = ram_ + addr;
  CachedList* cached = nullptr;
  if (sink_ && !g_trace) {
    const uint64_t hash = hash_bytes(list, size);
    cached = &lists_[addr];
    if (cached->size != size || cached->hash != hash) *cached = {hash, size, {}};
  }
  size_t next = 0;  // run
  for (uint32_t done = 0; done < size;) {
    if (cached && is_triangle_draw(list[done])) {
      if (next == cached->runs.size()) cached->runs.push_back(read_run(list, done, size));
      Run& run = cached->runs[next++];
      if (run.start != done || !same_format(run)) run = read_run(list, done, size);
      if (run.bytes) {
        stats_.commands += run.draws.draws;
        stats_.draws += run.draws.draws;
        stats_.vertices += run.draws.vertices;
        sink_->draw_list(run.draws);
        done += run.bytes;
        continue;
      }
    }
    const size_t n = command(list + done, size - done);
    if (!n) break;
    done += uint32_t(n);
  }
  need_ = 0;  // a truncated list says nothing of the FIFO's next command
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

uint32_t Gx::vertex_size(uint32_t vat) {
  if (!vertex_size_known_[vat]) {
    vertex_sizes_[vat] = vertex_layout(cp_regs_, vat, nullptr, nullptr);
    vertex_size_known_[vat] = true;
  }
  return vertex_sizes_[vat];
}

size_t Gx::command(const uint8_t* p, size_t n) {
  if (!n || desynced_) return 0;
  const uint8_t op = p[0];
  size_t size;
  // Writing a state register the value it holds changes nothing: games resend most of their state for each material
  // (Mario Kart: 60 % of the BP writes). Registers that act when written always go through: draw done and tokens,
  // copies, palette loads, cache invalidation, the write mask and the write it applies to, and texture addresses
  // (the texels may have changed).
  if (op == 0x61 && n >= 5 && !g_trace) {
    const uint32_t value = be32(p + 1), reg = value >> 24;
    if (bp_sent_[reg] == value && !bp_masked_) return 5;
    const bool state = reg <= 0x43 || reg == 0x59 || (reg >= 0x80 && reg < 0x94) || (reg >= 0xA0 && reg < 0xB4) ||
                       (reg >= 0xC0 && reg < 0xFE);
    bp_sent_[reg] = state && !bp_masked_ ? value : ~value;  // ~value: another register's, never matched
    bp_masked_ = reg == 0xFE;
  }
  switch (op) {
    case 0x00:  // NOP: padding, by the thousand
      size = 1;
      if (!g_trace) {
        while (size < n && !p[size]) ++size;
        return size;
      }
      break;
    case 0x44:
    case 0x48:  // invalidate vertex cache
      size = 1;
      break;
    case 0x08:  // LOAD_CP_REG: register byte, 32-bit value
      size = 6;
      if (n >= size) {
        const uint32_t value = be32(p + 2);
        // Array bases always go through: setting one again can mean its data changed.
        const bool array_base = p[1] >= 0xA0 && p[1] < 0xB0;
        if (!g_trace && cp_known_[p[1]] && cp_regs_[p[1]] == value && !array_base) return size;
        cp_regs_[p[1]] = value;
        cp_known_[p[1]] = true;
        if (is_vertex_format(p[1])) std::fill(vertex_size_known_, vertex_size_known_ + 8, false);
      }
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
  if (n < size) {
    need_ = size;
    return 0;
  }
  if (g_trace) {
    std::fprintf(stderr, "gx %02X", op);
    for (size_t i = 1; i < size && i < 64; ++i) std::fprintf(stderr, " %02X", p[i]);
    std::fprintf(stderr, size > 64 ? " ... (%zu)\n" : "\n", size);
  }
  ++stats_.commands;
  if (!sink_ || op == 0x40) return size;
  if (op >= 0x80 && ((cp_regs_[kCpVcdLo] >> 9) & 3) >= 2) {
    shown_.assign(p, p + 3);
    const uint32_t shown = copy_shown(p + 3, uint32_t(p[1]) << 8 | p[2], vertex_size(op & 7), &shown_);
    shown_[1] = uint8_t(shown >> 8), shown_[2] = uint8_t(shown);
    if (shown) sink_->command(shown_.data(), shown_.size());
  } else {
    sink_->command(p, size);
  }
  return size;
}
