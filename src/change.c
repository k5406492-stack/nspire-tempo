/* Changing the clock: deciding, checking, and proving it by timing. The change itself is
 * hw->switch_to: switch_arm.S on the calculator (and in the tests), sim/switch_ref.c as the
 * same thing in C on the simulator. */
#include "clock.h"

#define SPINS 0x100000u

static uint32_t t74_for(unsigned m) { return m <= M_USB ? T74_USB : T74_FAST; }

uint32_t clock_place(const ClockHw *hw)
{
    static const uint16_t REGISTERS[] = {0x900, 0x901, 0xDC0};
    uint32_t h = 2166136261u, odd = 0;
    for (uint32_t i = 0; i < OSCODE_BYTES; i += 4) {
        const uint32_t w = hw->r.rd(OSCODE_START + i);
        for (int b = 0; b < 32; b += 8)
            h = (h ^ (w >> b & 0xFF)) * 16777619u;
    }
    if (h != hw->code_hash)
        odd |= ODD_CODE;
    /* While memory sleeps the MMU must find every address we use without main memory: its
     * table on-chip, one-to-one 1 MB sections (type 2), registers uncached. */
    const uint32_t table = hw->table() & ~0x3FFFu;
    if (table < SRAM_START || table >= SRAM_START + 0x40000u || (table <= SWITCH_AT && table + 0x4000 > SWITCH_AT))
        return odd | ODD_PLACE;
    if (hw->r.rd(table + (SWITCH_AT >> 20) * 4) != ONCHIP_SECTION)
        odd |= ODD_PLACE;
    for (unsigned i = 0; i < sizeof REGISTERS / sizeof *REGISTERS; i++) {
        const uint32_t d = hw->r.rd(table + REGISTERS[i] * 4u);
        if ((d & 0xFFF0000Bu) != ((uint32_t)REGISTERS[i] << 20 | 2))
            odd |= ODD_PLACE;
    }
    /* the screen is read all the time: it has to be the on-chip one */
    if ((hw->r.rd(LCD_BASE) & 0xFFFC0000u) != 0xA8000000u)
        odd |= ODD_PLACE;
    return odd;
}

/* This once set the timer to 1 ms and back. After some thousands of those in a row the
 * calculator stopped answering and had to be reset (why isn't known), so now it only watches: the
 * OS's own next tick is taken away once, as the OS does itself, and has to come again. That the
 * timer also works as the switching code sets it is known from tens of thousands of steps. */
uint32_t clock_timer_saw;
int clock_timer_works(const ClockHw *hw)
{
    const uint32_t was = hw->mask();
    uint32_t bad = 0, took = 0;
    if (hw->r.rd(TIMER_TICK + T_CONTROL) != TICK_CONTROL || hw->r.rd(TIMER_TICK + T_LOAD) != TICK_LOAD)
        bad |= 1u << 16;
    else {
        hw->wr(TIMER_TICK + T_CLEAR, 1);
        const uint32_t t0 = ticks_now(&hw->r);
        for (uint32_t i = 0; i < SPINS && took <= TICK_COUNTS * 2 && !(hw->r.rd(TIMER_TICK + T_RAW) & 1); i++)
            took = ticks_since(&hw->r, t0);
        if (!(hw->r.rd(TIMER_TICK + T_RAW) & 1) || took > TICK_COUNTS + 40)
            bad |= 1u << 17;
        if (!(hw->r.rd(INT_RAW) & INT_TIMER2))
            bad |= 1u << 18;
    }
    hw->unmask(was);
    clock_timer_saw = bad | (took & 0xFFFF);
    return !bad;
}

void clock_init(Clock *c, int max_m)
{
    *c = (Clock){0};
    c->max_m = max_m > M_HARD_CAP ? M_HARD_CAP : max_m;
}

static unsigned now_m(const ClockHw *hw) { return PLL_M(hw->r.rd(PMU_PLL)); }

/* From `from` to m, and prove it. The last checks are made with interrupts already off, so
 * that nothing can come between them and the change. */
static void add_notes(SwitchNotes *all, const SwitchNotes *n)
{
    all->lost += n->lost, all->early += n->early;
    if (n->longest > all->longest)
        all->longest = n->longest;
    if (n->early)
        all->early_at = n->early_at, all->early_step = n->early_step,
        all->early_value = n->early_value, all->early_control = n->early_control;
    if (n->waited)
        all->waited = n->waited, all->raw = n->raw, all->flags = n->flags, all->control = n->control;
}

