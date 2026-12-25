#pragma once

#include <cstdint>
#include <functional>

// One controller as the serial interface reports it: SDK button bits, 0x80-centred sticks, analog triggers.
struct PadInput {
  uint16_t buttons = 0;
  uint8_t stick_x = 0x80, stick_y = 0x80, c_x = 0x80, c_y = 0x80, l = 0, r = 0;
  bool operator==(const PadInput&) const = default;
};

// Serial interface (SI, 0xCC006400), after YAGCD: controller ports, command transfers and polling.
// A controller is always plugged in port 0, the others as `presence` says; `source` fills their state.
class Si {
 public:
  using Source = std::function<void(uint32_t port, PadInput& pad)>;

  uint32_t read32(uint32_t off);
  void write32(uint32_t off, uint32_t value, uint64_t now);

  uint64_t event() const { return done_at_; }
  void run(uint64_t now);
  // Called once per video field: enabled ports report their state.
  void poll();
  bool interrupt_pending() const;
  void set_source(Source source) { source_ = std::move(source); }
  void set_presence(std::function<bool(uint32_t)> presence) { presence_ = std::move(presence); }

 private:
  // Port 0 always holds a controller (games expect one); the others when `presence` says so (a host controller).
  bool connected(uint32_t port) const { return port == 0 || (presence_ && presence_(port)); }
  bool transfer();
  void read_pad(uint32_t port, uint8_t out[8]);

  uint32_t out_[4] = {}, in_hi_[4] = {}, in_lo_[4] = {};
  uint32_t poll_ = 0, csr_ = 0, sr_ = 0, exilk_ = 0;
  uint8_t buffer_[128] = {};
  uint64_t done_at_ = UINT64_MAX;
  Source source_;
  std::function<bool(uint32_t)> presence_;
};
