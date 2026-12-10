#include "analysis.hpp"

#include <algorithm>
#include <deque>
#include <optional>

#include "ppc_decode.hpp"

namespace ppc {

namespace {

constexpr uint32_t kSprCtr = 9;

bool is_code(const Dol& dol, uint32_t addr) {
  if (addr & 3 || !dol.is_text(addr)) return false;
  const auto w = dol.read32(addr);
  return w && *w != 0 && decode(*w) != Op::invalid;
}

bool branch_always(uint32_t w) { return (ppc_bo(w) & 0x14) == 0x14; }

// Register written by an instruction, or -1. Only the ops that matter for jump-table matching.
int dest_reg(Op op, uint32_t w) {
  switch (op) {
    case Op::addi: case Op::addis: case Op::addic: case Op::addic_rc: case Op::subfic: case Op::mulli:
    case Op::add: case Op::subf: case Op::neg: case Op::mullw: case Op::divw: case Op::divwu:
    case Op::lbz: case Op::lhz: case Op::lha: case Op::lwz: case Op::lbzx: case Op::lhzx: case Op::lhax:
    case Op::lwzx: case Op::mfspr:
      return int(ppc_rD(w));
    case Op::ori: case Op::oris: case Op::xori: case Op::xoris: case Op::andi_rc: case Op::andis_rc:
    case Op::and_: case Op::andc: case Op::or_: case Op::orc: case Op::xor_: case Op::nand: case Op::nor:
    case Op::eqv: case Op::extsb: case Op::extsh: case Op::cntlzw: case Op::rlwimi: case Op::rlwinm:
    case Op::rlwnm: case Op::slw: case Op::srw: case Op::sraw: case Op::srawi:
      return int(ppc_rA(w));
    default:
      return -1;
  }
}

// MWCC switch pattern, in any instruction order:
//   cmplwi rI, N ; bgt default ; lis rT, tbl@ha ; addi rT, rT, tbl@l ; slwi rO, rI, 2 ;
//   lwzx rC, rT, rO ; mtctr rC ; bctr
std::optional<JumpTable> find_jump_table(const Dol& dol, uint32_t bctr, uint32_t func_start) {
  constexpr int kWindow = 32;
  std::vector<uint32_t> back;  // back[0] is the instruction just before bctr
  for (int i = 1; i <= kWindow && bctr - 4 * i >= func_start; ++i) back.push_back(*dol.read32(bctr - 4 * i));

  // Nearest instruction at or after `from` (going backwards) that writes `reg`.
  auto def = [&](int reg, size_t from) -> std::optional<size_t> {
    for (size_t i = from; i < back.size(); ++i)
      if (dest_reg(decode(back[i]), back[i]) == reg) return i;
    return std::nullopt;
  };

  std::optional<size_t> mtctr;
  for (size_t i = 0; i < back.size() && !mtctr; ++i)
    if (decode(back[i]) == Op::mtspr && ppc_spr(back[i]) == kSprCtr) mtctr = i;
  if (!mtctr) return std::nullopt;
  const auto load = def(int(ppc_rS(back[*mtctr])), *mtctr + 1);
  if (!load || decode(back[*load]) != Op::lwzx) return std::nullopt;

  const int ra = int(ppc_rA(back[*load])), rb = int(ppc_rB(back[*load]));
  for (auto [base, off] : {std::pair{ra, rb}, std::pair{rb, ra}}) {
    const auto shift = def(off, *load + 1);
    if (!shift || decode(back[*shift]) != Op::rlwinm || ppc_sh(back[*shift]) != 2) continue;
    const auto lo = def(base, *load + 1);
    if (!lo || decode(back[*lo]) != Op::addi) continue;
    const auto hi = def(int(ppc_rA(back[*lo])), *lo + 1);
    if (!hi || decode(back[*hi]) != Op::addis || ppc_rA(back[*hi]) != 0) continue;

    const int idx = int(ppc_rS(back[*shift]));
    std::optional<uint32_t> bound;
    for (size_t i = 0; i < back.size() && !bound; ++i)
      if (decode(back[i]) == Op::cmpli && int(ppc_rA(back[i])) == idx) bound = ppc_uimm(back[i]);
    if (!bound) continue;

    JumpTable jt{bctr, (ppc_uimm(back[*hi]) << 16) + uint32_t(ppc_simm(back[*lo])), {}};
    bool ok = true;
    for (uint32_t i = 0; i <= *bound && ok; ++i) {
      const auto t = dol.read32(jt.table + 4 * i);
      ok = t && is_code(dol, *t);
      if (ok) jt.targets.push_back(*t);
    }
    if (ok) return jt;
  }
  return std::nullopt;
}

class Analyzer {
 public:
  explicit Analyzer(const Dol& dol) : dol_(dol) {}

