#include "guard.h"

#define SCREEN_RAW     0xC0000020u   /* PL111: bit 2 is set when a new picture address is taken up */
#define SCREEN_CLEAR   0xC0000028u
#define SCREEN_TAKEN   4u
#define SCREEN_OWN     0xA8000000u   /* the screen's own memory, 256 KB; it stays awake */
#define SCREEN_WAIT    1966u         /* 60 ms: three pictures */
#define SPINS          0x100000u
#define HOLD           1092u         /* 1/30 s */

Guard guard;

/* Calls that only work in memory, or read the keypad's type or the touchpad (syscall-list.h). Anything
 * not here is made at 396, so one forgotten costs a few ms, not a file. */
static int harmless(uint32_t number)
{
    static const uint32_t OS[3] = {
        1u << 5 | 1u << 6 | 1u << 7 | 1u << 8 | 1u << 9                  /* malloc free memset memcpy memcmp */
            | 1u << 11 | 1u << 13                                        /* sprintf ascii2utf16 */
            | 1u << 26 | 1u << 27 | 1u << 28 | 1u << 29 | 1u << 31,      /* strcmp strcpy strncat strlen strrchr */
        1u << 0                                                          /* 32 vsprintf */
            | 0x3FFFu << 3                                               /* 35-48 unaligned, strncpy, is..., atoi, atof */
            | 1u << 17 | 1u << 18 | 1u << 19                             /* 49-51 calloc realloc strpbrk */
            | 0x1Fu << 23                                                /* 55-59 memmove memrev strchr strncmp keypad_type */
            | 1u << 29 | 1u << 30 | 1u << 31,                            /* 61-63 errno toupper strtod */
        1u << 0 | 1u << 2 | 1u << 3 | 1u << 4                            /* 64 strtol, 66-68 strerror strcat strstr */
            | 1u << 11 | 1u << 12                                        /* 75 76 touchpad */
            | 0x7FFu << 13};                                             /* 77-87 checksums and zlib, in memory */
    if (number & CALL_VAR)
        return !(number & (CALL_EXT | CALL_EMU));                        /* the address of an OS variable */
    if (number & CALL_EXT)
        return number != CALL_EXEC && number < CALL_EXT + 16;            /* Ndless's own: screen, model */
    return number < 96 && OS[number / 32] >> number % 32 & 1;
}

/* Reading and writing go in rows of a few hundred calls: after one of these the speed stays at 396
 * until something else happens. (Closing a file always raises again.) */
static int in_a_row(uint32_t n) { return n == 1 || n == 2 || n == 4 || n == 33 || n == 52 || n == 54 || n == 65 || n == 89; }

static unsigned now_m(void) { return PLL_M(guard.hw->r.rd(PMU_PLL)); }

/* The screen reads its picture all the time, and some programs (Terrane) keep theirs in main memory,
 * which sleeps during a change. So for that long it shows its own. 0: it didn't take that up. (Also
 * waited for when the register has it already: the program may have put it there only just now, and
 * the screen reads the old picture to its end.) */
static int screen_away(uint32_t *was)
{
    const ClockHw *const hw = guard.hw;
    *was = hw->r.rd(LCD_BASE);
    hw->wr(SCREEN_CLEAR, SCREEN_TAKEN);
    if ((*was & 0xFFFC0000u) != SCREEN_OWN) {
        guard.notes.screen_moved++;
        hw->wr(LCD_BASE, guard.screen);
    }
    const uint32_t t0 = ticks_now(&hw->r);
    for (uint32_t i = 0; i < SPINS && ticks_since(&hw->r, t0) < SCREEN_WAIT; i++)
        if (hw->r.rd(SCREEN_RAW) & SCREEN_TAKEN)
            return 1;
    return 0;
}
static void screen_back(uint32_t was)
{
    if ((was & 0xFFFC0000u) == SCREEN_OWN)
        return;
    guard.hw->wr(SCREEN_CLEAR, SCREEN_TAKEN);        /* so that the program sees its own taken up */
    guard.hw->wr(LCD_BASE, was);
}

static ClockResult move_to(unsigned m, int *screen)
{
    const ClockHw *const hw = guard.hw;
    uint32_t was;
    ClockResult r = CLOCK_REFUSED_ODD;
    const uint32_t irq = hw->mask(), t0 = ticks_now(&hw->r);
    if ((*screen = screen_away(&was)))
        r = clock_hop(guard.c, hw, m);
    if (*screen && r != CLOCK_OK && m == M_RATED && now_m() > M_RATED)
        r = clock_restore(guard.c, hw);              /* tries even after a step that never ended */
    screen_back(was);
    const uint32_t took = ticks_since(&hw->r, t0);
    if (took > guard.notes.longest)
        guard.notes.longest = took;
    hw->unmask(irq);
    return r;
}

