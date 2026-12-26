// Draws the game's GX command stream with Aurora (MIT, Metal through WebGPU).
// Aurora decodes raw CP/XF/BP commands itself; what it cannot know from a hardware stream are host pointers.
// This adapter forwards every command and adds Aurora's own commands for vertex arrays, textures, palettes and
// copy destinations, pointing into the emulated RAM. A copy to the display ends the frame.
#include "render.hpp"

#include <chrono>
#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/gfx.h>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/gx/GXCommandList.h>
#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "glyphs.hpp"
#include "gfx/recording.hpp"  // Aurora internal: size of the frame
#include "gx/fifo.hpp"        // Aurora internal: raw FIFO writes
#include "ppc_state.h"

namespace fifo = aurora::gx::fifo;

namespace {

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

void log_callback(AuroraLogLevel level, const char* module, const char* message, unsigned int) {
  if (level < (std::getenv("PPC_AURORA_DEBUG") ? LOG_DEBUG : LOG_WARNING)) return;
  std::fprintf(stderr, "[aurora %s] %s\n", module, message);
  if (level == LOG_FATAL) std::abort();
}

class AuroraSink final : public GxSink {
 public:
  Glyphs& glyphs() { return glyphs_; }
  AuroraSink(uint8_t* ram, const char* frame_times) : ram_(ram), glyphs_(std::string(reinterpret_cast<const char*>(ram), 6)) {
    if (frame_times && (frame_times_ = std::fopen(frame_times, "w"))) std::setvbuf(frame_times_, nullptr, _IOLBF, 0);
  }

  void command(const uint8_t* p, size_t size) override {
    const uint8_t op = p[0];
    if (op == 0x61) {
      // Aurora keeps one count of colour channels and texture coordinates, set by genMode and by its XF twins.
      if (p[1] == 0x00) xf_known_[0x1009] = xf_known_[0x103F] = false;
      bp(be32(p + 1));
    }
    if (op == 0x10 && redundant_xf(p, size)) return;
    if (op >= 0x20 && op < 0x40) forget_xf(op, be32(p + 1));
    bool depth_replaced = false;
    if (op >= 0x80 && op < 0xC0) {
      size_arrays(p, size);
      depth_replaced = begin_draws(1);
      keep_reference(p, size);
    }
    // Array bases are physical addresses: Aurora only takes them as host pointers.
    if (op == 0x08) {
      cp_[p[1]] = be32(p + 2);
      if (p[1] == 0x30) xf_known_[0x1018] = false;  // Aurora keeps one matrix index for both
      if (is_vertex_format(p[1]))
        for (Layout& l : layouts_) l.known = false;
    }
    if (op == 0x48) stale_ = ~0u, pushed_ = 0;  // Aurora drops its copies too
    if (op == 0x08 && p[1] >= 0xA0 && p[1] <= 0xAF) {
      cp(p[1], be32(p + 2));
      return;
    }
    if (op == 0x10) {
      xf(p, size);
      return;
    }
    if (op == 0x61 && (p[1] == 0x20 || p[1] == 0x21 || p[1] == 0x59)) {
      scissor(be32(p + 1));
      return;
    }
    // "Cull all" (genMode bits 14-15) is fatal in Aurora: such triangles are not sent, lines and points still draw.
    const bool cull_all = (bp_[0x00] >> 14 & 3) == 3;
    if (cull_all && op >= 0x80 && op < 0xA8) {
      if (depth_replaced) write_viewport(viewport_);
      return;
    }
    if (cull_all && op == 0x61 && p[1] == 0x00) {
      const uint8_t none[5] = {p[0], p[1], p[2], uint8_t(p[3] & 0x3F), p[4]};
      fifo::write_data(none, sizeof none);
      return;
    }
    if (op == 0x61) fifo::write_data(p, 5);  // constant size: copied in line
    else fifo::write_data(p, uint32_t(size));
    if (depth_replaced) write_viewport(viewport_);
    if (split_frame(size)) return;
    if (op == 0x61 && (p[1] == 0x52) && (be32(p + 1) & (1u << 14))) next_frame();
  }

  void draw_list(const DrawList& list) override {
    if (list.triangles.empty()) return;
    const size_t size = list.vertex_data.size() + 2 * list.triangles.size();
    size_arrays(list);
    const bool depth_replaced = begin_draws(list.draws);
    if (references_wanted()) {
      const uint16_t* last = list.triangles.data() + list.triangles.size() - 3;
      const size_t vertex = list.vertex_data.size() / list.vertices;
      set_reference(list.vat & 7, list.vertex_data.data() + last[0] * vertex, list.vertex_data.data() + last[1] * vertex,
                    list.vertex_data.data() + last[2] * vertex);
    }
    if ((bp_[0x00] >> 14 & 3) != 3) {  // "cull all": see command()
      aurora(GX_AURORA_DRAW_INDEXED);
      fifo::write_u8(list.vat);
      fifo::write_u32(list.vertices);
      fifo::write_u32(uint32_t(list.triangles.size()));
      fifo::write_data(list.vertex_data.data(), uint32_t(list.vertex_data.size()));
      fifo::write_data(list.triangles.data(), uint32_t(2 * list.triangles.size()));
    }
    if (depth_replaced) write_viewport(viewport_);
    split_frame(size);
  }

