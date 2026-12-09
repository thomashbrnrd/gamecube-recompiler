/* Calls between recompiled functions that the recompiler could not bind statically. */
#pragma once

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

/* Runs the guest code at `target` until it returns to `return_pc`: natively when `target` is a recompiled
 * function, otherwise in the interpreter (e.g. exception vectors the OS copies to low memory at run time). */
void ppc_call(PPCState* s, uint32_t target, uint32_t return_pc);

#ifdef __cplusplus
}
#endif
