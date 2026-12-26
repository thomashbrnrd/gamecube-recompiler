#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>
#include <windows.h>
#include <winioctl.h>
#include <wrl.h>

#include <algorithm>
#include <cstring>

#include "shell.hpp"
#include "text.h"
// after windows.h
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

namespace fs = std::filesystem;
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

static const std::wstring kHome = L"https://mako.localhost/";  // answered here, never asked to the network
constexpr UINT kWork = WM_APP;
constexpr UINT_PTR kFade = 2;      // a timer; 1 is the page's tick
static std::string behind_a_game;  // a picture of the screen, a .bmp

static shell::Page page;
static HWND window;
static ComPtr<ICoreWebView2Environment> environment;
static ComPtr<ICoreWebView2Controller> controller;
static ComPtr<ICoreWebView2> web;

// The manifest makes UTF-8 the narrow encoding of the whole app, the system's functions and std::filesystem included.
static std::wstring wide(const std::string& s) {
  std::wstring out(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()));
  return out;
}

static std::string narrow(const std::wstring& s) {
  std::string out(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr), 0);
  WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()), nullptr, nullptr);
  return out;
}

static fs::path folder(const KNOWNFOLDERID& which) {
  PWSTR path = nullptr;
  SHGetKnownFolderPath(which, 0, nullptr, &path);
  const fs::path found = path ? path : L"";
  CoTaskMemFree(path);
  return found;
}

// ---- The page

static void answer(ICoreWebView2WebResourceRequestedEventArgs* asked) {
  ComPtr<ICoreWebView2WebResourceRequest> request;
  PWSTR uri = nullptr;
  asked->get_Request(&request);
  request->get_Uri(&uri);
  const std::wstring address = uri;
  CoTaskMemFree(uri);
  const fs::path file = page.file(narrow(address.substr(kHome.size() - 1, address.find_first_of(L"?#") - (kHome.size() - 1))));
  const bool picture = address.starts_with(kHome + L"behind.bmp"), found = picture || (!file.empty() && fs::is_regular_file(file));
  const std::string content = picture ? behind_a_game : found ? read_file(file) : "", kind = file.extension().string();
  const wchar_t* type = kind == ".html"  ? L"text/html; charset=utf-8"
                        : kind == ".css" ? L"text/css"
                        : kind == ".js"  ? L"text/javascript"
                                         : L"image/png";
  ComPtr<IStream> stream;
  stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(content.data()), UINT(content.size())));
  ComPtr<ICoreWebView2WebResourceResponse> response;
  environment->CreateWebResourceResponse(stream.Get(), found ? 200 : 404, found ? L"OK" : L"Not Found",
                                         (std::wstring(L"Cache-Control: no-store\r\nContent-Type: ") + type).c_str(), &response);
  asked->put_Response(response.Get());
}

// ---- Above a game. The page cannot be seen through here: the HOME menu gets a picture of the screen instead.

static shell::Layer layer;
static int seen = 255;  // from 0 to 255

static void take_picture() {
  const shell::Screen on = shell::screen();
  MONITORINFO monitor = {sizeof monitor};
  GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
  const RECT r = monitor.rcMonitor;
  const int width = std::min(int(r.right - r.left), 1920), height = width * on.height / on.width;
  const HDC from = GetDC(nullptr), to = CreateCompatibleDC(from);
  const HBITMAP picture = CreateCompatibleBitmap(from, width, height);
  const HGDIOBJ old = SelectObject(to, picture);
  SetStretchBltMode(to, HALFTONE);
  StretchBlt(to, 0, 0, width, height, from, r.left, r.top, r.right - r.left, r.bottom - r.top, SRCCOPY);
  SelectObject(to, old);
  BITMAPINFOHEADER about = {sizeof about, width, height, 1, 32, BI_RGB};
  const DWORD size = DWORD(width) * height * 4, start = sizeof(BITMAPFILEHEADER) + sizeof about;
  const BITMAPFILEHEADER header = {0x4d42, start + size, 0, 0, start};
  behind_a_game.assign(start + size, '\0');
  std::memcpy(behind_a_game.data(), &header, sizeof header);
  std::memcpy(behind_a_game.data() + sizeof header, &about, sizeof about);
  GetDIBits(from, picture, 0, height, behind_a_game.data() + start, reinterpret_cast<BITMAPINFO*>(&about), DIB_RGB_COLORS);
  DeleteObject(picture);
  DeleteDC(to);
  ReleaseDC(nullptr, from);
}

static void show_at(int opacity) {
  seen = opacity;
  const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
  SetWindowLongPtrW(window, GWL_EXSTYLE, opacity < 255 ? style | WS_EX_LAYERED : style & ~WS_EX_LAYERED);
  if (opacity < 255) SetLayeredWindowAttributes(window, 0, BYTE(opacity), LWA_ALPHA);
}

