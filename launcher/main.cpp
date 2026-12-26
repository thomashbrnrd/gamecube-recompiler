// The launcher's side of the page in web/: discs, pictures, controllers, and the games' processes.
// The page sends "word argument", and gets objects through receive().
#include <SDL3/SDL.h>
#include <curl/curl.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <thread>

#include "disc.h"
#include "players.h"
#include "saves.h"
#include "shell.hpp"
#include "text.h"

namespace fs = std::filesystem;

static fs::path data, resources;

// ---- Messages to the page

static void send(const std::string& fields) { shell::script("receive({" + fields + "})"); }

// ---- Settings: one "key value" per line

static std::map<std::string, std::string> settings;
static std::vector<std::string> folders;

static void load_settings() {
  std::ifstream file(data / "settings.txt");
  for (std::string key, value; file >> key && std::getline(file >> std::ws, value);)
    if (key == "folder")
      folders.push_back(value);
    else
      settings[key] = value;
  if (folders.empty()) folders.push_back(std::string(SDL_GetUserFolder(SDL_FOLDER_HOME)) + "roms");
}

static void save_settings() {
  std::ofstream file(data / "settings.txt");
  for (const auto& f : folders) file << "folder " << f << '\n';
  for (const auto& [key, value] : settings) file << key << ' ' << value << '\n';
}

static void send_settings() {
  std::string list, home = SDL_GetUserFolder(SDL_FOLDER_HOME);
  for (const auto& f : folders) list += (list.empty() ? "" : ", ") + (f.starts_with(home) ? "~/" + f.substr(home.size()) : f);
  std::string fields = "version:" + json(MAKO_VERSION) + ",folders:" + json(list);
  for (const auto& [key, value] : settings) fields += "," + json(key) + ":" + json(value);
  send("settings:{" + fields + "}");
}

// ---- Pictures, kept in Art/

static fs::path art(const std::string& name) { return data / "Art" / name; }

static bool download_png(const std::string& address, const fs::path& to) {
  std::string body;
  CURL* curl = curl_easy_init();
  curl_easy_setopt(curl, CURLOPT_URL, address.c_str());
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
  curl_easy_setopt(
      curl, CURLOPT_WRITEFUNCTION, +[](char* part, size_t, size_t size, void* to) {
        static_cast<std::string*>(to)->append(part, size);
        return size;
      });
  const bool ok = curl_easy_perform(curl) == CURLE_OK && body.size() > 24 && body.starts_with("\x89PNG");
  curl_easy_cleanup(curl);
  if (!ok) return false;
  std::error_code error;
  fs::create_directories(to.parent_path(), error);
  return bool(std::ofstream(to, std::ios::binary) << body);
}

// A cover is the whole sleeve, unfolded: back, spine, front. The logo goes over a part of the front, so the printed title
// must stay out of it: of all heights, the one with the least writing, or near the middle. Returned as CSS counts it.
static double choose_part(const fs::path& cover) {
  const std::string png = read_file(cover);
  const auto size = [&](int at) { return double(uint8_t(png[at + 2]) << 8 | uint8_t(png[at + 3])); };
  const double part = 0.42 * size(16) / 1.6 / size(20);
  const auto writing = shell::writing(cover, {0.555, 0, 0.42, 1});
  double best = 0.47, least = 1e9;
  for (double top = 0.1; top < 0.57; top += 0.02) {
    double cost = std::abs(top - 0.47) * 0.02;
    for (const auto& b : writing) cost += b.width * std::max(0.0, std::min(top + part, b.y + b.height) - std::max(top, b.y));
    if (cost < least) least = cost, best = top;
  }
  return 100 * best / (1 - part);
}

static void save_picture(const std::string& name, const std::string& address) {
  std::thread([=] {
    std::string answer = download_png(address, art(name)) ? "true" : "false";
    if (answer == "true" && name.ends_with("-cover.png")) {
      answer = std::to_string(choose_part(art(name)));
      std::ofstream(art(name.substr(0, 6) + "-cover.txt")) << answer;
    }
    shell::on_main([=] { send("saved:" + json(name) + ",result:" + answer); });
  }).detach();
}

