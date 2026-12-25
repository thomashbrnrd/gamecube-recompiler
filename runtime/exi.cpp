#include "exi.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>

#include "ppc_state.h"

namespace {

// Channel registers, by 32-bit index.
enum : uint32_t { kCsr, kMar, kLength, kCr, kData };
// CSR: device interrupt, transfer-complete and insertion interrupts (status bits are write-1-to-clear),
// chip selects (one bit per device), device present (channels 0 and 1).
enum : uint32_t {
  kExiMask = 1 << 0, kExiInt = 1 << 1, kTcMask = 1 << 2, kTcInt = 1 << 3, kCsShift = 7, kCsBits = 7u << 7,
  kExtMask = 1 << 10, kExtInt = 1 << 11, kExt = 1 << 12,
};
constexpr uint32_t kStatusBits = kExiInt | kTcInt | kExtInt;
// CR: start, DMA (else immediate), direction (0 read, 1 write, 2 both), immediate length - 1.
enum : uint32_t { kStart = 1, kDma = 2 };

// Bytes a memory card command takes, command byte included.
size_t command_size(uint8_t cmd) {
  switch (cmd) {
    case 0x00: case 0x83: case 0x81: return 2;  // ID, status, interrupt enable
    case 0xF1: case 0xF4: return 3;             // sector erase, card erase
    case 0x52: case 0xF2: return 5;             // read array, page program
    default: return 1;                          // clear status, sleep, wake up...
  }
}

}  // namespace

bool MemoryCard::open(const std::string& path, std::string* error) {
  path_ = path;
  data_.assign(kSize, 0xFF);
  std::ifstream in(path, std::ios::binary);
  if (in) in.read(reinterpret_cast<char*>(data_.data()), kSize);
  else format();
  std::ofstream out(path, std::ios::binary | std::ios::in | std::ios::out);
  if (!out) out.open(path, std::ios::binary);
  if (!out) {
    *error = "cannot write memory card " + path;
    return false;
  }
  out.write(reinterpret_cast<const char*>(data_.data()), kSize);
  return true;
}

// A new card is ready to use, as the console's menu would leave it: a header, then two copies of the directory and of
// the block map, all blocks free. Games then create their save without asking anything.
void MemoryCard::format() {
  const auto put16 = [&](uint32_t at, uint32_t v) { data_[at] = uint8_t(v >> 8), data_[at + 1] = uint8_t(v); };
  const auto checksum = [&](uint32_t from, uint32_t to, uint32_t at) {
    uint32_t sum = 0, inverse = 0;
    for (; from < to; from += 2) {
      const uint32_t v = uint32_t(data_[from] << 8 | data_[from + 1]);
      sum += v, inverse += v ^ 0xFFFF;
    }
    put16(at, (sum & 0xFFFF) == 0xFFFF ? 0 : sum);
    put16(at + 2, (inverse & 0xFFFF) == 0xFFFF ? 0 : inverse);
  };
  constexpr uint32_t kBlock = 0x2000, kBlocks = kSize / kBlock, kSystemBlocks = 5;

  // Serial number: the slot's flash ID (blank, see IplDevice) scrambled by the time of formatting (0 here).
  std::memset(data_.data(), 0, 0x26);
  uint32_t random = 0;
  for (int i = 0; i < 12; ++i) {
    random = (random * 1103515245 + 12345) >> 16;
    data_[size_t(i)] = uint8_t(random);
    random = ((random * 1103515245 + 12345) >> 16) & 0x7FFF;
  }
  put16(0x22, kSize >> 17);  // Mbit
  checksum(0, 0x1FC, 0x1FC);
  for (uint32_t copy = 0; copy < 2; ++copy) {
    const uint32_t directory = (1 + copy) * kBlock, map = (3 + copy) * kBlock;
    put16(directory + 0x1FFA, copy);  // the higher count is the current copy
    checksum(directory, directory + 0x1FFC, directory + 0x1FFC);
    std::memset(&data_[map], 0, kBlock);
    put16(map + 4, copy);
    put16(map + 6, kBlocks - kSystemBlocks);
    put16(map + 8, kSystemBlocks - 1);  // last block given
    checksum(map + 4, map + kBlock, map);
  }
}

void MemoryCard::select() {
  cmd_.clear();
  cursor_ = 0;
}