static void stand_above(bool above) {
  SetWindowPos(window, above ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void fade() {  // a step of it
  const bool out = layer == shell::Layer::Behind;
  show_at(std::clamp(seen + (out ? -20 : 20), 1, 255));
  if (seen > 1 && seen < 255) return;
  KillTimer(window, kFade);
  if (!out) return;
  stand_above(false);
  if (const HWND game = GetForegroundWindow(); game != window)
    SetWindowPos(window, game, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);  // under it
  show_at(255);
}

void shell::stand(Layer wanted) {
  layer = wanted;
  KillTimer(window, kFade);
  if (layer == Layer::Over) {
    take_picture();
    show_at(1);
    // the page answers "seen" once it has the picture
    script(
        "{ const i = new Image(); i.src = 'behind.bmp?' + Date.now(); i.decode().finally(() => { "
        "document.body.style.background = `url(${i.src}) center / 100% 100%`; chrome.webview.postMessage('seen'); }); }");
  } else if (layer == Layer::Behind) {
    SetTimer(window, kFade, 15, nullptr);
  } else {
    show_at(255);
  }
  if (layer != Layer::Behind) stand_above(layer != Layer::Normal);
}

static void fill_window() {
  RECT inside;
  GetClientRect(window, &inside);
  if (controller) controller->put_Bounds(inside);
}

static HRESULT open_page(HRESULT, ICoreWebView2Controller* made) {
  if (!made) return E_FAIL;
  controller = made;
  controller->get_CoreWebView2(&web);
  ComPtr<ICoreWebView2Settings> settings;
  web->get_Settings(&settings);
  settings->put_AreDefaultContextMenusEnabled(FALSE);
  settings->put_IsStatusBarEnabled(FALSE);
  settings->put_IsZoomControlEnabled(FALSE);
  ComPtr<ICoreWebView2Settings3> more;
  if (SUCCEEDED(settings.As(&more))) more->put_AreBrowserAcceleratorKeysEnabled(FALSE);  // F5 would forget the game that runs
  web->add_WebMessageReceived(
      Callback<ICoreWebView2WebMessageReceivedEventHandler>([](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) {
        PWSTR text = nullptr;
        const std::string said = SUCCEEDED(e->TryGetWebMessageAsString(&text)) ? narrow(text) : "";
        if (said != "seen")
          page.message(said);
        else if (layer == shell::Layer::Over)
          SetTimer(window, kFade, 15, nullptr);
        CoTaskMemFree(text);
        return S_OK;
      }).Get(),
      nullptr);
  web->AddWebResourceRequestedFilter((kHome + L"*").c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
  web->add_WebResourceRequested(
      Callback<ICoreWebView2WebResourceRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* e) {
        answer(e);
        return S_OK;
      }).Get(),
      nullptr);
  fill_window();
  web->Navigate((kHome + L"index.html").c_str());
  controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
  return S_OK;
}

static HRESULT open_browser(HRESULT, ICoreWebView2Environment* made) {
  environment = made;
  return made ? made->CreateCoreWebView2Controller(window,
                                                   Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(open_page).Get())
              : E_FAIL;
}

// ---- The window

static LRESULT CALLBACK on_event(HWND w, UINT event, WPARAM a, LPARAM b) {
  switch (event) {
    case WM_SIZE:
      fill_window();
      return 0;
    case WM_ACTIVATEAPP:  // the HOME menu must not stay above the app that the player goes to
      if (layer == shell::Layer::Over) stand_above(a);
      return 0;
    case WM_SETFOCUS:  // the page reads the controllers only when it has the focus
      if (controller) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
      return 0;
    case WM_TIMER:
      if (a == kFade) return fade(), 0;
      SetTimer(w, 1, UINT(page.tick() * 1000), nullptr);
      return 0;
    case kWork: {
      const std::unique_ptr<std::function<void()>> work(reinterpret_cast<std::function<void()>*>(b));
      (*work)();
      return 0;
    }
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(w, event, a, b);
}

void shell::run(const Page& the_page, bool fullscreen) {
  page = the_page;
  CreateMutexW(nullptr, FALSE, L"MakoLauncher");  // held until the process ends
  if (GetLastError() == ERROR_ALREADY_EXISTS) {   // opened twice: show the first one, or both would follow the controller
    if (const HWND first = FindWindowW(L"Mako", L"Mako")) {
      if (IsIconic(first)) ShowWindow(first, SW_RESTORE);
      SetForegroundWindow(first);
    }
    return;
  }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  WNDCLASSW kind = {};
  kind.lpfnWndProc = on_event;
  kind.hInstance = GetModuleHandleW(nullptr);
  kind.hIcon = LoadIconW(kind.hInstance, MAKEINTRESOURCEW(1));
  kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  kind.hbrBackground = HBRUSH(COLOR_WINDOW + 1);
  kind.lpszClassName = L"Mako";
  RegisterClassW(&kind);
  const int scale = int(GetDpiForSystem());
  window = CreateWindowW(L"Mako", L"Mako", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280 * scale / 96, 800 * scale / 96, nullptr,
                         nullptr, kind.hInstance, nullptr);
  if (fullscreen) set_fullscreen(true);
  ShowWindow(window, SW_SHOW);

  const auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
  options->put_AdditionalBrowserArguments(L"--autoplay-policy=no-user-gesture-required");  // the music does not wait for a click
  const std::wstring cache = (folder(FOLDERID_LocalAppData) / "Mako").wstring();
  if (FAILED(CreateCoreWebView2EnvironmentWithOptions(
          nullptr, cache.c_str(), options.Get(),
          Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(open_browser).Get()))) {
    MessageBoxW(window, L"Mako needs WebView2, a free part of Windows. Its download page will open: choose the Evergreen Bootstrapper.",
                L"Mako", MB_OK);
    ShellExecuteW(nullptr, L"open", L"https://developer.microsoft.com/microsoft-edge/webview2/", nullptr, nullptr, SW_SHOW);
    return;
  }
  SetTimer(window, 1, 1, nullptr);
  for (MSG message; GetMessageW(&message, nullptr, 0, 0) > 0;) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
}

void shell::quit() { PostMessageW(window, WM_CLOSE, 0, 0); }

void shell::script(const std::string& code) {
  if (web) web->ExecuteScript(wide(code).c_str(), nullptr);
}

void shell::on_main(std::function<void()> work) { PostMessageW(window, kWork, 0, LPARAM(new std::function<void()>(std::move(work)))); }

void shell::set_fullscreen(bool on) {
  static WINDOWPLACEMENT before = {sizeof before};
  const bool is = !(GetWindowLongW(window, GWL_STYLE) & WS_CAPTION);
  if (is == on) return;
  if (on) {
    GetWindowPlacement(window, &before);
    MONITORINFO monitor = {sizeof monitor};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT r = monitor.rcMonitor;
    SetWindowLongW(window, GWL_STYLE, WS_POPUP | (GetWindowLongW(window, GWL_STYLE) & WS_VISIBLE));
    SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
  } else {
    SetWindowLongW(window, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    SetWindowPlacement(window, &before);
    SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  }
}

shell::Screen shell::screen() {
  struct Search {
    HMONITOR ours;
    int count, index;
  } search = {MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), 0, 0};
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR monitor, HDC, LPRECT, LPARAM to) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(to);
        if (monitor == search.ours) search.index = search.count;
        return ++search.count;
      },
      LPARAM(&search));
  MONITORINFO monitor = {sizeof monitor};
  GetMonitorInfoW(search.ours, &monitor);
  const RECT r = monitor.rcMonitor;
  const int scale = int(GetDpiForWindow(window));  // Qt keeps a screen's corner as it is, and counts its size in points
  return {search.index, int(r.left), int(r.top), int(r.right - r.left) * 96 / scale, int(r.bottom - r.top) * 96 / scale};
}