// ---- Games

struct Game {
  DiscInfo info;
  fs::path disc;
  bool native_readable;
};
static std::map<std::string, Game> games;

static std::map<std::string, Game> scan(const std::vector<std::string>& folders) {
  std::map<std::string, Game> found;
  std::error_code error;
  for (const auto& folder : folders)
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end; it != end;
         it.increment(error)) {
      const fs::path path = it->path();
      if (path.filename().string().starts_with('.')) {
        it.disable_recursion_pending();
        continue;
      }
      std::string kind = path.extension().string();
      for (char& c : kind) c = char(std::tolower(c));
      if (kind != ".iso" && kind != ".gcm" && kind != ".rvz" && kind != ".wbfs") continue;
      auto info = read_disc_info(path.string());
      if (!info) continue;
      const bool readable = info->native_readable;
      if (!readable)  // the image kept for the native build, if any, tells more
        if (auto other = read_disc_info((data / "Native" / info->id / "disc").string())) info = other;
      const auto known = found.find(info->id);
      if (known == found.end() || (readable && !known->second.native_readable)) found[info->id] = {*info, path, readable};
    }
  return found;
}

static std::string base64(const std::vector<uint32_t>& pixels) {
  static const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const auto* p = reinterpret_cast<const uint8_t*>(pixels.data());
  std::string out;
  for (size_t i = 0; i + 2 < pixels.size() * 4; i += 3) {  // 96 x 32 pixels: a multiple of 3 bytes
    const uint32_t v = p[i] << 16 | p[i + 1] << 8 | p[i + 2];
    for (int shift = 18; shift >= 0; shift -= 6) out += digits[v >> shift & 63];
  }
  return out;
}

// Builds are found in Native/<ID>: "game", the executable, and possibly "disc", an image it can read (register_native.py).
static bool is_native(const std::string& id, const Game& game) {
  const fs::path native = data / "Native" / id;
  return fs::exists(native / "game") && (fs::exists(native / "disc") || game.native_readable);
}

// The one the player showed, or the one the system finds.
static std::string dolphin() {
  const auto chosen = settings.find("dolphin");
  return chosen != settings.end() && fs::exists(chosen->second) ? chosen->second : shell::dolphin();
}

static Saves saves() {
  return {shell::dolphin_data(dolphin()), data.parent_path().parent_path() / "ppcrecomp", data / "Old Saves", data / "Same Saves"};
}

static void send_games() {
  std::string list;
  for (const auto& [id, game] : games) {
    const std::string part = read_file(art(id + "-cover.txt"));
    list += "{id:" + json(id) + ",title:" + json(game.info.title) + ",header:" + json(game.info.header) +
            ",file:" + json(game.disc.stem().string()) + ",wii:" + (game.info.wii ? "true" : "false") +
            ",native:" + (is_native(id, game) ? "true" : "false") + ",banner:" + json(base64(game.info.banner)) +
            ",cover:" + (part.empty() ? "null" : part) + ",logo:" + (fs::exists(art(id + "-logo.png")) ? "true" : "false") + "},";
  }
  send("games:[" + list + "]");
}

static void reload(bool folder_added = false) {
  std::thread([folders = folders, folder_added] {
    auto found = scan(folders);
    shell::on_main([found = std::move(found), folder_added] {
      games = found;
      send_games();
      if (folder_added && games.empty()) send("problem:'No games found there. Mako reads .iso, .gcm, .rvz and .wbfs files.'");
    });
  }).detach();
}

static void add_folder() {
  SDL_ShowOpenFolderDialog(
      [](void*, const char* const* chosen, int) {
        if (!chosen || !*chosen) return;
        shell::on_main([folder = std::string(*chosen)] {
          if (std::find(folders.begin(), folders.end(), folder) == folders.end()) folders.push_back(folder);
          save_settings();
          send_settings();
          reload(true);
        });
      },
      nullptr, nullptr, nullptr, false);
}

