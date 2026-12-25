#include "players.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>

#include "text.h"

namespace fs = std::filesystem;

constexpr size_t kPorts = 4;

// Replaces the list `key` of a JSON text, or adds it.
static void set_list(std::string& text, const std::string& key, const std::string& list) {
  const size_t name = text.find("\"" + key + "\": [");
  if (name == std::string::npos) {
    text.insert(text.find('{') + 1, "\n  \"" + key + "\": " + list + ",");
    return;
  }
  const size_t start = text.find('[', name);
  size_t end = start;
  for (int depth = 0; end < text.size(); ++end) {
    if (text[end] == '[') ++depth;
    if (text[end] == ']' && --depth == 0) break;
  }
  text.replace(start, end + 1 - start, list);
}

void set_native_players(const fs::path& file, const std::vector<Player>& players) {
  std::string ports = "[", letters;
  for (size_t i = 0; i < kPorts; ++i) {
    ports += i ? ",\n    " : "\n    ";
    if (i < players.size()) {
      const Player& p = players[i];
      const std::string identity = "\"guid\": " + json(p.guid) + ", \"serial\": " + json(p.serial) + ", \"name\": " + json(p.name) +
                                   ", \"vid\": " + std::to_string(p.vendor) + ", \"pid\": " + std::to_string(p.product);
      ports += "{\"state\": \"controller\", " + identity + "}";
      if (!p.letters) continue;
      letters += (letters.empty() ? "\n    " : ",\n    ") + ("{\"identity\": {" + identity) + "}, \"bindings\": {";
      for (const auto& [button, place] : {std::pair{"a", "east"}, {"b", "south"}, {"x", "north"}, {"y", "west"}})
        letters += std::string(*button == 'a' ? "" : ", ") + "\"aurora.pad." + button +
                   "\": {\"type\": \"gamepad_button\", \"button\": \"" + place + "\"}";
      letters += "}}";
    } else {
      ports += "{\"state\": \"auto\"}";
    }
  }
  ports += "\n  ]";
  std::string text = read_file(file);
  if (text.empty()) text = "{\n  \"$version\": 1\n}\n";
  set_list(text, "ports", ports);
  if (!players.empty()) set_list(text, "controllers", letters.empty() ? "[]" : "[" + letters + "\n  ]");
  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  std::ofstream(file, std::ios::binary) << text;
}

// ---- Dolphin

using Section = std::vector<std::string>;  // its lines
using Ini = std::map<std::string, Section>;

static Ini read_ini(const fs::path& path) {
  Ini ini;
  std::istringstream text(read_file(path));
  Section* section = nullptr;
  for (std::string line; std::getline(text, line);) {
    if (line.ends_with('\r')) line.pop_back();
    if (line.starts_with('['))
      section = &ini[line.substr(1, line.find(']') - 1)];
    else if (section && !line.empty())
      section->push_back(line);
  }
  return ini;
}

static void write_ini(const fs::path& path, const Ini& ini) {
  std::ofstream file(path);
  for (const auto& [name, lines] : ini) {
    file << '[' << name << "]\n";
    for (const auto& line : lines) file << line << '\n';
  }
}

static std::string get(const Section& section, const std::string& key) {
  for (const auto& line : section)
    if (line.starts_with(key + " = ")) return line.substr(key.size() + 3);
  return "";
}

static void set(Section& section, const std::string& key, const std::string& value) {
  std::erase_if(section, [&](const std::string& line) { return line.starts_with(key + " = "); });
  section.insert(section.begin(), key + " = " + value);
}

// Buttons by place, as in our own games; pad_for moves those with Nintendo's letters.
static const Section kStandardPad = {
    "Buttons/A = `Button S`",
    "Buttons/B = `Button E`",
    "Buttons/X = `Button W`",
    "Buttons/Y = `Button N`",
    "Buttons/Z = `Shoulder R`",
    "Buttons/Start = Start",
    "Main Stick/Up = `Left Y+`",
    "Main Stick/Down = `Left Y-`",
    "Main Stick/Left = `Left X-`",
    "Main Stick/Right = `Left X+`",
    "C-Stick/Up = `Right Y+`",
    "C-Stick/Down = `Right Y-`",
    "C-Stick/Left = `Right X-`",
    "C-Stick/Right = `Right X+`",
    "Triggers/L = `Trigger L`",
    "Triggers/R = `Trigger R`",
    "Triggers/L-Analog = `Trigger L`",
    "Triggers/R-Analog = `Trigger R`",
    "D-Pad/Up = `Pad N`",
    "D-Pad/Down = `Pad S`",
    "D-Pad/Left = `Pad W`",
    "D-Pad/Right = `Pad E`",
    "Rumble/Motor = `Motor L` | `Motor R`",
};