 private:
  // State the next draws need. Returns whether the viewport was replaced (to restore after them).
  bool begin_draws(uint32_t count) {
    flush_textures();
    draws_ += count;
    frame_draws_ += count;
    frame_uniforms_ += kMaxDrawUniforms;
    apply_reference();
    return replace_depth();
  }

  // Like Gx::command for BP registers: XF memory (matrices, lights) and registers, compared with what was last sent.
  bool redundant_xf(const uint8_t* p, size_t size) {
    const uint32_t first = be32(p + 1) & 0xFFFF, count = uint32_t(size - 5) / 4;
    if (first + count > kXfWords) return false;
    bool same = !std::memcmp(&xf_[first], p + 5, 4 * count);
    for (uint32_t i = first; same && i < first + count; ++i) same = xf_known_[i];
    if (same) return true;
    std::memcpy(&xf_[first], p + 5, 4 * count);
    std::fill(&xf_known_[first], &xf_known_[first] + count, true);
    return false;
  }

  // An indexed load fills XF memory from RAM: index << 16 | (count - 1) << 12 | address.
  void forget_xf(uint8_t op, uint32_t load) {
    const uint32_t first = load & 0xFFF, count = ((load >> 12) & 0xF) + 1;
    for (uint32_t i = first; i < std::min(first + count, kXfWords); ++i) xf_known_[i] = false;
    // Arrays 12-15 serve operations 0x20, 0x28, 0x30 and 0x38. Kept for the coplanar reference's matrix.
    const uint32_t array = 12 + ((op - 0x20) >> 3);
    const uint32_t from = physical(cp_[0xA0 + array] + (load >> 16) * (cp_[0xB0 + array] & 0xFF));
    if (first + count <= kXfWords && room(from) >= 4 * count) std::memcpy(&xf_[first], ram_ + from, 4 * count);
  }

  bool split_frame(size_t size) {
    // Aurora's per-frame buffers are fixed (it aborts past them): a frame about to outgrow them, or a long
    // stretch without a copy to the display (loading, fades), is cut into frames that re-present the last image.
    frame_bytes_ += size;
    bool full = frame_bytes_ > kMaxFrameBytes || frame_storage_ > kMaxFrameStorage;
    if (!full && frame_uniforms_ > kMaxFrameUniforms) {  // counted at worst, but most draws merge: ask Aurora
      fifo::drain();
      frame_uniforms_ = aurora::gfx::recorded_uniforms();
      full = frame_uniforms_ > kMaxFrameUniforms * 9 / 10;
    }
    if (full) {
      if (!split_reported_)
        std::fprintf(stderr, "render: frame split at %zu bytes, %u draws, %zu bytes of arrays\n", frame_bytes_,
                     frame_draws_, frame_storage_);
      split_reported_ = true;
      next_frame();
      return true;
    }
    return false;
  }

  static uint32_t physical(uint32_t addr) {
    addr = ppc_physical(addr);
    if (!ppc_is_ram(addr, 1)) addr &= 0x01FFFFFF;  // the GameCube ignores the bits above (Melee leaves some in palettes)
    return ppc_is_ram(addr, 1) ? addr : 0;
  }
  // Bytes of memory from a physical address on.
  static uint32_t room(uint32_t addr) { return (addr < PPC_RAM_SIZE ? PPC_RAM_SIZE : PPC_MEM2 + PPC_MEM2_SIZE) - addr; }
  const void* host(uint32_t addr) const { return ram_ + physical(addr); }

  static void aurora(uint16_t sub) {
    fifo::write_u8(GX_AURORA);
    fifo::write_u16(sub);
  }

