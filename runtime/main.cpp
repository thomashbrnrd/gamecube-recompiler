// Boots a DOL either in the reference interpreter or as recompiled code (ppcrun_native).
// Both log hardware accesses and a state digest in the same format, so their outputs can be diffed.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "analysis.hpp"
#include "dol.hpp"
#include "interp.hpp"
#include "ppc_runtime.h"
#include "ppc_sem.h"
#include "control.hpp"
#include "runtime.hpp"
#include "tape.hpp"
#ifdef PPC_RENDER
#include "banner.hpp"
#include "render.hpp"
#endif
#ifdef PPC_MENU
#include "menu.hpp"
#endif

#ifdef PPC_NATIVE
extern "C" const PPCFuncEntry ppc_gen_functions[];
extern "C" const size_t ppc_gen_function_count;
extern "C" const PPCWaitLoop ppc_gen_wait_loops[];
extern "C" const size_t ppc_gen_wait_loop_count;
extern "C" const uint32_t ppc_gen_entry;
#include "loaded_code.hpp"
#endif

namespace {

struct Run {
  uint64_t mmio_accesses = 0;
  uint64_t max_mmio = 200;
  uint64_t interpreted = 0;
  uint64_t max_instr = UINT64_MAX;  // interpreter only
  uint64_t dump_at = UINT64_MAX;    // hardware access at which to print every register
  bool quiet = false;               // no hardware access log, no limit (playing)
  const char* dump_ram = nullptr;   // file that receives MEM1 when the run stops (tools/os_threads.py reads it)
  std::unique_ptr<Hardware> hw;
  ppc::WaitLoops wait_loops;
  struct Step {
    uint32_t pc, r1, lr;
  };
  std::vector<Step> tail;  // last instructions (interpreter, PPC_TRACE_TAIL)
};

Run g_run;

uint64_t ppc_f64_bits_host(double d) {
  uint64_t u;
  std::memcpy(&u, &d, 8);
  return u;
}

uint64_t fnv(uint64_t h, const void* data, size_t n) {
  const auto* p = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}

// pc is left out: recompiled code only keeps it up to date where an exception can occur.
uint64_t register_digest(const PPCState* s) {
  uint64_t h = 0xCBF29CE484222325ull;
  h = fnv(h, s->gpr, sizeof s->gpr);
  h = fnv(h, s->ps, sizeof s->ps);
  const uint32_t regs[] = {ppc_cr(s), s->lr, s->ctr, s->xer_so, s->xer_ov, s->xer_ca, s->xer_bc, ppc_fpscr(s), s->msr};
  return fnv(h, regs, sizeof regs);
}

#ifdef PPC_NATIVE
extern "C" void native_print_tail();  // runtime/native.cpp
#endif

[[noreturn]] void finish(PPCState* s, const char* why) {
  uint64_t h = fnv(register_digest(s), s->spr, sizeof s->spr);
  h = fnv(h, s->ram, PPC_RAM_SIZE);
  if (g_run.hw->ios()) h = fnv(h, s->ram + PPC_MEM2, PPC_MEM2_SIZE);
  std::printf("stop: %s\nstate digest %016llX\n", why, (unsigned long long)h);
  if (g_run.dump_ram)
    if (std::FILE* f = std::fopen(g_run.dump_ram, "wb")) {
      std::fwrite(s->ram, 1, PPC_RAM_SIZE, f);
      std::fclose(f);
    }
  {  // where the game was: interpreted or not, a stop (limit, trap) says it
    std::fprintf(stderr, "%llu instructions interpreted, pc=%08X lr=%08X ctr=%08X\n",
                 (unsigned long long)g_run.interpreted, s->pc, s->lr, s->ctr);
    for (int i = 0; i < 32; ++i) std::fprintf(stderr, "r%-2d %08X%s", i, s->gpr[i], i % 8 == 7 ? "\n" : "  ");
    for (size_t i = 0; i < g_run.tail.size(); ++i) {
      const auto& t = g_run.tail[(g_run.interpreted + i) % g_run.tail.size()];
      if (t.pc) std::fprintf(stderr, "  pc %08X  r1 %08X  lr %08X\n", t.pc, t.r1, t.lr);
    }
#ifdef PPC_NATIVE
    native_print_tail();
#endif
    std::fprintf(stderr, "guest stack:");
    // EABI frames: back chain at 0(r1), saved LR at 4 of the caller's frame.
    for (uint32_t sp = s->gpr[1], i = 0; sp && ppc_ram_ptr(s, sp, 4) && i < 16; sp = ppc_read32(s, sp), ++i)
      std::fprintf(stderr, " %08X", ppc_read32(s, ppc_read32(s, sp) + 4));
    std::fprintf(stderr, "\n");
  }
  std::fflush(stdout);
  std::exit(0);
}

void dump_registers(const PPCState* s) {
  for (int i = 0; i < 32; ++i) std::printf("r%-2d %08X%s", i, s->gpr[i], i % 8 == 7 ? "\n" : "  ");
  for (int i = 0; i < 32; ++i)
    std::printf("f%-2d %016llX %016llX\n", i, (unsigned long long)ppc_f64_bits_host(s->ps[i][0]),
                (unsigned long long)ppc_f64_bits_host(s->ps[i][1]));
  std::printf("cr %08X lr %08X ctr %08X xer %u%u%u/%u fpscr %08X msr %08X\n", ppc_cr(s), s->lr, s->ctr, s->xer_so, s->xer_ov,
              s->xer_ca, s->xer_bc, ppc_fpscr(s), s->msr);
}

void log_mmio(char kind, uint32_t addr, uint32_t value, int size) {
  if (g_run.quiet) return;
  std::printf("%6llu %c%-2d %08X = %08X  t %llu\n", (unsigned long long)g_run.mmio_accesses, kind, size * 8, addr, value,
              (unsigned long long)g_run.hw->now());
  ++g_run.mmio_accesses;
}

}  // namespace

