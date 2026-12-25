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

// OS functions the runtime takes over, recognised by their code rather than by address. 0 when absent.
struct OsFunctions {
  bool saves(uint32_t f) const { return f && (f == save_context || f == save_jump); }
  bool loads(uint32_t f) const { return f && (f == load_context || f == load_jump); }

  uint32_t save_context = 0;  // OSSaveContext: returns 0, and 1 when the context is resumed
  uint32_t load_context = 0;  // OSLoadContext: restores a context and jumps to it with rfi
  uint32_t save_jump = 0;     // setjmp of the CodeWarrior library; some games build their own threads on it
  uint32_t load_jump = 0;     // longjmp
};

// Whether a jump from `from` to `to` can be the end of a wait loop headed by `to`: such loops are short.
inline bool loops_back(uint32_t from, uint32_t to) { return from - to < 128; }

// The heads of the loops that wait for an interrupt, which must be delivered there, and whether they are idle: only
// loads, compares and arithmetic, so that the clock may jump to the next hardware event. The others do some work until
// a variable changes.
using WaitLoops = std::map<uint32_t, bool>;

struct Analysis {
  std::map<uint32_t, Function> functions;
  size_t text_words = 0;
  size_t covered_words = 0;
  WaitLoops wait_loops;
  OsFunctions os;
};

Analysis analyze(const Dol& dol);

const char* origin_name(Origin o);

}  // namespace ppc
