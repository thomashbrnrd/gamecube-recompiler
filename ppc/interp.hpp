#pragma once

#include <cstdint>

#include "ppc_state.h"

namespace ppc {

// Reference interpreter: executes up to `count` instructions from s->pc, or until `*stop` becomes true
// (a host hook may set it). Returns the number of instructions executed.
uint64_t interpret(PPCState* s, uint64_t count, const volatile bool* stop = nullptr);

// Executes one instruction word at s->pc (s->pc must already point at it).
void execute(PPCState* s, uint32_t word);

}  // namespace ppc