  Analysis run() {
    seed(dol_.entry, Origin::entry);
    for (uint32_t a : linear_call_targets()) seed(a, Origin::call);
    trace_to_fixpoint();

    for (uint32_t a : pointer_candidates())
      if (!covered(a)) {
        seed(a, Origin::pointer);
        trace_to_fixpoint();
      }

    // Code nothing calls, found between functions. Some games keep data in their text section: a start whose
    // flow runs into an invalid word is data that happens to decode, and is left out (if it was code after all,
    // the runtime interprets it).
    for (const auto& s : dol_.sections) {
      if (!s.is_text) continue;
      for (uint32_t a = s.address; a < s.address + s.size; a += 4)
        if (!covered(a) && is_code(dol_, a) && !trace(a, Origin::gap).hit_invalid) {
          seed(a, Origin::gap);
          trace_to_fixpoint();
        }
    }

    // Final pass: every function sees the complete set of starts, so tail calls are classified consistently.
    result_.functions.clear();
    for (const auto& [start, origin] : starts_) result_.functions.emplace(start, trace(start, origin));
    compute_coverage();
    return std::move(result_);
  }

 private:
  void seed(uint32_t addr, Origin origin) {
    if (is_code(dol_, addr) && starts_.emplace(addr, origin).second) pending_.push_back(addr);
  }

  void trace_to_fixpoint() {
    while (!pending_.empty()) {
      const uint32_t start = pending_.front();
      pending_.pop_front();
      Function f = trace(start, starts_.at(start));
      for (uint32_t t : f.tail_calls) seed(t, Origin::call);
      for (uint32_t t : f.calls) seed(t, Origin::call);
      mark(f);
      result_.functions[start] = std::move(f);
    }
  }

  uint32_t next_start_after(uint32_t start) const {
    auto it = starts_.upper_bound(start);
    return it == starts_.end() ? UINT32_MAX : it->first;
  }

  Function trace(uint32_t start, Origin origin) {
    Function f{start, start, origin, {}, {}, {}, {}, {}};
    const uint32_t limit = next_start_after(start);
    std::set<uint32_t> visited;
    std::deque<uint32_t> work{start};

    auto jump = [&](uint32_t target) {
      if (target != start && (target < start || target >= limit)) {
        f.tail_calls.push_back(target);
      } else {
        f.labels.insert(target);
        work.push_back(target);
      }
    };

    while (!work.empty()) {
      uint32_t a = work.front();
      work.pop_front();
      while (!visited.count(a)) {
        const auto w = dol_.read32(a);
        if (!w || !dol_.is_text(a) || *w == 0 || decode(*w) == Op::invalid) {
          f.hit_invalid = true;
          break;
        }
        visited.insert(a);
        f.end = std::max(f.end, a + 4);
        const Op op = decode(*w);
        bool falls_through = true;
        switch (op) {
          case Op::b:
            if (ppc_lk(*w)) {
              f.calls.push_back(ppc_branch_target(*w, a));
            } else {
              jump(ppc_branch_target(*w, a));
              falls_through = false;
            }
            break;
          case Op::bc:
            if (ppc_lk(*w)) {
              f.calls.push_back(ppc_branch_target(*w, a));
            } else {
              jump(ppc_branch_target(*w, a));
              falls_through = !branch_always(*w);
            }
            break;
          case Op::bclr:
            falls_through = ppc_lk(*w) || !branch_always(*w);
            break;
          case Op::bcctr:
            if (ppc_lk(*w) || !branch_always(*w)) break;
            falls_through = false;
            if (auto jt = find_jump_table(dol_, a, start)) {
              for (uint32_t t : jt->targets) jump(t);
              f.jump_tables.push_back(std::move(*jt));
            } else {
              f.indirect_jumps.push_back(a);
            }
            break;
          case Op::rfi:
            falls_through = false;
            break;
          default:
            break;
        }
        if (!falls_through) break;
        a += 4;
      }
    }
    return f;
  }

