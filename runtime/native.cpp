// Recompiled code at run time: calls the recompiler could not bind, OS threads as fibers, interrupts.
//
// A guest call is a native call, so each OS thread needs its own native stack: a fiber. Only one fiber runs at
// a time, which keeps runs deterministic. A thread is suspended where its context is saved (OSSaveContext, or
// an interrupt taken at a safe point) and resumed by OSLoadContext with a longjmp back to that point.
#include <setjmp.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <vector>

#include "interp.hpp"
#include "ppc_runtime.h"
#include "ppc_sem.h"
#include "runtime.hpp"

extern "C" const uint32_t ppc_gen_save_context;
extern "C" const uint32_t ppc_gen_load_context;

namespace {

// ---- fibers (arm64) ----

#if defined(__aarch64__)
#if defined(__APPLE__)
#define FIBER_SYM(name) "_" #name
#else
#define FIBER_SYM(name) #name
#endif
// Saves the callee-saved registers on the current stack, stores sp in *from, switches to `to` and restores.
asm(".text\n.p2align 2\n.globl " FIBER_SYM(fiber_switch) "\n" FIBER_SYM(fiber_switch) ":\n"
    "  sub sp, sp, #160\n"
    "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n"
    "  stp x25, x26, [sp, #48]\n  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
    "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
    "  mov x9, sp\n  str x9, [x0]\n  mov sp, x1\n"
    "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n"
    "  ldp x25, x26, [sp, #48]\n  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
    "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
    "  add sp, sp, #160\n  ret\n"
    // First switch to a new fiber lands here: x19 = argument, x20 = function.
    ".globl " FIBER_SYM(fiber_entry) "\n" FIBER_SYM(fiber_entry) ":\n"
    "  mov x0, x19\n  blr x20\n  brk #0\n");
#else
#error "fibers are only implemented for arm64"
#endif

extern "C" void fiber_switch(void** from_sp, void* to_sp);
extern "C" void fiber_entry();

constexpr size_t kFiberStack = 8 << 20;  // the renderer (Metal through WebGPU) runs on the game thread that draws

struct Fiber {
  void* sp = nullptr;
  std::unique_ptr<uint8_t[]> stack;
};

// Where a saved OSContext continues: the fiber, the guest pc of the save point and a jump buffer in a frame
// of that fiber that stays live while the thread is suspended.
struct Resume {
  Fiber* fiber;
  uint32_t pc;
  jmp_buf buf;
};

PPCState* g_state;
Fiber g_main;
Fiber* g_current = &g_main;
std::vector<std::unique_ptr<Fiber>> g_fibers;
std::map<uint32_t, Resume> g_resumes;  // by OSContext address
Resume* g_pending = nullptr;           // where the fiber being switched to continues

[[noreturn]] void fatal(const char* what, uint32_t value) {
  std::fprintf(stderr, "fatal: %s %08X\n", what, value);
  std::exit(1);
}

Resume* bind(uint32_t ctx, uint32_t pc) {
  Resume& r = g_resumes[ctx];
  r.fiber = g_current;
  r.pc = pc;
  return &r;
}

[[noreturn]] void switch_to(Fiber* to, Resume* resume) {
  Fiber* from = g_current;
  g_pending = resume;
  g_current = to;
  fiber_switch(&from->sp, to->sp);
  // Switched back to `from`, by OSLoadContext of one of its saved contexts.
  Resume* r = g_pending;
  g_pending = nullptr;
  if (!r) fatal("fiber resumed without a context", 0);
  _longjmp(r->buf, 1);
}

// A new OS thread: its registers are loaded, it starts at its entry point and returns into OSExitThread.
void thread_main(Fiber*) {
  PPCState* s = g_state;
  ppc_call(s, s->pc, s->lr);
  ppc_call(s, s->lr & ~3u, 0);
  fatal("OS thread exit returned", s->pc);
}

[[noreturn]] void start_thread() {
  Fiber* f = nullptr;
  for (auto& candidate : g_fibers) {  // reuse a fiber no saved context refers to any more
    bool bound = candidate.get() == g_current;
    for (const auto& [_, r] : g_resumes) bound = bound || r.fiber == candidate.get();
    if (!bound) f = candidate.get();
  }
  if (!f) {
    g_fibers.push_back(std::make_unique<Fiber>());
    f = g_fibers.back().get();
    f->stack.reset(new uint8_t[kFiberStack]);
  }
  auto* frame = reinterpret_cast<uint64_t*>((reinterpret_cast<uintptr_t>(f->stack.get()) + kFiberStack - 160) & ~uintptr_t(15));
  std::fill(frame, frame + 20, 0);
  frame[0] = reinterpret_cast<uint64_t>(f);            // x19
  frame[1] = reinterpret_cast<uint64_t>(&thread_main);  // x20
  frame[11] = reinterpret_cast<uint64_t>(&fiber_entry);  // x30
  f->sp = frame;
  Fiber* from = g_current;
  g_current = f;
  fiber_switch(&from->sp, f->sp);
  Resume* r = g_pending;
  g_pending = nullptr;
  if (!r) fatal("fiber resumed without a context", 0);
  _longjmp(r->buf, 1);
}

// Interrupt taken in interpreted code: the handler runs on in the interpreter loop of the caller.
uint32_t pending_vector(PPCState* s, bool idle) { return hardware().pending_exception(s, idle); }

}  // namespace

