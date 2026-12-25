#include "tape.hpp"

#include <sstream>

bool Tape::record(const std::string& path) {
  out_ = std::fopen(path.c_str(), "w");
  if (out_) std::setvbuf(out_, nullptr, _IOLBF, 0);  // whole up to the last change, however the game stops
  return out_;
}

bool Tape::replay(const std::string& path) {
  in_.open(path);
  next_change();
  return change_field_ != UINT64_MAX;
}

void Tape::next_change() {
  change_field_ = UINT64_MAX;
  std::string line, pad;
  if (!std::getline(in_, line)) return;
  std::istringstream words(line);
  uint64_t field;
  uint32_t port;
  if (!(words >> field >> port >> pad) || port > 3) return;
  change_ = {};
  unsigned v[7];
  if (pad != "-") {
    if (std::sscanf(pad.c_str(), "%4x%2x%2x%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) != 7) return;
    change_.pad = {uint16_t(v[0]), uint8_t(v[1]), uint8_t(v[2]), uint8_t(v[3]), uint8_t(v[4]), uint8_t(v[5]), uint8_t(v[6])};
    change_.present = true;
  }
  change_port_ = port;
  change_field_ = field;
}

void Tape::update(uint64_t field, const Si::Source& source, const std::function<bool(uint32_t)>& presence) {
  if (field == field_) return;
  field_ = field;
  for (uint32_t port = 0; port < 4; ++port) {
    Port now;
    source(port, now.pad);  // on replay too: the control pipe's waits and marks go on
    if (!out_) continue;
    now.present = port == 0 || presence(port);
    if (!now.present) now.pad = {};
    if (now == ports_[port]) continue;
    ports_[port] = now;
    const PadInput& p = now.pad;
    if (now.present) std::fprintf(out_, "%llu %u %04x%02x%02x%02x%02x%02x%02x\n", static_cast<unsigned long long>(field), port,
                                  p.buttons, p.stick_x, p.stick_y, p.c_x, p.c_y, p.l, p.r);
    else std::fprintf(out_, "%llu %u -\n", static_cast<unsigned long long>(field), port);
  }
  if (out_) return;
  while (change_field_ <= field) {
    ports_[change_port_] = change_;
    next_change();
    if (change_field_ == UINT64_MAX) std::fprintf(stderr, "replay: end at field %llu\n", static_cast<unsigned long long>(field));
  }
}