static std::string device(const Player& p) { return "SDL/" + std::to_string(p.twin) + "/" + p.name; }

// The buttons the player chose in Dolphin for this model of controller, on the same port if possible.
static Section pad_for(const Player& player, const std::string& port, const Ini& chosen) {
  const auto fits = [&](const auto& entry) { return get(entry.second, "Device").ends_with("/" + player.name); };
  auto found = chosen.find("GCPad" + port);
  if (found == chosen.end() || !fits(*found)) found = std::find_if(chosen.begin(), chosen.end(), fits);
  Section pad = found == chosen.end() ? kStandardPad : found->second;
  if (found == chosen.end() && player.letters)
    for (const auto& [button, place] : {std::pair{"A", "E"}, {"B", "S"}, {"X", "N"}, {"Y", "W"}})
      set(pad, std::string("Buttons/") + button, std::string("`Button ") + place + "`");
  set(pad, "Device", device(player));
  return pad;
}

static void link_folder(const fs::path& ours, const fs::path& theirs) {
  std::error_code error;
  for (const char* saves : {"GC", "Wii"}) fs::create_directories(theirs / saves, error);
  fs::create_directories(ours, error);
  for (const auto& entry : fs::directory_iterator(theirs, error))
    if (entry.is_directory() && entry.path().filename() != "Config") shell::link_folder(entry.path(), ours / entry.path().filename());
  fs::remove_all(ours / "Config", error);
  fs::copy(theirs / "Config", ours / "Config", fs::copy_options::recursive, error);
  fs::create_directories(ours / "Config", error);
}

// Qt's own record of a window's place (QWidget::saveGeometry); a full-screen window covers the screen it was on.
static std::string window_place(const shell::Screen& screen) {
  std::string bytes;
  const auto put = [&](uint32_t value, int size) {
    for (int shift = 8 * (size - 1); shift >= 0; shift -= 8) {
      char code[5];
      std::snprintf(code, sizeof code, "\\x%02x", value >> shift & 255);
      bytes += code;
    }
  };
  const auto put_rectangle = [&] {
    const int width = 640, height = 480, x = screen.x + (screen.width - width) / 2, y = screen.y + (screen.height - height) / 2;
    for (const int side : {x, y, x + width - 1, y + height - 1}) put(uint32_t(side), 4);
  };
  put(0x01D9D0CB, 4), put(3, 2), put(0, 2);  // its mark and version
  put_rectangle(), put_rectangle();          // with and without its frame
  put(uint32_t(screen.index), 4);
  put(0, 2);  // neither maximized nor full screen
  put(0, 4);  // the screen's width: not checked
  put_rectangle();
  return "geometry=@ByteArray(" + bytes + ")";
}

static void place_windows(const fs::path& file, const shell::Screen& screen) {
  Ini ini = read_ini(file);
  for (const char* name : {"mainwindow", "renderwidget"}) {  // the game is in one or the other, as the player set it
    std::erase_if(ini[name], [](const std::string& line) { return line.starts_with("geometry="); });
    ini[name].push_back(window_place(screen));
  }
  write_ini(file, ini);
}

std::vector<std::string> prepare_dolphin(const fs::path& ours, const fs::path& theirs, const std::vector<Player>& players,
                                         const shell::Screen& screen) {
  link_folder(ours, theirs);
  place_windows(ours / "Config" / "Qt.ini", screen);
  std::vector<std::string> options = {"-u", ours.string()};
  if (players.empty()) return options;

  const fs::path pads_file = ours / "Config" / "GCPadNew.ini", remotes_file = ours / "Config" / "WiimoteNew.ini";
  const Ini chosen = read_ini(pads_file);
  Ini pads, remotes = read_ini(remotes_file);
  for (size_t i = 0; i < kPorts; ++i) {
    const bool plays = i < players.size();
    const std::string port = std::to_string(i + 1);
    options.insert(options.end(), {"-C", "Dolphin.Core.SIDevice" + std::to_string(i) + (plays ? "=6" : "=0")});  // 6: a standard controller
    if (plays) pads["GCPad" + port] = pad_for(players[i], port, chosen);
    // A Wii Remote played on a controller follows its player; a real one, or one on the keyboard, stays as it is.
    const auto remote = remotes.find("Wiimote" + port);
    if (remote == remotes.end() || get(remote->second, "Source") == "2" || !get(remote->second, "Device").starts_with("SDL/")) continue;
    set(remote->second, "Source", plays ? "1" : "0");
    if (plays) set(remote->second, "Device", device(players[i]));
  }
  write_ini(pads_file, pads);
  write_ini(remotes_file, remotes);
  return options;
}