static ClockResult go(Clock *c, const ClockHw *hw, unsigned from, unsigned m, int measure)
{
    SwitchNotes n = {0};
    const uint32_t was = hw->mask();
    int os_moved = 0;
    c->sw = 0;
    c->odd = clock_place(hw);                 /* every time: the OS or a program may have moved in */
    if (!c->odd && !c->timer_ok && !(c->timer_ok = clock_timer_works(hw)))
        c->odd = ODD_TIMER;
    if (!c->odd && !(os_moved = now_m(hw) != from))
        c->sw = hw->switch_to(m, &n);
    hw->unmask(was);
    add_notes(&c->notes, &n);
    if (c->odd)
        return CLOCK_REFUSED_ODD;
    if (os_moved)
        return CLOCK_OS_CHANGED;
    if (c->sw & (SW_STEP_LATE | SW_NO_WAKE | SW_INT_STUCK))
        c->stuck = 1;
    if (measure)
        c->khz = clock_measure_khz(&hw->r);
    if (c->sw & SW_BAD)
        return CLOCK_SWITCH_FAILED;
    if (now_m(hw) != m)
        return CLOCK_OS_CHANGED;
    return !measure || clock_near(c->khz, m) ? CLOCK_OK : CLOCK_NOT_REACHED;
}

/* What is odd about the clock and memory as they are now. */
static uint32_t odd_now(Clock *c, const ClockHw *hw)
{
    const unsigned m = now_m(hw);
    c->khz = clock_measure_khz(&hw->r);
    uint32_t odd = clock_judge(&hw->r, c->khz);
    if (hw->r.rd(MEMC_T74) != t74_for(m) || hw->r.rd(MEMC_T1C) != 0x502)
        odd |= ODD_MEMORY;                    /* timings we don't know */
    if (c->owned && m == c->set_m)
        odd &= ~(uint32_t)ODD_SPEED;          /* odd because of us */
    if (c->between && m >= M_USB && m <= M_RATED)
        odd &= ~(uint32_t)ODD_SPEED;
    return odd;
}

ClockResult clock_rehearse(Clock *c, const ClockHw *hw)
{
    if (c->stuck)
        return CLOCK_STUCK;
    if ((c->odd = odd_now(c, hw)))
        return CLOCK_REFUSED_ODD;
    const unsigned m = now_m(hw);
    return go(c, hw, m, m, 1);
}

ClockResult clock_set(Clock *c, const ClockHw *hw, unsigned m)
{
    if (c->stuck)
        return CLOCK_STUCK;
    if ((int)m > c->max_m || m < M_USB)
        return CLOCK_REFUSED_CAP;
    c->odd = odd_now(c, hw);
    const unsigned from = now_m(hw);
    if (c->odd)
        return CLOCK_REFUSED_ODD;
    if (from == m)
        return CLOCK_OK;
    if (!c->owned || from != c->set_m)
        c->found_m = from;                    /* the OS's own choice, to go back to */
    c->owned = 1;
    c->set_m = m;
    const ClockResult r = go(c, hw, from, m, 1);
    if (r == CLOCK_OK)
        return r;
    if (r == CLOCK_OS_CHANGED) {              /* the OS chose since: its choice stands */
        c->owned = 0;
        return r;
    }
    c->set_m = now_m(hw);
    if (r == CLOCK_NOT_REACHED) {             /* the registers back to what they were */
        go(c, hw, c->set_m, from, 1);
        c->set_m = now_m(hw);
        c->stuck = 1;                         /* this calculator doesn't follow: stop */
    }
    c->owned = c->set_m != c->found_m;
    return r;
}

ClockResult clock_hop(Clock *c, const ClockHw *hw, unsigned m)
{
    const unsigned from = now_m(hw);
    if (c->stuck)
        return CLOCK_STUCK;
    if ((int)m > c->max_m || m < M_USB)
        return CLOCK_REFUSED_CAP;
    if (from != (c->owned ? c->set_m : c->found_m))
        return CLOCK_OS_CHANGED;
    const ClockResult r = go(c, hw, from, m, 0);
    c->set_m = now_m(hw);
    c->owned = c->set_m != c->found_m;
    return r;
}

ClockResult clock_restore(Clock *c, const ClockHw *hw)
{
    if (!c->owned)
        return CLOCK_OK;
    if (now_m(hw) != c->set_m) {              /* the OS chose since: its choice stands */
        c->owned = 0;
        return CLOCK_OS_CHANGED;
    }
    /* tried even after a step that never finished: going back is worth one more go */
    const ClockResult r = go(c, hw, c->set_m, c->found_m, 1);
    if (r == CLOCK_OK || r == CLOCK_OS_CHANGED)
        c->owned = 0;
    else
        c->set_m = now_m(hw);
    return r;
}

ClockResult clock_keep(Clock *c, const ClockHw *hw)
{
    if (!c->owned || now_m(hw) == c->set_m)
        return CLOCK_OK;
    const unsigned want = c->set_m;
    const ClockResult r = clock_set(c, hw, want);
    return r == CLOCK_OS_CHANGED ? clock_set(c, hw, want) : r;    /* it moved just then: once more */
}