/* The time since the last look, to the speed it went by at. The free timer (it counts down) says where in its two seconds
 * it is, the calculator's clock how many times two seconds that were. */
static void count_time(void)
{
    Guard *const g = &guard;
    const uint32_t t = ticks_now(&g->hw->r), s = g->hw->r.rd(RTC_SECONDS);
    const uint32_t part = (g->mark - t) & 0xFFFFu, whole = s - g->mark_s < 86400u ? (s - g->mark_s) * FREE_HZ : 0;
    if (g->timed)
        *(g->fast ? &g->notes.fast : &g->notes.slow) += part + (whole + FREE_HZ > part ? (whole + FREE_HZ - part) >> 16 << 16 : 0);
    g->mark = t, g->mark_s = s;
}

static void give_up(GaveUp why) { if (!guard.notes.gave_up) guard.notes.gave_up = why; }

/* 1: at 396 or below */
static int lower(void)
{
    int screen = 1;
    guard.held = 0;
    if (guard.fast) {
        count_time();
        guard.notes.moved |= now_m() != guard.m;
        guard.fast = 0;
    }
    if (now_m() <= M_RATED)
        return 1;
    for (int i = 0; i < 3 && now_m() > M_RATED; i++) {
        const ClockResult r = move_to(M_RATED, &screen);
        if (r == CLOCK_OK)
            guard.notes.lowered++;
        else
            give_up(!screen ? GAVE_SCREEN : r == CLOCK_OS_CHANGED ? GAVE_OS_MOVED : GAVE_SWITCH);
    }
    return now_m() <= M_RATED;
}

static void raise(void)
{
    int screen = 1;
    guard.held = 0;
    if (guard.notes.gave_up || now_m() == guard.m)
        return;
    if (now_m() != M_RATED) {
        give_up(GAVE_OS_MOVED);
        return;
    }
    const ClockResult r = move_to(guard.m, &screen);
    if (r == CLOCK_OK) {
        guard.notes.raised++;
        count_time();
        guard.timed = guard.fast = 1;
        return;
    }
    give_up(!screen ? GAVE_SCREEN : r == CLOCK_OS_CHANGED ? GAVE_OS_MOVED : GAVE_SWITCH);
    lower();
}

void guard_begin(const ClockHw *hw, Clock *c, unsigned m)
{
    guard = (Guard){.hw = hw, .c = c, .m = m, .state = GUARD_LOADING, .screen = hw->r.rd(LCD_BASE)};
}

int guard_before(uint32_t number, uint32_t arg0)
{
    Guard *const g = &guard;
    if (g->state == GUARD_OFF)
        return 0;
    g->notes.calls++;
    if (g->depth) {                      /* a call made inside a slow one */
        g->depth++;
        return 1;
    }
    if (g->state == GUARD_LOADING) {     /* Ndless turns the interrupts off when the program is loaded */
        if (number != CALL_INTERRUPTS || arg0 != 0xFFFFFFFFu)
            return 0;
        g->state = GUARD_ON;
        g->depth = 1;
        return 1;
    }
    if (harmless(number) || (number == CALL_INTERRUPTS && arg0 & 0x80 && !g->held && now_m() == g->m)) {
        if (g->held && ticks_since(&g->hw->r, g->held_at) > HOLD)
            raise();
        return 0;
    }
    g->notes.slow_calls++;
    if (!lower())
        g->notes.not_lowered++;
    g->depth = 1;
    return 1;
}

void guard_after(uint32_t number, int irq_off)
{
    Guard *const g = &guard;
    if (g->state == GUARD_OFF || --g->depth)
        return;
    if (in_a_row(number))
        g->held = 1, g->held_at = ticks_now(&g->hw->r);
    else if (irq_off)
        raise();
}

int guard_end(void)
{
    const int down = lower();
    count_time();
    guard.state = GUARD_OFF;
    return down;
}

uint32_t guard_handler_hash(const uint32_t *h)
{
    uint32_t w[HANDLER_WORDS];
    for (int i = 0; i < HANDLER_WORDS; i++)
        w[i] = (h[i] & 0xFFFFF000u) == 0x059F2000u ? 0x059F2000u : h[i];
    return fnv1a(w, sizeof w);
}