extern "C" void ppc_load_context(PPCState* s) {
  const uint32_t ctx = s->gpr[3];
  // The game's own code restores the registers, recompiled with its final rfi only setting PC and MSR.
  static const PPCFunc restore = ppc_lookup(ppc_gen_load_context);
  restore(s);
  s->pc = s->npc;
  auto it = g_resumes.find(ctx);
  static const bool trace = std::getenv("PPC_TRACE_CONTEXTS") != nullptr;  // read once: runs per thread switch
  if (trace)
    std::fprintf(stderr, "load context %08X srr0 %08X: %s\n", ctx, s->pc,
                 it == g_resumes.end() ? "unknown" : it->second.pc == s->pc ? "resume" : "stale");
  if (it != g_resumes.end() && it->second.pc == s->pc) {
    if (it->second.fiber == g_current) _longjmp(it->second.buf, 1);
    switch_to(it->second.fiber, &it->second);
  }
  // A context that was never saved here is a thread that has not run yet.
  if (it != g_resumes.end()) g_resumes.erase(it);
  start_thread();
}

extern "C" jmp_buf* ppc_save_point(PPCState* s, uint32_t resume_pc) { return &bind(s->gpr[3], resume_pc)->buf; }

extern "C" void ppc_safepoint(PPCState* s, uint32_t pc, int idle) {
  const uint32_t vector = pending_vector(s, idle);
  if (!vector) return;
  Resume* r = bind(current_os_context(s), pc);
  if (_setjmp(r->buf)) return;  // the handler resumed the interrupted context
  log_exception(vector, pc);
  ppc_exception(s, vector, pc);
  ppc_call(s, s->npc, pc);
}

// PPC_TRACE_TAIL=N: the last N interpreted instructions (pc, r1, lr), printed when the run stops.
namespace {
struct TailStep {
  uint32_t pc, r1, lr;
};
std::vector<TailStep> g_tail;
uint64_t g_tail_next = 0;
}  // namespace

extern "C" void native_print_tail() {
  for (size_t i = 0; i < g_tail.size(); ++i) {
    const TailStep& t = g_tail[(g_tail_next + i) % g_tail.size()];
    if (!t.pc) continue;
    const char* kind = t.pc & 1 ? "native call" : t.pc & 2 ? "returned to" : "interpreted";
    std::fprintf(stderr, "  %-12s %08X  r1 %08X  %s %08X\n", kind, t.pc & ~3u, t.r1, t.pc & 2 ? "ctr" : "lr", t.lr);
  }
}

extern "C" void ppc_call(PPCState* s, uint32_t target, uint32_t return_pc) {
  static const bool tail_init = [] {
    if (const char* n = std::getenv("PPC_TRACE_TAIL")) g_tail.resize(std::strtoul(n, nullptr, 0));
    return true;
  }();
  (void)tail_init;
  g_state = s;
  if (target == ppc_gen_load_context) ppc_load_context(s);
  if (target == ppc_gen_save_context) fatal("OSSaveContext called indirectly", target);
  if (PPCFunc fn = ppc_lookup(target)) {
    fn(s);
    return;
  }
  // Interpret until the code returns. The stack pointer check keeps a recursive call through the same return
  // address from stopping early.
  const uint32_t sp = s->gpr[1];
  s->pc = target;
  volatile bool after_rfi = false;  // also set when a saved context resumes here, as after its rfi
  for (;;) {
    if (s->pc == return_pc && s->gpr[1] >= sp) return;
    if (s->pc == ppc_gen_load_context) ppc_load_context(s);
    if (s->pc == ppc_gen_save_context && _setjmp(bind(s->gpr[3], s->lr)->buf)) {
      after_rfi = true;
      continue;
    }
    if (!after_rfi && is_spin_loop(s->pc)) {
      if (const uint32_t vector = pending_vector(s, true)) {
        if (_setjmp(bind(current_os_context(s), s->pc)->buf)) {
          after_rfi = true;
          continue;
        }
        log_exception(vector, s->pc);
        ppc_exception(s, vector, s->pc);
        s->pc = s->npc;
      }
    }
    // Interpreted code (exception vectors, handlers) calling recompiled code runs it natively; its blr returns
    // here, with LR holding where execution continues.
    if (PPCFunc fn = ppc_lookup(s->pc)) {
      if (!g_tail.empty()) g_tail[g_tail_next++ % g_tail.size()] = {s->pc | 1, s->gpr[1], s->lr};  // native call
      fn(s);
      if (!g_tail.empty()) g_tail[g_tail_next++ % g_tail.size()] = {s->lr | 2, s->gpr[1], s->ctr};  // its return
      s->pc = s->lr & ~3u;
      after_rfi = false;
      continue;
    }
    const uint32_t w = ppc_read32(s, s->pc);
    if (!g_tail.empty()) g_tail[g_tail_next++ % g_tail.size()] = {s->pc, s->gpr[1], s->lr};
    ppc::execute(s, w);
    after_rfi = is_rfi(w);
    if (is_mtmsr(w)) {
      if (const uint32_t vector = pending_vector(s, false)) {
        if (_setjmp(bind(current_os_context(s), s->pc)->buf)) {
          after_rfi = true;
          continue;
        }
        log_exception(vector, s->pc);
        ppc_exception(s, vector, s->pc);
        s->pc = s->npc;
      }
    }
  }
}
