#pragma once

#include <cstdint>

#include "ppc_insn.h"

namespace ppc {

enum class Op : uint16_t {
#define PPC_ENUM(name) name,
  PPC_OPS(PPC_ENUM)
#undef PPC_ENUM
      count
};

Op decode(uint32_t w);
const char* op_name(Op op);

}  // namespace ppc
