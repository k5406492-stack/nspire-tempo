/* The calculator's side of ProbeHw: the only file in the probe that touches a register, and
 * it only loads. tools/check_readonly.sh holds it to that. */
#include <stdint.h>
#include <stdlib.h>
#include "hw_read_nspire.h"

static uint32_t rd(uint32_t addr)
{
    uint32_t v;
    __asm__ volatile("ldr %0, [%1]" : "=r"(v) : "r"(addr));
    return v;
}

/* 4 cycles a turn on the ARM926: 1 for the subtraction, 3 for the branch taken */
static __attribute__((noinline, aligned(32))) void loop(uint32_t n)
{
    __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b" : "+r"(n) : : "cc");
}

static uint32_t *walked;
int hw_read_init(void) { return !walked && !(walked = calloc(1, WALK_BYTES)); }
void hw_read_done(void) { free(walked); walked = 0; }

/* one word of every 32-byte cache line, so each is a line fetched from memory */
static __attribute__((noinline, aligned(32))) void walk(void)
{
    const uint32_t *p = walked, *const end = walked + WALK_BYTES / 4;
    uint32_t a;
    __asm__ volatile("1: ldr %1, [%0], #32\n\tcmp %0, %2\n\tblo 1b"
                     : "+r"(p), "=&r"(a) : "r"(end) : "cc", "memory");
}

const ProbeHw HW_READ = {rd, loop, walk};