#ifdef _WIN32  // where Dolphin is a folder that can be anywhere
static void find_dolphin() {
  static const SDL_DialogFileFilter kind = {"Dolphin", "exe"};
  SDL_ShowOpenFileDialog(
      [](void*, const char* const* chosen, int) {
        if (!chosen || !*chosen) return;
        shell::on_main([file = std::string(*chosen)] {
          settings["dolphin"] = file;
          save_settings();
          send("problem:'Dolphin is ready. Have fun!'");
        });
      },
      nullptr, nullptr, &kind, 1, nullptr, false);
}
#endif

// ---- Controllers, in the order of the players. The page reads them in the menu; behind a game it no longer can, so the way back
// is watched here.

static std::vector<SDL_Gamepad*> pads;
static int joined = -1;  // while the players choose their order: how many have pressed a button

static bool has_nintendo_letters(SDL_Gamepad* pad) {
  return SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_B;
}

// What a controller asks of the menu. Read here and not in the page, so that buttons are the same as in the games.
static std::string held_on(SDL_Gamepad* pad) {
  const auto down = [&](SDL_GamepadButton button) { return SDL_GetGamepadButton(pad, button); };
  const bool letters = has_nintendo_letters(pad);
  if (down(letters ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_SOUTH) || down(SDL_GAMEPAD_BUTTON_START)) return "confirm";
  if (down(letters ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GAMEPAD_BUTTON_EAST)) return "back";
  const float x =
      SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.f + down(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) - down(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
  const float y =
      SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.f + down(SDL_GAMEPAD_BUTTON_DPAD_DOWN) - down(SDL_GAMEPAD_BUTTON_DPAD_UP);
  if (std::max(std::abs(x), std::abs(y)) < 0.55f) return "";
  if (std::abs(x) > std::abs(y)) return x > 0 ? "right" : "left";
  return y > 0 ? "down" : "up";
}

static void send_held() {
  static std::string sent;
  std::string held;
  for (SDL_Gamepad* pad : pads)
    if (held = held_on(pad); !held.empty()) break;
  if (held != sent) send("held:" + json(sent = held));
}

static void send_controllers() {
  std::string list;
  for (SDL_Gamepad* pad : pads) {
    int battery = -1;
    if (SDL_GetGamepadPowerInfo(pad, &battery) <= SDL_POWERSTATE_UNKNOWN) battery = -1;
    list += "{name:" + json(SDL_GetGamepadName(pad) ?: "Controller") + ",battery:" + std::to_string(battery) + "},";
  }
  send("controllers:[" + list + "],joined:" + std::to_string(joined));
}

// Each player presses a button in turn; the first one presses again to leave the others as they are.
static void join(int by) {
  if (by >= joined) {
    std::rotate(pads.begin() + joined, pads.begin() + by, pads.begin() + by + 1);
    ++joined;
  } else if (by == 0) {
    joined = -1;
  }
}

static void number_players() {
  if (joined >= std::min(4, int(pads.size()))) joined = -1;
  for (size_t i = 0; i < pads.size(); ++i) SDL_SetGamepadPlayerIndex(pads[i], int(i));  // the lights on the controller
  send_controllers();
}

static std::vector<Player> players() {
  std::vector<Player> list;
  for (SDL_Gamepad* pad : pads) {
    char guid[33];
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(SDL_GetGamepadID(pad)), guid, sizeof guid);
    const std::string name = SDL_GetGamepadName(pad) ?: "";
    const auto before = std::count_if(pads.begin(), pads.end(), [&](SDL_Gamepad* other) {
      return SDL_GetGamepadID(other) < SDL_GetGamepadID(pad) && name == (SDL_GetGamepadName(other) ?: "");
    });
    list.push_back({name, guid, SDL_GetGamepadSerial(pad) ?: "", SDL_GetGamepadVendor(pad), SDL_GetGamepadProduct(pad), int(before),
                    has_nintendo_letters(pad)});
  }
  return list;
}

// ---- The game that runs: its native build when there is one, Dolphin otherwise.

