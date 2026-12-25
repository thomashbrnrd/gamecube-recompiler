#pragma once

#include <cstdint>
#include <deque>
#include <unordered_map>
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
// Whether a CP register takes part in it.
constexpr bool is_vertex_format(uint32_t cp_reg) { return cp_reg >= 0x50 && cp_reg < 0xA0; }

// Consecutive triangle draws of one vertex format in a display list.
struct DrawList {
  uint32_t draws = 0, vertices = 0;
  uint32_t arrays = 0;        // bit n: array n is indexed
  uint32_t highest[12] = {};  // highest index into each
  uint8_t vat = 0;            // their one vertex format
  // The draws as one set of indexed triangles: games send thousands of short strips a frame.
  std::vector<uint8_t> vertex_data;
  std::vector<uint16_t> triangles;
};

// Adds the array indices of a draw's vertices to `list`.
void scan_indices(const uint8_t* vertices, uint32_t count, const VertexAttribute* attrs, uint32_t attr_count,
                  uint32_t vertex_size, DrawList* list);

// Receives the decoded commands, display lists expanded in place of their call. Commands without effect are left
// out: no-ops, CP registers written with the value they hold.
class GxSink {
 public:
  virtual ~GxSink() = default;
  virtual void command(const uint8_t* bytes, size_t size) = 0;
  // A display list of triangle draws and no-ops only, whole.
  virtual void draw_list(const DrawList& list) = 0;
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

  // Bytes the CPU wrote to its FIFO. The command processor reads them only while linked to that FIFO. Draw done
  // and tokens they hold take effect at `gpu_done` (emulated time): the GPU is not instant, and games rely on it.
  void fifo_written(const uint8_t* bytes, size_t count, uint32_t addr, uint64_t gpu_done);
  uint64_t event() const;
  void run(uint64_t now);

  bool token_interrupt() const;
  bool cp_interrupt() const;
  bool finish_interrupt() const;
  const Stats& stats() const { return stats_; }
  void set_sink(GxSink* sink) { sink_ = sink; }

 private:
  // Decodes one command at `p` (at most `n` bytes); returns its size, or 0 if it is not complete yet.
  size_t command(const uint8_t* p, size_t n);
  void display_list(uint32_t addr, uint32_t size);
  void bp_write(uint32_t value);
  uint32_t cp32(uint32_t off) const;
  void set_cp32(uint32_t off, uint32_t value);
  uint32_t read_pointer() const;
  void drain();
  uint32_t vertex_size(uint32_t vat);

  uint8_t* ram_;
  uint16_t cp_[0x40] = {};
  uint16_t pe_[0x10] = {};
  // What the GPU signals once it has drawn (token, draw done, FIFO breakpoint), in stream order. They land one at a
  // time: a token handler writes back the PE control it read, which would also acknowledge a draw done pending
  // with it (Mario Power Tennis then never sees its frames drawn).
  enum class Signal { kToken, kTokenInterrupt, kDrawDone, kBreakpoint };
  struct GpuEvent {
    uint64_t due;
    Signal signal;
    uint16_t token;
    bool token_shown = false;  // the token register already holds it (an interrupt may still be held back)
  };
  static constexpr uint64_t kEventGap = 2000;  // timebase ticks (~50 us) between two signals
  void signal(Signal what, uint16_t token = 0);
  bool held() const;
  std::deque<GpuEvent> events_;
  bool cp_break_ = false;  // FIFO breakpoint reached
  uint64_t fifo_done_ = 0;
  uint32_t cp_regs_[0x100] = {};  // LOAD_CP_REG state: vertex descriptor and attribute formats
  struct Run {
    uint32_t start = 0, bytes = 0;  // in the list; no bytes: not a draw this can hold
    uint32_t format[5] = {};        // CP registers the vertex layout comes from
    DrawList draws;
  };
  // Display lists already seen. Games rebuild some at the same address: the contents' hash tells.
  struct CachedList {
    uint64_t hash = 0;
    uint32_t size = 0;
    std::vector<Run> runs;  // in order
  };
  uint32_t copy_shown(const uint8_t* vertices, uint32_t count, uint32_t vertex_size, std::vector<uint8_t>* out) const;
  std::vector<uint8_t> shown_;  // the draw being sent, without the vertices the console skips
  void read_format(uint32_t vat, uint32_t (&format)[5]) const;
  bool same_format(const Run& run) const;
  Run read_run(const uint8_t* list, uint32_t start, uint32_t size) const;
  std::unordered_map<uint32_t, CachedList> lists_;
  bool cp_known_[0x100] = {};  // written at least once: only then can a write be redundant
  uint32_t bp_sent_[0x100] = {~0u};  // last value of each BP state register, with its number
  bool bp_masked_ = false;           // the next BP write is a partial one
  uint32_t vertex_sizes_[8] = {};
  bool vertex_size_known_[8] = {};
  std::vector<uint8_t> pending_;  // FIFO bytes not yet decoded: [head_, tail_)
  size_t head_ = 0, tail_ = 0;
  size_t need_ = 0;  // bytes the command at the front takes (known so far): no use decoding it before
  static constexpr size_t kChunk = 32;   // the CPU writes the FIFO in 32-byte bursts
  std::deque<uint32_t> pending_chunks_;  // FIFO address of each burst in `pending_`
  size_t chunk_offset_ = 0;              // bytes of the first burst already decoded
  bool desynced_ = false;
  GxSink* sink_ = nullptr;
  Stats stats_;
};
