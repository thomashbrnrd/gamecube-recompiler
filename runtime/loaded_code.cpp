#include "loaded_code.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <map>
#include <vector>

#include "ppc_runtime.h"
#include "ppc_sem.h"

namespace {

constexpr uint32_t kLine = 32;

struct Range {
  uint32_t end;
  bool examined = false;
};

std::string g_directory;
std::vector<std::pair<uint32_t, uint32_t>> g_by_line;  // (cache line, function that has code there), sorted
std::map<uint32_t, Range> g_ranges;                    // code loaded, by start address
uint32_t g_last_line = 0, g_last_start = 0;
uint32_t g_seen_start = 0, g_seen_end = 0;  // the interpreter is in this range, already examined

auto functions_at(uint32_t line) {
  return std::equal_range(g_by_line.begin(), g_by_line.end(), std::pair{line, 0u},
                          [](const auto& a, const auto& b) { return a.first < b.first; });
}

void add_line(uint32_t line) {
  g_seen_start = g_seen_end = 0;
  if (g_ranges.empty() || line != g_last_line + kLine) {
    g_last_start = line;
    auto before = g_ranges.lower_bound(line);
    if (before != g_ranges.begin() && (--before)->second.end > line) before->second.end = line;
  }
  g_last_line = line;
  g_ranges.erase(g_ranges.upper_bound(g_last_start), g_ranges.lower_bound(line + kLine));
  g_ranges[g_last_start] = {line + kLine};
}

// Not worth keeping: a range already translated, but for code the recompiler did not find there.
bool is_new(uint32_t start, uint32_t end, uint32_t pc) {
  const auto [first, last] = functions_at(pc & ~(kLine - 1));
  for (auto i = first; i != last; ++i) {
    const PPCLoadedFunction& f = ppc_gen_loaded[i->second];
    if (pc >= f.addr && pc < f.addr + f.size) return true;  // other code was there
  }
  for (uint32_t a = start; a < end; a += 4)
    if (ppc_lookup(a)) return false;
  return true;
}

}  // namespace

void start_loaded_code(const std::string& directory) {
  g_directory = directory;
  for (uint32_t i = 0; i < ppc_gen_loaded_count; ++i) {
    const PPCLoadedFunction& f = ppc_gen_loaded[i];
    for (uint32_t line = f.addr & ~(kLine - 1); line < f.addr + f.size; line += kLine) g_by_line.push_back({line, i});
  }
  std::sort(g_by_line.begin(), g_by_line.end());
}

void code_invalidated(PPCState* s, uint32_t line) {
  add_line(line);
  const auto [first, last] = functions_at(line);
  for (auto i = first; i != last; ++i) {
    const PPCLoadedFunction& f = ppc_gen_loaded[i->second];
    // Checked once, on its last line: all of it has been written by then.
    const uint8_t* code = line + kLine >= f.addr + f.size ? ppc_ram_ptr(s, f.addr, f.size) : nullptr;
    if (code && ppc_code_hash(code, f.size) == f.hash) ppc_set_function(f.addr, f.fn);
    else if (ppc_lookup(f.addr) == f.fn) ppc_set_function(f.addr, nullptr);
  }
}

void code_interpreted(PPCState* s, uint32_t pc) {
  if (g_directory.empty() || (pc >= g_seen_start && pc < g_seen_end)) return;
  auto range = g_ranges.upper_bound(pc);
  if (range == g_ranges.begin() || pc >= (--range)->second.end) return;
  const uint32_t start = g_seen_start = range->first, end = g_seen_end = range->second.end;
  if (std::exchange(range->second.examined, true) || !is_new(start, end, pc)) return;
  const uint8_t* code = ppc_ram_ptr(s, start, end - start);
  if (!code) return;
  char name[32];
  std::snprintf(name, sizeof name, "%08X-%016llX", start, (unsigned long long)ppc_code_hash(code, end - start));
  std::error_code ec;
  std::filesystem::create_directories(g_directory, ec);
  const std::string path = g_directory + "/" + name;
  if (std::filesystem::exists(path, ec)) return;
  if (std::FILE* f = std::fopen(path.c_str(), "wb")) {
    std::fwrite(code, 1, end - start, f);
    std::fclose(f);
  }
}
