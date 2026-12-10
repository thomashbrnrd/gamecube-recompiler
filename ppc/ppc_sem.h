/* Semantics of every Gekko instruction, written once and shared by the interpreter and generated code.
 * Each op is `ppc_op_<name>(PPCState*, uint32_t word)`. Generated code passes the word as a constant so
 * field extraction folds away. Branch ops write s->npc (the interpreter sets npc = pc + 4 beforehand).
 * Behaviour marked "to validate" still has to be checked against Dolphin's interpreter. */
#pragma once

#include <math.h>
#include <string.h>

#include "ppc_insn.h"
#include "ppc_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PPC_SEM static inline __attribute__((always_inline))

/* ---- helpers ---- */

PPC_SEM uint32_t ppc_ra0(PPCState* s, uint32_t w) { return ppc_rA(w) ? s->gpr[ppc_rA(w)] : 0; }

PPC_SEM uint64_t ppc_f64_bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
PPC_SEM double ppc_bits_f64(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
PPC_SEM uint32_t ppc_f32_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
PPC_SEM float ppc_bits_f32(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

PPC_SEM void ppc_set_cr_field(PPCState* s, uint32_t field, uint32_t bits4) {
  uint32_t shift = 28 - 4 * field;
  s->cr = (s->cr & ~(0xFu << shift)) | ((bits4 & 0xF) << shift);
}

PPC_SEM uint32_t ppc_cr_bit(PPCState* s, uint32_t bit) { return (s->cr >> (31 - bit)) & 1; }

PPC_SEM void ppc_set_cr_bit(PPCState* s, uint32_t bit, uint32_t v) {
  s->cr = (s->cr & ~(1u << (31 - bit))) | ((v & 1) << (31 - bit));
}

PPC_SEM void ppc_set_cr0(PPCState* s, uint32_t r) {
  uint32_t bits = (int32_t)r < 0 ? 8 : (r ? 4 : 2);
  ppc_set_cr_field(s, 0, bits | (s->xer_so & 1));
}

PPC_SEM void ppc_set_ov(PPCState* s, uint32_t ov) {
  s->xer_ov = ov;
  s->xer_so |= ov;
}

PPC_SEM uint32_t ppc_xer(PPCState* s) {
  return (s->xer_so << 31) | (s->xer_ov << 30) | (s->xer_ca << 29) | (s->xer_bc & 0x7F);
}

PPC_SEM void ppc_set_xer(PPCState* s, uint32_t v) {
  s->xer_so = v >> 31;
  s->xer_ov = (v >> 30) & 1;
  s->xer_ca = (v >> 29) & 1;
  s->xer_bc = v & 0x7F;
}

PPC_SEM uint32_t ppc_rotl(uint32_t v, uint32_t n) { return n ? (v << n) | (v >> (32 - n)) : v; }

PPC_SEM uint32_t ppc_mask(uint32_t mb, uint32_t me) {
  uint32_t a = 0xFFFFFFFFu >> mb, b = 0xFFFFFFFFu << (31 - me);
  return mb <= me ? (a & b) : (a | b);
}

/* r = a + b + cin, with carry and signed overflow. Subtractions pass ~a and cin = 1. */
PPC_SEM uint32_t ppc_add3(uint32_t a, uint32_t b, uint32_t cin, uint32_t* ca, uint32_t* ov) {
  uint64_t sum = (uint64_t)a + b + cin;
  uint32_t r = (uint32_t)sum;
  *ca = (uint32_t)(sum >> 32);
  *ov = ((a ^ r) & (b ^ r)) >> 31;
  return r;
}

/* ---- integer arithmetic ---- */

PPC_SEM void ppc_op_addi(PPCState* s, uint32_t w) { s->gpr[ppc_rD(w)] = ppc_ra0(s, w) + (uint32_t)ppc_simm(w); }
PPC_SEM void ppc_op_addis(PPCState* s, uint32_t w) { s->gpr[ppc_rD(w)] = ppc_ra0(s, w) + (ppc_uimm(w) << 16); }

PPC_SEM void ppc_op_addic(PPCState* s, uint32_t w) {
  uint32_t ov;
  s->gpr[ppc_rD(w)] = ppc_add3(s->gpr[ppc_rA(w)], (uint32_t)ppc_simm(w), 0, &s->xer_ca, &ov);
}

PPC_SEM void ppc_op_addic_rc(PPCState* s, uint32_t w) {
  ppc_op_addic(s, w);
  ppc_set_cr0(s, s->gpr[ppc_rD(w)]);
}

PPC_SEM void ppc_op_subfic(PPCState* s, uint32_t w) {
  uint32_t ov;
  s->gpr[ppc_rD(w)] = ppc_add3(~s->gpr[ppc_rA(w)], (uint32_t)ppc_simm(w), 1, &s->xer_ca, &ov);
}

PPC_SEM void ppc_op_mulli(PPCState* s, uint32_t w) {
  s->gpr[ppc_rD(w)] = (uint32_t)((int32_t)s->gpr[ppc_rA(w)] * ppc_simm(w));
}

/* XO-form: writes rD, optional CA, OE and Rc. */
#define PPC_XO(name, A, B, CIN, SETS_CA)                                       \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {                       \
    uint32_t a = s->gpr[ppc_rA(w)], b = s->gpr[ppc_rB(w)], ca, ov;            \
    (void)b;                                                                  \
    uint32_t r = ppc_add3((A), (B), (CIN), &ca, &ov);                         \
    if (SETS_CA) s->xer_ca = ca;                                              \
    if (ppc_oe(w)) ppc_set_ov(s, ov);                                         \
    s->gpr[ppc_rD(w)] = r;                                                    \
    if (ppc_rc(w)) ppc_set_cr0(s, r);                                         \
  }

PPC_XO(add, a, b, 0, 0)
PPC_XO(addc, a, b, 0, 1)
PPC_XO(adde, a, b, s->xer_ca, 1)
PPC_XO(addme, a, 0xFFFFFFFFu, s->xer_ca, 1)
PPC_XO(addze, a, 0, s->xer_ca, 1)
PPC_XO(subf, ~a, b, 1, 0)
PPC_XO(subfc, ~a, b, 1, 1)
PPC_XO(subfe, ~a, b, s->xer_ca, 1)
PPC_XO(subfme, ~a, 0xFFFFFFFFu, s->xer_ca, 1)
PPC_XO(subfze, ~a, 0, s->xer_ca, 1)
PPC_XO(neg, ~a, 0, 1, 0)
#undef PPC_XO

PPC_SEM void ppc_op_mullw(PPCState* s, uint32_t w) {
  int64_t p = (int64_t)(int32_t)s->gpr[ppc_rA(w)] * (int32_t)s->gpr[ppc_rB(w)];
  uint32_t r = (uint32_t)p;
  if (ppc_oe(w)) ppc_set_ov(s, p != (int64_t)(int32_t)r);
  s->gpr[ppc_rD(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

PPC_SEM void ppc_op_mulhw(PPCState* s, uint32_t w) {
  int64_t p = (int64_t)(int32_t)s->gpr[ppc_rA(w)] * (int32_t)s->gpr[ppc_rB(w)];
  uint32_t r = (uint32_t)((uint64_t)p >> 32);
  s->gpr[ppc_rD(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

PPC_SEM void ppc_op_mulhwu(PPCState* s, uint32_t w) {
  uint64_t p = (uint64_t)s->gpr[ppc_rA(w)] * s->gpr[ppc_rB(w)];
  uint32_t r = (uint32_t)(p >> 32);
  s->gpr[ppc_rD(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

/* Division by zero and INT_MIN / -1 are undefined by the architecture. To validate against Dolphin. */
PPC_SEM void ppc_op_divw(PPCState* s, uint32_t w) {
  int32_t a = (int32_t)s->gpr[ppc_rA(w)], b = (int32_t)s->gpr[ppc_rB(w)];
  uint32_t r, ov = 0;
  if (b == 0 || (a == INT32_MIN && b == -1)) {
    r = a < 0 ? 0xFFFFFFFFu : 0;
    ov = 1;
  } else {
    r = (uint32_t)(a / b);
  }
  if (ppc_oe(w)) ppc_set_ov(s, ov);
  s->gpr[ppc_rD(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

PPC_SEM void ppc_op_divwu(PPCState* s, uint32_t w) {
  uint32_t a = s->gpr[ppc_rA(w)], b = s->gpr[ppc_rB(w)];
  uint32_t r = b ? a / b : 0;
  if (ppc_oe(w)) ppc_set_ov(s, b == 0);
  s->gpr[ppc_rD(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

/* ---- compare ---- */

PPC_SEM void ppc_cmp_signed(PPCState* s, uint32_t field, int32_t a, int32_t b) {
  ppc_set_cr_field(s, field, (a < b ? 8 : a > b ? 4 : 2) | (s->xer_so & 1));
}

PPC_SEM void ppc_cmp_unsigned(PPCState* s, uint32_t field, uint32_t a, uint32_t b) {
  ppc_set_cr_field(s, field, (a < b ? 8 : a > b ? 4 : 2) | (s->xer_so & 1));
}

PPC_SEM void ppc_op_cmp(PPCState* s, uint32_t w) {
  ppc_cmp_signed(s, ppc_crfD(w), (int32_t)s->gpr[ppc_rA(w)], (int32_t)s->gpr[ppc_rB(w)]);
}
PPC_SEM void ppc_op_cmpi(PPCState* s, uint32_t w) {
  ppc_cmp_signed(s, ppc_crfD(w), (int32_t)s->gpr[ppc_rA(w)], ppc_simm(w));
}
PPC_SEM void ppc_op_cmpl(PPCState* s, uint32_t w) {
  ppc_cmp_unsigned(s, ppc_crfD(w), s->gpr[ppc_rA(w)], s->gpr[ppc_rB(w)]);
}
PPC_SEM void ppc_op_cmpli(PPCState* s, uint32_t w) {
  ppc_cmp_unsigned(s, ppc_crfD(w), s->gpr[ppc_rA(w)], ppc_uimm(w));
}

/* ---- logical (result in rA, source rS) ---- */

PPC_SEM void ppc_op_andi_rc(PPCState* s, uint32_t w) {
  uint32_t r = s->gpr[ppc_rS(w)] & ppc_uimm(w);
  s->gpr[ppc_rA(w)] = r;
  ppc_set_cr0(s, r);
}
PPC_SEM void ppc_op_andis_rc(PPCState* s, uint32_t w) {
  uint32_t r = s->gpr[ppc_rS(w)] & (ppc_uimm(w) << 16);
  s->gpr[ppc_rA(w)] = r;
  ppc_set_cr0(s, r);
}
PPC_SEM void ppc_op_ori(PPCState* s, uint32_t w) { s->gpr[ppc_rA(w)] = s->gpr[ppc_rS(w)] | ppc_uimm(w); }
PPC_SEM void ppc_op_oris(PPCState* s, uint32_t w) { s->gpr[ppc_rA(w)] = s->gpr[ppc_rS(w)] | (ppc_uimm(w) << 16); }
PPC_SEM void ppc_op_xori(PPCState* s, uint32_t w) { s->gpr[ppc_rA(w)] = s->gpr[ppc_rS(w)] ^ ppc_uimm(w); }
PPC_SEM void ppc_op_xoris(PPCState* s, uint32_t w) { s->gpr[ppc_rA(w)] = s->gpr[ppc_rS(w)] ^ (ppc_uimm(w) << 16); }

#define PPC_LOGIC(name, EXPR)                                \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {     \
    uint32_t a = s->gpr[ppc_rS(w)], b = s->gpr[ppc_rB(w)];  \
    (void)b;                                                \
    uint32_t r = (EXPR);                                    \
    s->gpr[ppc_rA(w)] = r;                                  \
    if (ppc_rc(w)) ppc_set_cr0(s, r);                       \
  }

PPC_LOGIC(and_, a & b)
PPC_LOGIC(andc, a & ~b)
PPC_LOGIC(or_, a | b)
PPC_LOGIC(orc, a | ~b)
PPC_LOGIC(xor_, a ^ b)
PPC_LOGIC(nand, ~(a & b))
PPC_LOGIC(nor, ~(a | b))
PPC_LOGIC(eqv, ~(a ^ b))
PPC_LOGIC(extsb, (uint32_t)(int32_t)(int8_t)a)
PPC_LOGIC(extsh, (uint32_t)(int32_t)(int16_t)a)
PPC_LOGIC(cntlzw, a ? (uint32_t)__builtin_clz(a) : 32)
PPC_LOGIC(rlwinm, ppc_rotl(a, ppc_sh(w)) & ppc_mask(ppc_mb(w), ppc_me(w)))
PPC_LOGIC(rlwnm, ppc_rotl(a, b & 31) & ppc_mask(ppc_mb(w), ppc_me(w)))
PPC_LOGIC(rlwimi, (ppc_rotl(a, ppc_sh(w)) & ppc_mask(ppc_mb(w), ppc_me(w))) |
                      (s->gpr[ppc_rA(w)] & ~ppc_mask(ppc_mb(w), ppc_me(w))))
PPC_LOGIC(slw, (b & 0x20) ? 0 : a << (b & 31))
PPC_LOGIC(srw, (b & 0x20) ? 0 : a >> (b & 31))
#undef PPC_LOGIC

PPC_SEM uint32_t ppc_sra(PPCState* s, uint32_t a, uint32_t n) {
  if (n > 31) {
    s->xer_ca = a >> 31;
    return (uint32_t)((int32_t)a >> 31);
  }
  s->xer_ca = (a >> 31) && n && (a & ((1u << n) - 1));
  return (uint32_t)((int32_t)a >> n);
}

PPC_SEM void ppc_op_sraw(PPCState* s, uint32_t w) {
  uint32_t r = ppc_sra(s, s->gpr[ppc_rS(w)], s->gpr[ppc_rB(w)] & 63);
  s->gpr[ppc_rA(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

PPC_SEM void ppc_op_srawi(PPCState* s, uint32_t w) {
  uint32_t r = ppc_sra(s, s->gpr[ppc_rS(w)], ppc_sh(w));
  s->gpr[ppc_rA(w)] = r;
  if (ppc_rc(w)) ppc_set_cr0(s, r);
}

/* ---- branches ---- */

/* Evaluates BO/BI, decrementing CTR when BO asks for it. */
PPC_SEM int ppc_bc_taken(PPCState* s, uint32_t w) {
  uint32_t bo = ppc_bo(w);
  if (!(bo & 4)) s->ctr--;
  int ctr_ok = (bo & 4) || ((s->ctr != 0) != ((bo >> 1) & 1));
  int cond_ok = (bo & 16) || (ppc_cr_bit(s, ppc_bi(w)) == ((bo >> 3) & 1));
  return ctr_ok && cond_ok;
}

PPC_SEM void ppc_op_b(PPCState* s, uint32_t w) {
  if (ppc_lk(w)) s->lr = s->pc + 4;
  s->npc = ppc_branch_target(w, s->pc);
}

PPC_SEM void ppc_op_bc(PPCState* s, uint32_t w) {
  if (ppc_bc_taken(s, w)) s->npc = ppc_branch_target(w, s->pc);
  if (ppc_lk(w)) s->lr = s->pc + 4;
}

PPC_SEM void ppc_op_bclr(PPCState* s, uint32_t w) {
  uint32_t target = s->lr & ~3u;
  if (ppc_bc_taken(s, w)) s->npc = target;
  if (ppc_lk(w)) s->lr = s->pc + 4;
}

/* BO must not decrement CTR here (invalid form); CTR is read as-is. */
PPC_SEM int ppc_bcctr_taken(PPCState* s, uint32_t w) {
  uint32_t bo = ppc_bo(w);
  return (bo & 16) || ppc_cr_bit(s, ppc_bi(w)) == ((bo >> 3) & 1);
}

PPC_SEM void ppc_op_bcctr(PPCState* s, uint32_t w) {
  if (ppc_bcctr_taken(s, w)) s->npc = s->ctr & ~3u;
  if (ppc_lk(w)) s->lr = s->pc + 4;
}

/* Exception entry: SRR0/SRR1 saved, MSR bits cleared as on the 750, vector at 0x000nnn0 or 0xFFFnnnn0 (MSR[IP]). */
PPC_SEM void ppc_exception(PPCState* s, uint32_t vector, uint32_t return_pc) {
  s->spr[PPC_SPR_SRR0] = return_pc;
  s->spr[PPC_SPR_SRR1] = s->msr & 0x87C0FFFFu;
  s->msr = (s->msr & ~0x4EF33u) | ((s->msr >> 16) & 1);
  s->npc = ((s->msr & 0x40) ? 0xFFF00000u : 0) | vector;
  if (s->host && s->host->msr_written) s->host->msr_written(s);
}

PPC_SEM void ppc_op_sc(PPCState* s, uint32_t w) {
  (void)w;
  ppc_exception(s, 0xC00, s->pc + 4);
}

PPC_SEM void ppc_op_rfi(PPCState* s, uint32_t w) {
  (void)w;
  /* 750 manual: MSR[16-23, 25-27, 30-31] (IBM numbering) come back from SRR1. To validate. */
  const uint32_t mask = 0x0000FF73u;
  s->msr = (s->msr & ~mask) | (s->spr[PPC_SPR_SRR1] & mask);
  s->npc = s->spr[PPC_SPR_SRR0] & ~3u;
  if (s->host && s->host->msr_written) s->host->msr_written(s);
}

PPC_SEM int ppc_trap_cond(uint32_t to, uint32_t a, uint32_t b) {
  return ((to & 16) && (int32_t)a < (int32_t)b) || ((to & 8) && (int32_t)a > (int32_t)b) ||
         ((to & 4) && a == b) || ((to & 2) && a < b) || ((to & 1) && a > b);
}

PPC_SEM void ppc_op_tw(PPCState* s, uint32_t w) {
  if (ppc_trap_cond(ppc_rD(w), s->gpr[ppc_rA(w)], s->gpr[ppc_rB(w)]) && s->host && s->host->trap) s->host->trap(s);
}

PPC_SEM void ppc_op_twi(PPCState* s, uint32_t w) {
  if (ppc_trap_cond(ppc_rD(w), s->gpr[ppc_rA(w)], (uint32_t)ppc_simm(w)) && s->host && s->host->trap) s->host->trap(s);
}

/* ---- condition register ---- */

#define PPC_CRLOGIC(name, EXPR)                                                  \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {                         \
    uint32_t a = ppc_cr_bit(s, ppc_rA(w)), b = ppc_cr_bit(s, ppc_rB(w));        \
    ppc_set_cr_bit(s, ppc_rD(w), (EXPR) & 1);                                   \
  }

PPC_CRLOGIC(crand, a & b)
PPC_CRLOGIC(crandc, a & ~b)
PPC_CRLOGIC(creqv, ~(a ^ b))
PPC_CRLOGIC(crnand, ~(a & b))
PPC_CRLOGIC(crnor, ~(a | b))
PPC_CRLOGIC(cror, a | b)
PPC_CRLOGIC(crorc, a | ~b)
PPC_CRLOGIC(crxor, a ^ b)
#undef PPC_CRLOGIC

PPC_SEM void ppc_op_mcrf(PPCState* s, uint32_t w) {
  ppc_set_cr_field(s, ppc_crfD(w), s->cr >> (28 - 4 * ppc_crfS(w)));
}

PPC_SEM void ppc_op_mcrxr(PPCState* s, uint32_t w) {
  ppc_set_cr_field(s, ppc_crfD(w), (s->xer_so << 3) | (s->xer_ov << 2) | (s->xer_ca << 1));
  s->xer_so = s->xer_ov = s->xer_ca = 0;
}

PPC_SEM void ppc_op_mfcr(PPCState* s, uint32_t w) { s->gpr[ppc_rD(w)] = s->cr; }

PPC_SEM void ppc_op_mtcrf(PPCState* s, uint32_t w) {
  uint32_t crm = (w >> 12) & 0xFF, mask = 0;
  for (int i = 0; i < 8; ++i)
    if (crm & (0x80 >> i)) mask |= 0xF0000000u >> (4 * i);
  s->cr = (s->cr & ~mask) | (s->gpr[ppc_rS(w)] & mask);
}

/* ---- system registers ---- */

PPC_SEM void ppc_op_mfmsr(PPCState* s, uint32_t w) { s->gpr[ppc_rD(w)] = s->msr; }

PPC_SEM void ppc_op_mtmsr(PPCState* s, uint32_t w) {
  s->msr = s->gpr[ppc_rS(w)];
  if (s->host && s->host->msr_written) s->host->msr_written(s);
}

PPC_SEM uint32_t ppc_timebase_part(PPCState* s, int upper) {
  uint64_t tb = s->host && s->host->timebase ? s->host->timebase(s) : 0;
  return upper ? (uint32_t)(tb >> 32) : (uint32_t)tb;
}

PPC_SEM void ppc_op_mfspr(PPCState* s, uint32_t w) {
  uint32_t n = ppc_spr(w), v;
  switch (n) {
    case PPC_SPR_XER: v = ppc_xer(s); break;
    case PPC_SPR_LR: v = s->lr; break;
    case PPC_SPR_CTR: v = s->ctr; break;
    case PPC_SPR_TBL: v = ppc_timebase_part(s, 0); break;
    case PPC_SPR_TBU: v = ppc_timebase_part(s, 1); break;
    case PPC_SPR_DEC: v = s->host && s->host->spr_read ? s->host->spr_read(s, n) : s->spr[n]; break;
    default: v = s->spr[n]; break;
  }
  s->gpr[ppc_rD(w)] = v;
}

PPC_SEM void ppc_op_mtspr(PPCState* s, uint32_t w) {
  uint32_t n = ppc_spr(w), v = s->gpr[ppc_rS(w)];
  switch (n) {
    case PPC_SPR_XER: ppc_set_xer(s, v); break;
    case PPC_SPR_LR: s->lr = v; break;
    case PPC_SPR_CTR: s->ctr = v; break;
    default:
      s->spr[n] = v;
      /* Only machine SPRs concern the host (decrementer, DMA...); LR, CTR and XER writes stay plain stores. */
      if (s->host && s->host->spr_written) s->host->spr_written(s, n);
      break;
  }
}

PPC_SEM void ppc_op_mftb(PPCState* s, uint32_t w) {
  s->gpr[ppc_rD(w)] = ppc_timebase_part(s, ppc_spr(w) == PPC_SPR_TBU);
}

PPC_SEM void ppc_op_mfsr(PPCState* s, uint32_t w) { s->gpr[ppc_rD(w)] = s->sr[ppc_rA(w) & 15]; }
PPC_SEM void ppc_op_mfsrin(PPCState* s, uint32_t w) { s->gpr[ppc_rD(w)] = s->sr[s->gpr[ppc_rB(w)] >> 28]; }
PPC_SEM void ppc_op_mtsr(PPCState* s, uint32_t w) { s->sr[ppc_rA(w) & 15] = s->gpr[ppc_rS(w)]; }
PPC_SEM void ppc_op_mtsrin(PPCState* s, uint32_t w) { s->sr[s->gpr[ppc_rB(w)] >> 28] = s->gpr[ppc_rS(w)]; }

/* Barriers and TLB ops have no effect on a single-threaded guest without an MMU model. */
PPC_SEM void ppc_op_isync(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_sync(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_eieio(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_tlbie(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_tlbsync(PPCState* s, uint32_t w) { (void)s; (void)w; }

/* ---- caches ---- */

PPC_SEM uint32_t ppc_ea_x(PPCState* s, uint32_t w) { return ppc_ra0(s, w) + s->gpr[ppc_rB(w)]; }

/* Data is never stale in our memory model, so flush/invalidate/touch are no-ops. */
PPC_SEM void ppc_op_dcbf(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_dcbi(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_dcbst(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_dcbt(PPCState* s, uint32_t w) { (void)s; (void)w; }
PPC_SEM void ppc_op_dcbtst(PPCState* s, uint32_t w) { (void)s; (void)w; }

PPC_SEM void ppc_op_dcbz(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_x(s, w) & ~31u;
  uint8_t* p = ppc_ram_ptr(s, ea, 32);
  if (!p) p = ppc_l2c_ptr(s, ea, 32);
  if (p) memset(p, 0, 32);
}

PPC_SEM void ppc_op_dcbz_l(PPCState* s, uint32_t w) {
  uint8_t* p = ppc_l2c_ptr(s, ppc_ea_x(s, w) & ~31u, 32);
  if (p) memset(p, 0, 32);
}

PPC_SEM void ppc_op_icbi(PPCState* s, uint32_t w) {
  if (s->host && s->host->icache_invalidate) s->host->icache_invalidate(s, ppc_ea_x(s, w) & ~31u);
}

/* ---- integer loads and stores ---- */

PPC_SEM uint32_t ppc_ea_d(PPCState* s, uint32_t w) { return ppc_ra0(s, w) + (uint32_t)ppc_simm(w); }

#define PPC_LOAD(name, EA, EXPR, UPDATE)                         \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {         \
    uint32_t ea = EA(s, w);                                     \
    s->gpr[ppc_rD(w)] = (EXPR);                                 \
    if (UPDATE) s->gpr[ppc_rA(w)] = ea;                         \
  }

PPC_LOAD(lbz, ppc_ea_d, ppc_read8(s, ea), 0)
PPC_LOAD(lbzu, ppc_ea_d, ppc_read8(s, ea), 1)
PPC_LOAD(lbzx, ppc_ea_x, ppc_read8(s, ea), 0)
PPC_LOAD(lbzux, ppc_ea_x, ppc_read8(s, ea), 1)
PPC_LOAD(lhz, ppc_ea_d, ppc_read16(s, ea), 0)
PPC_LOAD(lhzu, ppc_ea_d, ppc_read16(s, ea), 1)
PPC_LOAD(lhzx, ppc_ea_x, ppc_read16(s, ea), 0)
PPC_LOAD(lhzux, ppc_ea_x, ppc_read16(s, ea), 1)
PPC_LOAD(lha, ppc_ea_d, (uint32_t)(int32_t)(int16_t)ppc_read16(s, ea), 0)
PPC_LOAD(lhau, ppc_ea_d, (uint32_t)(int32_t)(int16_t)ppc_read16(s, ea), 1)
PPC_LOAD(lhax, ppc_ea_x, (uint32_t)(int32_t)(int16_t)ppc_read16(s, ea), 0)
PPC_LOAD(lhaux, ppc_ea_x, (uint32_t)(int32_t)(int16_t)ppc_read16(s, ea), 1)
PPC_LOAD(lwz, ppc_ea_d, ppc_read32(s, ea), 0)
PPC_LOAD(lwzu, ppc_ea_d, ppc_read32(s, ea), 1)
PPC_LOAD(lwzx, ppc_ea_x, ppc_read32(s, ea), 0)
PPC_LOAD(lwzux, ppc_ea_x, ppc_read32(s, ea), 1)
PPC_LOAD(lhbrx, ppc_ea_x, __builtin_bswap16(ppc_read16(s, ea)), 0)
PPC_LOAD(lwbrx, ppc_ea_x, __builtin_bswap32(ppc_read32(s, ea)), 0)
PPC_LOAD(eciwx, ppc_ea_x, ppc_read32(s, ea), 0)
#undef PPC_LOAD

PPC_SEM void ppc_op_lwarx(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_x(s, w);
  s->gpr[ppc_rD(w)] = ppc_read32(s, ea);
  s->reserve = 1;
  s->reserve_addr = ea;
}

#define PPC_STORE(name, EA, WRITE, UPDATE)                       \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {         \
    uint32_t ea = EA(s, w), v = s->gpr[ppc_rS(w)];              \
    WRITE;                                                      \
    if (UPDATE) s->gpr[ppc_rA(w)] = ea;                         \
  }

PPC_STORE(stb, ppc_ea_d, ppc_write8(s, ea, (uint8_t)v), 0)
PPC_STORE(stbu, ppc_ea_d, ppc_write8(s, ea, (uint8_t)v), 1)
PPC_STORE(stbx, ppc_ea_x, ppc_write8(s, ea, (uint8_t)v), 0)
PPC_STORE(stbux, ppc_ea_x, ppc_write8(s, ea, (uint8_t)v), 1)
PPC_STORE(sth, ppc_ea_d, ppc_write16(s, ea, (uint16_t)v), 0)
PPC_STORE(sthu, ppc_ea_d, ppc_write16(s, ea, (uint16_t)v), 1)
PPC_STORE(sthx, ppc_ea_x, ppc_write16(s, ea, (uint16_t)v), 0)
PPC_STORE(sthux, ppc_ea_x, ppc_write16(s, ea, (uint16_t)v), 1)
PPC_STORE(stw, ppc_ea_d, ppc_write32(s, ea, v), 0)
PPC_STORE(stwu, ppc_ea_d, ppc_write32(s, ea, v), 1)
PPC_STORE(stwx, ppc_ea_x, ppc_write32(s, ea, v), 0)
PPC_STORE(stwux, ppc_ea_x, ppc_write32(s, ea, v), 1)
PPC_STORE(sthbrx, ppc_ea_x, ppc_write16(s, ea, __builtin_bswap16((uint16_t)v)), 0)
PPC_STORE(stwbrx, ppc_ea_x, ppc_write32(s, ea, __builtin_bswap32(v)), 0)
PPC_STORE(ecowx, ppc_ea_x, ppc_write32(s, ea, v), 0)
#undef PPC_STORE

PPC_SEM void ppc_op_stwcx_rc(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_x(s, w), ok = s->reserve && s->reserve_addr == ea;
  if (ok) ppc_write32(s, ea, s->gpr[ppc_rS(w)]);
  s->reserve = 0;
  ppc_set_cr_field(s, 0, (ok ? 2 : 0) | (s->xer_so & 1));
}

PPC_SEM void ppc_op_lmw(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_d(s, w);
  for (uint32_t r = ppc_rD(w); r < 32; ++r, ea += 4) s->gpr[r] = ppc_read32(s, ea);
}

PPC_SEM void ppc_op_stmw(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_d(s, w);
  for (uint32_t r = ppc_rS(w); r < 32; ++r, ea += 4) ppc_write32(s, ea, s->gpr[r]);
}

PPC_SEM void ppc_load_string(PPCState* s, uint32_t ea, uint32_t rd, uint32_t n) {
  uint32_t r = rd - 1, i = 0;
  while (n--) {
    if (i == 0) {
      r = (r + 1) & 31;
      s->gpr[r] = 0;
    }
    s->gpr[r] |= (uint32_t)ppc_read8(s, ea++) << (24 - i);
    i = (i + 8) & 31;
  }
}

PPC_SEM void ppc_store_string(PPCState* s, uint32_t ea, uint32_t rs, uint32_t n) {
  uint32_t r = rs - 1, i = 0;
  while (n--) {
    if (i == 0) r = (r + 1) & 31;
    ppc_write8(s, ea++, (uint8_t)(s->gpr[r] >> (24 - i)));
    i = (i + 8) & 31;
  }
}

PPC_SEM void ppc_op_lswi(PPCState* s, uint32_t w) {
  uint32_t nb = ppc_rB(w);
  ppc_load_string(s, ppc_ra0(s, w), ppc_rD(w), nb ? nb : 32);
}
PPC_SEM void ppc_op_lswx(PPCState* s, uint32_t w) { ppc_load_string(s, ppc_ea_x(s, w), ppc_rD(w), s->xer_bc & 0x7F); }
PPC_SEM void ppc_op_stswi(PPCState* s, uint32_t w) {
  uint32_t nb = ppc_rB(w);
  ppc_store_string(s, ppc_ra0(s, w), ppc_rS(w), nb ? nb : 32);
}
PPC_SEM void ppc_op_stswx(PPCState* s, uint32_t w) { ppc_store_string(s, ppc_ea_x(s, w), ppc_rS(w), s->xer_bc & 0x7F); }

/* ---- floating point: format conversions (bit-exact, as the architecture defines them) ---- */

/* Single to double without quieting signalling NaNs, which a host float->double conversion would do. */
PPC_SEM uint64_t ppc_single_to_double(uint32_t v) {
  uint64_t sign = (uint64_t)(v & 0x80000000u) << 32;
  uint32_t exp = (v >> 23) & 0xFF, frac = v & 0x7FFFFF;
  if (exp == 0xFF) return sign | (0x7FFull << 52) | ((uint64_t)frac << 29);
  if (exp) return sign | ((uint64_t)(exp - 127 + 1023) << 52) | ((uint64_t)frac << 29);
  if (!frac) return sign;
  int e = -126;
  while (!(frac & 0x800000)) {
    frac <<= 1;
    --e;
  }
  return sign | ((uint64_t)(e + 1023) << 52) | ((uint64_t)(frac & 0x7FFFFF) << 29);
}

/* stfs: no rounding; values below the single range are denormalized by shifting. */
PPC_SEM uint32_t ppc_double_to_single(uint64_t v) {
  uint32_t exp = (uint32_t)(v >> 52) & 0x7FF;
  if (exp > 896 || exp == 0 || exp < 874) {
    return (uint32_t)((v >> 32) & 0xC0000000u) | (uint32_t)((v >> 29) & 0x3FFFFFFFu);
  }
  uint32_t sign = (uint32_t)(v >> 32) & 0x80000000u;
  uint64_t frac = (v & 0xFFFFFFFFFFFFFull) | (1ull << 52);
  frac >>= (897 - exp);
  return sign | (uint32_t)(frac >> 29);
}

PPC_SEM double ppc_load_single(PPCState* s, uint32_t ea) { return ppc_bits_f64(ppc_single_to_double(ppc_read32(s, ea))); }

PPC_SEM void ppc_store_single(PPCState* s, uint32_t ea, double d) { ppc_write32(s, ea, ppc_double_to_single(ppc_f64_bits(d))); }

/* Round to single precision, as single-precision arithmetic results are. */
PPC_SEM double ppc_round_single(double d) { return (double)(float)d; }

/* Gekko single-precision multiplies use frC with its mantissa rounded to 24 bits. */
PPC_SEM double ppc_round_c(double c) {
  uint64_t u = ppc_f64_bits(c);
  u = (u & 0xFFFFFFFFF8000000ull) + (u & 0x8000000ull);
  return ppc_bits_f64(u);
}

/* ---- floating point: loads and stores ---- */

#define PPC_LFS(name, EA, UPDATE)                                 \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {          \
    uint32_t ea = EA(s, w);                                      \
    double d = ppc_load_single(s, ea);                           \
    s->ps[ppc_rD(w)][0] = s->ps[ppc_rD(w)][1] = d;               \
    if (UPDATE) s->gpr[ppc_rA(w)] = ea;                          \
  }
PPC_LFS(lfs, ppc_ea_d, 0)
PPC_LFS(lfsu, ppc_ea_d, 1)
PPC_LFS(lfsx, ppc_ea_x, 0)
PPC_LFS(lfsux, ppc_ea_x, 1)
#undef PPC_LFS

#define PPC_LFD(name, EA, UPDATE)                                 \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {          \
    uint32_t ea = EA(s, w);                                      \
    s->ps[ppc_rD(w)][0] = ppc_bits_f64(ppc_read64(s, ea));       \
    if (UPDATE) s->gpr[ppc_rA(w)] = ea;                          \
  }
PPC_LFD(lfd, ppc_ea_d, 0)
PPC_LFD(lfdu, ppc_ea_d, 1)
PPC_LFD(lfdx, ppc_ea_x, 0)
PPC_LFD(lfdux, ppc_ea_x, 1)
#undef PPC_LFD

#define PPC_STF(name, EA, WRITE, UPDATE)                          \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {          \
    uint32_t ea = EA(s, w);                                      \
    double d = s->ps[ppc_rS(w)][0];                              \
    WRITE;                                                       \
    if (UPDATE) s->gpr[ppc_rA(w)] = ea;                          \
  }
PPC_STF(stfs, ppc_ea_d, ppc_store_single(s, ea, d), 0)
PPC_STF(stfsu, ppc_ea_d, ppc_store_single(s, ea, d), 1)
PPC_STF(stfsx, ppc_ea_x, ppc_store_single(s, ea, d), 0)
PPC_STF(stfsux, ppc_ea_x, ppc_store_single(s, ea, d), 1)
PPC_STF(stfd, ppc_ea_d, ppc_write64(s, ea, ppc_f64_bits(d)), 0)
PPC_STF(stfdu, ppc_ea_d, ppc_write64(s, ea, ppc_f64_bits(d)), 1)
PPC_STF(stfdx, ppc_ea_x, ppc_write64(s, ea, ppc_f64_bits(d)), 0)
PPC_STF(stfdux, ppc_ea_x, ppc_write64(s, ea, ppc_f64_bits(d)), 1)
PPC_STF(stfiwx, ppc_ea_x, ppc_write32(s, ea, (uint32_t)ppc_f64_bits(d)), 0)
#undef PPC_STF

/* ---- floating point: arithmetic ----
 * FPSCR exception and FPRF bits are not tracked yet (to validate whether the game reads them);
 * Rc=1 copies FPSCR[FX,FEX,VX,OX] into CR1 as the architecture requires. */

PPC_SEM void ppc_fp_rc(PPCState* s, uint32_t w) {
  if (ppc_rc(w)) ppc_set_cr_field(s, 1, s->fpscr >> 28);
}

PPC_SEM double ppc_fa(PPCState* s, uint32_t w) { return s->ps[ppc_rA(w)][0]; }
PPC_SEM double ppc_fb(PPCState* s, uint32_t w) { return s->ps[ppc_rB(w)][0]; }
PPC_SEM double ppc_fc(PPCState* s, uint32_t w) { return s->ps[ppc_rC(w)][0]; }

/* Double-precision result: ps1 is left unchanged. */
#define PPC_FD(name, EXPR)                                \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {  \
    s->ps[ppc_rD(w)][0] = (EXPR);                        \
    ppc_fp_rc(s, w);                                     \
  }

/* Single-precision result: rounded, written to both slots (Gekko paired-single behaviour). */
#define PPC_FS(name, EXPR)                                \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {  \
    double r = ppc_round_single(EXPR);                   \
    s->ps[ppc_rD(w)][0] = s->ps[ppc_rD(w)][1] = r;       \
    ppc_fp_rc(s, w);                                     \
  }

PPC_SEM double ppc_negate_unless_nan(double d) { return isnan(d) ? d : -d; }

PPC_FD(fadd, ppc_fa(s, w) + ppc_fb(s, w))
PPC_FS(fadds, ppc_fa(s, w) + ppc_fb(s, w))
PPC_FD(fsub, ppc_fa(s, w) - ppc_fb(s, w))
PPC_FS(fsubs, ppc_fa(s, w) - ppc_fb(s, w))
PPC_FD(fmul, ppc_fa(s, w) * ppc_fc(s, w))
PPC_FS(fmuls, ppc_fa(s, w) * ppc_round_c(ppc_fc(s, w)))
PPC_FD(fdiv, ppc_fa(s, w) / ppc_fb(s, w))
PPC_FS(fdivs, ppc_fa(s, w) / ppc_fb(s, w))
/* Hardware uses estimate tables; these are exact results. To validate. */
PPC_FS(fres, 1.0 / ppc_fb(s, w))
PPC_FD(frsqrte, 1.0 / sqrt(ppc_fb(s, w)))
PPC_FD(fsel, ppc_fa(s, w) >= 0.0 ? ppc_fc(s, w) : ppc_fb(s, w))
PPC_FD(fmadd, fma(ppc_fa(s, w), ppc_fc(s, w), ppc_fb(s, w)))
PPC_FS(fmadds, fma(ppc_fa(s, w), ppc_round_c(ppc_fc(s, w)), ppc_fb(s, w)))
PPC_FD(fmsub, fma(ppc_fa(s, w), ppc_fc(s, w), -ppc_fb(s, w)))
PPC_FS(fmsubs, fma(ppc_fa(s, w), ppc_round_c(ppc_fc(s, w)), -ppc_fb(s, w)))
PPC_FD(fnmadd, ppc_negate_unless_nan(fma(ppc_fa(s, w), ppc_fc(s, w), ppc_fb(s, w))))
PPC_FS(fnmadds, ppc_negate_unless_nan(fma(ppc_fa(s, w), ppc_round_c(ppc_fc(s, w)), ppc_fb(s, w))))
PPC_FD(fnmsub, ppc_negate_unless_nan(fma(ppc_fa(s, w), ppc_fc(s, w), -ppc_fb(s, w))))
PPC_FS(fnmsubs, ppc_negate_unless_nan(fma(ppc_fa(s, w), ppc_round_c(ppc_fc(s, w)), -ppc_fb(s, w))))

/* Sign manipulations and moves act on raw bits, NaNs included. */
PPC_FD(fabs, ppc_bits_f64(ppc_f64_bits(ppc_fb(s, w)) & ~(1ull << 63)))
PPC_FD(fnabs, ppc_bits_f64(ppc_f64_bits(ppc_fb(s, w)) | (1ull << 63)))
PPC_FD(fneg, ppc_bits_f64(ppc_f64_bits(ppc_fb(s, w)) ^ (1ull << 63)))
PPC_FD(fmr, ppc_fb(s, w))
#undef PPC_FD
#undef PPC_FS

PPC_SEM void ppc_op_frsp(PPCState* s, uint32_t w) {
  double r = ppc_round_single(ppc_fb(s, w));
  s->ps[ppc_rD(w)][0] = s->ps[ppc_rD(w)][1] = r;
  ppc_fp_rc(s, w);
}

/* Saturating conversion; the high word of the result is 0xFFF80000 on the 750. */
PPC_SEM void ppc_fctiw_common(PPCState* s, uint32_t w, uint32_t rn) {
  double b = ppc_fb(s, w), r;
  switch (rn) {
    case 0: r = nearbyint(b); break; /* host default mode is round-to-nearest-even */
    case 1: r = trunc(b); break;
    case 2: r = ceil(b); break;
    default: r = floor(b); break;
  }
  uint32_t v;
  if (isnan(r) || r < -2147483648.0) v = 0x80000000u;
  else if (r > 2147483647.0) v = 0x7FFFFFFFu;
  else v = (uint32_t)(int32_t)r;
  s->ps[ppc_rD(w)][0] = ppc_bits_f64(0xFFF8000000000000ull | v);
  ppc_fp_rc(s, w);
}

PPC_SEM void ppc_op_fctiw(PPCState* s, uint32_t w) { ppc_fctiw_common(s, w, s->fpscr & 3); }
PPC_SEM void ppc_op_fctiwz(PPCState* s, uint32_t w) { ppc_fctiw_common(s, w, 1); }

PPC_SEM uint32_t ppc_fcmp_bits(double a, double b) {
  if (isnan(a) || isnan(b)) return 1;
  return a < b ? 8 : a > b ? 4 : 2;
}

PPC_SEM void ppc_fcmp(PPCState* s, uint32_t field, double a, double b) {
  uint32_t c = ppc_fcmp_bits(a, b);
  ppc_set_cr_field(s, field, c);
  s->fpscr = (s->fpscr & ~0xF000u) | (c << 12);
}

PPC_SEM void ppc_op_fcmpu(PPCState* s, uint32_t w) { ppc_fcmp(s, ppc_crfD(w), ppc_fa(s, w), ppc_fb(s, w)); }
PPC_SEM void ppc_op_fcmpo(PPCState* s, uint32_t w) { ppc_fcmp(s, ppc_crfD(w), ppc_fa(s, w), ppc_fb(s, w)); }

PPC_SEM void ppc_op_mffs(PPCState* s, uint32_t w) {
  s->ps[ppc_rD(w)][0] = ppc_bits_f64(0xFFF8000000000000ull | s->fpscr);
  ppc_fp_rc(s, w);
}

/* Arithmetic always runs in round-to-nearest; only fctiw reads FPSCR[RN]. To validate. */
PPC_SEM void ppc_op_mtfsf(PPCState* s, uint32_t w) {
  uint32_t fm = (w >> 17) & 0xFF, mask = 0, v = (uint32_t)ppc_f64_bits(ppc_fb(s, w));
  for (int i = 0; i < 8; ++i)
    if (fm & (0x80 >> i)) mask |= 0xF0000000u >> (4 * i);
  s->fpscr = (s->fpscr & ~mask) | (v & mask);
  ppc_fp_rc(s, w);
}

PPC_SEM void ppc_op_mtfsfi(PPCState* s, uint32_t w) {
  uint32_t shift = 28 - 4 * ppc_crfD(w);
  s->fpscr = (s->fpscr & ~(0xFu << shift)) | (((w >> 12) & 0xF) << shift);
  ppc_fp_rc(s, w);
}

PPC_SEM void ppc_op_mtfsb0(PPCState* s, uint32_t w) {
  s->fpscr &= ~(1u << (31 - ppc_rD(w)));
  ppc_fp_rc(s, w);
}

PPC_SEM void ppc_op_mtfsb1(PPCState* s, uint32_t w) {
  s->fpscr |= 1u << (31 - ppc_rD(w));
  ppc_fp_rc(s, w);
}

PPC_SEM void ppc_op_mcrfs(PPCState* s, uint32_t w) {
  uint32_t shift = 28 - 4 * ppc_crfS(w);
  ppc_set_cr_field(s, ppc_crfD(w), s->fpscr >> shift);
  /* Exception bits copied out are cleared (FX and the sticky exception bits). */
  s->fpscr &= ~((0xFu << shift) & 0x9FF80700u);
}

/* ---- paired singles ---- */

/* GQR: load scale bits 29-24, load type 18-16, store scale 13-8, store type 2-0 (LSB numbering). */
/* 2^e for the GQR's 6-bit signed scales, built in the exponent: exact, and no libm call on every psq. */
PPC_SEM double ppc_pow2(int32_t e) {
  uint64_t bits = (uint64_t)(1023 + e) << 52;
  double d;
  memcpy(&d, &bits, sizeof d);
  return d;
}

PPC_SEM double ppc_dequantize(PPCState* s, uint32_t ea, uint32_t type, uint32_t scale) {
  if (type < 4) return ppc_load_single(s, ea);
  double m = ppc_pow2(-(int32_t)((int8_t)(scale << 2) >> 2));
  switch (type) {
    case 4: return (double)ppc_read8(s, ea) * m;
    case 5: return (double)ppc_read16(s, ea) * m;
    case 6: return (double)(int8_t)ppc_read8(s, ea) * m;
    case 7: return (double)(int16_t)ppc_read16(s, ea) * m;
    default: return ppc_load_single(s, ea);
  }
}

PPC_SEM uint32_t ppc_quant_size(uint32_t type) { return type == 4 || type == 6 ? 1 : type == 5 || type == 7 ? 2 : 4; }

PPC_SEM double ppc_clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

PPC_SEM void ppc_quantize(PPCState* s, uint32_t ea, double v, uint32_t type, uint32_t scale) {
  if (type < 4) {
    ppc_store_single(s, ea, v);
    return;
  }
  double m = ppc_pow2((int32_t)((int8_t)(scale << 2) >> 2));
  switch (type) {
    case 4: ppc_write8(s, ea, (uint8_t)ppc_clamp(v * m, 0.0, 255.0)); break;
    case 5: ppc_write16(s, ea, (uint16_t)ppc_clamp(v * m, 0.0, 65535.0)); break;
    case 6: ppc_write8(s, ea, (uint8_t)(int8_t)ppc_clamp(v * m, -128.0, 127.0)); break;
    case 7: ppc_write16(s, ea, (uint16_t)(int16_t)ppc_clamp(v * m, -32768.0, 32767.0)); break;
    default: ppc_store_single(s, ea, v); break;
  }
}

PPC_SEM void ppc_psq_load(PPCState* s, uint32_t fd, uint32_t ea, uint32_t wbit, uint32_t i) {
  uint32_t gqr = s->spr[PPC_SPR_GQR0 + i], type = (gqr >> 16) & 7, scale = (gqr >> 24) & 0x3F;
  s->ps[fd][0] = ppc_dequantize(s, ea, type, scale);
  s->ps[fd][1] = wbit ? 1.0 : ppc_dequantize(s, ea + ppc_quant_size(type), type, scale);
}

PPC_SEM void ppc_psq_store(PPCState* s, uint32_t fs, uint32_t ea, uint32_t wbit, uint32_t i) {
  uint32_t gqr = s->spr[PPC_SPR_GQR0 + i], type = gqr & 7, scale = (gqr >> 8) & 0x3F;
  ppc_quantize(s, ea, s->ps[fs][0], type, scale);
  if (!wbit) ppc_quantize(s, ea + ppc_quant_size(type), s->ps[fs][1], type, scale);
}

/* D-form: W at bit 15, I at bits 14-12, 12-bit displacement. X-form: W at bit 10, I at bits 9-7. */
PPC_SEM uint32_t ppc_psq_ea_d(PPCState* s, uint32_t w) {
  return ppc_ra0(s, w) + (uint32_t)(((int32_t)(w << 20)) >> 20);
}

PPC_SEM void ppc_op_psq_l(PPCState* s, uint32_t w) {
  ppc_psq_load(s, ppc_rD(w), ppc_psq_ea_d(s, w), (w >> 15) & 1, (w >> 12) & 7);
}
PPC_SEM void ppc_op_psq_lu(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_psq_ea_d(s, w);
  ppc_psq_load(s, ppc_rD(w), ea, (w >> 15) & 1, (w >> 12) & 7);
  s->gpr[ppc_rA(w)] = ea;
}
PPC_SEM void ppc_op_psq_lx(PPCState* s, uint32_t w) {
  ppc_psq_load(s, ppc_rD(w), ppc_ea_x(s, w), (w >> 10) & 1, (w >> 7) & 7);
}
PPC_SEM void ppc_op_psq_lux(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_x(s, w);
  ppc_psq_load(s, ppc_rD(w), ea, (w >> 10) & 1, (w >> 7) & 7);
  s->gpr[ppc_rA(w)] = ea;
}
PPC_SEM void ppc_op_psq_st(PPCState* s, uint32_t w) {
  ppc_psq_store(s, ppc_rS(w), ppc_psq_ea_d(s, w), (w >> 15) & 1, (w >> 12) & 7);
}
PPC_SEM void ppc_op_psq_stu(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_psq_ea_d(s, w);
  ppc_psq_store(s, ppc_rS(w), ea, (w >> 15) & 1, (w >> 12) & 7);
  s->gpr[ppc_rA(w)] = ea;
}
PPC_SEM void ppc_op_psq_stx(PPCState* s, uint32_t w) {
  ppc_psq_store(s, ppc_rS(w), ppc_ea_x(s, w), (w >> 10) & 1, (w >> 7) & 7);
}
PPC_SEM void ppc_op_psq_stux(PPCState* s, uint32_t w) {
  uint32_t ea = ppc_ea_x(s, w);
  ppc_psq_store(s, ppc_rS(w), ea, (w >> 10) & 1, (w >> 7) & 7);
  s->gpr[ppc_rA(w)] = ea;
}

#define PPC_PS(name, E0, E1)                                         \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {             \
    const double* a = s->ps[ppc_rA(w)];                             \
    const double* b = s->ps[ppc_rB(w)];                             \
    const double* c = s->ps[ppc_rC(w)];                             \
    (void)a; (void)b; (void)c;                                      \
    double r0 = ppc_round_single(E0), r1 = ppc_round_single(E1);    \
    s->ps[ppc_rD(w)][0] = r0;                                       \
    s->ps[ppc_rD(w)][1] = r1;                                       \
    ppc_fp_rc(s, w);                                                \
  }

PPC_PS(ps_add, a[0] + b[0], a[1] + b[1])
PPC_PS(ps_sub, a[0] - b[0], a[1] - b[1])
PPC_PS(ps_mul, a[0] * ppc_round_c(c[0]), a[1] * ppc_round_c(c[1]))
PPC_PS(ps_div, a[0] / b[0], a[1] / b[1])
PPC_PS(ps_madd, fma(a[0], ppc_round_c(c[0]), b[0]), fma(a[1], ppc_round_c(c[1]), b[1]))
PPC_PS(ps_msub, fma(a[0], ppc_round_c(c[0]), -b[0]), fma(a[1], ppc_round_c(c[1]), -b[1]))
PPC_PS(ps_nmadd, ppc_negate_unless_nan(fma(a[0], ppc_round_c(c[0]), b[0])),
       ppc_negate_unless_nan(fma(a[1], ppc_round_c(c[1]), b[1])))
PPC_PS(ps_nmsub, ppc_negate_unless_nan(fma(a[0], ppc_round_c(c[0]), -b[0])),
       ppc_negate_unless_nan(fma(a[1], ppc_round_c(c[1]), -b[1])))
PPC_PS(ps_madds0, fma(a[0], ppc_round_c(c[0]), b[0]), fma(a[1], ppc_round_c(c[0]), b[1]))
PPC_PS(ps_madds1, fma(a[0], ppc_round_c(c[1]), b[0]), fma(a[1], ppc_round_c(c[1]), b[1]))
PPC_PS(ps_muls0, a[0] * ppc_round_c(c[0]), a[1] * ppc_round_c(c[0]))
PPC_PS(ps_muls1, a[0] * ppc_round_c(c[1]), a[1] * ppc_round_c(c[1]))
PPC_PS(ps_sum0, a[0] + b[1], c[1])
PPC_PS(ps_sum1, c[0], a[0] + b[1])
/* Hardware uses estimate tables; these are exact results. To validate. */
PPC_PS(ps_res, 1.0 / b[0], 1.0 / b[1])
PPC_PS(ps_rsqrte, 1.0 / sqrt(b[0]), 1.0 / sqrt(b[1]))
#undef PPC_PS

/* Selects, moves and merges copy values without rounding. */
#define PPC_PSMOVE(name, E0, E1)                                     \
  PPC_SEM void ppc_op_##name(PPCState* s, uint32_t w) {             \
    const double* a = s->ps[ppc_rA(w)];                             \
    const double* b = s->ps[ppc_rB(w)];                             \
    const double* c = s->ps[ppc_rC(w)];                             \
    (void)a; (void)b; (void)c;                                      \
    double r0 = (E0), r1 = (E1);                                    \
    s->ps[ppc_rD(w)][0] = r0;                                       \
    s->ps[ppc_rD(w)][1] = r1;                                       \
    ppc_fp_rc(s, w);                                                \
  }

PPC_PSMOVE(ps_sel, a[0] >= 0.0 ? c[0] : b[0], a[1] >= 0.0 ? c[1] : b[1])
PPC_PSMOVE(ps_neg, ppc_bits_f64(ppc_f64_bits(b[0]) ^ (1ull << 63)), ppc_bits_f64(ppc_f64_bits(b[1]) ^ (1ull << 63)))
PPC_PSMOVE(ps_abs, ppc_bits_f64(ppc_f64_bits(b[0]) & ~(1ull << 63)), ppc_bits_f64(ppc_f64_bits(b[1]) & ~(1ull << 63)))
PPC_PSMOVE(ps_nabs, ppc_bits_f64(ppc_f64_bits(b[0]) | (1ull << 63)), ppc_bits_f64(ppc_f64_bits(b[1]) | (1ull << 63)))
PPC_PSMOVE(ps_mr, b[0], b[1])
PPC_PSMOVE(ps_merge00, a[0], b[0])
PPC_PSMOVE(ps_merge01, a[0], b[1])
PPC_PSMOVE(ps_merge10, a[1], b[0])
PPC_PSMOVE(ps_merge11, a[1], b[1])
#undef PPC_PSMOVE

PPC_SEM void ppc_op_ps_cmpu0(PPCState* s, uint32_t w) { ppc_fcmp(s, ppc_crfD(w), s->ps[ppc_rA(w)][0], s->ps[ppc_rB(w)][0]); }
PPC_SEM void ppc_op_ps_cmpo0(PPCState* s, uint32_t w) { ppc_fcmp(s, ppc_crfD(w), s->ps[ppc_rA(w)][0], s->ps[ppc_rB(w)][0]); }
PPC_SEM void ppc_op_ps_cmpu1(PPCState* s, uint32_t w) { ppc_fcmp(s, ppc_crfD(w), s->ps[ppc_rA(w)][1], s->ps[ppc_rB(w)][1]); }
PPC_SEM void ppc_op_ps_cmpo1(PPCState* s, uint32_t w) { ppc_fcmp(s, ppc_crfD(w), s->ps[ppc_rA(w)][1], s->ps[ppc_rB(w)][1]); }

PPC_SEM void ppc_op_invalid(PPCState* s, uint32_t w) {
  (void)w;
  if (s->host && s->host->trap) s->host->trap(s);
}

#undef PPC_SEM

#ifdef __cplusplus
}
#endif
