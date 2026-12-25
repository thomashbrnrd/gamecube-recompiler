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
  PPC_MEM2 = 0x10000000,  /* the Wii's second memory, by physical address */
  PPC_MEM2_SIZE = 64 * 1024 * 1024,
};
#define PPC_L2C_BASE 0xE0000000u
#define PPC_VM_BASE 0x7E000000u

enum {
  PPC_SPR_XER = 1, PPC_SPR_LR = 8, PPC_SPR_CTR = 9, PPC_SPR_DSISR = 18, PPC_SPR_DAR = 19, PPC_SPR_DEC = 22,
  PPC_SPR_SRR0 = 26, PPC_SPR_SRR1 = 27, PPC_SPR_SPRG0 = 272, PPC_SPR_TBL = 268, PPC_SPR_TBU = 269,
  PPC_SPR_TBL_W = 284, PPC_SPR_TBU_W = 285, PPC_SPR_PVR = 287, PPC_SPR_GQR0 = 912, PPC_SPR_HID2 = 920,
  PPC_SPR_WPAR = 921, PPC_SPR_DMAU = 922, PPC_SPR_DMAL = 923, PPC_SPR_HID0 = 1008, PPC_SPR_HID1 = 1009,
  PPC_SPR_L2CR = 1017,
};

typedef struct PPCState PPCState;

/* Generated functions take the state as `PPCState* restrict` and callees promise not to keep the pointer: the
 * compiler then knows that guest memory never overlaps the registers and holds them in host registers. */
#if defined(__clang__)
#define PPC_NOESCAPE __attribute__((noescape))
#else
#define PPC_NOESCAPE
#endif

/* Hooks into the rest of the machine. Any may be null: the access is then ignored (reads return 0). */
typedef struct PPCHost {
  uint32_t (*mmio_read)(PPCState* s, uint32_t addr, int size);
  void (*mmio_write)(PPCState* s, uint32_t addr, uint32_t value, int size);
  uint32_t (*spr_read)(PPCState* s, uint32_t spr);  /* decrementer only */
  void (*spr_written)(PPCState* s, uint32_t spr);   /* after the value is stored: DMA, decrementer, ... */
  uint64_t (*timebase)(PPCState* s);
  void (*trap)(PPCState* s);
  void (*msr_written)(PPCState* s);
  void (*icache_invalidate)(PPCState* s, uint32_t addr);
} PPCHost;

/* Gather pipe: stores to 0xCC008000, handed over in 32-byte bursts. */
#define PPC_PIPE_BASE 0xCC008000u
typedef struct PPCPipe {
  uint8_t data[40];
  uint32_t len;
  void (*burst)(void* user); /* takes the first 32 bytes */
  void* user;
} PPCPipe;

struct PPCState {
  uint32_t gpr[32];
  double ps[32][2];  /* FPR i is ps[i][0]; ps[i][1] is the second paired-single slot */
  int64_t crf[9];    /* CR fields 0-7, then FPSCR[FPCC], as compare results: see "condition fields" in ppc_sem.h */
  uint8_t crso[9];   /* their SO (or unordered) bits */
  uint32_t lr, ctr;
  uint32_t xer_so, xer_ov, xer_ca, xer_bc;
  uint32_t fpscr, msr; /* fpscr without FPCC: read it with ppc_fpscr() */
  uint32_t pc, npc;  /* npc: next pc, written by branch semantics */
  uint32_t sr[16];
  uint32_t spr[1024]; /* every SPR not held above: GQRs, SRR0/1, HIDs, BATs, ... */
  uint32_t reserve, reserve_addr;
  uint8_t* ram;      /* indexed by physical address, big-endian guest layout */
  uint8_t* l2c;      /* locked cache, PPC_L2C_SIZE bytes */
  const PPCHost* host;
  void* user;
  PPCState* self;    /* this state, for the slow paths below (set by ppc_init_state) */
  PPCPipe* pipe;     /* when set, pipe stores skip mmio_write: games send tens of thousands a frame */
};

/* ---- memory ---- */