// Recompiled code only writes the guest registers back at calls and safe points: they are looked at here, once the
// access count is reached, never during a hardware access.
void check_limits(PPCState* s) {
  if (g_run.quiet) return;
  if (g_run.mmio_accesses > g_run.dump_at) {
    dump_registers(s);
    g_run.dump_at = UINT64_MAX;
  }
  if (g_run.mmio_accesses >= g_run.max_mmio) finish(s, "hardware access limit");
}

namespace {

uint32_t host_mmio_read(PPCState*, uint32_t addr, int size) {
  const uint32_t value = g_run.hw->read(addr, size);
  log_mmio('R', addr, value, size);
  return value;
}

void host_mmio_write(PPCState*, uint32_t addr, uint32_t value, int size) {
  log_mmio('W', addr, value, size);
  g_run.hw->write(addr, value, size);
}


void host_trap(PPCState* s) {
  char why[64];
  std::snprintf(why, sizeof why, "trap or invalid instruction at %08X", s->pc);
  finish(s, why);
}

uint64_t host_timebase(PPCState*) { return g_run.hw->read_timebase(); }

uint32_t host_spr_read(PPCState*, uint32_t) { return g_run.hw->decrementer(); }

// Locked cache DMA (Gekko user manual): DMA_U holds the memory address and the length's high bits, DMA_L the
// locked cache address, direction (load into the cache), length's low bits and the trigger. Done at once.
void locked_cache_dma(PPCState* s) {
  const uint32_t u = s->spr[PPC_SPR_DMAU], l = s->spr[PPC_SPR_DMAL];
  if (!(l & 2)) return;
  uint32_t lines = ((u & 0x1F) << 2) | ((l >> 2) & 3);
  if (!lines) lines = 128;
  const uint32_t mem = u & 0x1FFFFFE0, cache = (l & 0xFFFFFFE0) - PPC_L2C_BASE, size = lines * 32;
  if (ppc_is_ram(mem, size) && cache + size <= PPC_L2C_SIZE) {
    if (l & 0x10) std::memcpy(s->l2c + cache, s->ram + mem, size);
    else std::memcpy(s->ram + mem, s->l2c + cache, size);
  }
  s->spr[PPC_SPR_DMAL] = l & ~2u;  // trigger bit clears when the transfer is done
}

void host_spr_written(PPCState* s, uint32_t spr) {
  if (spr == PPC_SPR_DEC) g_run.hw->set_decrementer(s->spr[PPC_SPR_DEC]);
  if (spr == PPC_SPR_DMAL) locked_cache_dma(s);
  if (spr == PPC_SPR_SRR0) g_run.hw->context_loaded();  // only OSLoadContext writes it
  if (spr == PPC_SPR_WPAR) g_run.hw->pipe()->len = 0;  // drops the bytes short of a burst
}

// Interpreter only: takes a pending exception before the instruction at s->pc.
void take_exception(PPCState* s, Wait wait) {
  check_limits(s);
  if (const uint32_t vector = g_run.hw->pending_exception(s, wait)) {
    log_exception(s, vector, s->pc);
    ppc_exception(s, vector, s->pc);
    s->pc = s->npc;
  }
}

void put32(uint8_t* ram, uint32_t off, uint32_t v) {
  for (int i = 0; i < 4; ++i) ram[off + i] = uint8_t(v >> (24 - 8 * i));
}

// Low-memory globals the apploader leaves for the game (YAGCD, "Dolphin OS globals").
void boot_globals(uint8_t* ram) {
  put32(ram, 0x1C, 0xC2339F3D);  // GameCube disc magic
  put32(ram, 0x20, 0x0D15EA5E);  // booted from disc
  put32(ram, 0x24, 1);
  put32(ram, 0x28, PPC_RAM_SIZE);
  put32(ram, 0x2C, 3);  // retail console
  put32(ram, 0xF0, PPC_RAM_SIZE);
  put32(ram, 0xF8, 162000000);  // bus clock
  put32(ram, 0xFC, 486000000);  // CPU clock
}

// The same on Wii (wiibrew.org, "Memory map"): sizes and limits of both memories, clocks, the IOS that runs, which has
// to be the one the game asks for.
void boot_globals_wii(uint8_t* ram, const Ios& ios, bool pal) {
  put32(ram, 0x18, 0x5D1C9EA3);  // Wii disc magic
  put32(ram, 0x1C, 0);
  put32(ram, 0x2C, 0x23);
  put32(ram, 0xF8, 243000000);
  put32(ram, 0xFC, 729000000);
  // What IOS leaves to the game, then its own buffers: later ones are smaller (IOS 21 against 36 and 55, seen in Dolphin).
  const uint32_t mem2_end = ios.version() >> 16 < 28 ? 0x933E0000 : 0x935E0000, ipc_end = mem2_end + 0x20000;
  for (auto [at, value] : std::initializer_list<std::pair<uint32_t, uint32_t>>{
           {0x3100, PPC_RAM_SIZE}, {0x3104, PPC_RAM_SIZE}, {0x3108, 0x81800000}, {0x3110, 0x81800000},
           {0x3118, PPC_MEM2_SIZE}, {0x311C, PPC_MEM2_SIZE}, {0x3120, ipc_end}, {0x3124, 0x90000800},
           {0x3128, mem2_end}, {0x3130, mem2_end}, {0x3134, ipc_end}, {0x3138, 0x11},
           {0x3140, ios.version()}, {0x3144, 0x00030110}, {0x3148, 0x93600000}, {0x314C, 0x93620000}, {0x3158, 0xFF16},
           {0x3180, uint32_t(ram[0]) << 24 | uint32_t(ram[1]) << 16 | uint32_t(ram[2]) << 8 | ram[3]},
           {0x3184, 0x80000000}, {0x3188, ios.version()}})
    put32(ram, at, value);
  const auto region = console_region(pal);
  std::copy(region.begin(), region.end(), ram + 0x3800);
}

// What the apploader loads from the disc: its ID (first 32 bytes of the header) at 0x80000000, and the file
// system table at the top of MEM1, below which the OS arena ends.
bool boot_disc(Dvd& dvd, uint8_t* ram, const char* nand, std::string* error) {
  uint8_t header[0x430];
  if (!dvd.read(0, header, sizeof header)) {
    *error = "disc image too small";
    return false;
  }
  std::memcpy(ram, header, 0x20);
  // The console's region follows the disc's (fourth letter of its ID): games refuse a video mode of another one.
  const bool pal = std::strchr("PDFSIXYU", header[3]) != nullptr;
  put32(ram, 0xCC, pal ? 1 : 0);
  g_run.hw->set_pal(pal);
  auto be32 = [&](uint32_t off) {
    return uint32_t(header[off]) << 24 | uint32_t(header[off + 1]) << 16 | uint32_t(header[off + 2]) << 8 | header[off + 3];
  };
  if (dvd.disc().is_wii()) {
    g_run.hw->set_wii(nand ? nand : std::filesystem::temp_directory_path() / "ppcrecomp-nand");
    write_system_settings(g_run.hw->ios()->nand(), pal);
    boot_globals_wii(ram, *g_run.hw->ios(), pal);
    return true;  // its apploader does the rest
  }
  const uint32_t fst_offset = be32(0x424), fst_size = be32(0x428), fst_max = be32(0x42C);
  const uint32_t fst = (PPC_RAM_SIZE - fst_max) & ~31u;
  if (fst_size > fst_max || fst_max > PPC_RAM_SIZE / 2 || !dvd.read(fst_offset, ram + fst, fst_size)) {
    *error = "cannot read the disc's file system table";
    return false;
  }
  put32(ram, 0x34, 0x80000000 | fst);  // arena high
  put32(ram, 0x38, 0x80000000 | fst);
  put32(ram, 0x3C, fst_max);
  return true;
}

// Runs a guest function in the interpreter until it returns; false if it does not within a generous budget.
bool call_guest(PPCState* s, uint32_t function, std::initializer_list<uint32_t> args) {
  constexpr uint32_t kReturn = 0x81300100;
  uint32_t r = 3;
  for (uint32_t a : args) s->gpr[r++] = a;
  s->lr = kReturn;
  s->pc = function;
  for (uint64_t n = 0; n < 200000000 && s->pc != kReturn; ++n) ppc::execute(s, ppc_read32(s, s->pc));
  return s->pc == kReturn;
}

// The disc's own apploader loads the game and places the file system table and the OS arena where its game
// expects them (Mario Power Tennis keeps its main thread's stack at the top of MEM1, so an arena reaching the FST
// up there lets its heap overwrite that stack). Run as the IPL does (and Dolphin): entry, init, main until done.
bool run_apploader(PPCState* s, Dvd& dvd) {
  uint8_t header[0x20];
  if (!dvd.read(0x2440, header, sizeof header)) return false;
  auto be32 = [](const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; };
  const uint32_t entry = be32(header + 0x10), size = be32(header + 0x14) + be32(header + 0x18);
  if (!entry || size > 0x100000 || !dvd.read(0x2460, s->ram + 0x01200000, size)) return false;
  put32(s->ram, 0x01300000, 0x4E800020);  // the OSReport it is given: blr
  // As the IPL leaves them (Dolphin does the same): the system call it uses to sync returns at once; DSI and FPU
  // too. The game's OSInit installs its own vectors over them.
  for (uint32_t vector : {0x300u, 0x800u, 0xC00u}) put32(s->ram, vector, 0x4C000064);  // rfi
  constexpr uint32_t kInit = 0x81300004, kMain = 0x81300008, kClose = 0x8130000C;
  s->gpr[1] = 0x816FFFF0;
  if (!call_guest(s, entry, {kInit, kMain, kClose})) return false;
  const uint32_t init = ppc_read32(s, kInit), main_fn = ppc_read32(s, kMain), close = ppc_read32(s, kClose);
  if (!call_guest(s, init, {0x81300000})) return false;
  for (int requests = 0; requests < 10000; ++requests) {
    // main returns a read request in its three arguments: RAM address, length, disc offset; 0 when done.
    if (!call_guest(s, main_fn, {kInit, kMain, kClose})) return false;
    if (!s->gpr[3]) break;
    const uint32_t address = ppc_physical(ppc_read32(s, kInit)), length = ppc_read32(s, kMain);
    if (!ppc_is_ram(address, length) || !dvd.read(dvd.disc().offset(ppc_read32(s, kClose)), s->ram + address, length)) return false;
  }
  if (!call_guest(s, close, {})) return false;
  std::memset(s->gpr, 0, sizeof s->gpr);
  s->lr = 0;
  return true;
}

// Scripted input: presses held from a video field for a number of fields (default 6), for reproducible runs.
struct Press {
  uint64_t field, fields;
  uint16_t buttons;
};

std::vector<Press> parse_input(const char* text) {
  std::vector<Press> presses;
  for (const char* p = text; *p;) {
    char* end;
    Press press{std::strtoull(p, &end, 0), 6, 0};
    if (*end != ':') break;
    press.buttons = uint16_t(std::strtoul(end + 1, &end, 0));
    if (*end == ':') press.fields = std::strtoull(end + 1, &end, 0);
    presses.push_back(press);
    p = *end == ',' ? end + 1 : end;
  }
  return presses;
}

// Audio recording: a WAV header whose sizes are patched after every block, so the file is valid at any time.
struct Wav {
  std::FILE* f = nullptr;
  uint32_t bytes = 0;

