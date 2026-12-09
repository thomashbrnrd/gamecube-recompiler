#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include "dol.hpp"

namespace ppc {

enum class Origin : uint8_t {
  entry,       // DOL entry point
  call,        // target of bl
  pointer,     // address stored in data or built with lis/addi, not inside another function
  gap,         // code found between functions that nothing references statically
};

struct JumpTable {
  uint32_t bctr;     // address of the bctr instruction
  uint32_t table;    // address of the table in data
  std::vector<uint32_t> targets;
};

struct Function {
  uint32_t start;
  uint32_t end;  // exclusive
  Origin origin;
  std::set<uint32_t> labels;           // branch targets inside the function
  std::vector<uint32_t> calls;         // bl targets
  std::vector<uint32_t> tail_calls;    // b to another function
  std::vector<JumpTable> jump_tables;
  std::vector<uint32_t> indirect_jumps;  // bctr without a resolved table
  bool hit_invalid = false;
};

struct Analysis {
  std::map<uint32_t, Function> functions;
  size_t text_words = 0;
  size_t covered_words = 0;
};

Analysis analyze(const Dol& dol);

const char* origin_name(Origin o);

}  // namespace ppc
