/* The change in C, for the simulator only: easier to read than src/switch_arm.S, which must do
 * the same. (On a calculator C can't promise to stay out of sleeping memory.) */
#include "sim.h"

#define STEP_TICKS 1092u         /* 1/30 s; a step takes about 0.15 ms */
#define LATE_TICKS 1000u
#define SETTLE_TICKS 21u         /* 610-640 us: the OS waits 550 */
#define SPINS 0x10000u

static uint32_t t74_for(unsigned m) { return m <= M_USB ? T74_USB : T74_FAST; }

static int wait_clear(const ClockHw *hw, uint32_t addr, uint32_t bit)
{
    for (uint32_t i = 0; i < SPINS; i++)
        if (!(hw->r.rd(addr) & bit))
            return 1;
    return 0;
}

static void tick_once(const ClockHw *hw, uint32_t ticks)
{
    hw->wr(TIMER_TICK + T_CONTROL, 0);
    hw->wr(TIMER_TICK + T_CLEAR, 1);
    hw->wr(TIMER_TICK + T_LOAD, ticks);
    hw->wr(TIMER_TICK + T_CONTROL, 0xE3);     /* on, periodic, interrupt, 32-bit, one shot */
}

uint32_t switch_ref(unsigned target, SwitchNotes *n)
{
    *n = (SwitchNotes){.tries = 3};
    const ClockHw *const hw = &SIM_HW;
    uint32_t result = 0;
    const uint32_t enabled = hw->r.rd(INT_ENABLE);
    const uint32_t t1c = hw->r.rd(MEMC_T1C);
    const uint32_t tick_control = hw->r.rd(TIMER_TICK + T_CONTROL);
    const uint32_t tick_load = hw->r.rd(TIMER_TICK + T_LOAD);

    /* only the power controller, or the timer if that never comes, can end a halt */
    hw->wr(INT_DISABLE, 0xFFFFFFFFu);
    hw->wr(INT_ENABLE, INT_POWER | INT_TIMER2);
    sim_drain();
    hw->wr(MEMC_STATE, MEMC_SLEEP);
    if (!wait_clear(hw, MEMC_STATE, MEMC_SLEEP)) {
        result |= SW_NO_SLEEP;
        goto wake;
    }
    for (;;) {
        const uint32_t pll = hw->r.rd(PMU_PLL);
        const unsigned m = PLL_M(pll);
        if (m == target)
            break;
        hw->wr(PMU_FLAGS, hw->r.rd(PMU_FLAGS));
        if (!wait_clear(hw, INT_RAW, INT_POWER)) {
            result |= SW_INT_STUCK;
            break;
        }
        hw->wr(PMU_PLL, PLL_WITH_M(pll, m < target ? m + 1 : m - 1));
        const uint32_t t0 = ticks_now(&hw->r);
        tick_once(hw, STEP_TICKS);
        hw->wr(PMU_CONTROL, PMU_CMD_SWITCH);
        int done = 0, late = 0;
        while (!done && !late) {
            sim_wait_int();
            if ((hw->r.rd(INT_RAW) & INT_POWER) || (hw->r.rd(PMU_FLAGS) & PMU_FLAG_DONE))
                done = 1;
            else if (hw->r.rd(TIMER_TICK + T_RAW) & 1) {
                n->waited = ticks_since(&hw->r, t0);
                late = n->waited >= LATE_TICKS || ++n->early >= 0x100;
                if (!late) {
                    n->early_at = n->waited, n->waited = 0, n->early_step = result;
                    n->early_value = hw->r.rd(TIMER_TICK + T_VALUE);
                    n->early_control = hw->r.rd(TIMER_TICK + T_CONTROL);
                    tick_once(hw, STEP_TICKS);
                }
            }
        }
        if (late) {
            n->raw = hw->r.rd(INT_RAW), n->flags = hw->r.rd(PMU_FLAGS), n->control = hw->r.rd(PMU_CONTROL);
            hw->wr(PMU_PLL, pll);             /* the register tells the truth again */
            if (!(n->control & 0x100) && --n->tries) {
                n->lost++;                    /* never carried out: once more */
                continue;
            }
            result |= SW_STEP_LATE;
            break;
        }
        const uint32_t took = ticks_since(&hw->r, t0);
        if (took > n->longest)
            n->longest = took;
        n->tries = 3;
        hw->wr(PMU_FLAGS, hw->r.rd(PMU_FLAGS));
        result++;
    }
    /* the timings for the speed reached, not those found: 288 MHz's are not 396's */
    hw->wr(MEMC_T74, t74_for(PLL_M(hw->r.rd(PMU_PLL))));
    hw->wr(MEMC_T1C, t1c);
    const uint32_t t0 = ticks_now(&hw->r);
    while (ticks_since(&hw->r, t0) < SETTLE_TICKS)
        ;
wake:
    /* also when a request to sleep is still waiting: left there, the memory could drop off
     * later, under the OS (that waking calls it off is a guess: never seen on a calculator) */
    if (hw->r.rd(MEMC_STATE) & (MEMC_ASLEEP | MEMC_SLEEP)) {
        hw->wr(MEMC_STATE, MEMC_WAKE);
        if (!wait_clear(hw, MEMC_STATE, MEMC_WAKE))
            result |= SW_NO_WAKE;
    }
    /* the OS's tick and interrupts as they were */
    hw->wr(TIMER_TICK + T_CONTROL, 0);
    hw->wr(TIMER_TICK + T_CLEAR, 1);
    hw->wr(TIMER_TICK + T_LOAD, tick_load);
    hw->wr(TIMER_TICK + T_CONTROL, tick_control);
    hw->wr(INT_DISABLE, 0xFFFFFFFFu);
    hw->wr(INT_ENABLE, enabled);
    return result;
}
