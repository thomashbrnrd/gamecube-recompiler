#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bluetooth.hpp"
#include "disc.hpp"
#include "nand.hpp"

// The Wii's second processor and its system, IOS, by what the game sees of them (after wiibrew.org): the mailbox at
// 0xCD000000 through which the game sends requests (open, read, ioctl...) to devices named like files, and their answers.
class Ios {
 public:
  Ios(uint8_t* ram, const ppc::Disc& disc, std::filesystem::path nand, uint64_t ticks_per_second);

  uint32_t read32(uint32_t off) const;
  void write32(uint32_t off, uint32_t value, uint64_t now);
  uint64_t event() const;
  void run(uint64_t now);
  bool interrupt_pending() const { return irq_flags_ & irq_mask_ & kIpcInterrupt; }
  Nand& nand() { return nand_; }
  uint32_t version() const { return ios_version_; }  // of the IOS the title runs on: number, revision

 private:
  static constexpr uint32_t kIpcInterrupt = 1u << 30;
  static constexpr int32_t kNever = INT32_MIN;  // a request answered later, or not at all

  enum class Kind { kFile, kFs, kDi, kEs, kStm, kStmEvents, kBluetooth, kConnect24 };
  struct Handle {
    Kind kind;
    std::string path;           // of a file
    std::vector<uint8_t> data;  // its contents, written back when it is closed or synchronised
    uint32_t position = 0;
    bool changed = false;
  };
  struct Vector {
    uint32_t address, size;
  };
  struct Reply {
    uint64_t at;
    uint32_t request;
    int32_t result;
  };

  uint32_t get32(uint32_t address) const;
  void put32(uint32_t address, uint32_t value);
  std::string text(uint32_t address, size_t max) const;

  void execute(uint32_t request, uint64_t now);
  int32_t open(const std::string& path);
  int32_t close(int32_t fd);
  int32_t transfer(Handle& file, uint32_t address, uint32_t size, bool write);
  int32_t ioctl(Handle& h, uint32_t command, Vector in, Vector out, uint64_t* delay);
  int32_t ioctlv(Handle& h, uint32_t request, uint32_t command, const std::vector<Vector>& in, const std::vector<Vector>& out);
  int32_t fs_ioctl(uint32_t command, Vector in, Vector out);
  int32_t di_ioctl(uint32_t command, Vector in, Vector out, uint64_t* delay);
  int32_t es_ioctlv(uint32_t command, const std::vector<Vector>& in, const std::vector<Vector>& out);
  int32_t bluetooth_ioctlv(uint32_t request, uint32_t command, const std::vector<Vector>& in, const std::vector<Vector>& out);
  void answer(uint32_t request, int32_t result, uint64_t at);
  void deliver_bluetooth_events(uint64_t now);
  void save(Handle& file);

  uint8_t* ram_;
  const ppc::Disc& disc_;
  Nand nand_;
  const uint64_t ticks_per_second_;
  uint32_t drive_error_ = 0;
  uint64_t title_ = 0;
  uint32_t ios_version_ = 0;
  std::vector<uint8_t> tmd_;
  std::map<int32_t, Handle> handles_;
  Bluetooth bluetooth_;
  std::deque<std::pair<uint32_t, Vector>> event_reads_;  // requests that wait for a Bluetooth event, and its buffer
  uint32_t message_ = 0, reply_ = 0, control_ = 0, irq_flags_ = 0, irq_mask_ = 0;
  uint64_t acknowledge_at_ = UINT64_MAX;
  bool reply_taken_ = true;  // the game is done with the last answer
  std::deque<Reply> replies_;
};
