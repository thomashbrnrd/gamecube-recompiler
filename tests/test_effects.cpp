// register_effects against the semantics: on random states, an instruction changes no register that it does not
// declare, and gives the same result whatever is in the registers it does not declare to read.
#include <cstdio>
#include <cstring>
#include <random>

#include "effects.hpp"
#include "interp.hpp"
#include "ppc_sem.h"

using namespace ppc;

namespace {

std::mt19937_64 g_rng(1);

uint64_t random_register(int r) {
  const uint64_t v = g_rng();
  if (r >= kXerSo && r <= kXerCa) return v & 1;
  if (r >= kGqr) return v & 0x3F073F07;  // the fields that exist
  if (r < kPs0) return 0x80000000u + (v % 0x100000 & ~7u);  // any one may be an address
  if (r < kCrf) return ppc_f64_bits(double(int64_t(v % 2000001) - 1000000) / 64);
  return v;
}

// Register r of the state, as raw bits.
uint64_t get(const PPCState& s, int r) {
  if (r < kPs0) return s.gpr[r];
  if (r < kPs1) return ppc_f64_bits(s.ps[r - kPs0][0]);
  if (r < kCrf) return ppc_f64_bits(s.ps[r - kPs1][1]);
  if (r < kLr) return ppc_field(&s, uint32_t(r - kCrf));
  switch (r) {
    case kLr: return s.lr;
    case kCtr: return s.ctr;
    case kXerSo: return s.xer_so;
    case kXerOv: return s.xer_ov;
    case kXerCa: return s.xer_ca;
    default: return s.spr[PPC_SPR_GQR0 + r - kGqr];
  }
}

void set(PPCState& s, int r, uint64_t v) {
  if (r < kPs0) s.gpr[r] = uint32_t(v);
  else if (r < kPs1) s.ps[r - kPs0][0] = ppc_bits_f64(v);
  else if (r < kCrf) s.ps[r - kPs1][1] = ppc_bits_f64(v);
  else if (r < kLr) ppc_set_cr_field(&s, uint32_t(r - kCrf), uint32_t(v & 15));
  else if (r == kLr) s.lr = uint32_t(v);
  else if (r == kCtr) s.ctr = uint32_t(v);
  else if (r == kXerSo) s.xer_so = uint32_t(v);
  else if (r == kXerOv) s.xer_ov = uint32_t(v);
  else if (r == kXerCa) s.xer_ca = uint32_t(v);
  else s.spr[PPC_SPR_GQR0 + r - kGqr] = uint32_t(v);
}

constexpr uint32_t kUsed = 0x210000;  // the addresses above plus or minus a 16-bit displacement, or two of them added

}  // namespace

int main() {
  uint8_t *l2c, *ram = ppc_alloc_ram(&l2c);
  for (uint32_t i = 0; i < kUsed; i += 4) {  // plausible floats, big-endian
    const uint32_t v = __builtin_bswap32(ppc_f32_bits(float(int32_t(g_rng() % 2000001) - 1000000) / 64));
    std::memcpy(ram + i, &v, 4);
  }
  int failures = 0, words = 0;
  int seen[size_t(Op::count)] = {};
  auto s0 = std::make_unique<PPCState>(), s1 = std::make_unique<PPCState>(), s2 = std::make_unique<PPCState>();
  std::vector<uint8_t> before(64), after(64);
  for (int tries = 0; tries < 2000000; ++tries) {
    uint32_t w = uint32_t(g_rng());
    if (tries % 2) {  // the opcodes with many instructions, seldom drawn whole
      const uint32_t groups[] = {4, 19, 31, 59, 63};
      w = (w & 0x03FFFFFFu) | groups[g_rng() % 5] << 26;
      if (tries % 4 == 1 && w >> 26 == 31) w = (w & ~0x7FEu) | uint32_t(g_rng() % 1024) << 1;
    }
    const Op op = decode(w);
    RegSet reads, writes;
    if (!register_effects(op, w, &reads, &writes) || seen[size_t(op)] >= 400) continue;
    ++seen[size_t(op)];
    ++words;
    std::memset(s0.get(), 0, sizeof *s0);
    ppc_init_state(s0.get());
    s0->ram = ram;
    s0->l2c = l2c;
    s0->pc = 0x80001000;
    for (int r = 0; r < kRegCount; ++r) set(*s0, r, random_register(r));
    *s1 = *s2 = *s0;
    s1->self = s1.get();
    s2->self = s2.get();
    for (int r = 0; r < kRegCount; ++r)
      if (!(reads >> r & 1)) set(*s2, r, random_register(r));
    const auto changed = std::make_unique<PPCState>(*s2);
    // Stores: both runs must write the same thing at the same place, seen by hashing what the first one touched.
    static std::vector<uint8_t> image(ram, ram + kUsed), first;
    execute(s1.get(), w);
    first.assign(ram, ram + kUsed);
    std::memcpy(ram, image.data(), kUsed);
    execute(s2.get(), w);
    const bool same_memory = !std::memcmp(ram, first.data(), kUsed);
    std::memcpy(ram, image.data(), kUsed);
    bool ok = same_memory;
    int bad = -1;
    for (int r = 0; r < kRegCount; ++r) {
      const bool written = writes >> r & 1;
      const bool good = written ? get(*s1, r) == get(*s2, r)
                                : get(*s1, r) == get(*s0, r) && get(*s2, r) == get(*changed, r);
      if (!good) ok = false, bad = r;
    }
    if (!ok && ++failures < 20)
      std::printf("FAIL %s %08X: %s\n", op_name(op), w,
                  bad < 0 ? "memory" : copy_register(bad, "s", "g").c_str());
  }
  int ops = 0;
  for (int n : seen) ops += n > 0;
  std::printf("%d instructions checked, %d kinds, %d failures\n", words, ops, failures);
  return failures != 0;
}
