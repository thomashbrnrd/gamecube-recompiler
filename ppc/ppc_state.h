/* Guest CPU state and memory access, usable from C (generated code) and C++ (interpreter, runtime). */
#pragma once

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  PPC_RAM_SIZE = 24 * 1024 * 1024,
  PPC_L2C_SIZE = 16 * 1024,
};
#define PPC_L2C_BASE 0xE0000000u

enum {
  PPC_SPR_XER = 1, PPC_SPR_LR = 8, PPC_SPR_CTR = 9, PPC_SPR_DSISR = 18, PPC_SPR_DAR = 19, PPC_SPR_DEC = 22,
  PPC_SPR_SRR0 = 26, PPC_SPR_SRR1 = 27, PPC_SPR_SPRG0 = 272, PPC_SPR_TBL = 268, PPC_SPR_TBU = 269,
  PPC_SPR_TBL_W = 284, PPC_SPR_TBU_W = 285, PPC_SPR_PVR = 287, PPC_SPR_GQR0 = 912, PPC_SPR_HID2 = 920,
  PPC_SPR_WPAR = 921, PPC_SPR_DMAU = 922, PPC_SPR_DMAL = 923, PPC_SPR_HID0 = 1008, PPC_SPR_HID1 = 1009,
  PPC_SPR_L2CR = 1017,
};

typedef struct PPCState PPCState;

/* Hooks into the rest of the machine. Any may be null: the access is then ignored (reads return 0). */
typedef struct PPCHost {
  uint32_t (*mmio_read)(PPCState* s, uint32_t addr, int size);
  void (*mmio_write)(PPCState* s, uint32_t addr, uint32_t value, int size);
  void (*spr_written)(PPCState* s, uint32_t spr);  /* after the value is stored: DMA, decrementer, ... */
  uint64_t (*timebase)(PPCState* s);
  void (*trap)(PPCState* s);
  void (*msr_written)(PPCState* s);
  void (*icache_invalidate)(PPCState* s, uint32_t addr);
} PPCHost;

struct PPCState {
  uint32_t gpr[32];
  double ps[32][2];  /* FPR i is ps[i][0]; ps[i][1] is the second paired-single slot */
  uint32_t cr;       /* CR0 in bits 31..28 */
  uint32_t lr, ctr;
  uint32_t xer_so, xer_ov, xer_ca, xer_bc;
  uint32_t fpscr, msr;
  uint32_t pc, npc;  /* npc: next pc, written by branch semantics */
  uint32_t sr[16];
  uint32_t spr[1024]; /* every SPR not held above: GQRs, SRR0/1, HIDs, BATs, ... */
  uint32_t reserve, reserve_addr;
  uint8_t* ram;      /* PPC_RAM_SIZE bytes, big-endian guest layout */
  uint8_t* l2c;      /* locked cache, PPC_L2C_SIZE bytes */
  const PPCHost* host;
  void* user;
};

/* ---- memory ---- */

/* Cached (0x8...) and uncached (0xC...) views of MEM1 both map to physical RAM. */
static inline uint8_t* ppc_ram_ptr(PPCState* s, uint32_t ea, uint32_t size) {
  uint32_t p = ea & 0x3FFFFFFFu;
  return p <= PPC_RAM_SIZE - size ? s->ram + p : 0;
}

static inline uint8_t* ppc_l2c_ptr(PPCState* s, uint32_t ea, uint32_t size) {
  uint32_t off = ea - PPC_L2C_BASE;
  return off <= PPC_L2C_SIZE - size ? s->l2c + off : 0;
}

static inline uint32_t ppc_read_slow(PPCState* s, uint32_t ea, int size) {
  uint8_t* p = ppc_l2c_ptr(s, ea, (uint32_t)size);
  if (p) {
    uint32_t v = 0;
    for (int i = 0; i < size; ++i) v = (v << 8) | p[i];
    return v;
  }
  return s->host && s->host->mmio_read ? s->host->mmio_read(s, ea, size) : 0;
}

static inline void ppc_write_slow(PPCState* s, uint32_t ea, uint32_t v, int size) {
  uint8_t* p = ppc_l2c_ptr(s, ea, (uint32_t)size);
  if (p) {
    for (int i = size - 1; i >= 0; --i, v >>= 8) p[i] = (uint8_t)v;
    return;
  }
  if (s->host && s->host->mmio_write) s->host->mmio_write(s, ea, v, size);
}

static inline uint8_t ppc_read8(PPCState* s, uint32_t ea) {
  uint8_t* p = ppc_ram_ptr(s, ea, 1);
  return p ? *p : (uint8_t)ppc_read_slow(s, ea, 1);
}

static inline uint16_t ppc_read16(PPCState* s, uint32_t ea) {
  uint8_t* p = ppc_ram_ptr(s, ea, 2);
  if (!p) return (uint16_t)ppc_read_slow(s, ea, 2);
  uint16_t v;
  memcpy(&v, p, 2);
  return __builtin_bswap16(v);
}

static inline uint32_t ppc_read32(PPCState* s, uint32_t ea) {
  uint8_t* p = ppc_ram_ptr(s, ea, 4);
  if (!p) return ppc_read_slow(s, ea, 4);
  uint32_t v;
  memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}

static inline uint64_t ppc_read64(PPCState* s, uint32_t ea) {
  return ((uint64_t)ppc_read32(s, ea) << 32) | ppc_read32(s, ea + 4);
}

static inline void ppc_write8(PPCState* s, uint32_t ea, uint8_t v) {
  uint8_t* p = ppc_ram_ptr(s, ea, 1);
  if (p) *p = v;
  else ppc_write_slow(s, ea, v, 1);
}

static inline void ppc_write16(PPCState* s, uint32_t ea, uint16_t v) {
  uint8_t* p = ppc_ram_ptr(s, ea, 2);
  if (!p) {
    ppc_write_slow(s, ea, v, 2);
    return;
  }
  v = __builtin_bswap16(v);
  memcpy(p, &v, 2);
}

static inline void ppc_write32(PPCState* s, uint32_t ea, uint32_t v) {
  uint8_t* p = ppc_ram_ptr(s, ea, 4);
  if (!p) {
    ppc_write_slow(s, ea, v, 4);
    return;
  }
  v = __builtin_bswap32(v);
  memcpy(p, &v, 4);
}

static inline void ppc_write64(PPCState* s, uint32_t ea, uint64_t v) {
  ppc_write32(s, ea, (uint32_t)(v >> 32));
  ppc_write32(s, ea + 4, (uint32_t)v);
}

#ifdef __cplusplus
}
#endif