  // The hardware clamps window depth; WebGPU rejects a viewport whose depth range leaves [0, 1].
  // The game sets zRange > farZ (near below 0), so the range is clamped to start at 0.
  // The hardware's near-plane test is not exact: clip z one float step past -w still draws (Dolphin and the
  // gcn-recomp notes measure it), and games put full-screen layers (videos) just there. As Dolphin does, z is
  // scaled by 1 - 2^-23 through the projection's depth terms.
  void xf(const uint8_t* p, size_t size) {
    uint8_t copy[5 + 4 * 64];
    const uint32_t first = be32(p + 1) & 0xFFFF;
    const uint32_t count = uint32_t(size - 5) / 4;
    const bool viewport = first <= 0x101A && first + count >= 0x1020;
    const bool projection = first <= 0x1025 && first + count > 0x1024;
    if ((!viewport && !projection) || size > sizeof copy) {
      fifo::write_data(p, uint32_t(size));
      return;
    }
    std::memcpy(copy, p, size);
    auto adjust = [&](uint32_t reg, auto f) {
      if (reg < first || reg >= first + count) return;
      uint8_t* o = copy + 5 + 4 * (reg - first);
      uint32_t bits = be32(o);
      float value;
      std::memcpy(&value, &bits, 4);
      value = f(value);
      std::memcpy(&bits, &value, 4);
      for (int i = 0; i < 4; ++i) o[i] = uint8_t(bits >> (24 - 8 * i));
    };
    for (uint32_t reg : {0x1024u, 0x1025u}) adjust(reg, [](float v) { return v * (1.0f - 0x1p-23f); });
    if (viewport) {
      uint8_t* sz = copy + 5 + 4 * (0x101C - first);
      const uint8_t* oz = copy + 5 + 4 * (0x101F - first);
      float range, far;
      const uint32_t range_bits = be32(sz), far_bits = be32(oz);
      std::memcpy(&range, &range_bits, 4);
      std::memcpy(&far, &far_bits, 4);
      if (range > far) std::memcpy(sz, oz, 4);
      // Viewport origins carry the hardware's 342 bias; Aurora removes 340.
      for (uint32_t reg : {0x101Du, 0x101Eu}) adjust(reg, [](float v) { return v - 2.0f; });
    }
    for (uint32_t i = 0; i < count; ++i)
      if (first + i >= 0x101A && first + i < 0x1020) viewport_[first + i - 0x101A] = be32(copy + 5 + 4 * i);
    fifo::write_data(copy, uint32_t(size));
  }

  void write_viewport(const uint32_t (&words)[6]) {
    uint8_t cmd[5 + 24] = {0x10, 0x00, 0x05, 0x10, 0x1A};
    for (int i = 0; i < 6; ++i)
      for (int b = 0; b < 4; ++b) cmd[5 + 4 * i + b] = uint8_t(words[i] >> (24 - 8 * b));
    fifo::write_data(cmd, sizeof cmd);
  }

  // Coplanar draws (genMode bit 19, which Aurora ignores): they take their depth from the plane of the last triangle
  // drawn without the bit, often an invisible one, so that lines and shadows laid on a ground never fight with it.
  bool coplanar() const { return bp_[0x00] >> 19 & 1; }
  bool references_wanted() {
    coplanar_seen_ |= coplanar();
    return !coplanar() && (coplanar_seen_ || (bp_[0x00] >> 14 & 3) == 3);
  }

  static float to_float(const uint32_t& big_endian) {
    const uint32_t bits = be32(reinterpret_cast<const uint8_t*>(&big_endian));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
  }

  void keep_reference(const uint8_t* p, size_t size) {
    const uint32_t vertices = uint32_t(p[1]) << 8 | p[2], vertex = layout(p[0] & 7).size;
    if (p[0] >= 0xA8 || vertices < 3 || !references_wanted() || 3 + size_t(vertices) * vertex > size) return;
    const uint8_t* end = p + 3 + vertices * vertex;
    const bool fan = (p[0] & 0xF8) == 0xA0;
    set_reference(p[0] & 7, fan ? p + 3 : end - 3 * vertex, end - 2 * vertex, end - vertex);
  }

  // Position of a vertex in screen space, times its clip w (so that a point behind the eye still counts).
  bool project(uint32_t vat, const uint8_t* vertex, double (&out)[4]) {
    const uint32_t descriptor = cp_[0x50], format = cp_[0x70 + vat];
    const Layout& l = layout(vat);
    const uint32_t position = uint32_t(std::popcount(descriptor & 0x1FF));  // after the matrix indices
    const uint32_t matrix = descriptor & 1 ? vertex[0] & 0x3F : cp_[0x30] & 0x3F;
    if (position >= l.count) return false;
    for (uint32_t a = 0; a < position; ++a) vertex += l.attrs[a].size;
    if (l.attrs[position].array == 0) {
      const uint32_t index = l.attrs[position].index_bytes == 1 ? vertex[0] : uint32_t(vertex[0]) << 8 | vertex[1];
      vertex = static_cast<const uint8_t*>(host(cp_[0xA0] + index * (cp_[0xB0] & 0xFF)));
    }
    const uint32_t type = format >> 1 & 7, shift = format >> 4 & 0x1F;
    float at[3] = {};
    for (uint32_t i = 0; i < 2 + (format & 1); ++i) {
      if (type < 2) at[i] = std::ldexp(float(type ? int8_t(vertex[i]) : vertex[i]), -int(shift));
      else if (type < 4) {
        const uint16_t raw = uint16_t(vertex[2 * i] << 8 | vertex[2 * i + 1]);
        at[i] = std::ldexp(float(type == 3 ? int16_t(raw) : raw), -int(shift));
      } else {
        const uint32_t bits = be32(vertex + 4 * i);
        std::memcpy(&at[i], &bits, 4);
      }
    }
    double eye[3];
    for (uint32_t r = 0; r < 3; ++r) {
      const uint32_t* m = &xf_[4 * matrix + 4 * r];
      eye[r] = double(to_float(m[0])) * at[0] + double(to_float(m[1])) * at[1] + double(to_float(m[2])) * at[2] +
               to_float(m[3]);
    }
    const uint32_t *view = &xf_[0x101A], *proj = &xf_[0x1020];
    const bool orthographic = be32(reinterpret_cast<const uint8_t*>(&proj[6])) != 0;
    const double w = orthographic ? 1.0 : -eye[2], other = orthographic ? 1.0 : eye[2];
    out[0] = to_float(view[0]) * (to_float(proj[0]) * eye[0] + to_float(proj[1]) * other) + to_float(view[3]) * w;
    out[1] = to_float(view[1]) * (to_float(proj[2]) * eye[1] + to_float(proj[3]) * other) + to_float(view[4]) * w;
    out[2] = w;
    out[3] = to_float(view[2]) * (to_float(proj[4]) * eye[2] + to_float(proj[5])) + to_float(view[5]) * w;
    return true;
  }

