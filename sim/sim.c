#include "sim.h"
#include <string.h>

Sim sim;
#define TICK_NS (1000000000.0 / 32768)
#define OS_ENABLED 0x080D0186u           /* as our calculator had them: 19 on, 15 not */
#define MEMC_IDLE 0xC100u
#define T74_FOR(m) ((m) <= M_USB ? T74_USB : T74_FAST)
#define SCREEN_NS 20000000u               /* a picture (Terrane's logs) */
#define STEP_NS 150000u                  /* measured by PocketSNES */

void sim_broke(const char *what)
{
    if (!sim.broke)
        sim.broke = what;
    if (sim.out)
        longjmp(*sim.out, 1);
}

/* bits 2-3 of the control register divide the timer's clock: 0 by 1, 1 by 16. The OS's 0xE6 has
 * 16, so its tick is 20 x 16 / 32768 s: 10 ms. */
static uint64_t tick_ns(void)
{
    return (uint64_t)(sim.tick_load * ((sim.tick_control >> 2 & 3) == 1 ? 16 : 1) * TICK_NS);
}

void sim_reset(unsigned m)
{
    memset(&sim, 0, sizeof sim);
    sim.ns = 5000000000ull;
    sim.real_m = sim.highest_m = m;
    sim.pll = PLL_WITH_M(PLL_REST, m);
    sim.control = 0x10000000u;
    sim.source = 0x111u;
    sim.flags = m > M_USB ? 0x10000000u : 0;     /* set on battery, not on USB (measured) */
    sim.model = MODEL_CX2;
    sim.lcd = sim.lcd_shown = 0xA8000000u, sim.section = ONCHIP_SECTION;
    sim.lcd_next = sim.ns + SCREEN_NS / 3;
    sim.memc = MEMC_IDLE;
    sim.t74 = T74_FOR(m), sim.t1c = 0x502;
    sim.enabled = OS_ENABLED;
    sim.tick_load = 20, sim.tick_control = 0xE6;
    sim.timer_start = 4;
    sim.tick_next = sim.ns + tick_ns();
}

int sim_settled(void)
{
    return !sim.masked && !(sim.memc & 0x40C) && sim.enabled == OS_ENABLED &&
           sim.tick_load == 20 && sim.tick_control == 0xE6 && sim.t74 == T74_FOR(sim.real_m) &&
           sim.t1c == 0x502 && (sim.pll & ~0x3F000000u) == PLL_REST;
}

static uint32_t raw(void)
{
    uint32_t r = 0;
    if ((sim.flags & 0x101) || (sim.fault == FAULT_INT_STUCK && (int)sim.steps >= sim.fault_step))
        r |= INT_POWER;
    if (sim.tick_raw && !sim.timer_dead)
        r |= INT_TIMER2;
    return r;
}

/* Let time pass: the tick, a finishing step, and the OS noticing the USB cable. */
static void pass(uint64_t ns)
{
    sim.ns += ns;
    while (sim.ns >= sim.lcd_next) {
        sim.lcd_next += SCREEN_NS;
        if (sim.fault != FAULT_SCREEN)
            sim.lcd_shown = sim.lcd, sim.lcd_raw |= 4;
    }
    if ((sim.memc & MEMC_ASLEEP) && (sim.lcd_shown & 0xFFFC0000u) != 0xA8000000u)
        sim_broke("the screen read main memory while it slept");
    while ((sim.tick_control & 0x80) && sim.tick_next && sim.ns >= sim.tick_next) {
        sim.tick_raw = 1;
        sim.tick_next = (sim.tick_control & 1) ? 0       /* one shot */
                      : sim.tick_next + tick_ns();
        if (!sim.masked && (sim.enabled & INT_TIMER2))
            sim.tick_raw = 0;                            /* the OS's handler took it */
    }
    if (sim.step_done && sim.ns >= sim.step_done) {
        sim.step_done = 0;
        sim.last_step = sim.ns;
        sim.steps++;
        if (sim.fault != FAULT_IGNORED)
            sim.real_m = PLL_M(sim.pll);
        if (sim.real_m > sim.highest_m)
            sim.highest_m = sim.real_m;
        sim.flags |= 0x101;
        sim.control &= ~0x100u;
    }
    /* the OS can only act while interrupts are on; it switches properly, to 288 */
    if (sim.out_at && sim.ns >= sim.out_at && !sim.masked) {
        sim.out_at = 0;
        sim.real_m = M_RATED, sim.pll = PLL_WITH_M(sim.pll, M_RATED), sim.t74 = T74_FAST;
        sim.highest_m = sim.highest_m > M_RATED ? sim.highest_m : M_RATED;
    }
    if (sim.usb_at && !sim.usb_done && sim.ns >= sim.usb_at && !sim.masked) {
        if (sim.memc & MEMC_ASLEEP)
            sim_broke("the OS ran while the memory slept");
        sim.usb_done = sim.ns;
        sim.real_m = M_USB;
        sim.pll = PLL_WITH_M(sim.pll, M_USB);
        sim.t74 = T74_USB;
    }
}

