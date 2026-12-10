#include "emit_c.hpp"

#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>

#include "ppc_decode.hpp"

namespace ppc {
namespace {

// About 16 KiB of guest code per file, enough files to keep every core busy.
constexpr size_t kInstructionsPerFile = 4096;

void put(std::string& out, const char* fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  const int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  out.append(buf, size_t(n));
}

bool always_taken(uint32_t w) { return (ppc_bo(w) & 0x14) == 0x14; }

class FunctionEmitter {
 public:
  FunctionEmitter(const Dol& dol, const Analysis& an, const std::set<uint32_t>& spin_loops, const Function& f,
                  EmitStats& stats, std::string& out)
      : dol_(dol), an_(an), spin_loops_(spin_loops), f_(f), stats_(stats), out_(out) {}

  void run() {
    collect_labels();
    put(out_, "void f_%08X(PPCState* s) {\n", f_.start);
    // Where the function returns to. A jump out of its middle (unresolved bctr, branch to unknown code) is handed
    // to the interpreter until the function returns there; LR itself may by then hold an inner call's return.
    put(out_, "  const uint32_t lr0 = s->lr;\n  (void)lr0;\n");
    bool falls_through = true;
    for (uint32_t a = f_.start; a < f_.end; a += 4) {
      const uint32_t w = *dol_.read32(a);
      if (labels_.count(a)) put(out_, "L_%08X:\n", a);
      if (spin_loops_.count(a)) put(out_, "  ppc_safepoint(s, 0x%08Xu, 1);\n", a);
      falls_through = emit(a, w);
      ++stats_.instructions;
    }
    if (falls_through) {
      transfer(f_.end, "lr0");
      put(out_, "  return;\n");
    }
    put(out_, "}\n\n");
  }

 private:
  bool inside(uint32_t t) const { return t >= f_.start && t < f_.end; }

  void collect_labels() {
    for (uint32_t a = f_.start; a < f_.end; a += 4) {
      const uint32_t w = *dol_.read32(a);
      const Op op = decode(w);
      if ((op == Op::b || op == Op::bc) && !ppc_lk(w) && inside(ppc_branch_target(w, a)))
        labels_.insert(ppc_branch_target(w, a));
    }
    for (const auto& jt : f_.jump_tables)
      for (uint32_t t : jt.targets)
        if (inside(t)) labels_.insert(t);
  }

  // Calls `target` as a function that returns to `ret` (a C expression).
  void transfer(uint32_t target, const char* ret) {
    if (target == an_.os.load_context) {
      put(out_, "  ppc_load_context(s);\n");
    } else if (an_.functions.count(target)) {
      put(out_, "  f_%08X(s);\n", target);
    } else {
      ++stats_.dynamic_transfers;
      put(out_, "  ppc_call(s, 0x%08Xu, %s);\n", target, ret);
    }
  }

  // Jump to `target` from inside the function: a goto, or a tail call.
  void jump(uint32_t target) {
    if (inside(target)) {
      put(out_, "  goto L_%08X;\n", target);
    } else {
      transfer(target, "lr0");
      put(out_, "  return;\n");
    }
  }

  const JumpTable* jump_table_at(uint32_t a) const {
    for (const auto& jt : f_.jump_tables)
      if (jt.bctr == a) return &jt;
    return nullptr;
  }

