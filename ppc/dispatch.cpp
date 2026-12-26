#include <algorithm>
#include <climits>
#include <cstdlib>

#include "ppc_runtime.h"

namespace {

PPCFunc* g_table = nullptr;  // indexed by (addr - g_base) / 4; from calloc, so that only the pages used take memory
uint32_t g_base = 0, g_count = 0;
PPCFuncEntry g_contexts[4] = {};  // the functions kept out of the table

}  // namespace

PPCCallTable ppc_call_table = {nullptr, 0, 0};

extern "C" void ppc_register_functions(const PPCFuncEntry* list, size_t count, const PPCLoadedFunction* loaded, size_t loaded_count) {
  uint32_t lo = UINT32_MAX, hi = 0;
  for (size_t i = 0; i < count; ++i) {
    lo = std::min(lo, list[i].addr);
    hi = std::max(hi, list[i].addr);
  }
  if (!count) return;
  for (size_t i = 0; i < loaded_count; ++i) hi = std::max(hi, loaded[i].addr);
  g_base = lo;
  g_count = ((hi - lo) >> 2) + 1;
  std::free(g_table);
  g_table = static_cast<PPCFunc*>(std::calloc(g_count, sizeof *g_table));
  if (!g_table) std::abort();
  for (size_t i = 0; i < count; ++i) ppc_set_function(list[i].addr, list[i].fn);
}

extern "C" void ppc_enable_direct_calls(const PPCContextFunctions* contexts) {
  PPCFuncEntry* kept = g_contexts;
  for (uint32_t addr : {contexts->save_context, contexts->load_context, contexts->save_jump, contexts->load_jump}) {
    *kept++ = {addr, ppc_lookup(addr)};
    ppc_set_function(addr, nullptr);
  }
  ppc_call_table = {g_table, g_base, g_count};
}

extern "C" void ppc_set_function(uint32_t addr, PPCFunc fn) {
  const uint32_t i = (addr - g_base) >> 2;
  if (i < g_count) g_table[i] = fn;
}

extern "C" PPCFunc ppc_lookup(uint32_t addr) {
  const uint32_t i = (addr - g_base) >> 2;
  if ((addr & 3) || i >= g_count) return nullptr;
  if (g_table[i]) return g_table[i];
  for (const PPCFuncEntry& f : g_contexts)
    if (f.addr == addr) return f.fn;
  return nullptr;
}
