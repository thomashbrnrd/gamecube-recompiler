#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "analysis.hpp"
#include "dol.hpp"

namespace ppc {

struct EmitStats {
  size_t functions = 0;
  size_t loaded_functions = 0;
  size_t files = 0;
  size_t instructions = 0;
  size_t dynamic_transfers = 0;  // branches to addresses that are not recompiled function starts
};

// Writes one C function per discovered function into `dir`: gen_NNNN.c chunks, funcs.h and table.c. `loaded`: code seen in
// memory in earlier sessions, each translated for the address where it was.
bool emit_c(const Dol& dol, const Analysis& an, const std::vector<Section>& loaded, const std::string& dir, EmitStats* stats,
            std::string* error);

}  // namespace ppc