static SDL_Process* process;
static uint64_t stop_asked, freeze_at;  // 0: not asked
static bool windowed;                   // whatever the settings say
static bool paused, resuming;
static bool curtain, inside;     // inside: it draws in our window
static std::string playing;      // the game's ID
static uint64_t started, shown;  // the game's process, then its window (0: not yet)

static int64_t game_process() { return SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0); }

static fs::path native_ports() { return data.parent_path().parent_path() / "ppcrecomp" / "input.json"; }

static std::vector<std::string> command(const std::string& id, const Game& game) {
  const fs::path native = data / "Native" / id;
  inside = false;
  if (is_native(id, game)) {
    set_native_players(native_ports(), players());
    const fs::path disc = fs::exists(native / "disc") ? fs::canonical(native / "disc") : game.disc;
    return {fs::canonical(native / "game").string(), "--disc", disc.string(), "--render", "--fullscreen"};
  }
  const fs::path engine = data / "Engine" / "Engine.app" / "Contents" / "MacOS" / "Engine";
  inside = !shell::surface().empty() && fs::exists(engine);
  const std::string emulator = inside ? engine.string() : dolphin();
  if (emulator.empty()) return {};
  // The player's own Dolphin, with its saves and settings, but for these, the controllers and the screen.
  std::vector<std::string> words = {emulator};
  if (!inside) words.push_back("-b");
  for (const auto& word : prepare_dolphin(data / "Dolphin", shell::dolphin_data(emulator), players(), shell::screen()))
    words.push_back(word);
  for (const char* setting : {"Dolphin.Display.Fullscreen=True", "Dolphin.Interface.ConfirmStop=False", "Graphics.Settings.ShowFPS=False",
                              "Graphics.Settings.InternalResolution=0",       // as sharp as the screen
                              "Graphics.Settings.BorderlessFullscreen=True",  // on Windows: the HOME menu can come in front
                              "Dolphin.Analytics.PermissionAsked=True"})      // no question before a first game, and nothing sent
    words.insert(words.end(), {"-C", setting});
  words.insert(words.end(), {"-e", game.disc.string()});
  return words;
}

// Before and after each game, so that a save made outside Mako is there too.
static bool share_save(const std::string& id, Saves::Side keep = Saves::Side::None) {
  const auto game = games.find(id);
  return game == games.end() || !is_native(id, game->second) || saves().share(id, game->second.info.wii, keep);
}

static void play(const std::string& id, Saves::Side keep) {
  const auto game = games.find(id);
  if (process || game == games.end()) return;
  const bool wii = game->second.info.wii;
  if (!share_save(id, keep))
    return send("twoSaves:{id:" + json(id) + ",dolphin:" + std::to_string(saves().date(id, wii, Saves::Side::Dolphin)) +
                ",mako:" + std::to_string(saves().date(id, wii, Saves::Side::Ours)) + "}");
  const auto words = command(id, game->second);
  if (words.empty()) return send("needsDolphin:true");
  std::vector<const char*> arguments;
  for (const auto& word : words) arguments.push_back(word.c_str());
  arguments.push_back(nullptr);
  const SDL_PropertiesID how = SDL_CreateProperties();
  SDL_SetPointerProperty(how, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, arguments.data());
  SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, inside ? SDL_PROCESS_STDIO_APP : SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
  const shell::Screen screen = shell::screen();
  const std::string middle = std::to_string(screen.x + screen.width / 2) + "," + std::to_string(screen.y + screen.height / 2);
  SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "PPC_SCREEN", middle.c_str(), true);  // read by our games
  shell::set_fullscreen(true);                                                           // first: the engine draws at the window's size
  SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "MAKO_SURFACE", shell::surface().c_str(), true);
  process = SDL_CreateProcessWithProperties(how);
  SDL_DestroyProperties(how);
  if (!process) return send("problem:" + json(std::string("The game could not start: ") + SDL_GetError()));
  stop_asked = 0;
  paused = false;
  curtain = true;
  started = SDL_GetTicks();
  shown = 0;
  playing = id;
  send("playing:" + json(id) + ",stage:'loading'");
  if (inside) return;
  shell::stand(shell::Layer::Curtain);
  shell::bring_to_front(game_process());
}

