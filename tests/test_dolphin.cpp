// Our instruction semantics against Dolphin's interpreter, on the cases of tests/data/semantics.bin (made, and its
// format described, by tools/dolphin_semantics.py). Differences we know and keep:
// - FPSCR is not compared: our semantics do not keep it up to date;
// - the non-IEEE mode (FPSCR bit 2) makes results below the smallest normal single zero, ours stay; in that mode
//   Dolphin's reciprocal estimates also lose the sign of zero, infinite and out of range results;
// - a NaN may differ in sign or payload; the unused top half of fctiw's result does not tell a negative zero;
// - fused multiply-adds to single round twice (to double, then single), which can differ by the last bit, or round
//   the largest single to infinity; the negated ones may give the other zero;
// - Dolphin's interpreter departs from the PowerPC manual, and from Dolphin's own recompiler, for ps_abs, the carry of
//   addme and subfme, and fctiw of negative numbers in non-IEEE mode.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "interp.hpp"
#include "ppc_decode.hpp"
#include "ppc_sem.h"

using namespace ppc;

namespace {

constexpr size_t kIn = 96, kOut = 56;
constexpr uint32_t kOutput = 0x80800000, kMemory = 32;

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint64_t be64(const uint8_t* p) { return uint64_t(be32(p)) << 32 | be32(p + 4); }

bool any_of(Op op, std::initializer_list<Op> ops) { return std::find(ops.begin(), ops.end(), op) != ops.end(); }

bool same_float(Op op, bool non_ieee, uint64_t ours, uint64_t dolphin) {
  if (ours == dolphin) return true;
  if (any_of(op, {Op::fctiw, Op::fctiwz})) {
    const int32_t a = int32_t(ours), b = int32_t(dolphin);
    return a == b || (op == Op::fctiw && non_ieee && b < 0 && a == b - 1);
  }
  const double a = ppc_bits_f64(ours), b = ppc_bits_f64(dolphin);
  if (a != a && b != b) return true;
  if (op == Op::ps_abs) return ours == (dolphin & ~(1ull << 63));
  if (non_ieee && b == 0 && std::fabs(a) <= 0x1p-126) return true;
  if (non_ieee && any_of(op, {Op::fres, Op::ps_res})) return std::fabs(a) == std::fabs(b);
  if (any_of(op, {Op::fnmadd, Op::fnmadds, Op::ps_nmadd, Op::fnmsub, Op::fnmsubs, Op::ps_nmsub}) && a == 0 && b == 0) return true;
  if (any_of(op, {Op::fmadds, Op::fmsubs, Op::fnmadds, Op::fnmsubs})) return std::nextafter(float(b), float(a)) == float(a);
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::ifstream in(argv[1], std::ios::binary);
  const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), {});
  if (file.empty() || file.size() % (kIn + kOut)) {
    std::printf("cannot read %s\n", argv[1]);
    return 2;
  }
  uint8_t *l2c, *ram = ppc_alloc_ram(&l2c);
  auto s = std::make_unique<PPCState>();
  std::map<std::string, std::pair<int, int>> kinds;  // failures, cases
  const size_t count = file.size() / (kIn + kOut);
  for (size_t i = 0; i < count; ++i) {
    const uint8_t *r = &file[i * (kIn + kOut)], *want = r + kIn;
    const uint32_t w = be32(r);
    std::memset(s.get(), 0, sizeof *s);
    ppc_init_state(s.get());
    s->ram = ram;
    s->l2c = l2c;
    s->self = s.get();
    s->pc = 0x80010000;
    s->gpr[4] = be32(r + 4), s->gpr[5] = be32(r + 8), s->gpr[3] = be32(r + 12);
    ppc_set_xer(s.get(), be32(r + 16));
    for (uint32_t f = 0; f < 8; ++f) ppc_set_cr_field(s.get(), f, be32(r + 20) >> (28 - 4 * f) & 15);
    s->spr[PPC_SPR_GQR0 + 1] = be32(r + 24);
    s->fpscr = be32(r + 28);
    s->ps[1][0] = 1.5, s->ps[1][1] = -2.5;
    for (int f = 0; f < 6; ++f) s->ps[2 + f / 2][f % 2] = ppc_bits_f64(be64(r + 32 + 8 * f));
    uint8_t* const memory = ram + (kOutput & 0x3FFFFFFF) + i * kOut + kMemory;
    std::memcpy(memory, r + 80, 16);

    execute(s.get(), w);

    uint32_t cr = 0;
    for (uint32_t f = 0; f < 8; ++f) cr = cr << 4 | ppc_field(s.get(), f);
    const Op op = decode(w);
    const bool carry_differs = op == Op::addme || op == Op::subfme;
    const uint32_t got[4] = {s->gpr[3], s->gpr[4], cr, ppc_xer(s.get())};
    const uint64_t fd[2] = {ppc_f64_bits(s->ps[1][0]), ppc_f64_bits(s->ps[1][1])};
    std::string bad;
    static const char* const names[4] = {"rD", "rA", "CR", "XER"};
    char text[200];
    for (int k = 0; k < 4; ++k)
      if ((got[k] ^ be32(want + 4 * k)) & ~(k == 3 && carry_differs ? 1u << 29 : 0)) {
        std::snprintf(text, sizeof text, " %s %08X, Dolphin %08X", names[k], got[k], be32(want + 4 * k));
        bad += text;
      }
    for (int k = 0; k < 2; ++k)
      if (!same_float(op, s->fpscr & 4, fd[k], be64(want + 16 + 8 * k))) {
        std::snprintf(text, sizeof text, " ps%d %016llX, Dolphin %016llX", k, (unsigned long long)fd[k], (unsigned long long)be64(want + 16 + 8 * k));
        bad += text;
      }
    if (std::memcmp(memory, want + kMemory, 16)) bad += " memory";
    auto& kind = kinds[op_name(op)];
    ++kind.second;
    if (bad.empty()) continue;
    if (++kind.first > 3) continue;
    std::printf("FAIL %s %08X rA %08X rB %08X fA %016llX fB %016llX fC %016llX FPSCR %X:%s\n", op_name(op), w, be32(r + 4),
                be32(r + 8), (unsigned long long)be64(r + 32), (unsigned long long)be64(r + 48), (unsigned long long)be64(r + 64),
                be32(r + 28), bad.c_str());
  }
  int failures = 0;
  for (const auto& [name, n] : kinds)
    if (n.first) failures += n.first, std::printf("%s: %d of %d cases differ\n", name.c_str(), n.first, n.second);
  std::printf("%zu cases, %zu instructions, %d failures\n", count, kinds.size(), failures);
  return failures != 0;
}
