// Boots a DOL either in the reference interpreter or as recompiled code (ppcrun_native), with no hardware yet.
// Both log hardware accesses and a state digest in the same format, so their outputs can be diffed.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "dol.hpp"
#include "interp.hpp"
#include "ppc_runtime.h"
#include "ppc_state.h"

#ifdef PPC_NATIVE
extern "C" const PPCFuncEntry ppc_gen_functions[];
extern "C" const size_t ppc_gen_function_count;
#endif

namespace {

struct Run {
  uint64_t mmio_accesses = 0;
  uint64_t max_mmio = 200;
  uint64_t timebase = 0;
  uint64_t interpreted = 0;
};

Run g_run;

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
  const uint32_t regs[] = {s->cr, s->lr, s->ctr, s->xer_so, s->xer_ov, s->xer_ca, s->xer_bc, s->fpscr, s->msr};
  return fnv(h, regs, sizeof regs);
}

[[noreturn]] void finish(PPCState* s, const char* why) {
  uint64_t h = fnv(register_digest(s), s->spr, sizeof s->spr);
  h = fnv(h, s->ram, PPC_RAM_SIZE);
  std::printf("stop: %s\nstate digest %016llX\n", why, (unsigned long long)h);
  if (g_run.interpreted) std::fprintf(stderr, "%llu instructions interpreted\n", (unsigned long long)g_run.interpreted);
  std::fflush(stdout);
  std::exit(0);
}

void log_mmio(PPCState* s, char kind, uint32_t addr, uint32_t value, int size) {
  std::printf("%6llu %c%-2d %08X = %08X  regs %016llX\n", (unsigned long long)g_run.mmio_accesses, kind, size * 8, addr,
              value, (unsigned long long)register_digest(s));
  if (++g_run.mmio_accesses == g_run.max_mmio) finish(s, "hardware access limit");
}

uint32_t host_mmio_read(PPCState* s, uint32_t addr, int size) {
  log_mmio(s, 'R', addr, 0, size);
  return 0;
}

void host_mmio_write(PPCState* s, uint32_t addr, uint32_t value, int size) { log_mmio(s, 'W', addr, value, size); }

void host_trap(PPCState* s) {
  char why[64];
  std::snprintf(why, sizeof why, "trap or invalid instruction at %08X", s->pc);
  finish(s, why);
}

// Deterministic, so that both modes read the same clock.
uint64_t host_timebase(PPCState*) { return g_run.timebase += 1000; }

void put32(uint8_t* ram, uint32_t off, uint32_t v) {
  for (int i = 0; i < 4; ++i) ram[off + i] = uint8_t(v >> (24 - 8 * i));
}

// Low-memory globals the apploader leaves for the game (YAGCD, "Dolphin OS globals").
void boot_globals(uint8_t* ram) {
  std::memcpy(ram, "GFEP01", 6);
  put32(ram, 0x1C, 0xC2339F3D);  // GameCube disc magic
  put32(ram, 0x20, 0x0D15EA5E);  // booted from disc
  put32(ram, 0x24, 1);
  put32(ram, 0x28, PPC_RAM_SIZE);
  put32(ram, 0x2C, 3);  // retail console
  put32(ram, 0xCC, 1);  // PAL
  put32(ram, 0xF0, PPC_RAM_SIZE);
  put32(ram, 0xF8, 162000000);  // bus clock
  put32(ram, 0xFC, 486000000);  // CPU clock
}

int usage() {
  std::fprintf(stderr, "usage: ppcrun <file.dol> [--interp] [--max-mmio N]\n");
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  bool interp = true;
#ifdef PPC_NATIVE
  interp = false;
#endif
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--interp")) interp = true;
    else if (!std::strcmp(argv[i], "--max-mmio") && i + 1 < argc) g_run.max_mmio = std::strtoull(argv[++i], nullptr, 0);
    else return usage();
  }

  std::string error;
  auto dol = ppc::Dol::load(argv[1], &error);
  if (!dol) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
  }
  auto ram = std::make_unique<uint8_t[]>(PPC_RAM_SIZE);
  auto l2c = std::make_unique<uint8_t[]>(PPC_L2C_SIZE);
  std::memset(ram.get(), 0, PPC_RAM_SIZE);
  std::memset(l2c.get(), 0, PPC_L2C_SIZE);
  for (const auto& sec : dol->sections) std::memcpy(ram.get() + (sec.address & 0x3FFFFFFF), sec.bytes.data(), sec.bytes.size());
  boot_globals(ram.get());

  static const PPCHost host = {host_mmio_read, host_mmio_write, nullptr, host_timebase, host_trap, nullptr, nullptr};
  auto s = std::make_unique<PPCState>();
  s->ram = ram.get();
  s->l2c = l2c.get();
  s->host = &host;
  s->msr = 0x2032;  // FP, IR, DR, RI
  s->pc = dol->entry;

  if (interp) {
    for (;; ++g_run.interpreted) ppc::execute(s.get(), ppc_read32(s.get(), s->pc));
  }
#ifdef PPC_NATIVE
  ppc_register_functions(ppc_gen_functions, ppc_gen_function_count);
  ppc_call(s.get(), dol->entry, 0);
  finish(s.get(), "entry point returned");
#endif
  return 1;
}