// Read array and page program: the address is spread over four bytes (512-byte sector, then 128-byte page).
uint32_t MemoryCard::address() const {
  if (cmd_.size() < 5) return 0;
  return (uint32_t(cmd_[1] & 0x7F) << 17 | uint32_t(cmd_[2]) << 9 | uint32_t(cmd_[3] & 3) << 7 | (cmd_[4] & 0x7F)) %
         kSize;
}

void MemoryCard::write(const uint8_t* bytes, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    if (cmd_.empty() || cmd_.size() < command_size(cmd_[0])) {
      cmd_.push_back(bytes[i]);
      if (cmd_.size() == command_size(cmd_[0]) && (cmd_[0] == 0x52 || cmd_[0] == 0xF2)) cursor_ = address();
      continue;
    }
    // After a page program command: data, wrapping inside its 128-byte page. After a read: latency padding.
    if (cmd_[0] == 0xF2) {
      data_[(cursor_ & ~127u) | ((cursor_ + 0) & 127)] = bytes[i];
      cursor_ = (cursor_ & ~127u) | ((cursor_ + 1) & 127);
    }
  }
}

void MemoryCard::read(uint8_t* bytes, size_t size) {
  std::memset(bytes, 0, size);
  if (cmd_.empty()) return;
  switch (cmd_[0]) {
    case 0x00: {  // device ID: card size in Mbit
      static const uint8_t id[4] = {0x00, 0x00, 0x00, 0x04};
      for (size_t i = 0; i < size; ++i) bytes[i] = id[(cursor_ + i) % 4];
      cursor_ += uint32_t(size);
      break;
    }
    case 0x83:  // status: ready and unlocked
      bytes[0] = 0x41;
      break;
    case 0x52:  // read array
      for (size_t i = 0; i < size; ++i) bytes[i] = data_[(cursor_ + i) % kSize];
      cursor_ = uint32_t((cursor_ + size) % kSize);
      break;
  }
}

void MemoryCard::deselect() {
  if (cmd_.empty()) return;
  switch (cmd_[0]) {
    case 0xF1: {  // sector erase (8 KiB)
      if (cmd_.size() < 3) return;
      const uint32_t sector = ((uint32_t(cmd_[1] & 0x7F) << 17 | uint32_t(cmd_[2]) << 9) % kSize) & ~0x1FFFu;
      std::memset(data_.data() + sector, 0xFF, 0x2000);
      save(sector, 0x2000);
      interrupt_ = true;
      break;
    }
    case 0xF2:  // page program
      if (cmd_.size() < 5) return;
      save(address() & ~127u, 128);
      interrupt_ = true;
      break;
    case 0xF4:  // card erase
      std::memset(data_.data(), 0xFF, kSize);
      save(0, kSize);
      interrupt_ = true;
      break;
  }
  cmd_.clear();
}

bool MemoryCard::take_interrupt() {
  const bool pending = interrupt_;
  interrupt_ = false;
  return pending;
}

void MemoryCard::save(uint32_t offset, uint32_t size) {
  std::fstream out(path_, std::ios::binary | std::ios::in | std::ios::out);
  out.seekp(offset);
  out.write(reinterpret_cast<const char*>(data_.data() + offset), size);
}

IplDevice::IplDevice() {
  sram_[0x11] = 0x40;  // EuRGB60: PAL games that offer 60 Hz use it
  // SRAM checksums cover words 6..9 (sum, and sum of complements); each slot's flash ID checksum is the
  // complement of the byte sum of its (blank) 12-byte ID.
  uint16_t sum = 0, inv = 0;
  for (int w = 6; w < 10; ++w) {
    const uint16_t v = uint16_t(sram_[2 * w] << 8 | sram_[2 * w + 1]);
    sum = uint16_t(sum + v);
    inv = uint16_t(inv + (v ^ 0xFFFF));
  }
  sram_[0] = uint8_t(sum >> 8), sram_[1] = uint8_t(sum);
  sram_[2] = uint8_t(inv >> 8), sram_[3] = uint8_t(inv);
  sram_[0x3A] = sram_[0x3B] = 0xFF;
}

uint8_t* IplDevice::target(uint32_t offset) {
  const uint32_t addr = (cmd_ & 0x7FFFFFFF) >> 6;
  if (addr == 0x800000 && offset < sizeof rtc_) return rtc_;
  if (addr >= 0x800004 && addr < 0x800004 + sizeof sram_ / 4) {
    const uint32_t at = (addr - 0x800004) * 4 + offset;
    return at < sizeof sram_ ? sram_ + at : nullptr;
  }
  return nullptr;
}