static uint32_t rd_(uint32_t a)
{
    pass(sim.look ? sim.look : 50);
    switch (a) {
    case PMU_CONTROL: return sim.control;
    case PMU_FLAGS:   return sim.flags;
    case PMU_PLL:     return sim.pll;
    case PMU_SOURCE:  return sim.source;
    case MEMC_STATE:
        if ((sim.memc & MEMC_SLEEP) && sim.fault != FAULT_NO_SLEEP)
            sim.memc = MEMC_IDLE | MEMC_ASLEEP, sim.asleep_since = sim.ns;
        if ((sim.memc & MEMC_WAKE) && sim.fault != FAULT_NO_WAKE)
            sim.memc = MEMC_IDLE;
        return sim.memc;
    case MEMC_T74:    return sim.t74;
    case MEMC_T1C:    return sim.t1c;
    case INT_RAW:     return raw();
    case INT_SELECT:  return 0;
    case INT_ENABLE:  return sim.enabled;
    case TIMER_TICK + T_LOAD:    return sim.tick_load;
    case TIMER_TICK + T_CONTROL: return sim.tick_control;
    case TIMER_TICK + T_RAW:     return sim.tick_raw;
    case TIMER_FREE + T_VALUE:   /* the top half reads as ones, as on the calculator */
        return 0xFFFF0000u | (0xFFFFu - ((uint64_t)(sim.ns / TICK_NS) & 0xFFFF));
    case TIMER_FREE + T_CONTROL: return 0x80;
    case TIMER_FREE + T_LOAD:    return 0xFFFF;
    case RTC_SECONDS: return (uint32_t)(sim.ns / 1000000000u);
    case MODEL_ID:    return sim.model;
    case LCD_BASE:    return sim.lcd;
    case 0xC0000020u: pass(20000); return sim.lcd_raw;     /* (a look takes far less: this saves the tests 400000) */
    case SIM_TABLE + 0xA40 * 4: return sim.section;
    case SIM_TABLE + 0x900 * 4: return 0x90000C12u;
    case SIM_TABLE + 0x901 * 4: return 0x90100C12u;
    case SIM_TABLE + 0xDC0 * 4: return 0xDC000C12u;
    }
    if ((a >= TIMER_TICK && a < TIMER_TICK + 0x100) || (a >= 0x900C0000u && a < 0x900C0100u))
        return 0;
    if (a >= SRAM_START && a < SRAM_START + SRAM_BYTES)
        return a * 2654435761u + (uint32_t)(sim.other_code && a == OSCODE_START + 0x444);
    sim_broke("read of a register nobody has described");
    return 0;
}

static void wr_(uint32_t a, uint32_t v)
{
    pass(50);
    if (!sim.writes++)
        sim.first_write = sim.ns;
    sim.last_write = sim.ns;
    if (!sim.masked)
        sim_broke("a register written with interrupts on");
    switch (a) {
    case PMU_PLL:
        if ((v & ~0x3F000000u) != (sim.pll & ~0x3F000000u))
            sim_broke("bits other than M changed in the clock register (D1 would double the speed)");
        if (PLL_M(v) > M_HARD_CAP || PLL_M(v) < M_USB)
            sim_broke("M outside 24-42");
        if (PLL_M(v) > PLL_M(sim.pll) + 1 || PLL_M(v) + 1 < PLL_M(sim.pll))
            sim_broke("M moved by more than one step");
        sim.pll = v;                     /* by itself this changes nothing (OS 6.4) */
        return;
    case PMU_CONTROL:
        if (v != PMU_CMD_SWITCH)
            sim_broke("a power command other than the switch");
        if (!(sim.memc & MEMC_ASLEEP))
            sim_broke("the clock switched while the memory was awake");
        if (raw() & INT_POWER)
            sim_broke("a step started with the power interrupt still on");
        if (sim.step_armed || sim.step_done)
            sim_broke("a step started before the last one finished");
        sim.control = v;
        sim.step_armed = 1;
        sim.timings_due = 3;
        return;
    case LCD_BASE:    sim.lcd = v; return;
    case 0xC0000028u: sim.lcd_raw &= ~v; return;
    case PMU_FLAGS:   sim.flags &= ~v; return;
    case MEMC_STATE:
        if (v == MEMC_SLEEP) {
            sim.memc |= MEMC_SLEEP;
            return;
        }
        if (v != MEMC_WAKE)
            sim_broke("an unknown memory command");
        if (sim.timings_due)
            sim_broke("memory woken before its timings were written again");
        if (sim.real_m > M_USB && sim.t74 < T74_FAST)
            sim_broke("memory woken at a faster clock with a slower clock's timings");
        if (sim.last_step && sim.ns - sim.last_step < 550000 && sim.last_step > sim.asleep_since)
            sim_broke("memory woken less than 550 us after a step");
        sim.memc |= MEMC_WAKE;
        return;
    case MEMC_T74:    sim.t74 = v, sim.timings_due &= ~1; return;
    case MEMC_T1C:    sim.t1c = v, sim.timings_due &= ~2; return;
    case INT_DISABLE: sim.enabled &= ~v; return;
    case INT_ENABLE:  sim.enabled |= v; return;
    case TIMER_TICK + T_LOAD:
        sim.tick_load = v;
        sim.tick_next = sim.ns + tick_ns() + (uint64_t)(sim.timer_start * TICK_NS);
        return;
    case TIMER_TICK + T_CONTROL:
        sim.tick_control = v;
        sim.tick_next = sim.ns + tick_ns() + (uint64_t)(sim.timer_start * TICK_NS);
        return;
    case TIMER_TICK + T_CLEAR: sim.tick_raw = 0; return;
    }
    sim_broke("write to a register Tempo has no business with");
}

void sim_drain(void) {}                  /* no time: qemu does this one without telling us */

void sim_wait_int(void)
{
    sim.halts++;
    if (sim.step_armed) {                /* GUESS: the switch happens in the halt */
        sim.step_armed = 0;
        const int here = (int)sim.steps == sim.fault_step;
        if (here && (sim.fault == FAULT_STEP_NEVER || (sim.fault == FAULT_STEP_LOST && !sim.lost++) ||
                     (sim.fault == FAULT_STEP_THRICE && sim.lost++ < 3)))
            sim.control &= ~0x100u;      /* taken, never carried out (GUESS: seen once) */
        else if (!(here && sim.fault == FAULT_BUSY))
            sim.step_done = sim.ns + STEP_NS;
        if (sim.fault == FAULT_EARLY)
            sim.tick_next = sim.ns + 20000;
    }
    while (!(raw() & sim.enabled)) {
        /* only what is enabled can end the halt */
        uint64_t next = sim.enabled & INT_POWER ? sim.step_done : 0;
        if ((sim.enabled & INT_TIMER2) && (sim.tick_control & 0x80) && sim.tick_next && (!next || sim.tick_next < next))
            next = sim.tick_next;
        if (!next)
            sim_broke("halted with nothing to wake it: the calculator would hang");
        pass(next > sim.ns ? next - sim.ns : 1);
    }
}

static uint32_t mask(void) { uint32_t was = (uint32_t)sim.masked; sim.masked = 1; return was; }
static void unmask(uint32_t was)
{
    if (!was && (sim.memc & 0x40C) && sim.fault != FAULT_NO_WAKE)
        sim_broke("interrupts on while the memory slept");
    sim.masked = (int)was;
    pass(50);
}

/* 4 cycles a turn at the real speed, in pieces so that the cable can come in between */
static void loop(uint32_t n)
{
    while (n) {
        const uint32_t k = n < 5000 ? n : 5000;
        pass((uint64_t)k * 4 * 1000 / (sim.real_m * 12));
        n -= k;
    }
}
/* the bus runs at half the CPU's clock: 52 bus cycles for each 32 bytes
 * (our calculator: 2 MB in 23.65 ms at 288 MHz, 17.21 at 396) */
static void walk(void)
{
    for (uint32_t i = 0; i < WALK_BYTES / 32; i += 64)
        pass((uint64_t)64 * 52 * 1000 / (sim.real_m * 6));
}

static void note(uint32_t a, uint32_t v)
{
    if (!sim.writes)
        return;
    sim.trace = ((sim.trace ^ a) * 16777619u ^ v) * 16777619u;
    sim.accesses++;
}
uint32_t sim_rd(uint32_t a) { const uint32_t v = rd_(a); note(a, v); return v; }
void sim_wr(uint32_t a, uint32_t v) { wr_(a, v); note(a, v); }
static uint32_t table(void) { return SIM_TABLE; }

const ClockHw SIM_HW = {{sim_rd, loop, walk}, sim_wr, mask, unmask, table, switch_ref, SIM_CODE_HASH};
const ClockHw SIM_ARM_HW = {{sim_rd, loop, walk}, sim_wr, mask, unmask, table, switch_arm, SIM_CODE_HASH};