  // Finds the reference plane: depth = plane[0] * x + plane[1] * y + plane[2], in screen space.
  void set_reference(uint32_t vat, const uint8_t* v0, const uint8_t* v1, const uint8_t* v2) {
    double m[3][4];
    if (!project(vat, v0, m[0]) || !project(vat, v1, m[1]) || !project(vat, v2, m[2])) return;
    auto det = [&](int a, int b, int c) {
      return m[0][a] * (m[1][b] * m[2][c] - m[1][c] * m[2][b]) - m[0][b] * (m[1][a] * m[2][c] - m[1][c] * m[2][a]) +
             m[0][c] * (m[1][a] * m[2][b] - m[1][b] * m[2][a]);
    };
    const double d = det(0, 1, 2);
    if (d == 0.0 || !std::isfinite(d)) return;  // seen edge on: the console keeps the plane before
    plane_[0] = det(3, 1, 2) / d, plane_[1] = det(0, 3, 2) / d, plane_[2] = det(0, 1, 3) / d;
    reference_known_ = true, reference_applied_ = false;
  }

  // Tells Aurora, before a draw, whether its depth comes from the plane.
  void apply_reference() {
    const bool wanted = coplanar() && reference_known_;
    if (wanted == reference_sent_ && (!wanted || reference_applied_)) return;
    aurora(GX_AURORA_SET_DEPTH_PLANE);
    fifo::write_u8(wanted);
    if (wanted) {
      fifo::write_f32(float(plane_[0]));
      fifo::write_f32(float(plane_[1]));
      fifo::write_f32(float(plane_[2] + 342 * (plane_[0] + plane_[1])));  // the bias of viewport origins
    }
    reference_sent_ = reference_applied_ = wanted;
  }

  // Z textures (Aurora has none): with late depth, "replace" writes the last TEV stage's texel, plus a bias, as
  // the depth. Games use it to clear the depth buffer with a uniform texture, so the texel at the origin is
  // applied as a constant depth: a viewport of zero depth range for this draw.
  bool replace_depth() {
    const uint32_t ztex = bp_[0xF5];
    if (((ztex >> 2) & 3) != 2 || (bp_[0x43] & (1u << 6))) return false;
    const uint32_t stage = (bp_[0x00] >> 10) & 0xF, tref = bp_[0x28 + stage / 2];
    const uint32_t map = (stage & 1 ? tref >> 12 : tref) & 7;
    const uint32_t base = map < 4 ? 0x80 + map : 0xA0 + map - 4;
    const uint8_t* t = static_cast<const uint8_t*>(host(bp_[base + 0x14] << 5));
    uint32_t r, g, b, a;
    switch ((bp_[base + 0x08] >> 20) & 0xF) {
      case 1: r = g = b = a = t[0]; break;            // I8 (Z8)
      case 3: a = t[0], r = g = b = t[1]; break;      // IA8 (Z16)
      case 6: a = t[0], r = t[1], g = t[32], b = t[33]; break;  // RGBA8 (Z24X8)
    }
    static constexpr uint32_t kWeights[3][4] = {{0, 0, 0, 1}, {1, 0, 0, 256}, {65536, 256, 1, 0}};
    const uint32_t* w = kWeights[std::min<uint32_t>(ztex & 3, 2)];
    const uint32_t z = (w[0] * r + w[1] * g + w[2] * b + w[3] * a + bp_[0xF4]) & 0xFFFFFF;
    uint32_t words[6];
    std::copy(viewport_, viewport_ + 6, words);
    const float depth = float(z), zero = 0.0f;
    std::memcpy(&words[2], &zero, 4);
    std::memcpy(&words[5], &depth, 4);
    write_viewport(words);
    return true;
  }