// ---- The games

// The largest of its windows on the screen.
static HWND window_of(int64_t process) {
  struct Search {
    DWORD process;
    HWND best;
    int64_t area;
  } search = {DWORD(process), nullptr, -1};
  EnumWindows(
      [](HWND w, LPARAM to) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(to);
        DWORD owner = 0;
        GetWindowThreadProcessId(w, &owner);
        RECT r;
        if (owner != search.process || !IsWindowVisible(w) || !GetWindowRect(w, &r)) return TRUE;
        const int64_t area = int64_t(r.right - r.left) * (r.bottom - r.top);
        if (area > search.area) search.area = area, search.best = w;
        return TRUE;
      },
      LPARAM(&search));
  return search.best;
}

void shell::bring_to_front(int64_t process) {
  if (process) AllowSetForegroundWindow(DWORD(process));
  const HWND wanted = process ? window_of(process) : window;
  if (!wanted) return;  // a game that starts comes to the front by itself
  INPUT nothing = {INPUT_MOUSE};
  SendInput(1, &nothing, sizeof nothing);  // Windows only lets the app of the last input choose who is in front
  if (IsIconic(wanted)) ShowWindow(wanted, SW_RESTORE);
  SetForegroundWindow(wanted);
}

std::string shell::surface() { return ""; }
void shell::show_engine(uint32_t) {}

