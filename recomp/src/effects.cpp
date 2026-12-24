#include "effects.hpp"

namespace ppc {
namespace {

RegSet gpr(uint32_t r) { return reg_bit(kGpr + int(r)); }
RegSet ps0(uint32_t r) { return reg_bit(kPs0 + int(r)); }
RegSet ps1(uint32_t r) { return reg_bit(kPs1 + int(r)); }
RegSet both(uint32_t r) { return ps0(r) | ps1(r); }
RegSet crf(uint32_t f) { return reg_bit(kCrf + int(f)); }
RegSet cr_bit(uint32_t b) { return crf(b >> 2); }
RegSet from_gpr(uint32_t first) { return RegSet(0xFFFFFFFFu << first & 0xFFFFFFFFu); }

}  // namespace

bool register_effects(Op op, uint32_t w, RegSet* reads, RegSet* writes) {
  RegSet r = 0, out = 0;
  const uint32_t d = ppc_rD(w), a = ppc_rA(w), b = ppc_rB(w), c = ppc_rC(w);
  const RegSet a0 = a ? gpr(a) : 0;  // rA = 0 reads as zero in address computations
  // Record form of integer instructions: CR0 from the result and XER[SO].
  auto record = [&] {
    if (ppc_rc(w)) r |= reg_bit(kXerSo), out |= crf(0);
  };
  auto overflow = [&] {
    if (ppc_oe(w)) r |= reg_bit(kXerSo), out |= reg_bit(kXerSo) | reg_bit(kXerOv);
  };
  switch (op) {
    case Op::addi: case Op::addis: r = a0; out = gpr(d); break;
    case Op::mulli: r = gpr(a); out = gpr(d); break;
    case Op::addic: case Op::subfic: r = gpr(a); out = gpr(d) | reg_bit(kXerCa); break;
    case Op::addic_rc: r = gpr(a) | reg_bit(kXerSo); out = gpr(d) | reg_bit(kXerCa) | crf(0); break;
    case Op::adde: case Op::subfe:
      r = gpr(a) | gpr(b) | reg_bit(kXerCa); out = gpr(d) | reg_bit(kXerCa); record(); overflow(); break;
    case Op::addme: case Op::addze: case Op::subfme: case Op::subfze:
      r = gpr(a) | reg_bit(kXerCa); out = gpr(d) | reg_bit(kXerCa); record(); overflow(); break;
    case Op::addc: case Op::subfc:
      r = gpr(a) | gpr(b); out = gpr(d) | reg_bit(kXerCa); record(); overflow(); break;
    case Op::add: case Op::subf: case Op::mullw: case Op::divw: case Op::divwu:
      r = gpr(a) | gpr(b); out = gpr(d); record(); overflow(); break;
    case Op::neg: r = gpr(a); out = gpr(d); record(); overflow(); break;
    case Op::mulhw: case Op::mulhwu: r = gpr(a) | gpr(b); out = gpr(d); record(); break;

    case Op::cmp: case Op::cmpl: r = gpr(a) | gpr(b) | reg_bit(kXerSo); out = crf(ppc_crfD(w)); break;
    case Op::cmpi: case Op::cmpli: r = gpr(a) | reg_bit(kXerSo); out = crf(ppc_crfD(w)); break;

    case Op::andi_rc: case Op::andis_rc: r = gpr(d) | reg_bit(kXerSo); out = gpr(a) | crf(0); break;
    case Op::ori: case Op::oris: case Op::xori: case Op::xoris: r = gpr(d); out = gpr(a); break;
    case Op::and_: case Op::andc: case Op::or_: case Op::orc: case Op::xor_: case Op::nand: case Op::nor: case Op::eqv:
    case Op::rlwnm: case Op::slw: case Op::srw:
      r = gpr(d) | gpr(b); out = gpr(a); record(); break;
    case Op::extsb: case Op::extsh: case Op::cntlzw: case Op::rlwinm: r = gpr(d); out = gpr(a); record(); break;
    case Op::rlwimi: r = gpr(d) | gpr(a); out = gpr(a); record(); break;
    case Op::sraw: r = gpr(d) | gpr(b); out = gpr(a) | reg_bit(kXerCa); record(); break;
    case Op::srawi: r = gpr(d); out = gpr(a) | reg_bit(kXerCa); record(); break;

    case Op::b: if (ppc_lk(w)) out = reg_bit(kLr); break;
    case Op::bc: case Op::bclr: case Op::bcctr:
      if (!(ppc_bo(w) & 16)) r |= cr_bit(ppc_bi(w));
      if (op != Op::bcctr && !(ppc_bo(w) & 4)) r |= reg_bit(kCtr), out |= reg_bit(kCtr);
      if (op == Op::bcctr) r |= reg_bit(kCtr);
      if (op == Op::bclr && ppc_lk(w)) r |= reg_bit(kLr);  // a plain return goes back to the C caller
      if (ppc_lk(w)) out |= reg_bit(kLr);
      break;

    case Op::crand: case Op::crandc: case Op::creqv: case Op::crnand: case Op::crnor: case Op::cror: case Op::crorc:
    case Op::crxor:
      r = cr_bit(a) | cr_bit(b) | cr_bit(d); out = cr_bit(d); break;
    case Op::mcrf: r = crf(ppc_crfS(w)); out = crf(ppc_crfD(w)); break;
    case Op::mfcr: for (uint32_t i = 0; i < 8; ++i) r |= crf(i); out = gpr(d); break;
    case Op::mtcrf: r = gpr(d); for (uint32_t i = 0; i < 8; ++i) if (w >> (19 - i) & 1) out |= crf(i); break;
    case Op::mfspr:
      if (ppc_spr(w) == PPC_SPR_LR) r = reg_bit(kLr);
      else if (ppc_spr(w) == PPC_SPR_CTR) r = reg_bit(kCtr);
      else return false;
      out = gpr(d);
      break;
    case Op::mtspr:
      r = gpr(d);
      if (ppc_spr(w) == PPC_SPR_LR) out = reg_bit(kLr);
      else if (ppc_spr(w) == PPC_SPR_CTR) out = reg_bit(kCtr);
      else return false;
      break;

    case Op::isync: case Op::sync: case Op::eieio: case Op::tlbie: case Op::tlbsync:
    case Op::dcbf: case Op::dcbi: case Op::dcbst: case Op::dcbt: case Op::dcbtst: break;
    case Op::dcbz: case Op::dcbz_l: r = a0 | gpr(b); break;

    case Op::lbz: case Op::lhz: case Op::lha: case Op::lwz: r = a0; out = gpr(d); break;
    case Op::lbzu: case Op::lhzu: case Op::lhau: case Op::lwzu: r = a0; out = gpr(d) | gpr(a); break;
    case Op::lbzx: case Op::lhzx: case Op::lhax: case Op::lwzx: case Op::lhbrx: case Op::lwbrx:
      r = a0 | gpr(b); out = gpr(d); break;
    case Op::lbzux: case Op::lhzux: case Op::lhaux: case Op::lwzux: r = a0 | gpr(b); out = gpr(d) | gpr(a); break;
    case Op::lmw: r = a0; out = from_gpr(d); break;
    case Op::stb: case Op::sth: case Op::stw: r = a0 | gpr(d); break;
    case Op::stbu: case Op::sthu: case Op::stwu: r = a0 | gpr(d); out = gpr(a); break;
    case Op::stbx: case Op::sthx: case Op::stwx: case Op::sthbrx: case Op::stwbrx: r = a0 | gpr(b) | gpr(d); break;
    case Op::stbux: case Op::sthux: case Op::stwux: r = a0 | gpr(b) | gpr(d); out = gpr(a); break;
    case Op::stmw: r = a0 | from_gpr(d); break;

    case Op::lfs: r = a0; out = both(d); break;
    case Op::lfsu: r = a0; out = both(d) | gpr(a); break;
    case Op::lfsx: r = a0 | gpr(b); out = both(d); break;
    case Op::lfsux: r = a0 | gpr(b); out = both(d) | gpr(a); break;
    case Op::lfd: r = a0; out = ps0(d); break;
    case Op::lfdu: r = a0; out = ps0(d) | gpr(a); break;
    case Op::lfdx: r = a0 | gpr(b); out = ps0(d); break;
    case Op::lfdux: r = a0 | gpr(b); out = ps0(d) | gpr(a); break;
    case Op::stfs: case Op::stfd: r = a0 | ps0(d); break;
    case Op::stfsu: case Op::stfdu: r = a0 | ps0(d); out = gpr(a); break;
    case Op::stfsx: case Op::stfdx: case Op::stfiwx: r = a0 | gpr(b) | ps0(d); break;
    case Op::stfsux: case Op::stfdux: r = a0 | gpr(b) | ps0(d); out = gpr(a); break;

    case Op::fadd: case Op::fsub: case Op::fdiv: r = ps0(a) | ps0(b); out = ps0(d); break;
    case Op::fmul: r = ps0(a) | ps0(c); out = ps0(d); break;
    case Op::fmadd: case Op::fmsub: case Op::fnmadd: case Op::fnmsub: case Op::fsel:
      r = ps0(a) | ps0(b) | ps0(c); out = ps0(d); break;
    case Op::frsqrte: case Op::fabs: case Op::fnabs: case Op::fneg: case Op::fmr: case Op::fctiwz:
      r = ps0(b); out = ps0(d); break;
    case Op::fadds: case Op::fsubs: case Op::fdivs: r = ps0(a) | ps0(b); out = both(d); break;
    case Op::fmuls: r = ps0(a) | ps0(c); out = both(d); break;
    case Op::fmadds: case Op::fmsubs: case Op::fnmadds: case Op::fnmsubs:
      r = ps0(a) | ps0(b) | ps0(c); out = both(d); break;
    case Op::fres: case Op::frsp: r = ps0(b); out = both(d); break;
    case Op::fcmpu: case Op::fcmpo: case Op::ps_cmpu0: case Op::ps_cmpo0:
      r = ps0(a) | ps0(b); out = crf(ppc_crfD(w)) | crf(8); break;
    case Op::ps_cmpu1: case Op::ps_cmpo1: r = ps1(a) | ps1(b); out = crf(ppc_crfD(w)) | crf(8); break;

    case Op::psq_l: case Op::psq_lu: r = a0 | reg_bit(kGqr + int(w >> 12 & 7)); out = both(d); break;
    case Op::psq_lx: case Op::psq_lux: r = a0 | gpr(b) | reg_bit(kGqr + int(w >> 7 & 7)); out = both(d); break;
    case Op::psq_st: case Op::psq_stu: r = a0 | both(d) | reg_bit(kGqr + int(w >> 12 & 7)); break;
    case Op::psq_stx: case Op::psq_stux: r = a0 | gpr(b) | both(d) | reg_bit(kGqr + int(w >> 7 & 7)); break;

    case Op::ps_add: case Op::ps_sub: case Op::ps_div: r = both(a) | both(b); out = both(d); break;
    case Op::ps_mul: r = both(a) | both(c); out = both(d); break;
    case Op::ps_muls0: r = both(a) | ps0(c); out = both(d); break;
    case Op::ps_muls1: r = both(a) | ps1(c); out = both(d); break;
    case Op::ps_madds0: r = both(a) | both(b) | ps0(c); out = both(d); break;
    case Op::ps_madds1: r = both(a) | both(b) | ps1(c); out = both(d); break;
    case Op::ps_madd: case Op::ps_msub: case Op::ps_nmadd: case Op::ps_nmsub: case Op::ps_sel:
      r = both(a) | both(b) | both(c); out = both(d); break;
    case Op::ps_sum0: r = ps0(a) | ps1(b) | ps1(c); out = both(d); break;
    case Op::ps_sum1: r = ps0(a) | ps1(b) | ps0(c); out = both(d); break;
    case Op::ps_res: case Op::ps_rsqrte: case Op::ps_neg: case Op::ps_abs: case Op::ps_nabs: case Op::ps_mr:
      r = both(b); out = both(d); break;
    case Op::ps_merge00: r = ps0(a) | ps0(b); out = both(d); break;
    case Op::ps_merge01: r = ps0(a) | ps1(b); out = both(d); break;
    case Op::ps_merge10: r = ps1(a) | ps0(b); out = both(d); break;
    case Op::ps_merge11: r = ps1(a) | ps1(b); out = both(d); break;
    default: return false;
  }
  if (op == Op::psq_lu || op == Op::psq_lux || op == Op::psq_stu || op == Op::psq_stux) out |= gpr(a);
  // The record form of floating-point instructions copies FPSCR bits into CR1: left to the whole state.
  const uint32_t group = w >> 26;
  if ((group == 59 || group == 63 || (group == 4 && (out >> kPs0 & 0xFFFFFFFFu))) && ppc_rc(w) &&
      op != Op::psq_lx && op != Op::psq_lux) return false;
  *reads = r;
  *writes = out;
  return true;
}

std::string copy_register(int reg, const char* to, const char* from) {
  auto one = [&](const std::string& field) { return std::string(to) + "->" + field + " = " + from + "->" + field + ";"; };
  auto n = [&](int first) { return std::to_string(reg - first); };
  if (reg < kPs0) return one("gpr[" + n(kGpr) + "]");
  if (reg < kPs1) return one("ps[" + n(kPs0) + "][0]");
  if (reg < kCrf) return one("ps[" + n(kPs1) + "][1]");
  if (reg < kLr) return one("crf[" + n(kCrf) + "]") + " " + one("crso[" + n(kCrf) + "]");
  switch (reg) {
    case kLr: return one("lr");
    case kCtr: return one("ctr");
    case kXerSo: return one("xer_so");
    case kXerOv: return one("xer_ov");
    case kXerCa: return one("xer_ca");
    default: return one("spr[" + std::to_string(PPC_SPR_GQR0 + reg - kGqr) + "]");
  }
}

}  // namespace ppc
