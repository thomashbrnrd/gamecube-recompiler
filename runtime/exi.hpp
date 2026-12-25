#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// A device on an EXI channel: a transaction runs from select to deselect.
class ExiDevice {
 public:
  virtual ~ExiDevice() = default;
  virtual void select() {}
  virtual void deselect() {}
  virtual void write(const uint8_t* bytes, size_t size) = 0;
  virtual void read(uint8_t* bytes, size_t size) = 0;
  // The device raises its interrupt line (memory card: erase or program finished). Clears it.
  virtual bool take_interrupt() { return false; }
};

// Memory card (slot A), after YAGCD: get ID, status, read array, page program, sector and card erase. The card
// reports itself unlocked, so the SDK skips its DSP-assisted unlock. Backed by an image file the user keeps.
class MemoryCard final : public ExiDevice {
 public:
  static constexpr uint32_t kSize = 512 * 1024;  // 59 blocks + 5 system blocks of 8 KiB (4 Mbit)

  bool open(const std::string& path, std::string* error);
  void select() override;
  void deselect() override;
  void write(const uint8_t* bytes, size_t size) override;
  void read(uint8_t* bytes, size_t size) override;
  bool take_interrupt() override;

 private:
  uint32_t address() const;
  void format();
  void save(uint32_t offset, uint32_t size);

  std::string path_;
  std::vector<uint8_t> data_;
  std::vector<uint8_t> cmd_;
  uint32_t cursor_ = 0;  // read or program position once the command is complete
  bool interrupt_ = false;
};

// Channel 0, device 1: the console's ROM, clock and SRAM. A 4-byte command gives the address (byte address << 6,
// bit 31 = write). The ROM (fonts, boot code) is not ours to supply and reads as zeros; the clock is fixed so
// runs stay reproducible; the SRAM starts with valid checksums and keeps what the game writes.
class IplDevice final : public ExiDevice {
 public:
  IplDevice();
  void select() override { cmd_bytes_ = 0; }
  void write(const uint8_t* bytes, size_t size) override;
  void read(uint8_t* bytes, size_t size) override;

 private:
  uint8_t* target(uint32_t offset);
  uint32_t cmd_ = 0, cmd_bytes_ = 0, offset_ = 0;
  uint8_t sram_[64] = {};
  uint8_t rtc_[4] = {};
};

// External interface (0xCC006800): three channels of 32-bit registers. Transfers finish at once.
class Exi {
 public:
  explicit Exi(uint8_t* ram) : ram_(ram) {}
  void attach(uint32_t channel, uint32_t device, std::unique_ptr<ExiDevice> dev);

  uint32_t read32(uint32_t off);
  void write32(uint32_t off, uint32_t value);
  bool interrupt_pending() const;

 private:
  ExiDevice* selected(uint32_t channel) const;
  void transfer(uint32_t channel);
  void poll_device_interrupts(uint32_t channel);

  uint8_t* ram_;
  uint32_t regs_[3][5] = {};  // CSR, DMA address, DMA length, control, immediate data
  std::unique_ptr<ExiDevice> devices_[3][3];
};