  // The hardware biases scissor coordinates by 342 and stores the box offset as (offset + 342) / 2; Aurora
  // takes both unbiased.
  void scissor(uint32_t value) {
    const uint32_t reg = value >> 24;
    uint32_t v = value & 0xFFFFFF;
    if (reg == 0x59) {
      const uint32_t x = ((v & 0x3FF) - 171) & 0x3FF, y = (((v >> 10) & 0x3FF) - 171) & 0x3FF;
      v = x | y << 10;
    } else {
      const uint32_t a = v & 0x7FF, b = (v >> 12) & 0x7FF;
      v = (a >= 342 ? a - 342 : 0) | (b >= 342 ? b - 342 : 0) << 12;
    }
    const uint8_t bytes[5] = {0x61, uint8_t(reg), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
    fifo::write_data(bytes, 5);
  }

  // Aurora uploads the whole declared extent of an indexed array at each draw that uses it, into an 8 MiB buffer
  // per frame. Vertex arrays (0xA0-0xAB) are therefore declared as large as the draws actually index, growing
  // when needed; matrix arrays (0xAC-0xAF) are read in place, so they get the rest of RAM.
  // An array set again at the same base keeps its copy in Aurora's storage until the game invalidates the vertex
  // cache (which it does after rewriting vertex data): re-copying it at every model would fill the buffer.
  void cp(uint8_t reg, uint32_t value) {
    const uint32_t array = reg - 0xA0;
    if (array < 12 && physical(value) == base_[array] && !(stale_ >> array & 1)) return;
    stale_ &= ~(1u << array);
    base_[array] = physical(value);
    declared_[array] = array < 12 ? 0 : room(base_[array]);
    declare(array);
  }

  void declare(uint32_t array) {
    pushed_ &= ~(1u << array);
    aurora(uint16_t(GX_AURORA_LOAD_ARRAYBASE + array));
    fifo::write_u64(reinterpret_cast<uint64_t>(host(base_[array])));
    fifo::write_u32(declared_[array]);
    fifo::write_u8(0);  // big-endian
  }

  struct Layout {
    VertexAttribute attrs[kMaxVertexAttributes];
    uint32_t count, size;
    bool known;
  };

  const Layout& layout(uint32_t vat) {
    Layout& l = layouts_[vat];
    if (!l.known) {
      l.size = vertex_layout(cp_, vat, l.attrs, &l.count);
      l.known = true;
    }
    return l;
  }

  void size_arrays(const uint8_t* p, size_t size) {
    const Layout& l = layout(p[0] & 7);
    const uint32_t vertices = uint32_t(p[1]) << 8 | p[2];
    if (!l.size || 3 + size_t(vertices) * l.size > size) return;
    DrawList draw;
    scan_indices(p + 3, vertices, l.attrs, l.count, l.size, &draw);
    size_arrays(draw);
  }

  void size_arrays(const DrawList& draw) {
    for (uint32_t a = 0; a < 12; ++a) {
      if (!(draw.arrays >> a & 1)) continue;
      // Stride (0xB0 + array), plus room for the largest element (9 floats: normal, binormal, tangent).
      const uint32_t needed = (draw.highest[a] + 1) * std::max<uint32_t>(cp_[0xB0 + a] & 0xFF, 1) + 36;
      if (needed > declared_[a]) {
        declared_[a] = std::min(std::max(needed, declared_[a] * 2), room(base_[a]));
        declare(a);
      }
      // Aurora copies a declared array into its storage buffer at the first draw that indexes it.
      if (!(pushed_ >> a & 1)) frame_storage_ += (declared_[a] + 255) & ~255u;
      pushed_ |= 1u << a;
    }
  }

  // Runs before the BP write is forwarded, so Aurora sees the pointers when the register acts.
  void bp(uint32_t value) {
    const uint32_t reg = value >> 24;
    if (reg == 0xFE) {  // write mask for the next BP write
      bp_mask_ = value & 0xFFFFFF;
      return;
    }
    const uint32_t v = ((bp_[reg] & ~bp_mask_) | (value & bp_mask_)) & 0xFFFFFF;
    bp_mask_ = 0xFFFFFF;
    bp_[reg] = v;
    if (trace_ && reg >= 0x60 && reg <= 0x65) std::fprintf(stderr, "bp %02X %06X\n", reg, v);
    if (reg == 0x66) ++texture_version_;
    if (reg == 0x52) {
      copy(v);
      ++texture_version_;
      return;
    }
    if (reg == 0x65) {
      tluts_[v & 0x3FF] = {bp_[0x64] << 5, std::max<uint32_t>((v >> 10) & 0x7FF, 1) * 16};
      return;
    }
    // Texture registers: 0x80 + kind * 4 + map for maps 0-3, the same from 0xA0 for maps 4-7.
    if ((reg >= 0x80 && reg < 0xA0) || (reg >= 0xA0 && reg < 0xC0)) {
      const uint32_t idx = reg & 0x1F, kind = idx / 4, map = (idx & 3) + (reg >= 0xA0 ? 4 : 0);
      if (kind == 5 || kind == 6) pending_tex_[map] = true;  // image3 or TLUT reference
    }
  }

  // Texture state is complete once its image address (and, for palettes, its TLUT reference) has been sent.
  void flush_textures() {
    for (uint32_t map = 0; map < 8; ++map) {
      if (!pending_tex_[map]) continue;
      pending_tex_[map] = false;
      const uint32_t base = map < 4 ? 0x80 + map : 0xA0 + map - 4;
      const uint32_t mode0 = bp_[base], image0 = bp_[base + 0x08], image3 = bp_[base + 0x14],
                     tlut = bp_[base + 0x18];
      const uint32_t format = (image0 >> 20) & 0xF;
      const Tlut& palette = tluts_[tlut & 0x3FF];
      if (format >= 8 && format <= 10) {  // C4, C8, C14X2
        aurora(GX_AURORA_LOAD_TLUT);
        fifo::write_u8(uint8_t(map));  // Aurora has 20 slots, games up to 1024 addresses: one slot per map
        fifo::write_u64(reinterpret_cast<uint64_t>(host(palette.addr)));
        fifo::write_u32((tlut >> 10) & 3);
        fifo::write_u16(uint16_t(palette.entries));
        fifo::write_u32(0);  // no object id: Aurora hashes the contents
        fifo::write_u32(0);
      }
      ++textures_;
      if (trace_)
        std::fprintf(stderr, "tex map %u fmt %u %ux%u at %08X image1 %06X mode0 %06X mode1 %06X tlut %06X\n", map,
                     format, (image0 & 0x3FF) + 1, ((image0 >> 10) & 0x3FF) + 1, image3 << 5, bp_[base + 0x0C], mode0,
                     bp_[base + 0x04], tlut);
      const uint32_t min_filter = (mode0 >> 5) & 7;
      const bool mipmaps = min_filter == 1 || min_filter == 2 || min_filter == 5 || min_filter == 6;
      // Named, a texture is hashed once until the game invalidates its cache, not at each binding. Palettes have no name.
      const uint64_t key = uint64_t(image3) << 25 | uint64_t(image0) << 1 | mipmaps;
      const uint32_t id = format >= 8 && format <= 10 ? 0 : texture_ids_.try_emplace(key, uint32_t(texture_ids_.size() + 1)).first->second;
      aurora(GX_AURORA_LOAD_TEXOBJ);
      fifo::write_u8(uint8_t(map));
      fifo::write_u64(reinterpret_cast<uint64_t>(host(image3 << 5)));
      fifo::write_u32((image0 & 0x3FF) + 1);
      fifo::write_u32(((image0 >> 10) & 0x3FF) + 1);
      fifo::write_u32(format);
      fifo::write_u32(map);
      fifo::write_u8(mipmaps);
      fifo::write_u32(id);
      fifo::write_u32(id ? texture_version_ : 0);
      glyphs_.texture_bound(static_cast<const uint8_t*>(host(image3 << 5)), (image0 & 0x3FF) + 1,
                            ((image0 >> 10) & 0x3FF) + 1, format, static_cast<const uint8_t*>(host(palette.addr)),
                            (tlut >> 10) & 3);
    }
  }

  // European games may draw up to 528 lines.
  void set_lines() {
    const uint32_t lines = std::max(copied_lines_, 480u);
    copied_lines_ = 0;
    if (lines == lines_) return;
    lines_ = lines;
    GXRenderModeObj mode{};
    mode.fbWidth = 640;
    mode.efbHeight = uint16_t(lines);
    VIConfigure(&mode);
  }

  static uint32_t depth_format(uint32_t format) {
    if (format == 0xB) return GX_TF_Z16;                          // the SDK's Z16, sent as "red and green"
    const bool top = format == 1 || format == 3 || format == 6;  // Z8, Z16, Z24X8; the others take lower bits
    return format | (top ? 0x10 : 0x30);
  }

  void copy(uint32_t v) {
    const uint32_t src = bp_[0x49], size = bp_[0x4A];
    const int32_t x = src & 0x3FF, y = (src >> 10) & 0x3FF, w = (size & 0x3FF) + 1, h = ((size >> 10) & 0x3FF) + 1;
    copied_lines_ = std::max(copied_lines_, uint32_t(y + h));
    if (v & (1u << 14)) {
      set_lines();
      aurora(GX_AURORA_LOAD_DISP_COPY_SRC);
    } else {
      // Texture copy: destination format from the rotated field, colour formats unless intensity is asked.
      const uint32_t field = (v >> 3) & 0xF, format = (field >> 1) | (field & 1) << 3;
      const bool intensity = v & (1u << 15);
      const bool depth = (bp_[0x43] & 7) == 3;  // the pixels are 24-bit depths
      const uint32_t tex_format = depth ? depth_format(format)
                                  : intensity || (format >= 4 && format <= 6) ? format : format | 0x20;
      const bool half = v & (1u << 9);
      ++copies_;
      if (trace_)
        std::fprintf(stderr, "copy %d,%d %dx%d%s to %06X: format %02X, pixels %u, stride %u%s\n", x, y, w, h, half ? " halved" : "",
                     bp_[0x4B] << 5, tex_format, bp_[0x43] & 7, bp_[0x4D] << 5, v & (1u << 11) ? ", cleared" : "");
      aurora(GX_AURORA_LOAD_COPY_DST);
      fifo::write_u32(uint32_t(half ? w / 2 : w));
      fifo::write_u32(uint32_t(half ? h / 2 : h));
      fifo::write_u32(tex_format);
      fifo::write_u8(0);
      aurora(GX_AURORA_LOAD_COPY_DEST);
      fifo::write_u64(reinterpret_cast<uint64_t>(host(bp_[0x4B] << 5)));
      aurora(GX_AURORA_LOAD_COPY_SRC);
    }
    fifo::write_u32(uint32_t(x));
    fifo::write_u32(uint32_t(y));
    fifo::write_u32(uint32_t(w));
    fifo::write_u32(uint32_t(h));
  }

  void next_frame() {
    frame_uniforms_ = 0;
    frame_bytes_ = 0;
    frame_storage_ = 0;
    frame_draws_ = 0;
    pushed_ = 0;
    aurora_end_frame();
    if (frame_times_) {
      const auto now = std::chrono::steady_clock::now();
      std::fprintf(frame_times_, "%.3f\n", std::chrono::duration<double, std::milli>(now - last_frame_).count());
      last_frame_ = now;
    }
    glyphs_.update();
    if (++frames_ % 60 == 0) {
      const AuroraStats* stats = aurora_get_stats();
      std::fprintf(stderr, "frame %u: %u draws, %u texture binds, %u texture copies; last frame %u GPU draw calls, "
                   "%u merged, %u KB vertices, %u KB uniforms, %u KB arrays\n", frames_, draws_, textures_, copies_,
                   stats->drawCallCount, stats->mergedDrawCallCount, stats->lastVertSize >> 10,
                   stats->lastUniformSize >> 10, stats->lastStorageSize >> 10);
      draws_ = textures_ = copies_ = 0;
    }
    for (const AuroraEvent* e = aurora_update(); e && e->type != AURORA_NONE; ++e) {
      if (e->type == AURORA_EXIT) {
        aurora_shutdown();  // joins Aurora's render worker before the process goes away
        std::_Exit(0);
      }
    }
    aurora_begin_frame();
  }

  struct Tlut {
    uint32_t addr = 0, entries = 16;
  };
  uint8_t* ram_;
  Glyphs glyphs_;
  uint32_t cp_[0x100] = {};  // CP registers as the stream set them (vertex formats, array strides)
  Layout layouts_[8] = {};
  uint32_t base_[16] = {}, declared_[16] = {};
  uint32_t bp_[0x100] = {};
  uint32_t bp_mask_ = 0xFFFFFF;
  static constexpr uint32_t kXfWords = 0x1058;
  uint32_t xf_[kXfWords] = {};  // as sent by the game (big-endian)
  bool xf_known_[kXfWords] = {};
  uint32_t viewport_[6] = {};  // XF 0x101A-0x101F as sent to Aurora
  double plane_[3] = {};            // of the coplanar reference
  bool coplanar_seen_ = false;      // the game uses coplanar draws: every draw may be a reference
  bool reference_known_ = false;
  bool reference_applied_ = false;  // Aurora has the latest plane
  bool reference_sent_ = false;     // Aurora draws with a plane
  bool pending_tex_[8] = {};
  std::unordered_map<uint64_t, uint32_t> texture_ids_;
  uint32_t texture_version_ = 1;  // changes when memory may have: invalidation or copy, the one to the screen included
  uint32_t lines_ = 480;
  uint32_t copied_lines_ = 0;  // lowest line copied in this frame: some games draw textures below the picture
  Tlut tluts_[1024];  // by TMEM address
  static constexpr size_t kMaxFrameBytes = 3 << 20;       // vertices: 5 MiB
  static constexpr size_t kMaxFrameStorage = 7 << 20;     // indexed arrays: 8 MiB
  static constexpr size_t kMaxFrameUniforms = 20 << 20;   // uniforms: 24 MiB
  static constexpr size_t kMaxDrawUniforms = 3840;        // Aurora's largest uniform block
  size_t frame_bytes_ = 0, frame_storage_ = 0, frame_uniforms_ = 0;
  uint32_t frame_draws_ = 0;
  uint32_t pushed_ = 0;                 // arrays already in this frame's storage
  uint32_t stale_ = ~0u;                // arrays to declare again even at the same base
  bool split_reported_ = false;
  const bool trace_ = std::getenv("PPC_TRACE_TEX") != nullptr;
  std::FILE* frame_times_ = nullptr;
  std::chrono::steady_clock::time_point last_frame_ = std::chrono::steady_clock::now();
  uint32_t frames_ = 0, draws_ = 0, textures_ = 0, copies_ = 0;
};

}  // namespace

namespace {
SDL_Window* g_window = nullptr;
AuroraSink* g_sink = nullptr;
}  // namespace

void set_render_scale(float scale) { VISetFrameBufferScale(scale); }

namespace aurora::window {
void set_frame_buffer_aspect_fit(bool fit);  // Aurora internal (lib/window.hpp)
}

void set_keep_aspect(bool on) { aurora::window::set_frame_buffer_aspect_fit(on); }

void set_fullscreen(bool on) {
  if (g_window) SDL_SetWindowFullscreen(g_window, on);
}

void set_glyph_mode(Settings::Glyphs mode) {
  if (g_sink)
    g_sink->glyphs().set_mode(mode == Settings::Glyphs::kPlayStation ? Glyphs::Mode::kPlayStation
                              : mode == Settings::Glyphs::kOriginal  ? Glyphs::Mode::kOriginal
                                                                     : Glyphs::Mode::kAuto);
}

std::unique_ptr<GxSink> start_renderer(uint8_t* ram, const RenderOptions& options, int argc, char** argv) {
  AuroraConfig config{};
  config.appName = "ppcrecomp";
  // By game: every shader of the cache is prepared again at each start.
  const std::string game_folder = "ppcrecomp/" + std::string(reinterpret_cast<const char*>(ram), 6);
  config.cachePath = SDL_GetPrefPath(nullptr, game_folder.c_str());
  config.allowTextureDumps = std::getenv("PPC_DUMP_TEXTURES") != nullptr;  // <cache>/texture_dumps, by hash
  config.emulateXfb = true;
  config.vsync = true;
  config.windowWidth = options.width ? options.width : 1280;
  config.windowHeight = options.height ? options.height : options.widescreen ? 720 : 960;
  config.startFullscreen = options.settings.fullscreen;
  SDL_Point there;  // a point of the screen to open on, given by the launcher
  if (const char* screen = std::getenv("PPC_SCREEN"); screen && std::sscanf(screen, "%d,%d", &there.x, &there.y) == 2 &&
                                                       SDL_InitSubSystem(SDL_INIT_VIDEO))
    config.windowPosX = config.windowPosY = SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForPoint(&there));
  config.logCallback = log_callback;
  config.logLevel = std::getenv("PPC_AURORA_DEBUG") ? LOG_DEBUG : LOG_WARNING;
  config.gxProcessingMode = GX_PROCESSING_DRAIN;
  g_window = aurora_initialize(argc, argv, &config).window;
  const std::string title =
      options.title.empty() ? "ppcrecomp — " + std::string(reinterpret_cast<const char*>(ram), 6) : options.title;
  VISetWindowTitle(title.c_str());
  set_render_scale(options.settings.scale);
  if (options.widescreen) VILockAspectRatio(16, 9);
  set_keep_aspect(options.settings.keep_aspect);
  PADInit();
  aurora_begin_frame();
  auto sink = std::make_unique<AuroraSink>(ram, options.frame_times);
  g_sink = sink.get();
  set_glyph_mode(options.settings.glyphs);
  return sink;
}

