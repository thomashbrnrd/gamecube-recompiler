#include "ppc_state.h"

extern "C" uint32_t ppc_read_slow(PPCState* s, uint32_t ea, int size) {
  uint8_t* p = ppc_l2c_ptr(s, ea, (uint32_t)size);
  if (p) {
    uint32_t v = 0;
    for (int i = 0; i < size; ++i) v = (v << 8) | p[i];
    return v;
  }
  return s->host && s->host->mmio_read ? s->host->mmio_read(s, ea, size) : 0;
}

extern "C" void ppc_write_slow(PPCState* s, uint32_t ea, uint32_t v, int size) {
  uint8_t* p = ppc_l2c_ptr(s, ea, (uint32_t)size);
  if (p) {
    for (int i = size - 1; i >= 0; --i, v >>= 8) p[i] = (uint8_t)v;
    return;
  }
  if (s->host && s->host->mmio_write) s->host->mmio_write(s, ea, v, size);
}
