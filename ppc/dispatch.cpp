#include <climits>
#include <vector>

#include "interp.hpp"
#include "ppc_runtime.h"

namespace {

uint32_t g_base = 0;
std::vector<PPCFunc> g_table;  // indexed by (addr - g_base) / 4

}  // namespace

extern "C" void ppc_register_functions(const PPCFuncEntry* list, size_t count) {
  uint32_t lo = UINT32_MAX, hi = 0;
  for (size_t i = 0; i < count; ++i) {
    lo = std::min(lo, list[i].addr);
    hi = std::max(hi, list[i].addr);
  }
  if (!count) return;
  g_base = lo;
  g_table.assign(((hi - lo) >> 2) + 1, nullptr);
  for (size_t i = 0; i < count; ++i) g_table[(list[i].addr - lo) >> 2] = list[i].fn;
}

extern "C" PPCFunc ppc_lookup(uint32_t addr) {
  const uint32_t i = (addr - g_base) >> 2;
  return !(addr & 3) && i < g_table.size() ? g_table[i] : nullptr;
}

extern "C" void ppc_call(PPCState* s, uint32_t target, uint32_t return_pc) {
  if (PPCFunc fn = ppc_lookup(target)) {
    fn(s);
    return;
  }
  // The stack pointer check keeps a recursive call through the same return address from stopping early.
  const uint32_t sp = s->gpr[1];
  s->pc = target;
  while (!(s->pc == return_pc && s->gpr[1] >= sp)) ppc::execute(s, ppc_read32(s, s->pc));
}
