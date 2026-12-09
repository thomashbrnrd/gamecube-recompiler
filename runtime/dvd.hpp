#pragma once

#include <cstdint>
#include <string>

// DVD interface (DI, 0xCC006000), after YAGCD. Reads come from the user's raw disc image.
// A command completes a fixed delay after it starts, as the SDK arms its timeout before the interrupt can come.
class Dvd {
 public:
  explicit Dvd(uint8_t* ram) : ram_(ram) {}
  ~Dvd();

  bool open(const std::string& path, std::string* error);
  // Reads disc bytes; false past the end of the image or without a disc.
  bool read(uint64_t offset, void* out, uint32_t size) const;

  uint16_t read16(uint32_t off) const;
  void write16(uint32_t off, uint16_t value, uint64_t now);

  // Time at which the running command completes, or UINT64_MAX.
  uint64_t event() const { return done_at_; }
  void run(uint64_t now);
  bool interrupt_pending() const;

 private:
  bool execute();

  uint8_t* ram_;
  int fd_ = -1;
  uint64_t size_ = 0;
  uint32_t regs_[0x0A] = {};  // 32-bit registers, 0x00..0x24
  uint64_t done_at_ = UINT64_MAX;
};
