#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "analysis.hpp"
#include "dol.hpp"
#include "interp.hpp"
#include "ppc_decode.hpp"
#include "ppc_state.h"

namespace {

int usage() {
  std::fprintf(stderr,
               "usage: ppcrecomp opcodes <file.dol>              opcode histogram of the text sections\n"
               "       ppcrecomp disasm <file.dol>               one line per text word: address word op\n"
               "       ppcrecomp functions <file.dol> [out.tsv]  discover functions\n"
               "       ppcrecomp run <file.dol> [count]          interpret from the entry point, log hardware accesses\n");
  return 2;
}

int cmd_opcodes(const ppc::Dol& dol) {
  std::map<std::string, size_t> counts;
  for (const auto& s : dol.sections) {
    if (!s.is_text) continue;
    for (uint32_t a = s.address; a < s.address + s.size; a += 4) counts[ppc::op_name(ppc::decode(*dol.read32(a)))]++;
  }
  for (const auto& [name, n] : counts) std::printf("%s %zu\n", name.c_str(), n);
  return 0;
}

int cmd_disasm(const ppc::Dol& dol) {
  for (const auto& s : dol.sections) {
    if (!s.is_text) continue;
    for (uint32_t a = s.address; a < s.address + s.size; a += 4) {
      const uint32_t w = *dol.read32(a);
      std::printf("%08X %08X %s\n", a, w, ppc::op_name(ppc::decode(w)));
    }
  }
  return 0;
}

int cmd_functions(const ppc::Dol& dol, const char* out_path) {
  const ppc::Analysis an = ppc::analyze(dol);
  std::map<ppc::Origin, size_t> by_origin;
  size_t tables = 0, table_targets = 0, unresolved = 0, invalid = 0;
  for (const auto& [_, f] : an.functions) {
    by_origin[f.origin]++;
    tables += f.jump_tables.size();
    for (const auto& jt : f.jump_tables) table_targets += jt.targets.size();
    unresolved += f.indirect_jumps.size();
    invalid += f.hit_invalid;
  }
  std::printf("functions: %zu\n", an.functions.size());
  for (const auto& [o, n] : by_origin) std::printf("  %-8s %zu\n", ppc::origin_name(o), n);
  std::printf("jump tables: %zu (%zu targets)\n", tables, table_targets);
  std::printf("unresolved indirect jumps (bctr): %zu\n", unresolved);
  std::printf("functions running into invalid code: %zu\n", invalid);
  std::printf("text coverage: %zu / %zu words (%.2f%%)\n", an.covered_words, an.text_words,
              100.0 * double(an.covered_words) / double(an.text_words));

  if (out_path) {
    std::ofstream out(out_path);
    out << "start\tend\torigin\tcalls\tjump_tables\tindirect\tinvalid\n";
    char buf[128];
    for (const auto& [_, f] : an.functions) {
      std::snprintf(buf, sizeof buf, "%08X\t%08X\t%s\t%zu\t%zu\t%zu\t%d\n", f.start, f.end, ppc::origin_name(f.origin),
                    f.calls.size(), f.jump_tables.size(), f.indirect_jumps.size(), int(f.hit_invalid));
      out << buf;
    }
  }
  return 0;
}

struct RunLog {
  bool stop = false;
  uint64_t executed = 0;
  std::set<uint32_t> mmio_seen;
  uint64_t mmio_accesses = 0;
};

RunLog& run_log(PPCState* s) { return *static_cast<RunLog*>(s->user); }

void log_mmio(PPCState* s, const char* kind, uint32_t addr, uint32_t value, int size) {
  RunLog& log = run_log(s);
  ++log.mmio_accesses;
  if (log.mmio_seen.insert(addr).second)
    std::printf("%10llu  pc=%08X  %s%d %08X = %08X\n", (unsigned long long)log.executed, s->pc, kind, size * 8, addr, value);
}

uint32_t host_mmio_read(PPCState* s, uint32_t addr, int size) {
  log_mmio(s, "R", addr, 0, size);
  return 0;
}

void host_mmio_write(PPCState* s, uint32_t addr, uint32_t value, int size) { log_mmio(s, "W", addr, value, size); }

void host_trap(PPCState* s) {
  std::printf("trap or invalid instruction at pc=%08X (word %08X)\n", s->pc, ppc_read32(s, s->pc));
  run_log(s).stop = true;
}

uint64_t host_timebase(PPCState* s) { return run_log(s).executed; }

void put32(uint8_t* ram, uint32_t off, uint32_t v) {
  for (int i = 0; i < 4; ++i) ram[off + i] = uint8_t(v >> (24 - 8 * i));
}

// Loads the DOL and fills the low-memory globals the apploader leaves for the game (YAGCD, "Dolphin OS globals").
int cmd_run(const ppc::Dol& dol, uint64_t count) {
  auto ram = std::make_unique<uint8_t[]>(PPC_RAM_SIZE);
  auto l2c = std::make_unique<uint8_t[]>(PPC_L2C_SIZE);
  std::memset(ram.get(), 0, PPC_RAM_SIZE);
  for (const auto& sec : dol.sections) std::memcpy(ram.get() + (sec.address & 0x3FFFFFFF), sec.bytes.data(), sec.bytes.size());
  std::memcpy(ram.get(), "GFEP01", 6);
  put32(ram.get(), 0x1C, 0xC2339F3D);  // GameCube disc magic
  put32(ram.get(), 0x20, 0x0D15EA5E);  // booted from disc
  put32(ram.get(), 0x24, 1);
  put32(ram.get(), 0x28, PPC_RAM_SIZE);
  put32(ram.get(), 0x2C, 3);           // retail console
  put32(ram.get(), 0xCC, 1);           // PAL
  put32(ram.get(), 0xF0, PPC_RAM_SIZE);
  put32(ram.get(), 0xF8, 162000000);   // bus clock
  put32(ram.get(), 0xFC, 486000000);   // CPU clock

  RunLog log;
  static const PPCHost host = {host_mmio_read, host_mmio_write, nullptr, host_timebase, host_trap, nullptr, nullptr};
  auto s = std::make_unique<PPCState>();
  s->ram = ram.get();
  s->l2c = l2c.get();
  s->host = &host;
  s->user = &log;
  s->msr = 0x2032;  // FP, IR, DR, RI
  s->pc = dol.entry;

  std::map<uint32_t, uint64_t> hot;
  while (log.executed < count && !log.stop) {
    if ((log.executed & 0xFFF) == 0) hot[s->pc]++;
    ppc::execute(s.get(), ppc_read32(s.get(), s->pc));
    ++log.executed;
  }
  std::printf("executed %llu instructions, pc=%08X lr=%08X, %llu hardware accesses to %zu addresses\n",
              (unsigned long long)log.executed, s->pc, s->lr, (unsigned long long)log.mmio_accesses, log.mmio_seen.size());
  std::multimap<uint64_t, uint32_t, std::greater<>> by_count;
  for (auto [pc, n] : hot) by_count.emplace(n, pc);
  int shown = 0;
  for (auto [n, pc] : by_count) {
    if (shown++ == 5) break;
    std::printf("  hot pc %08X (%llu samples)\n", pc, (unsigned long long)n);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return usage();
  std::string error;
  auto dol = ppc::Dol::load(argv[2], &error);
  if (!dol) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
  }
  if (!std::strcmp(argv[1], "opcodes")) return cmd_opcodes(*dol);
  if (!std::strcmp(argv[1], "disasm")) return cmd_disasm(*dol);
  if (!std::strcmp(argv[1], "run")) return cmd_run(*dol, argc > 3 ? std::strtoull(argv[3], nullptr, 0) : 100000000);
  if (!std::strcmp(argv[1], "functions")) return cmd_functions(*dol, argc > 3 ? argv[3] : nullptr);
  return usage();
}