bool shell::fills_screen(int64_t process) {
  RECT r;
  const HWND game = window_of(process);
  if (!game || !GetWindowRect(game, &r)) return false;
  MONITORINFO monitor = {sizeof monitor};
  GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &monitor);
  const RECT all = monitor.rcMonitor;
  return r.left <= all.left && r.top <= all.top && r.right >= all.right && r.bottom >= all.bottom;
}

void shell::freeze(int64_t process, bool frozen) {
  const HANDLE handle = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, DWORD(process));
  if (!handle) return;
  // not in the SDK, but the same since Windows XP
  const auto change = reinterpret_cast<LONG(NTAPI*)(HANDLE)>(
      GetProcAddress(GetModuleHandleW(L"ntdll.dll"), frozen ? "NtSuspendProcess" : "NtResumeProcess"));
  if (change) change(handle);
  CloseHandle(handle);
}

// Only one of its windows: a second request would make Dolphin stop a game that is still putting its things away.
void shell::ask_to_quit(int64_t process) {
  if (const HWND w = window_of(process)) PostMessageW(w, WM_CLOSE, 0, 0);
}

// Dolphin comes as a folder that people put anywhere: the newest one in the usual places.
std::string shell::dolphin() {
  fs::path best;
  fs::file_time_type newest;
  std::error_code error;
  const auto look_in = [&](const auto& self, const fs::path& place, int depth) -> void {
    const fs::path exe = place / "Dolphin.exe";
    if (const auto time = fs::last_write_time(exe, error); !error && (best.empty() || time > newest)) best = exe, newest = time;
    if (depth)
      for (fs::directory_iterator it(place, fs::directory_options::skip_permission_denied, error), end; !error && it != end;
           it.increment(error))
        if (std::error_code no; it->is_directory(no)) self(self, it->path(), depth - 1);
  };
  for (const fs::path& root : {folder(FOLDERID_ProgramFiles), folder(FOLDERID_LocalAppData) / "Programs", folder(FOLDERID_Downloads),
                               folder(FOLDERID_Desktop), folder(FOLDERID_Documents), folder(FOLDERID_Profile), fs::path("C:\\")})
    for (fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; !error && it != end;
         it.increment(error)) {
      std::string name = it->path().filename().string();
      std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (std::error_code no; name.find("dolphin") != std::string::npos && it->is_directory(no)) look_in(look_in, it->path(), 2);
    }
  return best.string();
}

// In the order Dolphin itself follows.
fs::path shell::dolphin_data(const std::string& dolphin) {
  const wchar_t* key = L"Software\\Dolphin Emulator";
  const fs::path beside = fs::path(dolphin).parent_path();
  DWORD local = 0, size = sizeof local;
  RegGetValueW(HKEY_CURRENT_USER, key, L"LocalUserConfig", RRF_RT_ANY, nullptr, &local, &size);
  if (local || fs::exists(beside / "portable.txt")) return beside / "User";
  wchar_t chosen[1024];
  size = sizeof chosen;
  if (!RegGetValueW(HKEY_CURRENT_USER, key, L"UserConfigPath", RRF_RT_REG_SZ, nullptr, chosen, &size)) return chosen;
  const fs::path old = folder(FOLDERID_Documents) / "Dolphin Emulator";
  return fs::exists(old) ? old : folder(FOLDERID_RoamingAppData) / "Dolphin Emulator";
}

// A junction: unlike a symbolic link, it asks for no special right.
void shell::link_folder(const fs::path& target, const fs::path& link) {
  std::error_code error;
  if (fs::exists(link, error) || !fs::create_directory(link, error)) return;
  const std::wstring shown = fs::absolute(target).make_preferred().wstring(), real = L"\\??\\" + shown;
  struct {
    DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
    WORD size = 0, reserved = 0, real_at = 0, real_size = 0, shown_at = 0, shown_size = 0;
    wchar_t names[4096];
  } data;
  if (real.size() + shown.size() + 2 > std::size(data.names)) return;
  data.real_size = WORD(real.size() * 2);
  data.shown_at = data.real_size + 2;
  data.shown_size = WORD(shown.size() * 2);
  data.size = 8 + data.shown_at + data.shown_size + 2;
  std::copy_n(real.c_str(), real.size() + 1, data.names);
  std::copy_n(shown.c_str(), shown.size() + 1, data.names + real.size() + 1);
  const HANDLE handle = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  DWORD written = 0;
  const bool made = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &data, 8 + data.size, nullptr, 0, &written, nullptr);
  CloseHandle(handle);
  if (!made) fs::remove(link, error);
}

std::vector<shell::Box> shell::writing(const fs::path&, Box) { return {}; }
