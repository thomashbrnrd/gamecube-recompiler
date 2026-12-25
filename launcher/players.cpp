#include "players.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>

#include "text.h"

namespace fs = std::filesystem;

constexpr size_t kPorts = 4;

// Keys that are at the same place on QWERTY and AZERTY keyboards; the page tells them to the player (drawControllers).
struct Key {
  const char *key, *control;  // in our games' file; scale is the direction of a stick
  int scale;
  const char *dolphin_key, *dolphin_control;
};
static const Key kKeys[] = {
    {"space", "a", 1, "Space", "Buttons/A"},
    {"s", "b", 1, "S", "Buttons/B"},
    {"d", "x", 1, "D", "Buttons/X"},
    {"f", "y", 1, "F", "Buttons/Y"},
    {"t", "z", 1, "T", "Buttons/Z"},
    {"return", "start", 1, "Return", "Buttons/Start"},
    {"e", "l", 1, "E", "Triggers/L"},
    {"r", "r", 1, "R", "Triggers/R"},
    {"up", "left_y", 1, "Up Arrow", "Main Stick/Up"},
    {"down", "left_y", -1, "Down Arrow", "Main Stick/Down"},
    {"left", "left_x", -1, "Left Arrow", "Main Stick/Left"},
    {"right", "left_x", 1, "Right Arrow", "Main Stick/Right"},
    {"i", "right_y", 1, "I", "C-Stick/Up"},
    {"k", "right_y", -1, "K", "C-Stick/Down"},
    {"j", "right_x", -1, "J", "C-Stick/Left"},
    {"l", "right_x", 1, "L", "C-Stick/Right"},
    {"1", "up", 1, "1", "D-Pad/Up"},
    {"2", "down", 1, "2", "D-Pad/Down"},
    {"3", "left", 1, "3", "D-Pad/Left"},
    {"4", "right", 1, "4", "D-Pad/Right"},
};

// Puts a list in the place of the one with this name, in a file laid out by our games.
static void replace_list(std::string& text, const std::string& name, const std::string& list) {
  const size_t start = text.find("\n  \"" + name + "\": ["), end = text.find("\n  ]", start);
  if (start != std::string::npos && end != std::string::npos)
    text.replace(start, end + 4 - start, "\n  \"" + name + "\": [" + list + "\n  ]");
}

static std::string native_keys() {
  std::map<std::string, std::string> controls;
  for (const Key& k : kKeys) {
    std::string& keys = controls[k.control];
    keys += (keys.empty() ? "" : ", ") + ("{\"type\": \"key\", \"key\": " + json(k.key) + ", \"scale\": " + std::to_string(k.scale) + "}");
  }
  std::string all;
  for (const auto& [control, keys] : controls) all += (all.empty() ? "" : ", ") + json("aurora.pad." + control) + ": [" + keys + "]";
  return all;
}

void set_native_players(const fs::path& file, const std::vector<Player>& players) {
  std::string ports, keyboard;
  for (size_t i = 0; i < kPorts; ++i) {
    const std::string next = i ? ",\n    " : "\n    ";
    const bool plays = i < players.size(), keys = plays && players[i].keyboard;
    keyboard += next + "{\"bindings\": {" + (keys ? native_keys() : "") + "}}";
    if (plays && !keys) {
      const Player& p = players[i];
      ports += next + "{\"state\": \"controller\", \"guid\": " + json(p.guid) + ", \"serial\": " + json(p.serial) +
               ", \"name\": " + json(p.name) + ", \"vid\": " + std::to_string(p.vendor) + ", \"pid\": " + std::to_string(p.product) + "}";
    } else {
      ports += next + "{\"state\": \"auto\"}";
    }
  }
  std::string text = read_file(file);
  if (text.empty()) text = "{\n  \"$version\": 1,\n  \"keyboard\": [\n  ],\n  \"ports\": [\n  ]\n}\n";
  replace_list(text, "keyboard", keyboard);
  replace_list(text, "ports", ports);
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
  for (std::string line; std::getline(text, line);)
    if (line.starts_with('['))
      section = &ini[line.substr(1, line.find(']') - 1)];
    else if (section && !line.empty())
      section->push_back(line);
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

// Buttons by place, as in our own games.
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

static std::string device(const Player& p) {
  return p.keyboard ? "Quartz/0/Keyboard & Mouse" : "SDL/" + std::to_string(p.twin) + "/" + p.name;  // Quartz: macOS
}

static Section keyboard_pad() {
  Section pad;
  for (const Key& k : kKeys) pad.push_back(std::string(k.dolphin_control) + " = `" + k.dolphin_key + "`");
  return pad;
}

// The buttons the player chose in Dolphin for this model of controller, on the same port if possible.
static Section pad_for(const Player& player, const std::string& port, const Ini& chosen) {
  const auto fits = [&](const auto& entry) { return get(entry.second, "Device").ends_with("/" + player.name); };
  auto found = chosen.find("GCPad" + port);
  if (found == chosen.end() || !fits(*found)) found = std::find_if(chosen.begin(), chosen.end(), fits);
  Section pad = player.keyboard ? keyboard_pad() : found == chosen.end() ? kStandardPad : found->second;
  set(pad, "Device", device(player));
  return pad;
}

static void link_folder(const fs::path& ours, const fs::path& theirs) {
  std::error_code error;
  for (const char* saves : {"GC", "Wii"}) fs::create_directories(theirs / saves, error);
  fs::create_directories(ours, error);
  for (const auto& entry : fs::directory_iterator(theirs, error))
    if (entry.path().filename() != "Config") fs::create_symlink(entry.path(), ours / entry.path().filename(), error);
  fs::remove_all(ours / "Config", error);
  fs::copy(theirs / "Config", ours / "Config", fs::copy_options::recursive, error);
  fs::create_directories(ours / "Config", error);
}

std::vector<std::string> set_dolphin_players(const fs::path& ours, const fs::path& theirs, const std::vector<Player>& players) {
  link_folder(ours, theirs);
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
    if (plays && !players[i].keyboard) set(remote->second, "Device", device(players[i]));
  }
  write_ini(pads_file, pads);
  write_ini(remotes_file, remotes);
  return options;
}
