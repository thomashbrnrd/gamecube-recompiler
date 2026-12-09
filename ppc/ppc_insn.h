/* Gekko instruction list and field accessors, shared by the recompiler, the interpreter and generated code. */
#pragma once

#include <stdint.h>

/* Every Gekko (PowerPC 750CL) instruction. Record (Rc) and overflow (OE) bits are fields, not separate ops. */
#define PPC_OPS(X)                                                                                   \
  X(invalid)                                                                                         \
  /* integer arithmetic */                                                                           \
  X(addi) X(addis) X(addic) X(addic_rc) X(subfic) X(mulli)                                           \
  X(add) X(addc) X(adde) X(addme) X(addze) X(subf) X(subfc) X(subfe) X(subfme) X(subfze) X(neg)      \
  X(mullw) X(mulhw) X(mulhwu) X(divw) X(divwu)                                                       \
  /* compare, logical, rotate, shift */                                                              \
  X(cmp) X(cmpi) X(cmpl) X(cmpli)                                                                    \
  X(andi_rc) X(andis_rc) X(ori) X(oris) X(xori) X(xoris)                                             \
  X(and_) X(andc) X(or_) X(orc) X(xor_) X(nand) X(nor) X(eqv) X(extsb) X(extsh) X(cntlzw)            \
  X(rlwimi) X(rlwinm) X(rlwnm) X(slw) X(srw) X(sraw) X(srawi)                                        \
  /* branch, condition register, system */                                                          \
  X(b) X(bc) X(bclr) X(bcctr) X(sc) X(rfi) X(tw) X(twi)                                              \
  X(crand) X(crandc) X(creqv) X(crnand) X(crnor) X(cror) X(crorc) X(crxor) X(mcrf) X(mcrxr)          \
  X(mfcr) X(mtcrf) X(mfmsr) X(mtmsr) X(mfspr) X(mtspr) X(mftb) X(mfsr) X(mfsrin) X(mtsr) X(mtsrin)   \
  X(isync) X(sync) X(eieio) X(tlbie) X(tlbsync) X(eciwx) X(ecowx)                                    \
  X(dcbf) X(dcbi) X(dcbst) X(dcbt) X(dcbtst) X(dcbz) X(dcbz_l) X(icbi)                               \
  /* integer load/store */                                                                           \
  X(lbz) X(lbzu) X(lbzx) X(lbzux) X(lhz) X(lhzu) X(lhzx) X(lhzux) X(lha) X(lhau) X(lhax) X(lhaux)    \
  X(lwz) X(lwzu) X(lwzx) X(lwzux) X(lhbrx) X(lwbrx) X(lwarx) X(lmw) X(lswi) X(lswx)                  \
  X(stb) X(stbu) X(stbx) X(stbux) X(sth) X(sthu) X(sthx) X(sthux) X(stw) X(stwu) X(stwx) X(stwux)    \
  X(sthbrx) X(stwbrx) X(stwcx_rc) X(stmw) X(stswi) X(stswx)                                          \
  /* floating-point load/store */                                                                    \
  X(lfs) X(lfsu) X(lfsx) X(lfsux) X(lfd) X(lfdu) X(lfdx) X(lfdux)                                    \
  X(stfs) X(stfsu) X(stfsx) X(stfsux) X(stfd) X(stfdu) X(stfdx) X(stfdux) X(stfiwx)                  \
  /* floating-point arithmetic */                                                                    \
  X(fadd) X(fadds) X(fsub) X(fsubs) X(fmul) X(fmuls) X(fdiv) X(fdivs) X(fres) X(frsqrte) X(fsel)     \
  X(fmadd) X(fmadds) X(fmsub) X(fmsubs) X(fnmadd) X(fnmadds) X(fnmsub) X(fnmsubs)                    \
  X(fabs) X(fnabs) X(fneg) X(fmr) X(frsp) X(fctiw) X(fctiwz) X(fcmpu) X(fcmpo)                       \
  X(mffs) X(mtfsf) X(mtfsfi) X(mtfsb0) X(mtfsb1) X(mcrfs)                                            \
  /* paired singles */                                                                               \
  X(psq_l) X(psq_lu) X(psq_lx) X(psq_lux) X(psq_st) X(psq_stu) X(psq_stx) X(psq_stux)                \
  X(ps_add) X(ps_sub) X(ps_mul) X(ps_div) X(ps_madd) X(ps_msub) X(ps_nmadd) X(ps_nmsub)              \
  X(ps_madds0) X(ps_madds1) X(ps_muls0) X(ps_muls1) X(ps_sum0) X(ps_sum1)                            \
  X(ps_res) X(ps_rsqrte) X(ps_sel) X(ps_neg) X(ps_abs) X(ps_nabs) X(ps_mr)                           \
  X(ps_merge00) X(ps_merge01) X(ps_merge10) X(ps_merge11)                                            \
  X(ps_cmpu0) X(ps_cmpu1) X(ps_cmpo0) X(ps_cmpo1)

/* Field accessors. PowerPC numbers bits from the MSB; these use shifts on the raw word. */
static inline uint32_t ppc_opcd(uint32_t w) { return w >> 26; }
static inline uint32_t ppc_rD(uint32_t w) { return (w >> 21) & 31; }
static inline uint32_t ppc_rS(uint32_t w) { return (w >> 21) & 31; }
static inline uint32_t ppc_rA(uint32_t w) { return (w >> 16) & 31; }
static inline uint32_t ppc_rB(uint32_t w) { return (w >> 11) & 31; }
static inline uint32_t ppc_rC(uint32_t w) { return (w >> 6) & 31; }
static inline int32_t ppc_simm(uint32_t w) { return (int16_t)(w & 0xFFFF); }
static inline uint32_t ppc_uimm(uint32_t w) { return w & 0xFFFF; }
static inline int ppc_rc(uint32_t w) { return w & 1; }
static inline int ppc_oe(uint32_t w) { return (w >> 10) & 1; }
static inline int ppc_lk(uint32_t w) { return w & 1; }
static inline int ppc_aa(uint32_t w) { return (w >> 1) & 1; }
static inline uint32_t ppc_bo(uint32_t w) { return (w >> 21) & 31; }
static inline uint32_t ppc_bi(uint32_t w) { return (w >> 16) & 31; }
static inline uint32_t ppc_crfD(uint32_t w) { return (w >> 23) & 7; }
static inline uint32_t ppc_crfS(uint32_t w) { return (w >> 18) & 7; }
static inline uint32_t ppc_spr(uint32_t w) { return ((w >> 6) & 0x3E0) | ((w >> 16) & 0x1F); }
static inline uint32_t ppc_sh(uint32_t w) { return (w >> 11) & 31; }
static inline uint32_t ppc_mb(uint32_t w) { return (w >> 6) & 31; }
static inline uint32_t ppc_me(uint32_t w) { return (w >> 1) & 31; }

/* Target of b / bc, given the instruction address. */
static inline uint32_t ppc_branch_target(uint32_t w, uint32_t pc) {
  int32_t disp = ppc_opcd(w) == 18 ? ((int32_t)(w << 6) >> 6) & ~3 : (int32_t)(int16_t)(w & 0xFFFC);
  return ppc_aa(w) ? (uint32_t)disp : pc + (uint32_t)disp;
}
