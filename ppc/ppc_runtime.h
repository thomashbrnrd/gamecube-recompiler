/* Calls between recompiled functions that the recompiler could not bind statically. */
#pragma once

#include <setjmp.h>
#include <stddef.h>

#include "ppc_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*PPCFunc)(PPCState* s);

typedef struct PPCFuncEntry {
  uint32_t addr;
  PPCFunc fn;
} PPCFuncEntry;

void ppc_register_functions(const PPCFuncEntry* list, size_t count);
PPCFunc ppc_lookup(uint32_t addr);

/* Provided by the runtime. */

/* Runs the guest code at `target` until it returns to `return_pc`: natively when `target` is a recompiled
 * function, otherwise in the interpreter (e.g. exception vectors the OS copies to low memory at run time). */
void ppc_call(PPCState* s, uint32_t target, uint32_t return_pc);

/* Takes a pending interrupt before the instruction at `pc`. `idle`: head of a busy-wait loop. */
void ppc_safepoint(PPCState* s, uint32_t pc, int idle);

/* Call to OSSaveContext: the thread resumes here, at `resume_pc`, when OSLoadContext loads that context. */
jmp_buf* ppc_save_point(PPCState* s, uint32_t resume_pc);

/* OSLoadContext: continues the thread whose context r3 points to. */
void ppc_load_context(PPCState* s) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif
