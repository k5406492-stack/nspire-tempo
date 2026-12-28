#include "probe.h"
#include <stdarg.h>
#include <stdio.h>

void text_add(Text *t, const char *fmt, ...)
{
    va_list ap;
    if (t->len + 1 >= t->size)
        return;
    va_start(ap, fmt);
    int n = vsnprintf(t->buf + t->len, t->size - t->len, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    t->len += (uint32_t)n < t->size - t->len ? (uint32_t)n : t->size - t->len - 1;
}

/* Only registers that the OS, Terrane or another published program already reads on a CX II. */
static const struct { uint32_t addr; const char *name; } REGS[] = {
    {PMU_PLL, "clock register"}, {PMU_CONTROL, "power control"}, {PMU_FLAGS, "power flags"},
    {PMU_SOURCE, "clock source"}, {MEMC_STATE, "memory state"}, {MEMC_T1C, "memory timing 1C"},
    {MEMC_T74, "memory timing 74"}, {INT_RAW, "interrupts raised"},
    {INT_SELECT, "interrupts as FIQ"}, {INT_ENABLE, "interrupts enabled"},
    {TIMER_TICK + T_LOAD, "OS tick load"}, {TIMER_TICK + T_CONTROL, "OS tick control"},
    {TIMER_TICK + 0x80, "tick pair speed"}, {TIMER_FREE + T_LOAD, "32 kHz timer load"},
    {TIMER_FREE + T_CONTROL, "32 kHz timer control"}, {0x900C0008u, "other timer control"},
    {0x900C0080u, "other pair speed"}, {LCD_BASE, "screen address"},
};
#define NREGS (sizeof REGS / sizeof *REGS)

/* The media player's fingerprint of the OS's switch routine (docs/HOW_IT_WORKS.md). */
#define PLAYER_BLOCK 0xA40012C8u
#define PLAYER_BYTES 0x258u
#define PLAYER_HASH 0x8D914E2Fu

/* 32 kHz counts in one second of the real-time clock; 0 if that isn't ticking. */
static uint32_t check_timer(const ProbeHw *hw)
{
    uint32_t s = hw->rd(RTC_SECONDS), i;
    for (i = 0; i < 100000000u && hw->rd(RTC_SECONDS) == s; i++)
        ;
    const uint32_t t0 = ticks_now(hw);
    s = hw->rd(RTC_SECONDS);
    for (i = 0; i < 100000000u && hw->rd(RTC_SECONDS) == s; i++)
        ;
    return i == 100000000u ? 0 : ticks_since(hw, t0);
}

void probe_run(const ProbeHw *hw, ProbeResult *res, uint32_t *sram, Text *out)
{
    *res = (ProbeResult){0};
    const uint32_t model = hw->rd(MODEL_ID);
    text_add(out, "model id %08X\n", (unsigned)model);
    if (model != MODEL_CX2) {
        res->odd = ODD_MODEL;
        text_add(out, "not a CX II: nothing else read\n");
        return;
    }
    text_add(out, "\nregisters, before and after the timing below:\n");
    uint32_t before[NREGS];
    for (unsigned i = 0; i < NREGS; i++)
        before[i] = hw->rd(REGS[i].addr);

    const uint32_t rate = check_timer(hw);
    res->khz = clock_measure_khz(hw);
    res->walk_us = memory_measure_us(hw);
    for (unsigned i = 0; i < NREGS; i++) {
        const uint32_t now = hw->rd(REGS[i].addr);
        text_add(out, "  %08X  %08X  %08X%s %s\n", (unsigned)REGS[i].addr, (unsigned)before[i],
                 (unsigned)now, now == before[i] ? "  " : " *", REGS[i].name);
    }
    const uint32_t pll = hw->rd(PMU_PLL);
    res->m = PLL_M(pll);
    res->khz_reg = clock_decode(pll, hw->rd(PMU_CONTROL), hw->rd(PMU_SOURCE)) / 1000;
    text_add(out, "\n32 kHz timer: %u counts in a second of the real-time clock\n", (unsigned)rate);
    text_add(out, "speed by the registers: %u kHz (x%u)\n", (unsigned)res->khz_reg, res->m);
    text_add(out, "speed measured:         %u kHz\n", (unsigned)res->khz);
    text_add(out, "memory: %u KB read in %u us\n", WALK_BYTES / 1024, (unsigned)res->walk_us);

    for (uint32_t i = 0; i < SRAM_BYTES / 4; i++)
        sram[i] = hw->rd(SRAM_START + i * 4);
    res->code_hash = fnv1a(sram + (OSCODE_START - SRAM_START) / 4, OSCODE_BYTES);
    const uint32_t player = fnv1a(sram + (PLAYER_BLOCK - SRAM_START) / 4, PLAYER_BYTES);
    text_add(out, "\nOS clock code %08X-%08X: fingerprint %08X\n", OSCODE_START,
             OSCODE_START + OSCODE_BYTES - 1, (unsigned)res->code_hash);
    text_add(out, "media player's block: %08X (%s)\n", (unsigned)player,
             player == PLAYER_HASH ? "the same as theirs" : "not theirs, 8D914E2F");

    res->odd = clock_judge(hw, res->khz);
    text_add(out, "\nverdict: %s\n", res->odd ? "something is unfamiliar" : "as expected");
    for (int i = 0; i < ODD_BITS; i++)
        if (res->odd & (1u << i))
            text_add(out, "  - %s\n", ODD_TEXT[i]);
}