  std::vector<uint32_t> linear_call_targets() const {
    std::vector<uint32_t> out;
    for (const auto& s : dol_.sections) {
      if (!s.is_text) continue;
      for (uint32_t a = s.address; a < s.address + s.size; a += 4) {
        const uint32_t w = *dol_.read32(a);
        const Op op = decode(w);
        if ((op == Op::b || op == Op::bc) && ppc_lk(w)) out.push_back(ppc_branch_target(w, a));
      }
    }
    return out;
  }

  // Code addresses stored in data sections or built with lis/addi: function pointers, vtables, callbacks.
  std::vector<uint32_t> pointer_candidates() const {
    std::set<uint32_t> out;
    for (const auto& s : dol_.sections) {
      for (uint32_t a = s.address; a + 4 <= s.address + s.size; a += 4) {
        const uint32_t w = *dol_.read32(a);
        if (!s.is_text) {
          if (is_code(dol_, w)) out.insert(w);
          continue;
        }
        if (decode(w) != Op::addis || ppc_rA(w) != 0) continue;
        for (int i = 1; i <= 8; ++i) {
          const auto n = dol_.read32(a + 4 * i);
          if (!n) break;
          const Op op = decode(*n);
          if ((op == Op::addi || op == Op::ori) && ppc_rA(*n) == ppc_rD(w)) {
            const uint32_t v = op == Op::addi ? (ppc_uimm(w) << 16) + uint32_t(ppc_simm(*n)) : (ppc_uimm(w) << 16) | ppc_uimm(*n);
            if (is_code(dol_, v)) out.insert(v);
            break;
          }
        }
      }
    }
    return {out.begin(), out.end()};
  }

  void mark(const Function& f) {
    for (uint32_t a = f.start; a < f.end; a += 4) covered_.insert(a);
  }

  bool covered(uint32_t a) const { return covered_.count(a); }

  void compute_coverage() {
    std::set<uint32_t> words;
    for (const auto& [_, f] : result_.functions)
      for (uint32_t a = f.start; a < f.end; a += 4) words.insert(a);
    result_.covered_words = words.size();
    for (const auto& s : dol_.sections)
      if (s.is_text) result_.text_words += s.size / 4;
  }

