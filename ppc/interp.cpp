#include "interp.hpp"

#include "ppc_decode.hpp"
#include "ppc_sem.h"

namespace ppc {

void execute(PPCState* s, uint32_t w) {
  s->npc = s->pc + 4;
  switch (decode(w)) {
#define PPC_CASE(name)  \
  case Op::name:        \
    ppc_op_##name(s, w); \
    break;
    PPC_OPS(PPC_CASE)
#undef PPC_CASE
    case Op::count:
      break;
  }
  s->pc = s->npc;
}

uint64_t interpret(PPCState* s, uint64_t count, const volatile bool* stop) {
  uint64_t n = 0;
  while (n < count && !(stop && *stop)) {
    execute(s, ppc_read32(s, s->pc));
    ++n;
  }
  return n;
}

}  // namespace ppc
