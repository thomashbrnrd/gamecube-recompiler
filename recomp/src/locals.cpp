#include "locals.hpp"

#include <iterator>
#include <utility>

namespace ppc {
namespace {

constexpr RegSet kAll = (RegSet(1) << kRegCount) - 1;
constexpr RegSet kFprs = RegSet(~0ull) << kPs0;

// A block, with what only the analysis needs.
struct Node {
  Block block;
  std::vector<Node*> next;
  std::vector<Step> steps;
  bool leaves = false;    // may also leave the function
  RegSet may_dirty = 0;   // on entry: modified since the last store, on some path, whether still useful or not
  RegSet live = 0;        // on entry: value used on some path (storing it back is a use)
  RegSet wanted = kAll;   // on entry: value used on every path
};
using Nodes = std::map<uint32_t, Node>;

bool ends_block(uint32_t w) {
  const Op op = decode(w);
  return op == Op::rfi || (!ppc_lk(w) && (op == Op::b || op == Op::bc || op == Op::bclr || op == Op::bcctr));
}

Nodes split(const Dol& dol, const Function& f, const std::set<uint32_t>& spin_loops) {
  auto inside = [&](uint32_t t) { return t >= f.start && t < f.end; };
  Nodes nodes;
  nodes[f.start];
  for (uint32_t a = f.start; a < f.end; a += 4) {
    const uint32_t w = *dol.read32(a);
    const Op op = decode(w);
    if (ends_block(w) && a + 4 < f.end) nodes[a + 4];
    if ((op == Op::b || op == Op::bc) && !ppc_lk(w) && inside(ppc_branch_target(w, a)))
      nodes[ppc_branch_target(w, a)].block.label = true;
  }
  for (const JumpTable& jt : f.jump_tables)
    for (uint32_t t : jt.targets)
      if (inside(t)) nodes[t].block.label = true;
  for (auto it = spin_loops.lower_bound(f.start); it != spin_loops.end() && *it < f.end; ++it)
    nodes[*it].block.safepoint = true;

  for (auto it = nodes.begin(); it != nodes.end(); ++it) {
    Node& n = it->second;
    n.block.end = std::next(it) == nodes.end() ? f.end : std::next(it)->first;
    if (n.block.safepoint) n.steps.push_back({0, 0, true});
    for (uint32_t a = it->first; a < n.block.end; a += 4) n.steps.push_back(register_step(a, *dol.read32(a)));
    auto to = [&](uint32_t t) {
      if (inside(t)) n.next.push_back(&nodes.at(t));
      else n.leaves = true;
    };
    const uint32_t last = n.block.end - 4, w = *dol.read32(last);
    const Op op = decode(w);
    if (!ends_block(w)) {
      to(n.block.end);
      continue;
    }
    if (op == Op::b || op == Op::bc) to(ppc_branch_target(w, last));
    else n.leaves = true;
    for (const JumpTable& jt : f.jump_tables)
      if (jt.bctr == last)
        for (uint32_t t : jt.targets) to(t);
    if (!always_taken(w)) to(n.block.end);
  }
  return nodes;
}

bool grow(RegSet& set, RegSet more) {
  const RegSet before = set;
  set |= more;
  return set != before;
}

bool shrink(RegSet& set, RegSet to) {
  const RegSet before = set;
  set &= to;
  return set != before;
}

// Applies `pass` to every node until none changes. Each pass only grows or only shrinks its sets, so this ends.
template <class Pass>
void settle(Nodes& nodes, Pass pass) {
  for (bool again = true; again;) {
    again = false;
    for (auto& [start, node] : nodes) again |= pass(start, node);
  }
}

// What is dirty once the block has run, given what was before.
RegSet dirty_after(const Node& n, RegSet dirty) {
  for (const Step& st : n.steps) dirty = st.sync ? 0 : dirty | st.writes;
  return dirty;
}

bool find_uses(Node& n) {
  std::vector<RegSet> dirty;  // at each step, what a sync there would store
  RegSet d = n.may_dirty;
  for (const Step& st : n.steps) {
    dirty.push_back(d |= st.writes);
    if (st.sync) d = 0;
  }
  RegSet live = n.leaves ? d : 0, wanted = n.leaves ? d : kAll;
  for (const Node* t : n.next) live |= t->live, wanted &= t->wanted;
  for (size_t i = n.steps.size(); i-- > 0;) {
    const Step& st = n.steps[i];
    if (st.sync) live |= dirty[i], wanted = dirty[i];
    live = (live & ~st.writes) | st.reads;
    wanted = (wanted & ~st.writes) | st.reads;
  }
  const bool grown = grow(n.live, live);
  return shrink(n.wanted, wanted) || grown;
}

}  // namespace

bool always_taken(uint32_t w) {
  const Op op = decode(w);
  if (op == Op::b || op == Op::rfi) return true;
  return op == Op::bcctr ? ppc_bo(w) & 0x10 : (ppc_bo(w) & 0x14) == 0x14;
}

Step register_step(uint32_t addr, uint32_t w) {
  Step st;
  const Op op = decode(w);
  if (!register_effects(op, w, &st.reads, &st.writes)) return {0, 0, true};
  // Calls. Not bcl to the next instruction, which only reads the pc.
  const bool branch = op == Op::b || op == Op::bc || op == Op::bclr || op == Op::bcctr;
  st.sync = branch && ppc_lk(w) && !(op == Op::bc && ppc_branch_target(w, addr) == addr + 4);
  return st;
}

RegSet singles_after(uint32_t addr, uint32_t w, RegSet singles) {
  const Step st = register_step(addr, w);
  if (st.sync) return 0;
  auto of = [&](uint32_t r, int slot) { return bool(singles >> ((slot ? kPs1 : kPs0) + int(r)) & 1); };
  auto a = [&](int slot) { return of(ppc_rA(w), slot); };
  auto b = [&](int slot) { return of(ppc_rB(w), slot); };
  auto c = [&](int slot) { return of(ppc_rC(w), slot); };
  auto both = [&](bool s0, bool s1) {
    const RegSet d0 = reg_bit(kPs0 + int(ppc_rD(w))), d1 = reg_bit(kPs1 + int(ppc_rD(w)));
    return (singles & ~(d0 | d1)) | (s0 ? d0 : 0) | (s1 ? d1 : 0);
  };
  switch (decode(w)) {
    case Op::lfs: case Op::lfsu: case Op::lfsx: case Op::lfsux:
    case Op::psq_l: case Op::psq_lu: case Op::psq_lx: case Op::psq_lux:
    case Op::fadds: case Op::fsubs: case Op::fmuls: case Op::fdivs: case Op::fres: case Op::frsp:
    case Op::fmadds: case Op::fmsubs: case Op::fnmadds: case Op::fnmsubs:
    case Op::ps_add: case Op::ps_sub: case Op::ps_mul: case Op::ps_div: case Op::ps_madd: case Op::ps_msub:
    case Op::ps_nmadd: case Op::ps_nmsub: case Op::ps_madds0: case Op::ps_madds1: case Op::ps_muls0:
    case Op::ps_muls1: case Op::ps_sum0: case Op::ps_sum1: case Op::ps_res: case Op::ps_rsqrte:
      return both(true, true);
    case Op::fmr: case Op::fneg: case Op::fabs: case Op::fnabs: return both(b(0), of(ppc_rD(w), 1));
    case Op::ps_mr: case Op::ps_neg: case Op::ps_abs: case Op::ps_nabs: return both(b(0), b(1));
    case Op::ps_sel: return both(b(0) && c(0), b(1) && c(1));
    case Op::ps_merge00: return both(a(0), b(0));
    case Op::ps_merge01: return both(a(0), b(1));
    case Op::ps_merge10: return both(a(1), b(0));
    case Op::ps_merge11: return both(a(1), b(1));
    default: return singles & ~st.writes;
  }
}

std::map<uint32_t, Block> analyse_blocks(const Dol& dol, const Function& f, const std::set<uint32_t>& spin_loops,
                                         bool locals) {
  Nodes nodes = split(dol, f, spin_loops);
  if (locals) {
    settle(nodes, [](uint32_t, Node& n) {
      bool changed = false;
      const RegSet dirty = dirty_after(n, n.may_dirty);
      for (Node* t : n.next) changed |= grow(t->may_dirty, dirty);
      return changed;
    });
    settle(nodes, [](uint32_t, Node& n) { return find_uses(n); });
    // A register is held on entry when every path will use it, or when some path uses it and it comes from one that
    // holds it: that path may have modified it.
    for (auto& [start, n] : nodes) {
      n.block.valid = n.wanted & n.live;
      n.block.singles = start == f.start ? 0 : kFprs;
    }
    settle(nodes, [&](uint32_t start, Node& n) {
      RegSet valid = n.block.valid, singles = n.block.safepoint ? 0 : n.block.singles;
      for (const Step& st : n.steps) valid = st.sync ? 0 : valid | st.reads | st.writes;
      for (uint32_t a = start; a < n.block.end; a += 4) singles = singles_after(a, *dol.read32(a), singles);
      const RegSet dirty = dirty_after(n, n.block.dirty);
      bool changed = false;
      for (Node* t : n.next) {
        changed |= grow(t->block.valid, valid & t->live);
        changed |= grow(t->block.dirty, dirty & t->live);
        changed |= shrink(t->block.singles, singles);
      }
      return changed;
    });
  }
  std::map<uint32_t, Block> blocks;
  for (const auto& [start, n] : nodes) blocks.emplace(start, n.block);
  return blocks;
}

}  // namespace ppc