void IplDevice::write(const uint8_t* bytes, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    if (cmd_bytes_ < 4) {
      cmd_ = cmd_ << 8 | bytes[i];
      if (++cmd_bytes_ == 4) offset_ = 0;
      continue;
    }
    if (!(cmd_ & 0x80000000)) continue;
    if (uint8_t* p = target(offset_)) *p = bytes[i];
    ++offset_;
  }
}

void IplDevice::read(uint8_t* bytes, size_t size) {
  for (size_t i = 0; i < size; ++i, ++offset_) {
    const uint8_t* p = target(offset_);
    bytes[i] = p ? *p : 0;
  }
}

void Exi::attach(uint32_t channel, uint32_t device, std::unique_ptr<ExiDevice> dev) {
  devices_[channel][device] = std::move(dev);
  if (channel < 2 && device == 0) regs_[channel][kCsr] |= kExt;
}

ExiDevice* Exi::selected(uint32_t channel) const {
  const uint32_t cs = (regs_[channel][kCsr] & kCsBits) >> kCsShift;
  for (uint32_t d = 0; d < 3; ++d)
    if (cs & (1u << d)) return devices_[channel][d].get();
  return nullptr;
}

uint32_t Exi::read32(uint32_t off) {
  const uint32_t channel = off / 0x14, reg = (off % 0x14) / 4;
  return channel < 3 ? regs_[channel][reg] : 0;
}

void Exi::write32(uint32_t off, uint32_t value) {
  const uint32_t channel = off / 0x14, reg = (off % 0x14) / 4;
  if (channel >= 3) return;
  uint32_t& csr = regs_[channel][kCsr];
  switch (reg) {
    case kCsr: {
      ExiDevice* before = selected(channel);
      const uint32_t keep = (csr & kExt) | (csr & kStatusBits & ~value);
      csr = (value & ~(kStatusBits | kExt)) | keep;
      ExiDevice* after = selected(channel);
      if (before != after) {
        if (before) before->deselect();
        if (after) after->select();
      }
      poll_device_interrupts(channel);  // a card raises its line once its command, ended by deselect, is done
      break;
    }
    case kCr:
      regs_[channel][kCr] = value;
      if (value & kStart) transfer(channel);
      break;
    default:
      regs_[channel][reg] = value;
  }
}

void Exi::transfer(uint32_t channel) {
  uint32_t* r = regs_[channel];
  const uint32_t cr = r[kCr], direction = (cr >> 2) & 3;
  ExiDevice* dev = selected(channel);
  if (cr & kDma) {
    const uint32_t mar = r[kMar] & 0x03FFFFE0, len = r[kLength] & 0x03FFFFE0;
    if (mar + len <= PPC_RAM_SIZE) {
      if (direction == 1) {
        if (dev) dev->write(ram_ + mar, len);
      } else if (dev) {
        dev->read(ram_ + mar, len);
      } else {
        std::memset(ram_ + mar, 0, len);
      }
    }
    r[kLength] = 0;
  } else {
    const uint32_t len = ((cr >> 4) & 3) + 1;
    uint8_t bytes[4] = {};
    if (direction != 0) {
      for (uint32_t i = 0; i < len; ++i) bytes[i] = uint8_t(r[kData] >> (24 - 8 * i));
      if (dev) dev->write(bytes, len);
    }
    if (direction != 1) {
      uint8_t in[4] = {};
      if (dev) dev->read(in, len);
      r[kData] = uint32_t(in[0]) << 24 | uint32_t(in[1]) << 16 | uint32_t(in[2]) << 8 | in[3];
    }
  }
  r[kCr] &= ~kStart;
  r[kCsr] |= kTcInt;
  poll_device_interrupts(channel);
}

void Exi::poll_device_interrupts(uint32_t channel) {
  for (auto& dev : devices_[channel])
    if (dev && dev->take_interrupt()) regs_[channel][kCsr] |= kExiInt;
}

bool Exi::interrupt_pending() const {
  bool pending = false;
  for (uint32_t c = 0; c < 3; ++c) {
    const uint32_t csr = regs_[c][kCsr];
    if (((csr & kExiInt) && (csr & kExiMask)) || ((csr & kTcInt) && (csr & kTcMask)) ||
        ((csr & kExtInt) && (csr & kExtMask)))
      pending = true;
  }
  return pending;
}