// The game leaves the front before it is frozen: a full-screen window that no longer answers could keep the screen.
static void pause() {
  curtain = false;
  paused = true;
  resuming = false;
  freeze_at = SDL_GetTicks() + (inside ? 0 : 400);
  send_held();  // first, so that a button still down does not choose anything
  send("stage:'paused'");
  if (inside) return;
  shell::stand(shell::Layer::Over);
  shell::bring_to_front(0);
}

static void unfreeze() {
  if (process && paused && !freeze_at) shell::freeze(game_process(), false);
  paused = false;
}

static void resume() {
  unfreeze();
  send(inside ? "stage:'inside'" : "stage:'playing'");
  if (inside) return;
  shell::bring_to_front(game_process());
  shell::stand(shell::Layer::Behind);
}

// Asks the game to quit, as closing its window does, so that it finishes writing its save.
static void stop() {
  if (!process || stop_asked) return;
  stop_asked = SDL_GetTicks();
  send("stage:'closing'");
  if (!inside) shell::stand(shell::Layer::Curtain);
  unfreeze();
  shell::ask_to_quit(game_process());
}

// The engine says where its picture is ("surface <number>"), then that the game has drawn ("picture").
static void listen_to_engine() {
  static std::string heard;
  static SDL_Process* speaker;
  if (speaker != process) heard.clear(), speaker = process;
  char some[256];
  for (size_t n; (n = SDL_ReadIO(SDL_GetProcessOutput(process), some, sizeof some));) heard.append(some, n);
  for (size_t end; (end = heard.find('\n')) != std::string::npos; heard.erase(0, end + 1)) {
    const std::string line = heard.substr(0, end);
    if (line.starts_with("surface ")) shell::show_engine(uint32_t(std::strtoul(line.c_str() + 8, nullptr, 10)));
    if (line == "picture" && curtain) curtain = false, send("stage:'inside'");
  }
}

static void lift_curtain() {
#ifdef __APPLE__
  constexpr uint64_t settling = 0;  // macOS shows the window that grows, whatever is above it
#else
  constexpr uint64_t settling = 1000;
#endif
  const uint64_t now = SDL_GetTicks();
  if (!shown && shell::fills_screen(game_process())) shown = now;
  if (!(shown && now - shown >= settling) && now - started < 15'000) return;
  curtain = false;
  shell::stand(shell::Layer::Behind);
  send("stage:'playing'");
}

static void watch_game() {
  int code = 0;
  if (stop_asked && SDL_GetTicks() - stop_asked > 10'000) SDL_KillProcess(process, true);
  if (!SDL_WaitProcess(process, false, &code)) return;
  SDL_DestroyProcess(process);
  process = nullptr;
  paused = curtain = false;
  if (inside) shell::show_engine(0);
  share_save(playing);
  set_native_players(native_ports(), {});  // a game started without the launcher takes any controller
  send(code && !stop_asked ? "playing:null,crashed:true" : "playing:null");
  shell::stand(shell::Layer::Normal);
  shell::set_fullscreen(!windowed && settings["fullscreen"] != "Off");
  shell::bring_to_front(0);
}

static bool asks_for_menu(SDL_Gamepad* pad) {
  const auto down = [&](SDL_GamepadButton button) { return SDL_GetGamepadButton(pad, button); };
  return down(SDL_GAMEPAD_BUTTON_GUIDE) ||  // PS, Xbox or HOME, when the system leaves it to us
         (down(SDL_GAMEPAD_BUTTON_START) &&
          (down(SDL_GAMEPAD_BUTTON_BACK) || (down(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) && down(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))));
}

static double tick() {
  for (SDL_Event event; SDL_PollEvent(&event);) {
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
      if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) pads.push_back(pad);
    } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
      std::erase_if(pads, [&](SDL_Gamepad* pad) {
        const bool gone = SDL_GetGamepadID(pad) == event.gdevice.which;
        if (gone) SDL_CloseGamepad(pad);
        return gone;
      });
      if (joined > 0) joined = 0;  // whoever left may have been counted
    } else {
      if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN || process) continue;
      int by = int(std::find_if(pads.begin(), pads.end(), [&](SDL_Gamepad* pad) { return SDL_GetGamepadID(pad) == event.gbutton.which; }) -
                   pads.begin());
      if (by == int(pads.size())) continue;
      if (joined < 0) {
        send("pressed:" + std::to_string(by));
        continue;
      }
      join(by);
    }
    number_players();
  }
  static uint64_t asked_since;
  const uint64_t now = SDL_GetTicks();
  const bool asked = std::any_of(pads.begin(), pads.end(), asks_for_menu);
  if (!process || paused || !asked) asked_since = now;
  if (!process) {
    send_held();
    return 1 / 60.;
  }
  if (now - asked_since >= 1000) pause();
  if (paused) {
    if (freeze_at && now >= freeze_at) shell::freeze(game_process(), true), freeze_at = 0;
    send_held();
    // once the button that chose it is up: the game would take it for its own
    if (resuming && !asked && std::all_of(pads.begin(), pads.end(), [](SDL_Gamepad* pad) { return held_on(pad).empty(); })) resume();
  }
  if (inside)
    listen_to_engine();
  else if (curtain)
    lift_curtain();
  watch_game();
  return paused ? 1 / 60. : 0.1;
}

