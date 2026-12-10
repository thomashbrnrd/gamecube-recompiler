#pragma once

#include <cstdint>
#include <vector>

// One vertex attribute as a draw stores it: direct data, or indices into array 0..11 (position, normal, two
// colours, eight texture coordinates; CP registers 0xA0 + array).
struct VertexAttribute {
  uint8_t array;        // 0xFF when direct (data or matrix index)
  uint8_t index_bytes;  // 1 or 2 when indexed
  uint8_t indices;      // 3 for normal/binormal/tangent with separate indices
  uint8_t size;         // bytes in the vertex
};
constexpr uint32_t kMaxVertexAttributes = 21;

// Layout of a vertex of format `vat` from the CP registers (descriptor 0x50/0x60, formats 0x70/0x80/0x90).
// Fills `attrs` (if given) in stream order and returns the vertex size.
uint32_t vertex_layout(const uint32_t* cp_regs, uint32_t vat, VertexAttribute* attrs, uint32_t* count);

// Receives every decoded command, display lists expanded in place of their call.
class GxSink {
 public:
  virtual ~GxSink() = default;
  virtual void command(const uint8_t* bytes, size_t size) = 0;
};

// Graphics command processor (CP, 0xCC000000) and pixel engine (PE, 0xCC001000), after YAGCD.
// Commands written through the gather pipe are decoded as soon as they are complete. Nothing is drawn yet:
// the decoder keeps the state needed to size every command and signals draw sync tokens and draw done.
class Gx {
 public:
  struct Stats {
    uint64_t commands = 0, draws = 0, vertices = 0, display_lists = 0, unknown = 0;
  };

  explicit Gx(uint8_t* ram) : ram_(ram) {}

  uint16_t read_cp(uint32_t off) const;
  void write_cp(uint32_t off, uint16_t value);
  uint16_t read_pe(uint32_t off) const;
  void write_pe(uint32_t off, uint16_t value);

  // Bytes the CPU wrote to its FIFO. The command processor reads them only while linked to that FIFO.
  void fifo_written(const uint8_t* bytes, size_t count, uint32_t addr);

  bool token_interrupt() const;
  bool finish_interrupt() const;
  const Stats& stats() const { return stats_; }
  void set_sink(GxSink* sink) { sink_ = sink; }

 private:
  // Decodes one command at `p` (at most `n` bytes); returns its size, or 0 if it is not complete yet.
  size_t command(const uint8_t* p, size_t n);
  void display_list(uint32_t addr, uint32_t size);
  void bp_write(uint32_t value);
  uint32_t vertex_size(uint32_t vat) const;

  uint8_t* ram_;
  uint16_t cp_[0x40] = {};
  uint16_t pe_[0x10] = {};
  uint32_t cp_regs_[0x100] = {};  // LOAD_CP_REG state: vertex descriptor and attribute formats
  std::vector<uint8_t> pending_;  // FIFO bytes not yet decoded
  bool desynced_ = false;
  GxSink* sink_ = nullptr;
  Stats stats_;
};
