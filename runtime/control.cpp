#include "control.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace {

// SDK PAD button bits.
uint16_t button_bits(const std::string& names) {
  static const struct {
    const char* name;
    uint16_t bit;
  } kButtons[] = {{"left", 0x0001}, {"right", 0x0002}, {"down", 0x0004}, {"up", 0x0008}, {"z", 0x0010},
                  {"r", 0x0020},    {"l", 0x0040},     {"a", 0x0100},    {"b", 0x0200},  {"x", 0x0400},
                  {"y", 0x0800},    {"start", 0x1000}};
  uint16_t bits = 0;
  std::stringstream in(names);
  for (std::string name; std::getline(in, name, '+');) {
    bool known = false;
    for (const auto& b : kButtons)
      if (name == b.name) bits |= b.bit, known = true;
    if (!known) std::fprintf(stderr, "control: unknown button '%s'\n", name.c_str());
  }
  return bits;
}

}  // namespace

bool Control::open(const std::string& path, Setting speed, Setting scale) {
  speed_ = std::move(speed);
  scale_ = std::move(scale);
  if (mkfifo(path.c_str(), 0600) != 0 && errno != EEXIST) return false;
  // Read-write so the pipe never reports end of file when a writer closes.
  fd_ = ::open(path.c_str(), O_RDWR | O_NONBLOCK);
  return fd_ >= 0;
}

void Control::read_commands() {
  char buf[512];
  for (ssize_t n; (n = read(fd_, buf, sizeof buf)) > 0;) partial_.append(buf, size_t(n));
  for (size_t eol; (eol = partial_.find('\n')) != std::string::npos;) {
    parse(partial_.substr(0, eol));
    partial_.erase(0, eol + 1);
  }
}

void Control::parse(const std::string& line) {
  std::stringstream in(line);
  std::string cmd;
  in >> cmd;
  uint32_t port = 0;
  if (cmd.size() == 2 && cmd[0] == 'p' && cmd[1] >= '1' && cmd[1] <= '4') {
    port = uint32_t(cmd[1] - '1');
    in >> cmd;
  }
  std::deque<Step>& steps_ = this->steps_[port];
  if (cmd == "press" || cmd == "stick" || cmd == "wait") driven_ |= 1u << port;
  if (cmd == "press") {
    std::string names;
    uint32_t fields = 6;
    in >> names >> fields;
    Step press;
    press.pad.buttons = button_bits(names);
    press.fields = fields;
    steps_.push_back(press);
    steps_.push_back(Step{PadInput{}, false, 2});  // release, so repeated presses are distinct
  } else if (cmd == "stick") {
    int x = 0, y = 0;
    uint32_t fields = 6;
    in >> x >> y >> fields;
    Step move;
    move.pad.stick_x = uint8_t(x + 0x80);
    move.pad.stick_y = uint8_t(y + 0x80);
    move.has_stick = true;
    move.fields = fields;
    steps_.push_back(move);
  } else if (cmd == "wait") {
    uint32_t fields = 0;
    in >> fields;
    steps_.push_back(Step{PadInput{}, false, fields});
  } else if (cmd == "mark") {
    std::string text;
    std::getline(in >> std::ws, text);
    Step mark;
    mark.mark = text;
    steps_.push_back(mark);
  } else if (cmd == "speed") {
    double factor = 1;
    in >> factor;
    if (speed_ && factor > 0) speed_(factor);
  } else if (cmd == "scale") {
    double factor = 0;
    in >> factor;
    if (scale_ && factor >= 0) scale_(factor);
  } else if (!cmd.empty()) {
    std::fprintf(stderr, "control: unknown command '%s'\n", line.c_str());
  }
}

void Control::apply(uint32_t port, PadInput& pad) {
  if (fd_ < 0 || port >= 4) return;
  read_commands();
  std::deque<Step>& steps_ = this->steps_[port];
  while (!steps_.empty() && steps_.front().fields == 0) {
    if (!steps_.front().mark.empty()) std::fprintf(stderr, "control: mark %s\n", steps_.front().mark.c_str());
    steps_.pop_front();
  }
  if (steps_.empty()) return;
  Step& step = steps_.front();
  pad.buttons |= step.pad.buttons;
  if (step.has_stick) {
    pad.stick_x = step.pad.stick_x;
    pad.stick_y = step.pad.stick_y;
  }
  --step.fields;
}