/* With PPC_MIRRORED_RAM, s->ram heads a 4 GiB range laid out as the guest sees it:
 * MEM1 at 0, 0x80000000 and 0xC0000000, MEM2 0x10000000 above each, the locked cache at 0xE0000000, blank memory
 * elsewhere (MEM2 too on GameCube, where nothing uses it). An access then needs
 * one bit test instead of a masked range check, and none at all when it cannot be to hardware registers. Set it to 0
 * where address space cannot be laid out so (WebAssembly). */
#ifndef PPC_MIRRORED_RAM
#define PPC_MIRRORED_RAM 1
#endif

static inline uint32_t ppc_physical(uint32_t ea) { return ea & 0x1FFFFFFFu; }

/* Whether [physical, physical + size) is in MEM1 or MEM2. */
static inline int ppc_is_ram(uint32_t physical, uint32_t size) {
  if (physical < PPC_RAM_SIZE) return size <= PPC_RAM_SIZE - physical;
#if PPC_MIRRORED_RAM
  if (physical - PPC_MEM2 < PPC_MEM2_SIZE) return size <= PPC_MEM2_SIZE - (physical - PPC_MEM2);
#endif
  return 0;
}

/* Cached (0x8...) and uncached (0xC...) views both map to physical RAM. */
static inline uint8_t* ppc_ram_ptr(PPCState* s, uint32_t ea, uint32_t size) {
  uint32_t p = ea & 0x3FFFFFFFu;
  return ppc_is_ram(p, size) ? s->ram + p : 0;
}

static inline uint8_t* ppc_l2c_ptr(PPCState* s, uint32_t ea, uint32_t size) {
  uint32_t off = ea - PPC_L2C_BASE;
  return off <= PPC_L2C_SIZE - size ? s->l2c + off : 0;
}

/* Memory other than MEM1: the locked cache, and the virtual memory of the SDK's VM library (up to 32 MiB below
 * 0x80000000). The library fills its pages from ARAM when they are touched; here all of them are always present. */
static inline uint8_t* ppc_other_ptr(PPCState* s, uint32_t ea, uint32_t size) {
#if PPC_MIRRORED_RAM
  if (ea >= PPC_VM_BASE && ea <= 0x80000000u - size) return s->ram + ea;
#endif
  return ppc_l2c_ptr(s, ea, size);
}

static inline void ppc_init_state(PPCState* s) {
  s->self = s;
  for (int i = 0; i < 9; ++i) s->crf[i] = (int64_t)0x4000000000000001; /* LT, GT and EQ clear */
}

/* Locked cache and hardware registers. Out of line: inlining them at every access almost doubles code size.
 * They take `s->self`, not `s`: the compiler sees they cannot touch the registers, and need not write them back
 * before a call that hardly ever happens. So a hardware access must not look at guest registers. */
/* The rare paths keep nearly every register themselves (all but x0-x8, x16-x18 and v0-v7), so that recompiled code
 * need not spill its own around them. */
#if __has_attribute(preserve_all) && defined(__aarch64__)
#define PPC_RARE_CALL __attribute__((preserve_all))
#else
#define PPC_RARE_CALL
#endif
PPC_RARE_CALL uint32_t ppc_read_slow(PPCState* self, uint32_t ea, int size);
PPC_RARE_CALL void ppc_write_slow8(PPCState* self, uint32_t ea, uint32_t v); /* one per size: most calls feed the GX pipe */
PPC_RARE_CALL void ppc_write_slow16(PPCState* self, uint32_t ea, uint32_t v);
PPC_RARE_CALL void ppc_write_slow32(PPCState* self, uint32_t ea, uint32_t v);

/* s->ram and s->l2c come from here. */
uint8_t* ppc_alloc_ram(uint8_t** l2c);

/* Always inlined: a call given the local copy of the registers would keep all of it in memory. */
#define PPC_SEM static inline __attribute__((always_inline))

/* Whether [ea, ea + size) is in MEM1, at offset *p. The accesses below load s->ram before testing it: the compiler
 * then loads it once per function instead of once per access. */
PPC_SEM int ppc_in_ram(uint32_t ea, uint32_t size, uint32_t* p) {
#if PPC_MIRRORED_RAM
  (void)size;
  *p = ea;
  return __builtin_expect(!(ea & 0x40000000u), 1); /* a set bit: uncached RAM, hardware or locked cache */
#else
  *p = ea & 0x3FFFFFFFu;
  return __builtin_expect(*p <= PPC_RAM_SIZE - size, 1);
#endif
}

