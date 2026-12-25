#include <climits>
#include <vector>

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

PPCCallTable ppc_call_table = {nullptr, 0, 0};

extern "C" void ppc_enable_direct_calls(const PPCContextFunctions* contexts) {
  static std::vector<PPCFunc> direct = g_table;
  for (uint32_t addr : {contexts->save_context, contexts->load_context, contexts->save_jump, contexts->load_jump})
    if (ppc_lookup(addr)) direct[(addr - g_base) >> 2] = nullptr;
  ppc_call_table = {direct.data(), g_base, uint32_t(direct.size())};
}

extern "C" PPCFunc ppc_lookup(uint32_t addr) {
  const uint32_t i = (addr - g_base) >> 2;
  return !(addr & 3) && i < g_table.size() ? g_table[i] : nullptr;
}
