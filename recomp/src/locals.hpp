#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include "analysis.hpp"
#include "dol.hpp"
#include "effects.hpp"

namespace ppc {

// Which registers a recompiled function holds in its local copy of the CPU state, and where: a register is loaded
// before its first use, and stored back wherever the real state is seen by others (calls, instructions that need the
// whole state, returns).

// Whether a branch never continues to the next instruction (calls aside).
bool always_taken(uint32_t w);

// What an instruction does to registers: reads, writes, then `sync` when the real state must be right and may change.
struct Step {
  RegSet reads = 0, writes = 0;
  bool sync = false;
};
Step register_step(uint32_t addr, uint32_t w);

// The FPR slots known to hold single-precision values after an instruction, given those before.
RegSet singles_after(uint32_t addr, uint32_t w, RegSet singles);

// A stretch of code entered only at its start. The register sets are those on entry.
struct Block {
  uint32_t end = 0;
  bool label = false;      // target of a branch
  bool safepoint = false;  // head of a busy-wait loop: interrupts are taken there
  RegSet valid = 0;        // held in the local copy
  RegSet dirty = 0;        // modified there since the last store, on some path
  RegSet singles = 0;      // FPR slots known to hold single-precision values
};

// The blocks of a function by address. With `locals` off, their register sets are empty.
std::map<uint32_t, Block> analyse_blocks(const Dol& dol, const Function& f, const std::set<uint32_t>& spin_loops,
                                         bool locals);

}  // namespace ppc