// ----

static void on_message(const std::string& message) {
  const size_t space = message.find(' ');
  const std::string word = message.substr(0, space), rest = space == std::string::npos ? "" : message.substr(space + 1);
  const size_t second = rest.find(' ');
  const std::string first = rest.substr(0, second), last = second == std::string::npos ? "" : rest.substr(second + 1);
  if (word == "ready") {
    send_settings();
    number_players();
    reload();
  } else if (word == "controllers")
    send_controllers();
  else if (word == "order") {
    SDL_PumpEvents();
    SDL_FlushEvent(SDL_EVENT_GAMEPAD_BUTTON_DOWN);  // the press that asked for it is not player 1's
    joined = rest == "start" ? 0 : -1;
    number_players();
  } else if (word == "reload")
    reload();
  else if (word == "add-folder")
    add_folder();
  else if (word == "forget-pictures") {
    std::error_code error;
    fs::remove_all(data / "Art", error);
    reload();
  } else if (word == "save-picture" && first.find('/') == std::string::npos)
    save_picture(first, last);
  else if (word == "set") {
    settings[first] = last;
    save_settings();
    if (first == "fullscreen") shell::set_fullscreen(last == "On");
  } else if (word == "play")
    play(first, last == "dolphin" ? Saves::Side::Dolphin : last == "mako" ? Saves::Side::Ours : Saves::Side::None);
  else if (word == "get-dolphin")
    SDL_OpenURL("https://dolphin-emu.org/download/");
#ifdef _WIN32
  else if (word == "find-dolphin")
    find_dolphin();
#endif
  else if (word == "resume" && process)
    paused ? void(resuming = true) : resume();
  else if (word == "pause" && process && inside && !paused)
    pause();
  else if (word == "stop")
    stop();
  else if (word == "quit")
    shell::quit();
}

static fs::path file_of(const std::string& address) {
  if (address.find("..") != std::string::npos) return {};
  return address.starts_with("/art/") ? art(address.substr(5)) : resources / "web" / address.substr(std::min<size_t>(1, address.size()));
}

int main(int count, char** arguments) {
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");  // the way back works with the game in front
  SDL_Init(SDL_INIT_GAMEPAD);
  curl_global_init(CURL_GLOBAL_DEFAULT);
  char* folder = SDL_GetPrefPath(nullptr, "Mako");
  data = folder;
  SDL_free(folder);
  resources = SDL_GetBasePath();
  load_settings();
  set_native_players(native_ports(), {});                            // in case the launcher was closed during a game
  windowed = count > 1 && !std::strcmp(arguments[1], "--windowed");  // to work on it
  settings.try_emplace("fullscreen", "On");
  std::atexit(unfreeze);  // never leave a frozen game behind
  shell::run({file_of, on_message, tick}, !windowed && settings["fullscreen"] != "Off");
}