void read_controller(uint32_t port, PadInput& pad) {
  PADStatus status[PAD_CHANMAX];
  PADRead(status);
  const PADStatus& s = status[port];
  if (s.err != PAD_ERR_NONE) return;  // nothing plugged: neutral
  // The SDK reads buttons as the serial report's top 16 bits and subtracts the 0x80 origin from the sticks.
  pad.buttons = s.button;
  pad.stick_x = uint8_t(s.stickX + 0x80);
  pad.stick_y = uint8_t(s.stickY + 0x80);
  pad.c_x = uint8_t(s.substickX + 0x80);
  pad.c_y = uint8_t(s.substickY + 0x80);
  pad.l = s.triggerLeft;
  pad.r = s.triggerRight;
}

bool controller_present(uint32_t port) {
  PADStatus status[PAD_CHANMAX];
  PADRead(status);
  return port < PAD_CHANMAX && status[port].err == PAD_ERR_NONE;
}

namespace {
SDL_AudioStream* g_stream = nullptr;
uint32_t g_stream_rate = 0;
double g_audio_speed = 1;
bool g_muted = false;
}  // namespace

void mute_playback() { g_muted = true; }

void set_playback_speed(double factor) {
  aurora_enable_vsync(factor <= 1);
  g_audio_speed = factor;
  if (g_stream) SDL_SetAudioStreamFrequencyRatio(g_stream, float(factor));
}

void play_audio(const int16_t* frames, size_t count, uint32_t rate) {
  SDL_AudioStream*& stream = g_stream;
  uint32_t& stream_rate = g_stream_rate;
  if (!stream) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, int(rate)};
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream) return;
    stream_rate = rate;
    SDL_SetAudioStreamFrequencyRatio(stream, float(g_audio_speed));
    if (g_muted) SDL_SetAudioStreamGain(stream, 0);
    SDL_ResumeAudioStreamDevice(stream);
  }
  if (rate != stream_rate) {
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, int(rate)};
    SDL_SetAudioStreamFormat(stream, &spec, nullptr);
    stream_rate = rate;
  }
  SDL_PutAudioStreamData(stream, frames, int(count * 2 * sizeof(int16_t)));
}

