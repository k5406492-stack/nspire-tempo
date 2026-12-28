/* The probe: everything Tempo needs to know about a calculator, by reading only. It is given a ProbeHw,
 * which has no way to write a register. */
#ifndef TEMPO_PROBE_H
#define TEMPO_PROBE_H
#include "clock.h"

typedef struct {
    uint32_t khz_reg, khz, walk_us, odd;
    unsigned m;
    uint32_t code_hash;          /* the OS's clock code, 0xA4001000-0xA40019FF */
} ProbeResult;

typedef struct { char *buf; uint32_t size, len; } Text;

/* Fill sram (SRAM_BYTES) with a copy of the on-chip memory, report into out. */
void probe_run(const ProbeHw *hw, ProbeResult *res, uint32_t *sram, Text *out);
void text_add(Text *t, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