/* Eight bytes at once are never read from a hardware register: with mirrored RAM, any address will do. */
PPC_SEM int ppc_in_ram_read8(uint32_t ea, uint32_t* p) {
#if PPC_MIRRORED_RAM
  *p = ea;
  return 1;
#else
  return ppc_in_ram(ea, 8, p);
#endif
}

PPC_SEM uint8_t ppc_read8(PPCState* s, uint32_t ea) {
  uint8_t* ram = s->ram;
  uint32_t p;
  return ppc_in_ram(ea, 1, &p) ? ram[p] : (uint8_t)ppc_read_slow(s->self, ea, 1);
}

PPC_SEM uint16_t ppc_read16(PPCState* s, uint32_t ea) {
  uint8_t* ram = s->ram;
  uint32_t p;
  uint16_t v;
  if (!ppc_in_ram(ea, 2, &p)) return (uint16_t)ppc_read_slow(s->self, ea, 2);
  memcpy(&v, ram + p, 2);
  return __builtin_bswap16(v);
}

PPC_SEM uint32_t ppc_read32(PPCState* s, uint32_t ea) {
  uint8_t* ram = s->ram;
  uint32_t p, v;
  if (!ppc_in_ram(ea, 4, &p)) return ppc_read_slow(s->self, ea, 4);
  memcpy(&v, ram + p, 4);
  return __builtin_bswap32(v);
}

PPC_SEM uint64_t ppc_read64(PPCState* s, uint32_t ea) {
  uint8_t* ram = s->ram;
  uint32_t p;
  uint64_t v;
  if (!ppc_in_ram_read8(ea, &p)) return (uint64_t)ppc_read32(s, ea) << 32 | ppc_read32(s, ea + 4);
  memcpy(&v, ram + p, 8);
  return __builtin_bswap64(v);
}

PPC_SEM void ppc_write8(PPCState* s, uint32_t ea, uint8_t v) {
  uint8_t* ram = s->ram;
  uint32_t p;
  if (ppc_in_ram(ea, 1, &p)) ram[p] = v;
  else ppc_write_slow8(s->self, ea, v);
}

PPC_SEM void ppc_write16(PPCState* s, uint32_t ea, uint16_t v) {
  uint8_t* ram = s->ram;
  uint32_t p;
  if (!ppc_in_ram(ea, 2, &p)) {
    ppc_write_slow16(s->self, ea, v);
    return;
  }
  v = __builtin_bswap16(v);
  memcpy(ram + p, &v, 2);
}

PPC_SEM void ppc_write32(PPCState* s, uint32_t ea, uint32_t v) {
  uint8_t* ram = s->ram;
  uint32_t p;
  if (!ppc_in_ram(ea, 4, &p)) {
    ppc_write_slow32(s->self, ea, v);
    return;
  }
  v = __builtin_bswap32(v);
  memcpy(ram + p, &v, 4);
}

PPC_SEM void ppc_write64(PPCState* s, uint32_t ea, uint64_t v) {
  uint8_t* ram = s->ram;
  uint32_t p;
  if (!ppc_in_ram(ea, 8, &p)) {
    ppc_write32(s, ea, (uint32_t)(v >> 32));
    ppc_write32(s, ea + 4, (uint32_t)v);
    return;
  }
  v = __builtin_bswap64(v);
  memcpy(ram + p, &v, 8);
}

/* Whether the pipe now holds a whole burst. */
static inline int ppc_pipe_append(PPCPipe* pipe, uint32_t v, int size) {
  v = __builtin_bswap32(v << (32 - 8 * size));
  memcpy(pipe->data + pipe->len, &v, 4);
  return (pipe->len += (uint32_t)size) >= 32;
}

static inline void ppc_pipe_burst(PPCPipe* pipe) {
  pipe->burst(pipe->user);
  pipe->len -= 32;
  memcpy(pipe->data, pipe->data + 32, 4);
}

static inline void ppc_pipe_store(PPCPipe* pipe, uint32_t v, int size) {
  if (ppc_pipe_append(pipe, v, size)) ppc_pipe_burst(pipe);
}

#ifdef __cplusplus
}
#endif