  const Dol& dol_;
  std::map<uint32_t, Origin> starts_;
  std::deque<uint32_t> pending_;
  std::set<uint32_t> covered_;
  Analysis result_;
};

}  // namespace

// Register effects of the instructions a busy-wait loop may contain, as GPR bitmasks; false for any other.
bool spin_loop_effects(Op op, uint32_t w, uint32_t& reads, uint32_t& writes) {
  auto bit = [](uint32_t r) { return 1u << r; };
  const uint32_t a0 = ppc_rA(w) ? bit(ppc_rA(w)) : 0;  // rA = 0 reads as zero in address computations
  reads = writes = 0;
  switch (op) {
    case Op::lbz: case Op::lhz: case Op::lha: case Op::lwz: reads = a0; writes = bit(ppc_rD(w)); return true;
    case Op::lbzx: case Op::lhzx: case Op::lhax: case Op::lwzx:
      reads = a0 | bit(ppc_rB(w));
      writes = bit(ppc_rD(w));
      return true;
    case Op::cmp: case Op::cmpl: reads = bit(ppc_rA(w)) | bit(ppc_rB(w)); return true;
    case Op::cmpi: case Op::cmpli: reads = bit(ppc_rA(w)); return true;
    case Op::rlwinm: case Op::andi_rc: case Op::andis_rc: case Op::ori: case Op::oris: case Op::extsb:
    case Op::extsh: case Op::cntlzw:
      reads = bit(ppc_rS(w));
      writes = bit(ppc_rA(w));
      return true;
    case Op::rlwimi: reads = bit(ppc_rS(w)) | bit(ppc_rA(w)); writes = bit(ppc_rA(w)); return true;
    case Op::and_: case Op::or_: case Op::xor_:
      reads = bit(ppc_rS(w)) | bit(ppc_rB(w));
      writes = bit(ppc_rA(w));
      return true;
    case Op::addi: case Op::addis: reads = a0; writes = bit(ppc_rD(w)); return true;
    case Op::add: case Op::subf: reads = bit(ppc_rA(w)) | bit(ppc_rB(w)); writes = bit(ppc_rD(w)); return true;
    case Op::b: return !ppc_lk(w);
    case Op::bc: return !ppc_lk(w) && (ppc_bo(w) & 4);  // no CTR decrement: not a counted loop
    default: return false;
  }
}

// A busy-wait loop only re-reads memory: no register carries a value from one iteration to the next.
bool is_spin_loop(const Dol& dol, uint32_t head, uint32_t branch) {
  uint32_t all_writes = 0;
  for (uint32_t a = head; a <= branch; a += 4) {
    const uint32_t w = *dol.read32(a);
    uint32_t r, wr;
    if (!spin_loop_effects(decode(w), w, r, wr)) return false;
    all_writes |= wr;
  }
  uint32_t written = 0;
  for (uint32_t a = head; a <= branch; a += 4) {
    const uint32_t w = *dol.read32(a);
    uint32_t r, wr;
    spin_loop_effects(decode(w), w, r, wr);
    if (r & all_writes & ~written) return false;
    written |= wr;
  }
  return true;
}

void find_spin_loops(const Dol& dol, Analysis& an) {
  constexpr uint32_t kMaxLength = 12;
  std::set<uint32_t> heads;
  for (const auto& [start, f] : an.functions) {
    for (uint32_t a = f.start; a < f.end; a += 4) {
      const uint32_t w = *dol.read32(a);
      const Op op = decode(w);
      if ((op != Op::b && op != Op::bc) || ppc_lk(w)) continue;
      const uint32_t t = ppc_branch_target(w, a);
      if (t > a || t < f.start || (a - t) / 4 >= kMaxLength) continue;
      if (is_spin_loop(dol, t, a)) heads.insert(t);
    }
  }
  an.spin_loops.assign(heads.begin(), heads.end());
}

bool has_words(const Dol& dol, const Function& f, std::initializer_list<uint32_t> words) {
  for (uint32_t a = f.start; a + 4 * words.size() <= f.end; a += 4) {
    bool match = true;
    uint32_t off = 0;
    for (uint32_t w : words) {
      match = match && *dol.read32(a + off) == w;
      off += 4;
    }
    if (match) return true;
  }
  return false;
}

void find_os_functions(const Dol& dol, Analysis& an) {
  for (const auto& [start, f] : an.functions) {
    if (*dol.read32(start) == 0xBDA30034) an.os.save_context = start;  // stmw r13, 0x34(r3)
    // lwz r4, 0x198(r3); mtsrr0 r4; lwz r4, 0x19C(r3); mtsrr1 r4  (SRR0/SRR1 slots of OSContext)
    if (has_words(dol, f, {0x80830198, 0x7C9A03A6, 0x8083019C, 0x7C9B03A6})) an.os.load_context = start;
  }
}

Analysis analyze(const Dol& dol) {
  Analysis an = Analyzer(dol).run();
  find_spin_loops(dol, an);
  find_os_functions(dol, an);
  return an;
}

const char* origin_name(Origin o) {
  switch (o) {
    case Origin::entry: return "entry";
    case Origin::call: return "call";
    case Origin::pointer: return "pointer";
    case Origin::gap: return "gap";
  }
  return "?";
}

}  // namespace ppc
