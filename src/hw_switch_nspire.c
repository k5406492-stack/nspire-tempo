/* The calculator's side of ClockHw: the one file that writes registers, and the one that puts
 * switch_arm.S into on-chip memory. With interrupts off from the borrowing to the giving back,
 * nobody else sees that memory changed. */
#include <stdlib.h>
#include <string.h>
#include "hw_read_nspire.h"
#include "hw_switch_nspire.h"

extern const uint32_t tempo_switch[], tempo_switch_end[];
#define CODE_MAX 2048u
static uint32_t kept[CODE_MAX / 4] __attribute__((aligned(32)));

static uint32_t rd(uint32_t addr) { return HW_READ.rd(addr); }
static void loop(uint32_t n) { HW_READ.loop(n); }
static void walk(void) { HW_READ.walk(); }

static void wr(uint32_t addr, uint32_t value)
{
    __asm__ volatile("str %0, [%1]" : : "r"(value), "r"(addr) : "memory");
}

static uint32_t mask(void)
{
    uint32_t was, off;
    __asm__ volatile("mrs %0, cpsr\n\torr %1, %0, #0xC0\n\tmsr cpsr_c, %1" : "=r"(was), "=r"(off) : : "memory");
    return was;
}
static void unmask(uint32_t was)
{
    __asm__ volatile("msr cpsr_c, %0" : : "r"(was) : "memory");
}

static uint32_t table(void)
{
    uint32_t t;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(t));
    return t;
}

/* data cache written out and emptied, write buffer empty, instruction cache emptied */
static void caches(void)
{
    __asm__ volatile("1: mrc p15, 0, apsr_nzcv, c7, c14, 3\n\tbne 1b\n\t"
                     "mcr p15, 0, %0, c7, c10, 4\n\tmcr p15, 0, %0, c7, c5, 0"
                     : : "r"(0) : "cc", "memory");
}

void hw_caches(void) { caches(); }

static void copy(volatile uint32_t *to, const volatile uint32_t *from, uint32_t words)
{
    while (words--)
        *to++ = *from++;
}

static uint32_t switch_to(unsigned target, SwitchNotes *notes)
{
    volatile uint32_t *const at = (volatile uint32_t *)SWITCH_AT;
    const uint32_t words = (uint32_t)(tempo_switch_end - tempo_switch);
    uint32_t wrong = 0, result = SW_NO_SLEEP;
    if (words > CODE_MAX / 4)
        return result;
    copy(kept, at, words);
    copy(at, tempo_switch, words);
    caches();
    for (uint32_t i = 0; i < words; i++)
        wrong |= at[i] ^ tempo_switch[i];
    if (!wrong) {
        result = ((uint32_t (*)(unsigned))SWITCH_AT)(target);
        copy((uint32_t *)notes, at + words - sizeof *notes / 4, sizeof *notes / 4);
    }
    copy(at, kept, words);
    caches();
    return result;
}

const ClockHw HW_SWITCH = {{rd, loop, walk}, wr, mask, unmask, table, switch_to, OSCODE_HASH};

#define PATTERN_WORDS (256u * 1024)
static uint32_t *pattern;
int hw_pattern_init(void) { return !pattern && !(pattern = malloc(PATTERN_WORDS * 4)); }
void hw_pattern_done(void) { free(pattern); pattern = 0; }
void hw_pattern_fill(uint32_t seed)
{
    for (uint32_t i = 0, v = seed * 2654435761u; i < PATTERN_WORDS; i++, v += 0x9E3779B9u)
        pattern[i] = v ^ v >> 15;
}
uint32_t hw_pattern_wrong(uint32_t seed)
{
    uint32_t wrong = 0;
    for (uint32_t i = 0, v = seed * 2654435761u; i < PATTERN_WORDS; i++, v += 0x9E3779B9u)
        wrong += pattern[i] != (v ^ v >> 15);
    return wrong;
}