  bool open(const char* path) { return (f = std::fopen(path, "wb")) != nullptr; }
  void write(const int16_t* frames, size_t count, uint32_t rate) {
    const uint32_t size = uint32_t(count * 4);
    bytes += size;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };  // little-endian host, as WAV wants
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fseek(f, 0, SEEK_SET);
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + bytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16), u16(1), u16(2), u32(rate), u32(rate * 4), u16(4), u16(16);
    std::fwrite("data", 1, 4, f);
    u32(bytes);
    std::fseek(f, 0, SEEK_END);
    std::fwrite(frames, 2, count * 2, f);
  }
};

int usage() {
  std::fprintf(stderr,
               "usage: ppcrun [file.dol] --disc <image.iso> [--interp] [--max-mmio N] [--max-instr N] [--dump-at N]\n"
               "              [--input FIELD:BUTTONS[:FIELDS],...]   scripted presses on port 0 (SDK button bits)\n"
               "              [--wav FILE]   record the audio output (16-bit stereo) instead of playing it\n"
               "              [--record FILE | --replay FILE]   the controllers, field by field (runtime/tape.hpp)\n"
               "              [--dump-ram FILE]   write MEM1 when the run stops (tools/os_threads.py lists its threads)\n"
               "              [--memcard FILE]   memory card in slot A (created blank if missing; with --render the\n"
               "                                 default is ~/Library/Application Support/ppcrecomp/<game id>/)\n"
               "              [--module PATH@BASE,BSS]   interpreter: a .rel module and where the game loads it, whose\n"
               "                                         wait loops are then known (ppcrecomp emit takes the same)\n"
               "              [--nand DIR]   the Wii's internal storage (temporary by default; with --render, kept in\n"
               "                             ~/Library/Application Support/ppcrecomp/nand)\n"
               "              [--control PIPE]   commands while running: press a+start [fields], stick X Y [fields],\n"
               "                                 wait fields, speed N (see runtime/control.hpp)\n"
               "              [--render [--speed N] [--scale N] [--window WxH] [--fullscreen] [--stretch] [--mute] [--frame-times FILE] [--glyphs auto|playstation|original]]\n"
               "                                 play in a window: N times faster; N times the original resolution (0 =\n"
               "                                 window pixels). Settings chosen in the menu bar are kept in\n"
               "                                 ~/Library/Application Support/ppcrecomp/settings.ini\n");
  return 2;
}

}  // namespace

