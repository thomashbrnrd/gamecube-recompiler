// Semantics checks on cases where hosts and PowerPC differ or the encoding is easy to get wrong.
// Expected values come from the PowerPC 750 manual, not from another emulator.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

#include "interp.hpp"
#include "ppc_sem.h"

namespace {

int g_failures = 0;

#define CHECK_EQ(actual, expected)                                                                          \
  do {                                                                                                      \
    auto a_ = (actual);                                                                                     \
    auto e_ = (expected);                                                                                   \
    if (!(a_ == e_)) {                                                                                      \
      std::printf("FAIL %s:%d: %s == 0x%llx, expected 0x%llx\n", __FILE__, __LINE__, #actual,              \
                  (unsigned long long)a_, (unsigned long long)e_);                                          \
      ++g_failures;                                                                                         \
    }                                                                                                       \
  } while (0)

struct Cpu {
  uint8_t* l2c;
  uint8_t* ram = ppc_alloc_ram(&l2c);
  PPCState s{};
  Cpu() {
    ppc_init_state(&s);
    s.ram = ram;
    s.l2c = l2c;
    s.pc = 0x80001000;
  }
  void run(uint32_t word) { ppc::execute(&s, word); }
  uint32_t cr0() { return ppc_field(&s, 0); }
};

uint64_t bits(double d) { return ppc_f64_bits(d); }

void integer() {
  Cpu c;
  c.s.gpr[3] = 0x40000001;
  c.run(0x5463103A);  // rlwinm r3,r3,2,0,29
  CHECK_EQ(c.s.gpr[3], 0x4u);
  CHECK_EQ(ppc_mask(30, 1), 0xC0000003u);  // wrap-around mask

  c.s.gpr[3] = 0xFFFFFFFF;
  c.s.gpr[4] = 1;
  c.run(0x7CA32014);  // addc r5,r3,r4
  CHECK_EQ(c.s.gpr[5], 0u);
  CHECK_EQ(c.s.xer_ca, 1u);

  c.s.gpr[3] = 0x7FFFFFFF;
  c.run(0x7CA32615);  // addo. r5,r3,r4
  CHECK_EQ(c.s.gpr[5], 0x80000000u);
  CHECK_EQ(c.s.xer_ov, 1u);
  CHECK_EQ(c.cr0(), 0x9u);  // LT | SO

  c.s.gpr[3] = 5;
  c.s.gpr[4] = 3;
  c.run(0x7CA32010);  // subfc r5,r3,r4: 3 - 5 borrows
  CHECK_EQ(c.s.gpr[5], 0xFFFFFFFEu);
  CHECK_EQ(c.s.xer_ca, 0u);

  c.s.gpr[3] = 0xFFFFFFFF;
  c.run(0x7C640E70);  // srawi r4,r3,1: -1 >> 1 shifts out a 1
  CHECK_EQ(c.s.gpr[4], 0xFFFFFFFFu);
  CHECK_EQ(c.s.xer_ca, 1u);
  c.s.gpr[3] = 0xFFFFFFFC;
  c.run(0x7C640E70);  // -4 >> 1 shifts out a 0
  CHECK_EQ(c.s.gpr[4], 0xFFFFFFFEu);
  CHECK_EQ(c.s.xer_ca, 0u);
}

void branches() {
  Cpu c;
  c.s.xer_so = 0;
  c.s.gpr[3] = 3;
  c.run(0x2C030005);  // cmpwi r3,5
  CHECK_EQ(c.cr0(), 0x8u);

  c.s.pc = 0x80001000;
  c.s.ctr = 2;
  c.run(0x4200FFF8);  // bdnz -8
  CHECK_EQ(c.s.ctr, 1u);
  CHECK_EQ(c.s.pc, 0x80000FF8u);
  c.s.pc = 0x80001000;
  c.run(0x4200FFF8);  // CTR reaches 0: falls through
  CHECK_EQ(c.s.pc, 0x80001004u);
}

void memory() {
  Cpu c;
  c.s.gpr[3] = 0x80000100;
  c.s.gpr[4] = 0x11223344;
  c.run(0x90830000);  // stw r4,0(r3)
  CHECK_EQ(c.ram[0x100], 0x11);
  CHECK_EQ(c.ram[0x103], 0x44);
  c.s.gpr[3] = 0xC0000100;  // uncached mirror
  c.run(0x88A30001);        // lbz r5,1(r3)
  CHECK_EQ(c.s.gpr[5], 0x22u);

  c.s.gpr[3] = 0x80000100;
  c.s.gpr[4] = 0;
  c.run(0x7CA02028);  // lwarx r5,0,r4 (address 0): reservation elsewhere
  c.s.gpr[6] = 0xAABBCCDD;
  c.run(0x7CC0192D);  // stwcx. r6,0,r3: reservation mismatch, no store
  CHECK_EQ(c.cr0() & 2, 0u);
  CHECK_EQ(c.ram[0x100], 0x11);
}

void floating() {
  CHECK_EQ(ppc_single_to_double_bits(0x00000001), 0x36A0000000000000ull);  // smallest denormal, 2^-149
  CHECK_EQ(ppc_double_to_single_bits(0x36A0000000000000ull), 0x00000001u);
  CHECK_EQ(ppc_single_to_double_bits(0x7F800001), 0x7FF0000020000000ull);  // signalling NaN kept as is
  CHECK_EQ(bits(ppc_round_c(ppc_bits_f64(0x3FF0000008000000ull))), 0x3FF0000010000000ull);
  CHECK_EQ(bits(ppc_round_c(ppc_bits_f64(0x3FF0000007FFFFFFull))), 0x3FF0000000000000ull);

  Cpu c;
  c.s.ps[2][0] = -2.7;
  c.run(0xFC20101E);  // fctiwz f1,f2
  CHECK_EQ(bits(c.s.ps[1][0]) & 0xFFFFFFFF, 0xFFFFFFFEull);
  c.s.ps[2][0] = 3e10;
  c.run(0xFC20101E);
  CHECK_EQ(bits(c.s.ps[1][0]) & 0xFFFFFFFF, 0x7FFFFFFFull);
}

// In RAM, in the locked cache (where video decoders work), and through the uncached view.
void paired_singles(uint32_t address) {
  Cpu c;
  c.s.gpr[3] = address;
  uint8_t* at = address == 0xE0000200 ? c.s.l2c + 0x200 : c.ram + 0x200;
  at[0] = 200;
  at[1] = 10;
  c.s.spr[PPC_SPR_GQR0 + 2] = 0x01040000;  // load: u8, scale 1
  c.run(0xE0232000);                       // psq_l f1,0(r3),0,qr2
  CHECK_EQ(c.s.ps[1][0], 100.0);
  CHECK_EQ(c.s.ps[1][1], 5.0);

  c.s.ps[1][0] = 1.75;
  c.s.ps[1][1] = -3.6;
  c.s.spr[PPC_SPR_GQR0 + 3] = 0x00000207;  // store: s16, scale 2
  c.run(0xF0233000);                       // psq_st f1,0(r3),0,qr3
  CHECK_EQ(at[0], 0x00);
  CHECK_EQ(at[1], 0x07);  // 1.75 * 4
  CHECK_EQ(at[2], 0xFF);
  CHECK_EQ(at[3], 0xF2);  // -3.6 * 4 truncated to -14

  c.s.ps[1][0] = 300.0;
  c.s.spr[PPC_SPR_GQR0 + 3] = 0x00000004;  // store: u8, scale 0
  c.run(0xF0233000);
  CHECK_EQ(at[0], 255);  // clamped
}

// The fast conversions (host ones, two slots at once) give the architecture's bits for any input.
void conversions() {
  Cpu c;
  c.s.gpr[3] = 0x80000300;
  uint64_t seed = 0x9E3779B97F4A7C15ull;
  auto next = [&] { return seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17; };
  const uint32_t singles[] = {0x7F800001, 0xFFBFFFFF, 0x7FC00000, 0x7F800000, 0x00000001, 0x807FFFFF, 0x80000000, 0};
  const uint32_t top[] = {0x36900000, 0x38000000, 0x47F00000, 0x7FF00000};  // exponents around the edges of singles
  for (int i = 0; i < 200000; ++i) {
    uint32_t v[2] = {i < 8 ? singles[i] : uint32_t(next()), i < 64 ? singles[i / 8] : uint32_t(next())};
    ppc_write32(&c.s, 0x80000300, v[0]);
    ppc_write32(&c.s, 0x80000304, v[1]);
    c.run(0xC0430000);  // lfs f2,0(r3)
    c.run(0xE0230000);  // psq_l f1,0(r3),0,qr0
    CHECK_EQ(bits(c.s.ps[2][0]), ppc_single_to_double_bits(v[0]));
    CHECK_EQ(bits(c.s.ps[1][0]), ppc_single_to_double_bits(v[0]));
    CHECK_EQ(bits(c.s.ps[1][1]), ppc_single_to_double_bits(v[1]));
    uint64_t d[2] = {next(), next()};
    for (uint64_t& u : d)
      if (i & 1) u = (u & 0x800FFFFFFFFFFFFFull) + (uint64_t(top[next() & 3]) << 32) + ((next() & 31) << 52);
    if (i & 2) d[0] = ppc_single_to_double_bits(v[1]), d[1] = ppc_single_to_double_bits(v[0]);
    std::memcpy(c.s.ps[1], d, sizeof d);
    c.run(0xF0230000);  // psq_st f1,0(r3),0,qr0
    c.run(0xD0230008);  // stfs f1,8(r3)
    CHECK_EQ(ppc_read32(&c.s, 0x80000300), ppc_double_to_single_bits(d[0]));
    CHECK_EQ(ppc_read32(&c.s, 0x80000304), ppc_double_to_single_bits(d[1]));
    CHECK_EQ(ppc_read32(&c.s, 0x80000308), ppc_double_to_single_bits(d[0]));
  }
}

}  // namespace

int main() {
  integer();
  branches();
  memory();
  floating();
  for (uint32_t address : {0x80000200u, 0xE0000200u, 0xC0000200u}) paired_singles(address);
  conversions();
  if (g_failures) {
    std::printf("%d check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("all semantics checks passed\n");
  return 0;
}
