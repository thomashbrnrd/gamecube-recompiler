#include "interp.hpp"

#include "ppc_decode.hpp"
#include "ppc_sem.h"

namespace ppc {

namespace {

// The same few hundred words (exception vectors) are interpreted all the time: remember their decoding.
Op decode_cached(uint32_t w) {
  struct Entry {
    uint32_t word;
    Op op;
  };
  static Entry cache[1024];
  Entry& e = cache[(w ^ w >> 10 ^ w >> 20) & 1023];
  if (e.word != w || !w) e = {w, decode(w)};
  return e.op;
}

}  // namespace

void execute(PPCState* s, uint32_t w) {
  s->npc = s->pc + 4;
  switch (decode_cached(w)) {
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
