#include "bluetooth.hpp"

namespace {

enum : uint8_t { kInquiryComplete = 0x01, kCommandComplete = 0x0E, kCommandStatus = 0x0F };
enum : uint16_t {
  kInquiry = 0x0401, kReadStoredLinkKey = 0x0C0D, kReadLocalVersion = 0x1001, kReadLocalFeatures = 0x1003,
  kReadBufferSize = 0x1005, kReadAddress = 0x1009,
};

}  // namespace

void Bluetooth::complete(uint16_t opcode, const std::vector<uint8_t>& result) {
  // The number of commands that may follow, the command, status 0, its results.
  std::vector<uint8_t> event{kCommandComplete, uint8_t(4 + result.size()), 1, uint8_t(opcode), uint8_t(opcode >> 8), 0};
  event.insert(event.end(), result.begin(), result.end());
  events_.push_back(std::move(event));
}

void Bluetooth::command(const uint8_t* data, size_t size) {
  if (size < 3) return;
  const uint16_t opcode = uint16_t(data[0] | data[1] << 8);
  switch (opcode) {
    case kInquiry:
      events_.push_back({kCommandStatus, 4, 0, 1, uint8_t(opcode), uint8_t(opcode >> 8)});
      events_.push_back({kInquiryComplete, 1, 0});
      break;
    case kReadStoredLinkKey: complete(opcode, {0xFF, 0, 0, 0}); break;  // room for 255, none stored
    case kReadLocalVersion: complete(opcode, {3, 0xA7, 0x40, 3, 0x0F, 0, 0x0E, 0x43}); break;  // Broadcom, Bluetooth 2.0
    case kReadLocalFeatures: complete(opcode, {0xFF, 0xFF, 0x8D, 0xFE, 0x9B, 0xF9, 0x00, 0x80}); break;
    case kReadBufferSize: complete(opcode, {0x53, 0x01, 0x40, 10, 0, 0, 0}); break;  // 10 packets of 339 bytes
    case kReadAddress: complete(opcode, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}); break;
    default: complete(opcode, {});
  }
}

std::vector<uint8_t> Bluetooth::next_event() {
  if (events_.empty()) return {};
  std::vector<uint8_t> event = std::move(events_.front());
  events_.pop_front();
  return event;
}