  // Emits one instruction; returns whether execution can continue at the next address.
  bool emit(uint32_t a, uint32_t w) {
    const Op op = decode(w);
    switch (op) {
      case Op::b: {
        const uint32_t t = ppc_branch_target(w, a);
        if (ppc_lk(w)) {
          put(out_, "  s->lr = 0x%08Xu;\n", a + 4);
          if (t == an_.os.save_context) {
            put(out_, "  if (!_setjmp(*ppc_save_point(s, 0x%08Xu))) f_%08X(s);\n", a + 4, t);
            return true;
          }
          transfer(t, "s->lr");
          return t != an_.os.load_context;
        }
        jump(t);
        return false;
      }
      case Op::bc: {
        const uint32_t t = ppc_branch_target(w, a);
        if (ppc_lk(w)) {
          // bcl to the next instruction only reads the pc into LR.
          put(out_, "  { int taken = ppc_bc_taken(s, 0x%08Xu); s->lr = 0x%08Xu; (void)taken;\n", w, a + 4);
          if (t != a + 4) {
            put(out_, "  if (taken) {\n");
            transfer(t, "s->lr");
            put(out_, "  }\n");
          }
          put(out_, "  }\n");
          return true;
        }
        if (always_taken(w)) {
          jump(t);
          return false;
        }
        put(out_, "  if (ppc_bc_taken(s, 0x%08Xu)) {\n", w);
        jump(t);
        put(out_, "  }\n");
        return true;
      }
      case Op::bclr:
        if (ppc_lk(w)) {
          put(out_, "  { uint32_t t = s->lr & ~3u; int taken = ppc_bc_taken(s, 0x%08Xu); s->lr = 0x%08Xu;\n", w, a + 4);
          put(out_, "  if (taken) ppc_call(s, t, 0x%08Xu); }\n", a + 4);
          return true;
        }
        if (always_taken(w)) {
          put(out_, "  return;\n");
          return false;
        }
        put(out_, "  if (ppc_bc_taken(s, 0x%08Xu)) return;\n", w);
        return true;
      case Op::bcctr: {
        const bool always = ppc_bo(w) & 16;
        if (ppc_lk(w)) {
          put(out_, "  { uint32_t t = s->ctr & ~3u; int taken = ppc_bcctr_taken(s, 0x%08Xu); s->lr = 0x%08Xu;\n", w, a + 4);
          put(out_, "  if (taken) ppc_call(s, t, 0x%08Xu); }\n", a + 4);
          return true;
        }
        if (!always) put(out_, "  if (ppc_bcctr_taken(s, 0x%08Xu)) {\n", w);
        if (const JumpTable* jt = jump_table_at(a)) {
          put(out_, "  switch (s->ctr) {\n");
          std::set<uint32_t> seen;
          for (uint32_t t : jt->targets) {
            if (!seen.insert(t).second) continue;
            put(out_, "  case 0x%08Xu:\n", t);
            jump(t);
          }
          put(out_, "  }\n");
        }
        ++stats_.dynamic_transfers;
        put(out_, "  ppc_call(s, s->ctr & ~3u, lr0);\n  return;\n");
        if (!always) put(out_, "  }\n");
        return !always;
      }
      case Op::sc:
        put(out_, "  s->pc = 0x%08Xu;\n  ppc_op_sc(s, 0x%08Xu);\n  ppc_call(s, s->npc, 0x%08Xu);\n", a, w, a + 4);
        return true;
      case Op::rfi:
        // OSLoadContext only restores the context: the runtime resumes the thread it belongs to.
        if (f_.start == an_.os.load_context) {
          put(out_, "  ppc_op_rfi(s, 0x%08Xu);\n  return;\n", w);
          return false;
        }
        // A jump to SRR0: the OS uses it to enter real mode and to switch thread contexts.
        ++stats_.dynamic_transfers;
        put(out_, "  ppc_op_rfi(s, 0x%08Xu);\n  ppc_call(s, s->npc, s->lr);\n  return;\n", w);
        return false;
      case Op::mtmsr:
        put(out_, "  ppc_op_mtmsr(s, 0x%08Xu);\n  ppc_safepoint(s, 0x%08Xu, 0);\n", w, a + 4);
        return true;
      case Op::tw:
      case Op::twi:
      case Op::invalid:
        put(out_, "  s->pc = 0x%08Xu;\n  ppc_op_%s(s, 0x%08Xu);\n", a, op_name(op), w);
        return true;
      default:
        put(out_, "  ppc_op_%s(s, 0x%08Xu);\n", op_name(op), w);
        return true;
    }
  }

  const Dol& dol_;
  const Analysis& an_;
  const std::set<uint32_t>& spin_loops_;
  const Function& f_;
  EmitStats& stats_;
  std::string& out_;
  std::set<uint32_t> labels_;
};

bool write_file(const std::filesystem::path& path, const std::string& text, std::string* error) {
  std::ofstream out(path, std::ios::binary);
  out << text;
  if (!out) {
    *error = "cannot write " + path.string();
    return false;
  }
  return true;
}

}  // namespace

bool emit_c(const Dol& dol, const Analysis& an, const std::string& dir, EmitStats* stats, std::string* error) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::create_directories(dir, ec);
  for (const auto& entry : fs::directory_iterator(dir, ec))
    if (entry.path().extension() == ".c") fs::remove(entry.path(), ec);

  const char* header = "#include \"ppc_sem.h\"\n#include \"ppc_runtime.h\"\n#include \"funcs.h\"\n\n";
  std::string funcs = "#pragma once\n#include \"ppc_state.h\"\n\n";
  std::string table = "#include \"ppc_runtime.h\"\n#include \"funcs.h\"\n\nconst PPCFuncEntry ppc_gen_functions[] = {\n";
  std::string chunk;
  size_t in_chunk = 0;  // guest instructions
  auto flush = [&]() {
    if (!in_chunk) return true;
    char name[32];
    std::snprintf(name, sizeof name, "gen_%04zu.c", stats->files++);
    in_chunk = 0;
    const bool ok = write_file(fs::path(dir) / name, header + chunk, error);
    chunk.clear();
    return ok;
  };

  const std::set<uint32_t> spin_loops(an.spin_loops.begin(), an.spin_loops.end());
  for (const auto& [start, f] : an.functions) {
    put(funcs, "void f_%08X(PPCState* s);\n", start);
    put(table, "  {0x%08Xu, f_%08X},\n", start, start);
    FunctionEmitter(dol, an, spin_loops, f, *stats, chunk).run();
    ++stats->functions;
    in_chunk += (f.end - f.start) / 4;
    if (in_chunk >= kInstructionsPerFile && !flush()) return false;
  }
  if (!flush()) return false;
  put(table, "};\nconst size_t ppc_gen_function_count = %zu;\n\nconst uint32_t ppc_gen_spin_loops[] = {\n",
      an.functions.size());
  for (uint32_t a : an.spin_loops) put(table, "  0x%08Xu,\n", a);
  put(table, "};\nconst size_t ppc_gen_spin_loop_count = %zu;\n", an.spin_loops.size());
  put(table, "const uint32_t ppc_gen_save_context = 0x%08Xu;\nconst uint32_t ppc_gen_load_context = 0x%08Xu;\n",
      an.os.save_context, an.os.load_context);
  put(table, "const uint32_t ppc_gen_entry = 0x%08Xu;\n", dol.entry);
  return write_file(fs::path(dir) / "funcs.h", funcs, error) && write_file(fs::path(dir) / "table.c", table, error);
}

}  // namespace ppc
