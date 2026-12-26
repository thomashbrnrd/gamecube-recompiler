// What differs from one system to another: the window with the web page in it, and a few services. shell_mac.mm for macOS,
// shell_win.cpp for Windows.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace shell {

struct Page {
  std::function<std::filesystem::path(const std::string&)> file;  // of an address of the page; empty: none
  std::function<void(const std::string&)> message;                // sent by the page
  std::function<double()> tick;                                   // returns the seconds until the next one
};

struct Box {
  double x, y, width, height;
};  // from 0 to 1, y down

struct Screen {
  int index;                // among the system's
  int x, y, width, height;  // among all screens; y down, from the top of the first one
};

enum class Layer {
  Normal,   // a window as any other
  Curtain,  // hides a game that opens or closes, and leaves it the keyboard
  Over,     // the HOME menu: fades in, with the game seen through the page
  Behind,   // fades out, and leaves the screen to the game
};

void run(const Page& page, bool fullscreen);  // until the player quits
void quit();
void script(const std::string& code);      // runs it in the page
void on_main(std::function<void()> work);  // the only one to call from another thread
void set_fullscreen(bool on);
Screen screen();                       // the one the launcher is on
void bring_to_front(int64_t process);  // 0: the launcher
void stand(Layer layer);
std::string surface();               // for an engine that draws in our window: its size, given as MAKO_SURFACE; empty: not here
void show_engine(uint32_t picture);  // under the page; 0: none
bool fills_screen(int64_t process);  // has a window as large as the launcher's screen
void freeze(int64_t process, bool frozen);
void ask_to_quit(int64_t process);                               // as closing its window does
std::string dolphin();                                           // its executable; empty if it is not installed
std::filesystem::path dolphin_data(const std::string& dolphin);  // the folder with its saves and settings
void link_folder(const std::filesystem::path& target, const std::filesystem::path& link);
std::vector<Box> writing(const std::filesystem::path& cover, Box part);  // where letters are; none if the system cannot tell

}  // namespace shell
