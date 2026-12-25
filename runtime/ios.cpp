#include "ios.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ppc_state.h"

namespace {

// Registers, from 0xCD000000.
enum : uint32_t { kMessage = 0x00, kControl = 0x04, kReply = 0x08, kIrqFlags = 0x30, kIrqMask = 0x34 };
// Control: the game sends a request, IOS acknowledges it, IOS answers one, the game is done with the answer; then the
// interrupts for an answer and for an acknowledgement.
enum : uint32_t { kSend = 1, kAcknowledged = 2, kAnswered = 4, kDone = 8, kAnswerIrq = 0x10, kAcknowledgeIrq = 0x20 };

enum : uint32_t { kOpen = 1, kClose, kRead, kWrite, kSeek, kIoctl, kIoctlv };
enum : int32_t { kNoDevice = -6, kBadArgument = -4 };

bool tracing() {
  static const bool on = std::getenv("PPC_TRACE_IOS") != nullptr;
  return on;
}

}  // namespace

Ios::Ios(uint8_t* ram, const ppc::Disc& disc, std::filesystem::path nand, uint64_t ticks_per_second)
    : ram_(ram), disc_(disc), nand_(std::move(nand)), ticks_per_second_(ticks_per_second) {
  uint8_t place[8];  // the title's description, in the partition's header
  if (disc_.read_disc(disc_.partition_offset() + 0x2A4, place, sizeof place)) {
    auto be32 = [](const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; };
    tmd_.resize(std::min(be32(place), 0x10000u));
    disc_.read_disc(disc_.partition_offset() + (uint64_t(be32(place + 4)) << 2), tmd_.data(), tmd_.size());
    if (tmd_.size() >= 0x1E4) {
      title_ = uint64_t(be32(&tmd_[0x18C])) << 32 | be32(&tmd_[0x190]);
      ios_version_ = be32(&tmd_[0x188]) << 16 | 0xFFFF;  // no game may ask for a later revision
    }
  }
  char dir[64];
  for (const char* format : {"/title", "/title/%08x", "/title/%08x/%08x", "/title/%08x/%08x/data"}) {
    std::snprintf(dir, sizeof dir, format, uint32_t(title_ >> 32), uint32_t(title_));
    nand_.create_dir(dir);
  }
}

