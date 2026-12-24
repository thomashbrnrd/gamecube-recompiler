#pragma once

#include <cstdint>
#include <string>

#include "ppc_decode.hpp"
#include "ppc_state.h"

namespace ppc {

// Set of the guest registers that recompiled functions keep in local variables, one bit each.
using RegSet = unsigned __int128;

enum Reg : int {
  kGpr = 0,
  kPs0 = 32,  // slot 0 of the FPRs
  kPs1 = 64,  // slot 1
  kCrf = 96,  // CR fields, then FPCC
  kLr = 105,
  kCtr,
  kXerSo,
  kXerOv,
  kXerCa,
  kGqr = 110,
  kRegCount = 118,
};

constexpr RegSet kGprs = 0xFFFFFFFFu;

inline RegSet reg_bit(int r) { return RegSet(1) << r; }

// The registers an instruction reads and writes, branches included (their LR and CTR side). False when it needs or
// changes more than those: it then works on the whole CPU state. Checked against the semantics by tests/test_effects.cpp.
bool register_effects(Op op, uint32_t w, RegSet* reads, RegSet* writes);

// C statement(s) copying a register from one PPCState to another: copy_register(3, "s", "g") is "s->gpr[3] = g->gpr[3];".
std::string copy_register(int reg, const char* to, const char* from);

}  // namespace ppc
