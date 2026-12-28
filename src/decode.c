#include "clock.h"

const char *const ODD_TEXT[ODD_BITS] = {
    "not a CX II", "the CPU isn't on the PLL", "unusual bits in the clock register",
    "a second divider is on", "a power command is under way", "neither 288 nor 396 MHz",
    "the memory controller is busy", "the measured speed isn't the registers' speed",
    "the OS's clock code is not one we know", "memory isn't laid out as a change needs",
    "the tick timer doesn't work as thought"};

uint32_t clock_decode(uint32_t pll, uint32_t control, uint32_t source)
{
    if (!(source & 0x10u))
        return 48000000u;
    if (pll & 0x10u)
        return 24000000u;
    if (!PLL_D1(pll) || !PLL_M(pll))
        return 0;
    return 24000000u / PLL_D1(pll) * PLL_M(pll) / (CONTROL_D2(control) + 1);
}

/* only the low half of the 16-bit timer's value is its own */
uint32_t ticks_now(const ProbeHw *hw) { return hw->rd(TIMER_FREE + T_VALUE) & 0xFFFFu; }
uint32_t ticks_since(const ProbeHw *hw, uint32_t start)
{
    return (start - ticks_now(hw)) & 0xFFFFu;    /* it counts down */
}

#define GOES 7
#define LOOP_TURNS 2000000u      /* 8 million cycles: 20 ms at 396 MHz, 28 at 288 */

/* Start on a fresh count, so the start is exact to one register read. 0: not counting. */
static int fresh_count(const ProbeHw *hw, uint32_t *start)
{
    const uint32_t was = ticks_now(hw);
    for (uint32_t i = 0; i < 1000000u; i++)
        if ((*start = ticks_now(hw)) != was)
            return 1;
    return 0;
}

uint32_t clock_measure_khz(const ProbeHw *hw)
{
    uint32_t best = 0xFFFFFFFFu;
    hw->loop(1000);                                 /* into the cache */
    for (int i = 0; i < GOES; i++) {
        uint32_t t0, t;
        if (!fresh_count(hw, &t0))
            return 0;
        hw->loop(LOOP_TURNS);
        t = ticks_since(hw, t0);
        if (t < best)
            best = t;
    }
    if (!best)
        return 0;
    return (uint32_t)((uint64_t)LOOP_TURNS * 4 * FREE_HZ / best / 1000);
}

uint32_t memory_measure_us(const ProbeHw *hw)
{
    uint32_t best = 0xFFFFFFFFu;
    for (int i = 0; i < GOES; i++) {
        uint32_t t0, t;
        if (!fresh_count(hw, &t0))
            return 0;
        hw->walk();
        t = ticks_since(hw, t0);
        if (t < best)
            best = t;
    }
    return (uint32_t)((uint64_t)best * 1000000u / FREE_HZ);
}

int clock_near(uint32_t khz, unsigned m)
{
    const uint32_t want = m * 12000u;
    return khz >= want / 50 * 49 && khz <= want / 50 * 51;
}

uint32_t fnv1a(const uint32_t *words, uint32_t bytes)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < bytes; i++)
        h = (h ^ ((words[i / 4] >> (i % 4 * 8)) & 0xFF)) * 16777619u;
    return h;
}

uint32_t clock_judge(const ProbeHw *hw, uint32_t khz)
{
    if (hw->rd(MODEL_ID) != MODEL_CX2)
        return ODD_MODEL;                 /* the rest would mean nothing */
    const uint32_t pll = hw->rd(PMU_PLL), control = hw->rd(PMU_CONTROL);
    const uint32_t source = hw->rd(PMU_SOURCE), command = control & ~0x00F00000u;
    uint32_t odd = 0;
    if (!(source & 0x10u))
        odd |= ODD_SOURCE;
    if ((pll & ~0x3F000000u) != PLL_REST)
        odd |= ODD_PATTERN;
    if (CONTROL_D2(control))
        odd |= ODD_DIVIDER;
    /* the top bits of the last command stay; its low bits go when it is done */
    if (command != 0 && command != 0x10000000u && command != 0x80000000u)
        odd |= ODD_COMMAND;
    if (PLL_M(pll) != M_USB && PLL_M(pll) != M_RATED)
        odd |= ODD_SPEED;
    if (hw->rd(MEMC_STATE) & (MEMC_SLEEP | MEMC_WAKE | MEMC_ASLEEP))
        odd |= ODD_MEMORY;
    if (!clock_near(khz, clock_decode(pll, control, source) / 12000000u))
        odd |= ODD_MEASURE;
    return odd;
}