uint32_t Ios::get32(uint32_t address) const {
  const uint8_t* p = ram_ + ppc_physical(address);
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

void Ios::put32(uint32_t address, uint32_t value) {
  value = __builtin_bswap32(value);
  std::memcpy(ram_ + ppc_physical(address), &value, 4);
}

std::string Ios::text(uint32_t address, size_t max) const {
  const char* p = reinterpret_cast<const char*>(ram_ + ppc_physical(address));
  return std::string(p, strnlen(p, max));
}

uint32_t Ios::read32(uint32_t off) const {
  switch (off) {
    case kMessage: return message_;
    case kControl: return control_;
    case kReply: return reply_;
    case kIrqFlags: return irq_flags_;
    case kIrqMask: return irq_mask_;
    default: return 0;
  }
}

void Ios::write32(uint32_t off, uint32_t value, uint64_t now) {
  if (off == kMessage) message_ = value;
  if (off == kIrqFlags) irq_flags_ &= ~value;
  if (off == kIrqMask) irq_mask_ = value;
  if (off != kControl) return;
  control_ = (control_ & (kAcknowledged | kAnswered) & ~value) | (value & (kAnswerIrq | kAcknowledgeIrq));
  if (value & kDone) reply_taken_ = true;
  if (value & kSend) {
    acknowledge_at_ = now + ticks_per_second_ / 100000;
    execute(message_, now);
  }
}

uint64_t Ios::event() const {
  const uint64_t reply = replies_.empty() || !reply_taken_ || (control_ & kAnswered) ? UINT64_MAX : replies_.front().at;
  return std::min(acknowledge_at_, reply);
}

void Ios::run(uint64_t now) {
  if (acknowledge_at_ <= now) {
    acknowledge_at_ = UINT64_MAX;
    control_ |= kAcknowledged;
    if (control_ & kAcknowledgeIrq) irq_flags_ |= kIpcInterrupt;
  }
  if (event() > now) return;
  const Reply r = replies_.front();
  replies_.pop_front();
  put32(r.request + 8, get32(r.request));  // the answer carries the command it is for
  put32(r.request, 8);
  put32(r.request + 4, uint32_t(r.result));
  reply_ = r.request;
  reply_taken_ = false;
  control_ |= kAnswered;
  if (control_ & kAnswerIrq) irq_flags_ |= kIpcInterrupt;
}

// A request: command, result, device, then arguments.
void Ios::execute(uint32_t request, uint64_t now) {
  const uint32_t command = get32(request), a = get32(request + 0xC), b = get32(request + 0x10), c = get32(request + 0x14);
  const int32_t fd = int32_t(get32(request + 8));
  uint64_t delay = ticks_per_second_ / 10000;
  int32_t result = kBadArgument;
  if (command == kOpen) {
    result = open(text(a, 64));
    if (tracing()) std::fprintf(stderr, "ios: open %s = %d\n", text(a, 64).c_str(), result);
  } else if (const auto it = handles_.find(fd); it != handles_.end()) {
    Handle& h = it->second;
    if (tracing()) std::fprintf(stderr, "ios: fd %d command %u: %X %X %X", fd, command, a, b, c);
    switch (command) {
      case kClose: result = close(fd); break;
      case kRead: result = transfer(h, a, b, false); break;
      case kWrite: result = transfer(h, a, b, true); break;
      case kSeek: {
        if (h.kind != Kind::kFile) break;
        const int64_t to = int64_t(int32_t(a)) + (b == 1 ? h.position : b == 2 ? h.data.size() : 0);
        if (b > 2 || to < 0 || to > int64_t(h.data.size())) result = Nand::kInvalid;
        else result = int32_t(h.position = uint32_t(to));
        break;
      }
      case kIoctl: result = ioctl(h, a, {b, c}, {get32(request + 0x18), get32(request + 0x1C)}, &delay); break;
      case kIoctlv: {
        std::vector<Vector> in, out;
        const uint32_t vectors = get32(request + 0x18);
        for (uint32_t i = 0; i < std::min(b + c, 32u); ++i)
          (i < b ? in : out).push_back({get32(vectors + 8 * i), get32(vectors + 8 * i + 4)});
        result = ioctlv(h, request, a, in, out);
        break;
      }
    }
    if (tracing()) std::fprintf(stderr, " = %d\n", result);
  }
  if (result != kNever) answer(request, result, now + delay);
  deliver_bluetooth_events(now + delay);
}

void Ios::answer(uint32_t request, int32_t result, uint64_t at) {
  const Reply reply{at, request, result};
  replies_.insert(std::upper_bound(replies_.begin(), replies_.end(), reply,
                                   [](const Reply& x, const Reply& y) { return x.at < y.at; }), reply);
}

void Ios::deliver_bluetooth_events(uint64_t at) {
  while (!event_reads_.empty()) {
    const std::vector<uint8_t> event = bluetooth_.next_event();
    if (event.empty()) return;
    const auto [request, buffer] = event_reads_.front();
    event_reads_.pop_front();
    const size_t size = std::min<size_t>(event.size(), buffer.size);
    std::memcpy(ram_ + ppc_physical(buffer.address), event.data(), size);
    answer(request, int32_t(size), at);
  }
}

int32_t Ios::open(const std::string& path) {
  Handle h{};
  if (path == "/dev/fs") h.kind = Kind::kFs;
  else if (path == "/dev/di") h.kind = Kind::kDi;
  else if (path == "/dev/es") h.kind = Kind::kEs;
  else if (path == "/dev/stm/immediate") h.kind = Kind::kStm;
  else if (path == "/dev/stm/eventhook") h.kind = Kind::kStmEvents;
  else if (path == "/dev/usb/oh1/57e/305") h.kind = Kind::kBluetooth;
  else if (path == "/dev/net/kd/request" || path == "/dev/net/kd/time") h.kind = Kind::kConnect24;
  else if (path.rfind("/dev/", 0) == 0) return kNoDevice;
  else {
    h.kind = Kind::kFile;
    h.path = path;
    if (!nand_.read(path, &h.data)) return Nand::kNoEntry;
  }
  int32_t fd = 0;
  while (handles_.count(fd)) ++fd;
  handles_.emplace(fd, std::move(h));
  return fd;
}

void Ios::save(Handle& file) {
  if (file.changed) nand_.write(file.path, file.data);
  file.changed = false;
}

int32_t Ios::close(int32_t fd) {
  if (handles_.at(fd).kind == Kind::kFile) save(handles_.at(fd));
  handles_.erase(fd);
  return 0;
}

int32_t Ios::transfer(Handle& file, uint32_t address, uint32_t size, bool write) {
  if (file.kind != Kind::kFile || !ppc_is_ram(ppc_physical(address), size)) return kBadArgument;
  uint8_t* memory = ram_ + ppc_physical(address);
  if (write) {
    if (file.position + size > file.data.size()) file.data.resize(file.position + size);
    std::copy_n(memory, size, file.data.begin() + file.position);
    file.changed = true;
  } else {
    size = std::min<uint32_t>(size, uint32_t(file.data.size()) - file.position);
    std::copy_n(file.data.begin() + file.position, size, memory);
  }
  file.position += size;
  return int32_t(size);
}

int32_t Ios::ioctl(Handle& h, uint32_t command, Vector in, Vector out, uint64_t* delay) {
  if ((in.size && !ppc_is_ram(ppc_physical(in.address), in.size)) || (out.size && !ppc_is_ram(ppc_physical(out.address), out.size)))
    return kBadArgument;
  switch (h.kind) {
    case Kind::kFile:
      if (command != 0x0B) return kBadArgument;  // size and position
      put32(out.address, uint32_t(h.data.size()));
      put32(out.address + 4, h.position);
      return 0;
    case Kind::kFs: return fs_ioctl(command, in, out);
    case Kind::kDi: return di_ioctl(command, in, out, delay);
    case Kind::kConnect24:  // the service that exchanged messages overnight: there, with nothing to say
      if (tracing()) std::fprintf(stderr, " connect24");
      std::memset(ram_ + ppc_physical(out.address), 0, out.size);
      return 0;
    case Kind::kStm: return 0;            // lights, power
    case Kind::kStmEvents: return kNever;  // answered when a button of the console is pressed
    default: break;
  }
  std::fprintf(stderr, "ios: unknown ioctl %X\n", command);
  return kBadArgument;
}

// Attributes: owner, group, path, then the rights of the owner, of the group and of others, and flags.
int32_t Ios::fs_ioctl(uint32_t command, Vector in, Vector out) {
  switch (command) {
    case 0x02:  // sizes: block, then free, used, bad, reserved blocks; free and used entries
      for (uint32_t i = 0; const uint32_t v : {0x4000u, 0x5DECu, 0x1DD4u, 0x10u, 0x2F0u, 0x146Bu, 0x394u}) put32(out.address + 4 * i++, v);
      return 0;
    case 0x03: return nand_.create_dir(text(in.address + 6, 64));
    case 0x05: return nand_.exists(text(in.address + 6, 64)) ? 0 : Nand::kNoEntry;  // rights are not kept
    case 0x06: {
      const std::string path = text(in.address, 64);
      if (!nand_.exists(path)) return Nand::kNoEntry;
      uint8_t* p = ram_ + ppc_physical(out.address);
      std::memset(p, 0, out.size);
      put32(out.address, 0x1000);
      std::memcpy(p + 6, path.c_str(), path.size());
      std::memset(p + 70, 3, 3);
      return 0;
    }
    case 0x07: return nand_.remove(text(in.address, 64));
    case 0x08: return nand_.rename(text(in.address, 64), text(in.address + 64, 64));
    case 0x09: return nand_.create_file(text(in.address + 6, 64));
    case 0x0D: return 0;  // shutdown
  }
  std::fprintf(stderr, "ios: unknown /dev/fs ioctl %X\n", command);
  return kBadArgument;
}

int32_t Ios::di_ioctl(uint32_t command, Vector in, Vector out, uint64_t* delay) {
  enum : int32_t { kSuccess = 1, kDriveError = 2 };
  constexpr uint32_t kOutOfRange = 0x052100, kUnknownCommand = 0x052000;  // games check that the drive answers these
  auto done = [&](bool ok, uint32_t error = kOutOfRange) {
    drive_error_ = ok ? 0 : error;
    return ok ? kSuccess : kDriveError;
  };
  switch (command) {
    case 0x12:  // inquiry: drive revision, device code, release date
      for (uint32_t i = 0; i < out.size; i += 4) put32(out.address + i, i == 4 ? 0x20020402 : i == 0 ? 0x00020000 : 0);
      return kSuccess;
    case 0x70:  // the disc's ID
      return done(disc_.read(0, ram_ + ppc_physical(out.address), std::min(out.size, 0x20u)));
    case 0x71: {  // read from the game's partition: length, offset / 4
      const uint32_t size = std::min(get32(in.address + 4), out.size), offset = get32(in.address + 8);
      *delay = ticks_per_second_ / 2000 + uint64_t(size) * ticks_per_second_ / (32u << 20);
      return done(disc_.read(uint64_t(offset) << 2, ram_ + ppc_physical(out.address), size));
    }
    case 0x8D: {  // read outside partitions
      const uint32_t size = std::min(get32(in.address + 4), out.size), offset = get32(in.address + 8);
      return done(disc_.read_disc(uint64_t(offset) << 2, ram_ + ppc_physical(out.address), size));
    }
    case 0xDA:  // burst cutting area, absent from disc images: zeroes but for the byte New Super Mario Bros. Wii reads
      std::memset(ram_ + ppc_physical(out.address), 0, out.size);
      if (out.size > 0x33) ram_[ppc_physical(out.address) + 0x33] = 1;
      return kSuccess;
    case 0xA4: return done(false, kUnknownCommand);  // DVD video keys
    case 0x79: return 4;  // the cover opening: closed
    case 0x7A: case 0x88: case 0x95: case 0xE0:  // cover, status, last error
      if (out.size >= 4) put32(out.address, command == 0x88 ? 2 : command == 0xE0 ? drive_error_ : 0);  // 2: a disc is in
      return kSuccess;
    case 0x86: case 0x8A: case 0x8C: case 0x8E: case 0xAB: case 0xE3: case 0xE4:  // reset, close, seek, motor, audio
      return kSuccess;
  }
  std::fprintf(stderr, "ios: unknown /dev/di ioctl %X\n", command);
  return kDriveError;
}

int32_t Ios::ioctlv(Handle& h, uint32_t request, uint32_t command, const std::vector<Vector>& in, const std::vector<Vector>& out) {
  for (const auto& list : {in, out})
    for (const Vector& v : list)
      if (v.size && !ppc_is_ram(ppc_physical(v.address), v.size)) return kBadArgument;
  if (h.kind == Kind::kBluetooth) return bluetooth_ioctlv(request, command, in, out);
  if (h.kind == Kind::kEs) return es_ioctlv(command, in, out);
  if (h.kind == Kind::kDi && command == 0x8B && !out.empty()) {  // open the partition: returns the title's description
    std::memcpy(ram_ + ppc_physical(out[0].address), tmd_.data(), std::min<size_t>(tmd_.size(), out[0].size));
    return 1;
  }
  if (h.kind == Kind::kFs && command == 0x04 && !in.empty() && !out.empty()) {  // directory: names, how many
    std::vector<std::string> names;
    if (const int32_t e = nand_.list(text(in[0].address, 64), &names)) return e;
    if (in.size() > 1 && out.size() > 1) {
      names.resize(std::min<size_t>(names.size(), get32(in[1].address)));
      uint32_t at = ppc_physical(out[0].address);
      for (const auto& name : names) {
        if (at + name.size() + 1 > ppc_physical(out[0].address) + out[0].size) break;
        std::memcpy(ram_ + at, name.c_str(), name.size() + 1);
        at += uint32_t(name.size()) + 1;
      }
    }
    put32(out.back().address, uint32_t(names.size()));
    return 0;
  }
  if (h.kind == Kind::kFs && command == 0x0C && !in.empty() && out.size() > 1) {
    uint32_t blocks, entries;
    if (tracing()) std::fprintf(stderr, " %s", text(in[0].address, 64).c_str());
    if (const int32_t e = nand_.usage(text(in[0].address, 64), &blocks, &entries)) return e;
    put32(out[0].address, blocks);
    put32(out[1].address, entries);
    return 0;
  }
  std::fprintf(stderr, "ios: unknown ioctlv %X\n", command);
  return kBadArgument;
}

// USB transfers: 0 control (commands), 1 bulk (data to and from remotes), 2 interrupt (events).
int32_t Ios::bluetooth_ioctlv(uint32_t request, uint32_t command, const std::vector<Vector>& in,
                              const std::vector<Vector>& out) {
  if (out.empty()) return kBadArgument;
  if (command == 0) {
    bluetooth_.command(ram_ + ppc_physical(out[0].address), out[0].size);
    return int32_t(out[0].size);
  }
  if (command == 2) {
    event_reads_.push_back({request, out[0]});
    return kNever;
  }
  const bool to_game = !in.empty() && ram_[ppc_physical(in[0].address)] & 0x80;
  return to_game ? kNever : int32_t(out[0].size);
}

int32_t Ios::es_ioctlv(uint32_t command, const std::vector<Vector>& in, const std::vector<Vector>& out) {
  switch (command) {
    case 0x07:  // the console's number
      put32(out.at(0).address, 0x01234567);
      return 0;
    case 0x12:  // tickets for a title: one for the disc's
      put32(out.at(0).address, get32(in.at(0).address + 4) == uint32_t(title_) ? 1 : 0);
      return 0;
    case 0x16:  // time played, for limited titles: none
      put32(out.at(1).address, 0);
      return 0;
    case 0x1B: {  // the disc's ticket, without its signature and key
      put32(out.at(0).address, 0);
      if (out[0].size < 0xD8) return kBadArgument;
      disc_.read_disc(disc_.partition_offset() + 0x1D0, ram_ + ppc_physical(out[0].address) + 4, 0xD4);
      return 0;
    }
    case 0x1D:  // where a title keeps its data
      std::snprintf(reinterpret_cast<char*>(ram_ + ppc_physical(out.at(0).address)), out[0].size, "/title/%08x/%08x/data",
                    get32(in.at(0).address), get32(in[0].address + 4));
      return 0;
    case 0x20:
      put32(out.at(0).address, uint32_t(title_ >> 32));
      put32(out[0].address + 4, uint32_t(title_));
      return 0;
    case 0x21: return 0;  // act as a title
  }
  std::fprintf(stderr, "ios: unknown /dev/es ioctlv %X (%zu in, %zu out)\n", command, in.size(), out.size());
  return kBadArgument;
}
