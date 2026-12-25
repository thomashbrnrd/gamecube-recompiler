#pragma once

#include <cstdint>
#include <vector>

#include "hw.hpp"
#include "ppc_state.h"

Hardware& hardware();

// Safe points: heads of the loops that wait for an interrupt (ppc::WaitLoops), where pending ones are taken and, when
// the loop is idle, the clock may jump ahead. Which kind of loop the jump from `from` to `pc` starts another pass of.
enum class Wait { kNo, kWorking, kIdle };
Wait wait_loop(uint32_t from, uint32_t pc);

// Returning from an exception does not stop at the safe point it lands on: the interrupted code first runs
// again, as recompiled code does when it resumes after its safe point.
inline bool is_rfi(uint32_t w) { return w == 0x4C000064; }

// mtmsr may enable interrupts: a pending one is taken right after it.
inline bool is_mtmsr(uint32_t w) { return (w >> 26) == 31 && ((w >> 1) & 0x3FF) == 146; }

// Exception taken: logged in the same trace as hardware accesses.
void log_exception(const PPCState* s, uint32_t vector, uint32_t pc);
void check_limits(PPCState* s);

// Address of the running thread's OSContext (OS global at 0x800000D4).
inline uint32_t current_os_context(PPCState* s) { return ppc_read32(s, 0x800000D4); }
