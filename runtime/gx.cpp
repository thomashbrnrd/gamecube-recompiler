#include "gx.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

// CP registers (16-bit offsets).
enum : uint32_t { kCpStatus = 0x00, kCpControl = 0x02, kCpFifoEnd = 0x24, kCpDistance = 0x30, kCpWrite = 0x34, kCpRead = 0x38 };
enum : uint16_t { kCpReadEnable = 0x01, kCpLink = 0x10 };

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
  if (off == kCpStatus) return 0x000C;  // read and command idle: the FIFO is always drained
  return off < sizeof cp_ ? cp_[off / 2] : 0;
}

void Gx::write_cp(uint32_t off, uint16_t value) {
  if (off < sizeof cp_) cp_[off / 2] = value;
}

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

void Gx::fifo_written(const uint8_t* bytes, size_t count, uint32_t addr) {
  const uint16_t control = cp_[kCpControl / 2];
  if (!(control & kCpReadEnable) || !(control & kCpLink)) return;
  // The CP reads everything the CPU writes at once: its read and write pointers meet after the burst.
  const uint32_t end = uint32_t(cp_[kCpFifoEnd / 2 + 1]) << 16 | cp_[kCpFifoEnd / 2];
  uint32_t next = addr + uint32_t(count);
  if (next >= (end & 0x03FFFFE0)) next = uint32_t(cp_[0x20 / 2 + 1]) << 16 | cp_[0x20 / 2];
  for (uint32_t reg : {kCpWrite, kCpRead}) {
    cp_[reg / 2] = uint16_t(next);
    cp_[reg / 2 + 1] = uint16_t(next >> 16);
  }
  cp_[kCpDistance / 2] = cp_[kCpDistance / 2 + 1] = 0;
  pending_.insert(pending_.end(), bytes, bytes + count);
  size_t done = 0;
  while (size_t n = command(pending_.data() + done, pending_.size() - done)) done += n;
  pending_.erase(pending_.begin(), pending_.begin() + done);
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
  uint16_t& control = pe_[kPeControl / 2];
  switch (reg) {
    case kBpDrawDone:
      control |= kPeFinishInt;
      break;
    case kBpToken:
    case kBpTokenInt:
      pe_[kPeToken / 2] = uint16_t(value);
      if (reg == kBpTokenInt) control |= kPeTokenInt;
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