Hardware& hardware() { return *g_run.hw; }

void log_exception(const PPCState* s, uint32_t vector, uint32_t pc) {
  if (!g_run.quiet)
    std::printf("       exception %03X at %08X  regs %016llX\n", vector, pc, (unsigned long long)register_digest(s));
}

Wait wait_loop(uint32_t from, uint32_t pc) {
  if (!ppc::loops_back(from, pc)) return Wait::kNo;
  const auto it = g_run.wait_loops.find(pc);
  return it == g_run.wait_loops.end() ? Wait::kNo : Wait(it->second);
}

// Errors go to the terminal, or to an alert when the app was opened from the Finder.
int fail(bool app, const std::string& message) {
#ifdef PPC_MENU
  if (app) show_error(message);
#else
  (void)app;
#endif
  std::fprintf(stderr, "error: %s\n", message.c_str());
  return 1;
}

int main(int argc, char** argv) {
  // The DOL is optional (read from the disc otherwise). Launched with no arguments, as an app is, the game is
  // played: the disc comes from the settings, or is asked for. macOS may add a -psn_ argument.
  int first = 1;
  const char* dol_path = nullptr;
  if (argc > 1 && argv[1][0] != '-') dol_path = argv[first++];
  bool app = true;
  for (int i = 1; i < argc; ++i) app = app && !std::strncmp(argv[i], "-psn_", 5);
  bool interp = true;
#ifdef PPC_NATIVE
  interp = false;
#endif
  std::vector<Press> script;
  const char* wav_path = nullptr;
  const char* control_path = nullptr;
  static Tape tape;
  [[maybe_unused]] const char* icon_path = nullptr;
  const char* memcard_path = nullptr;
  const char* nand_path = nullptr;
  std::vector<const char*> modules;
#ifdef PPC_RENDER
  double speed = 1;
  RenderOptions render;
  const std::string settings_path = Settings::default_path();
  render.settings.load(settings_path);  // command-line options below take precedence
#endif
  const char* disc = nullptr;
  for (int i = first; i < argc; ++i) {
    if (!std::strncmp(argv[i], "-psn_", 5)) continue;
    if (!std::strcmp(argv[i], "--interp")) interp = true;
    else if (!std::strcmp(argv[i], "--disc") && i + 1 < argc) disc = argv[++i];
#ifdef PPC_RENDER
    else if (!std::strcmp(argv[i], "--render")) g_run.quiet = true;
    else if (!std::strcmp(argv[i], "--speed") && i + 1 < argc) speed = std::strtod(argv[++i], nullptr);
    else if (!std::strcmp(argv[i], "--scale") && i + 1 < argc) render.settings.scale = std::strtof(argv[++i], nullptr);
    else if (!std::strcmp(argv[i], "--window") && i + 1 < argc &&
             std::sscanf(argv[++i], "%ux%u", &render.width, &render.height) == 2) {}
    else if (!std::strcmp(argv[i], "--frame-times") && i + 1 < argc) render.frame_times = argv[++i];
    else if (!std::strcmp(argv[i], "--fullscreen")) render.settings.fullscreen = true;
    else if (!std::strcmp(argv[i], "--stretch")) render.settings.keep_aspect = false;
    else if (!std::strcmp(argv[i], "--mute")) mute_playback();
    else if (!std::strcmp(argv[i], "--glyphs") && i + 1 < argc) {
      const std::string g = argv[++i];
      render.settings.glyphs = g == "playstation" ? Settings::Glyphs::kPlayStation
                               : g == "original"  ? Settings::Glyphs::kOriginal
                                                  : Settings::Glyphs::kAuto;
    }
#endif
    else if (!std::strcmp(argv[i], "--dump-at") && i + 1 < argc) g_run.dump_at = std::strtoull(argv[++i], nullptr, 0);
    else if (!std::strcmp(argv[i], "--dump-ram") && i + 1 < argc) g_run.dump_ram = argv[++i];
    else if (!std::strcmp(argv[i], "--max-instr") && i + 1 < argc) g_run.max_instr = std::strtoull(argv[++i], nullptr, 0);
    else if (!std::strcmp(argv[i], "--input") && i + 1 < argc) script = parse_input(argv[++i]);
    else if (!std::strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
    else if (!std::strcmp(argv[i], "--control") && i + 1 < argc) control_path = argv[++i];
    else if ((!std::strcmp(argv[i], "--record") || !std::strcmp(argv[i], "--replay")) && i + 1 < argc) {
      const bool ok = !std::strcmp(argv[i], "--record") ? tape.record(argv[i + 1]) : tape.replay(argv[i + 1]);
      if (!ok) return fail(false, std::string("cannot use the recording ") + argv[i + 1]);
      ++i;
    }
    else if (!std::strcmp(argv[i], "--memcard") && i + 1 < argc) memcard_path = argv[++i];
    else if (!std::strcmp(argv[i], "--module") && i + 1 < argc) modules.push_back(argv[++i]);
    else if (!std::strcmp(argv[i], "--nand") && i + 1 < argc) nand_path = argv[++i];
    else if (!std::strcmp(argv[i], "--max-mmio") && i + 1 < argc) g_run.max_mmio = std::strtoull(argv[++i], nullptr, 0);
#ifdef PPC_MENU
    else if (!std::strcmp(argv[i], "--export-icon") && i + 1 < argc) icon_path = argv[++i];
#endif
    else return usage();
  }

#ifdef PPC_RENDER
  if (app) {
    g_run.quiet = true;
    // An app built for the player's disc carries its path (tools/make_app.sh); the shared settings come next.
    std::ifstream bundled(std::filesystem::path(argv[0]).parent_path() / "../Resources/disc.txt");
    if (std::string path; std::getline(bundled, path) && std::filesystem::exists(path)) render.settings.disc = path;
    if (render.settings.disc.empty() || !std::filesystem::exists(render.settings.disc)) {
#ifdef PPC_MENU
      render.settings.disc = choose_disc();
#endif
      if (render.settings.disc.empty()) return 0;
      Settings saved;
      saved.load(settings_path);
      saved.disc = render.settings.disc;
      saved.save(settings_path);
    }
    disc = render.settings.disc.c_str();
  }
#endif
  if (!disc) return usage();
  std::string error;
  auto dol = ppc::Dol::load(dol_path ? dol_path : disc, &error);
  if (!dol) return fail(app, error);
#ifdef PPC_NATIVE
  if (dol->entry != ppc_gen_entry)
    return fail(app, "This build was translated from another game's disc; choose that disc instead.");
#endif
  uint8_t* l2c;
  uint8_t* const ram = ppc_alloc_ram(&l2c);  // blank
  for (const auto& sec : dol->sections) std::memcpy(ram + (sec.address & 0x3FFFFFFF), sec.bytes.data(), sec.bytes.size());
  boot_globals(ram);
  g_run.hw = std::make_unique<Hardware>(ram);
  if (wav_path) {
    static Wav wav;
    if (!wav.open(wav_path)) {
      std::fprintf(stderr, "error: cannot write %s\n", wav_path);
      return 1;
    }
    g_run.hw->set_audio_sink([](const int16_t* frames, size_t count, uint32_t rate) { wav.write(frames, count, rate); });
  }
  // A port's state adds up: the host controller when playing, scripted presses (port 0), the control pipe.
  std::vector<Si::Source> sources;
  std::vector<std::function<bool(uint32_t)>> presences;  // ports 1-3 are plugged in when one of these says so
  if (!script.empty()) {
    sources.push_back([script, field = uint64_t(0)](uint32_t port, PadInput& pad) mutable {
      if (port != 0) return;
      for (const Press& p : script)
        if (field >= p.field && field < p.field + p.fields) pad.buttons |= p.buttons;
      ++field;
    });
  }
  if (control_path) {
    static Control control;
    if (!control.open(
            control_path, ram,
            [](double factor) {
              g_run.hw->set_speed(factor);
#ifdef PPC_RENDER
              set_playback_speed(factor);
#endif
            },
            [](double factor) {
#ifdef PPC_RENDER
              set_render_scale(float(factor));
#else
              (void)factor;
#endif
            })) {
      std::fprintf(stderr, "error: cannot open control pipe %s\n", control_path);
      return 1;
    }
    sources.push_back([](uint32_t port, PadInput& pad) { control.apply(port, pad); });
    presences.push_back([](uint32_t port) { return control.drives(port); });
  }
#ifdef PPC_RENDER
  // Playing: what the game saves is kept in the user's data, unless told otherwise.
  const std::string user_data = std::string(std::getenv("HOME") ? std::getenv("HOME") : ".") + "/Library/Application Support/ppcrecomp";
  const std::string default_nand = user_data + "/nand";
  if (!nand_path && g_run.quiet) nand_path = default_nand.c_str();
#endif
  if (!g_run.hw->dvd().open(disc, &error) || !boot_disc(g_run.hw->dvd(), ram, nand_path, &error)) return fail(app, error);
#ifdef PPC_MENU
  if (icon_path) {  // for tools/make_app.sh: the game's ID and title, and its icon
    Banner banner;
    if (!read_banner(g_run.hw->dvd(), &banner) || banner.rgba.empty() || !write_app_icon(banner.rgba.data(), Banner::kWidth,
                                                                  Banner::kHeight, icon_path)) {
      std::fprintf(stderr, "error: no banner on this disc\n");
      return 1;
    }
    std::printf("%.6s\t%s\n", reinterpret_cast<const char*>(ram), banner.title.c_str());
    return 0;
  }
#endif
  // Without --memcard, slot A holds a card, one per game. Wii games save in the console.
  std::string default_card;
#ifdef PPC_RENDER
  if (!memcard_path && g_run.quiet && !g_run.hw->ios()) {
    const std::string dir = user_data + "/" + std::string(reinterpret_cast<const char*>(ram), 6);
    std::filesystem::create_directories(dir);
    default_card = dir + "/MemoryCardA.raw";
    memcard_path = default_card.c_str();
  }
#endif
  if (memcard_path) {
    auto card = std::make_unique<MemoryCard>();
    if (!card->open(memcard_path, &error)) {
      std::fprintf(stderr, "error: %s\n", error.c_str());
      return 1;
    }
    g_run.hw->exi().attach(0, 0, std::move(card));
  }
#ifdef PPC_NATIVE
  std::string code_directory;  // playing: the code this game loads is kept, to be translated next time
#ifdef PPC_RENDER
  if (g_run.quiet) code_directory = user_data + "/" + std::string(reinterpret_cast<const char*>(ram), 6) + "/code";
#endif
  start_loaded_code(code_directory);
#endif
#ifdef PPC_RENDER
  std::unique_ptr<GxSink> renderer;
  if (g_run.quiet) {
    Banner banner;
    if (read_banner(g_run.hw->dvd(), &banner)) render.title = banner.title;
    render.widescreen = g_run.hw->dvd().disc().is_wii();
    renderer = start_renderer(ram, render, argc, argv);
#ifdef PPC_MENU
    if (!banner.rgba.empty()) set_app_icon(banner.rgba.data(), Banner::kWidth, Banner::kHeight);
#endif
    g_run.hw->gx().set_sink(renderer.get());
    if (!control_path) {  // a script plays alone: a controller switched on nearby would join the game
      sources.insert(sources.begin(), read_controller);
      presences.push_back(controller_present);
    }
    g_run.hw->set_speed(speed);
    set_playback_speed(speed);
    if (!wav_path) g_run.hw->set_audio_sink(play_audio);
#ifdef PPC_MENU
    // Choices made in the menu bar are kept for the next session (speed excepted).
    static Settings saved = render.settings;
    install_menus(saved, speed,
                  {[path = settings_path](float scale) {
                     set_render_scale(scale);
                     saved.scale = scale;
                     saved.save(path);
                   },
                   [path = settings_path](bool on) {
                     set_fullscreen(on);
                     saved.fullscreen = on;
                     saved.save(path);
                   },
                   [path = settings_path](bool on) {
                     set_keep_aspect(on);
                     saved.keep_aspect = on;
                     saved.save(path);
                   },
                   [](double factor) {
                     g_run.hw->set_speed(factor);
                     set_playback_speed(factor);
                   },
                   [path = settings_path](Settings::Glyphs mode) {
                     set_glyph_mode(mode);
                     saved.glyphs = mode;
                     saved.save(path);
                   }});
#endif
  }
#endif
  const Si::Source source = [sources](uint32_t port, PadInput& pad) {
    for (const auto& read : sources) read(port, pad);
  };
  const auto presence = [presences](uint32_t port) {
    return std::any_of(presences.begin(), presences.end(), [port](const auto& present) { return present(port); });
  };
  if (tape) {
    auto update = [source, presence] { tape.update(g_run.hw->field_count(), source, presence); };
    g_run.hw->si().set_source([update](uint32_t port, PadInput& pad) { update(), pad = tape.pad(port); });
    g_run.hw->si().set_presence([update](uint32_t port) { return update(), tape.present(port); });
  } else {
    g_run.hw->si().set_source(source);
    g_run.hw->si().set_presence(presence);
  }

  static const PPCHost host = {.mmio_read = host_mmio_read,
                               .mmio_write = host_mmio_write,
                               .spr_read = host_spr_read,
                               .spr_written = host_spr_written,
                               .timebase = host_timebase,
                               .trap = host_trap,
#ifdef PPC_NATIVE
                               .icache_invalidate = code_invalidated,
#endif
  };
  auto s = std::make_unique<PPCState>();
  ppc_init_state(s.get());
  s->ram = ram;
  s->l2c = l2c;
  s->host = &host;
  if (g_run.quiet) s->pipe = g_run.hw->pipe();  // the access log and limit see every store otherwise
  s->msr = 0x2032;  // FP, IR, DR, RI
  if (!run_apploader(s.get(), g_run.hw->dvd()) && !g_run.quiet) std::printf("apploader failed: FST placed by default\n");
  s->pc = dol->entry;

  if (interp) {
    for (const char* module : modules)
      if (!dol->add_module(g_run.hw->dvd().disc(), module, &error)) return fail(app, error);
    g_run.wait_loops = ppc::analyze(*dol).wait_loops;
    bool after_rfi = false;
    uint32_t from = 0;
    // PPC_WATCH=address: report every instruction that changes that word (finding what overwrites memory).
    const char* watch_env = std::getenv("PPC_WATCH");
    const uint32_t watch = watch_env ? uint32_t(std::strtoul(watch_env, nullptr, 16)) : 0;
    uint32_t watched = watch ? ppc_read32(s.get(), watch) : 0, last_pc = 0;
    // PPC_TRACE_TAIL=N: the last N instructions (pc, r1, lr) are printed when the run stops.
    const char* tail_env = std::getenv("PPC_TRACE_TAIL");
    g_run.tail.resize(tail_env ? std::strtoul(tail_env, nullptr, 0) : 0);
    for (; g_run.interpreted < g_run.max_instr; ++g_run.interpreted) {
      if (watch && ppc_read32(s.get(), watch) != watched) {
        const uint32_t now = ppc_read32(s.get(), watch);
        std::fprintf(stderr, "watch %08X: %08X -> %08X by pc %08X (lr %08X, r1 %08X, mmio %llu)\n", watch, watched,
                     now, last_pc, s->lr, s->gpr[1], (unsigned long long)g_run.mmio_accesses);
        watched = now;
      }
      last_pc = s->pc;
      if (!g_run.tail.empty()) g_run.tail[g_run.interpreted % g_run.tail.size()] = {s->pc, s->gpr[1], s->lr};
      if (const Wait wait = wait_loop(from, s->pc); wait != Wait::kNo && !after_rfi)
        take_exception(s.get(), wait);
      from = s->pc;
      const uint32_t w = ppc_read32(s.get(), s->pc);
      ppc::execute(s.get(), w);
      if (is_mtmsr(w)) take_exception(s.get(), Wait::kNo);
      after_rfi = is_rfi(w);
    }
    finish(s.get(), "instruction limit");
  }
#ifdef PPC_NATIVE
  for (size_t i = 0; i < ppc_gen_wait_loop_count; ++i)
    g_run.wait_loops[ppc_gen_wait_loops[i].head] = ppc_gen_wait_loops[i].wait;
  ppc_register_functions(ppc_gen_functions, ppc_gen_function_count, ppc_gen_loaded, ppc_gen_loaded_count);
  ppc_enable_direct_calls(&ppc_gen_contexts);
  ppc_call(s.get(), dol->entry, 0);
  finish(s.get(), "entry point returned");
#endif
  return 1;
}
