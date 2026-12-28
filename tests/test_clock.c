/* Tempo's tests on the simulator. test_clock N runs group N; without N, all of them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../src/probe.h"
#include "../src/trial.h"
#include "../sim/arm.h"

static unsigned checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; \
    printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* Run code; what the simulator objected to, or 0. */
#define TRY(code) ({ jmp_buf out_; sim.out = &out_; if (!setjmp(out_)) { code; } sim.out = 0; sim.broke; })

static const ProbeHw *const RO = &SIM_HW.r;
static const ClockHw *HW = &SIM_HW;      /* or SIM_ARM_HW: the same tests on the real bytes */

static void t_reading(void)
{
    CHECK(clock_decode(0x21020303, 0x10000000, 0x111) == 396000000, "396");
    CHECK(clock_decode(0x18020303, 0x10000000, 0x111) == 288000000, "288");
    CHECK(clock_decode(0x29020303, 0x10000000, 0x111) == 492000000, "492");
    CHECK(clock_decode(0x21010303, 0x10000000, 0x111) == 792000000, "D1 = 1 is double, not normal");
    CHECK(clock_decode(0x21020303, 0x10100000, 0x111) == 198000000, "second divider");
    CHECK(clock_decode(0x21020303, 0, 0x101) == 48000000, "not on the PLL");
    CHECK(clock_decode(0x21000303, 0, 0x111) == 0, "D1 = 0");
    for (unsigned m = 24; m <= 42; m++) {
        sim_reset(m);
        const uint32_t khz = clock_measure_khz(RO);
        CHECK(khz > m * 11940 && khz < m * 12060, "x%u measured %u kHz", m, khz);
        CHECK(clock_near(khz, m) && !clock_near(khz, m + 1) && !clock_near(khz, m - 1), "near x%u", m);
        CHECK(!sim.writes, "measuring wrote");
    }
    sim_reset(33); const uint32_t fast = memory_measure_us(RO);
    sim_reset(24); const uint32_t slow = memory_measure_us(RO);
    CHECK(slow * 100 / fast >= 134 && slow * 100 / fast <= 141, "memory %u and %u us", fast, slow);
    /* across the 16-bit timer's wrap */
    for (int i = 0; i < 100; i++) {
        sim_reset(33);
        sim.ns += (uint64_t)i * 20000000;
        CHECK(clock_near(clock_measure_khz(RO), 33), "start %d", i);
    }
}

static uint32_t judged(void) { return clock_judge(RO, clock_measure_khz(RO)); }
static void t_judge(void)
{
    sim_reset(33); CHECK(!judged(), "396 is normal");
    sim_reset(24); CHECK(!judged(), "288 is normal");
    sim_reset(33); sim.model = 0x101; CHECK(judged() == ODD_MODEL, "an older CX");
    sim_reset(33); sim.source = 0x101; CHECK(judged() & ODD_SOURCE, "source");
    sim_reset(33); sim.pll = 0x21010303; CHECK(judged() & ODD_PATTERN, "D1");
    sim_reset(33); sim.control = 0x10100000; CHECK(judged() & ODD_DIVIDER, "D2");
    sim_reset(33); sim.control = 0x10000100; CHECK(judged() & ODD_COMMAND, "command going");
    sim_reset(33); sim.control = 0x80000000; CHECK(!judged(), "after standby");
    sim_reset(36); CHECK(judged() == ODD_SPEED, "someone's overclock");
    sim_reset(33); sim.memc = 0x400; CHECK(judged() & ODD_MEMORY, "memory");
    sim_reset(33); sim.pll = 0x29020303; CHECK(judged() & ODD_MEASURE, "NoverII's way: only the register");
}

static void t_change(void)
{
    Clock c;
    ClockResult r = CLOCK_OK;
    for (unsigned from = 24; from <= 33; from += 9)
        for (unsigned to = 24; to <= 33; to++) {
            sim_reset(from);
            clock_init(&c, M_RATED);
            const char *b = TRY(r = clock_set(&c, HW, to));
            CHECK(!b, "x%u to x%u: %s", from, to, b);
            CHECK(r == CLOCK_OK && sim.real_m == to, "x%u to x%u: %d, x%u", from, to, r, sim.real_m);
            CHECK(sim.steps == (unsigned)abs((int)to - (int)from), "%u steps", sim.steps);
            CHECK(sim_settled(), "x%u to x%u: not as it was", from, to);
            b = TRY(r = clock_restore(&c, HW));
            CHECK(!b && r == CLOCK_OK && sim.real_m == from && sim_settled(), "back to x%u: %s", from, b);
            CHECK(sim.highest_m <= 33, "went over 396");
        }
    /* the caps */
    sim_reset(33); clock_init(&c, M_RATED);
    CHECK(clock_set(&c, HW, 34) == CLOCK_REFUSED_CAP && !sim.writes, "over the cap");
    CHECK(clock_set(&c, HW, 23) == CLOCK_REFUSED_CAP && !sim.writes, "under 288");
    clock_init(&c, 63);
    CHECK(clock_set(&c, HW, 43) == CLOCK_REFUSED_CAP && !sim.writes, "over the hard cap");
    CHECK(clock_set(&c, HW, 36) == CLOCK_OK && sim.real_m == 36, "432 when allowed");
    CHECK(clock_set(&c, HW, 35) == CLOCK_OK && sim.real_m == 35, "and on from there");
    CHECK(clock_restore(&c, HW) == CLOCK_OK && sim.real_m == 33, "and back to 396");
    /* unfamiliar: nothing written */
    sim_reset(33); sim.pll = 0x21010303; clock_init(&c, 33);
    CHECK(clock_set(&c, HW, 30) == CLOCK_REFUSED_ODD && !sim.writes, "unfamiliar");
    sim_reset(33); sim.t74 = T74_USB; clock_init(&c, 33);
    CHECK(clock_set(&c, HW, 30) == CLOCK_REFUSED_ODD && !sim.writes, "timings we don't know");
    sim_reset(33); sim.t1c = 0x528; clock_init(&c, 33);
    CHECK(clock_set(&c, HW, 30) == CLOCK_REFUSED_ODD && !sim.writes, "the media player's timings");
    sim_reset(36); clock_init(&c, 33);
    CHECK(clock_set(&c, HW, 33) == CLOCK_REFUSED_ODD && !sim.writes, "not ours");
}

static void t_faults(void)
{
    Clock c;
    ClockResult r = CLOCK_OK;
    for (int step = 0; step < 9; step++) {
        sim_reset(24); sim.fault = FAULT_STEP_NEVER; sim.fault_step = step; clock_init(&c, 33);
        const char *b = TRY(r = clock_set(&c, HW, 33));
        CHECK(!b && r == CLOCK_SWITCH_FAILED && (c.sw & SW_STEP_LATE), "step %d never: %s %d", step, b, r);
        CHECK(sim.real_m == 24u + (unsigned)step && PLL_M(sim.pll) == sim.real_m, "register true");
        CHECK(sim_settled(), "step %d never: not as it was", step);
        CHECK(clock_set(&c, HW, 33) == CLOCK_STUCK, "raised again after a late step");
        sim.fault = FAULT_NONE;
        b = TRY(r = clock_restore(&c, HW));
        CHECK(!b && r == CLOCK_OK && sim.real_m == 24 && sim_settled(), "back from step %d: %s %d", step, b, r);

        sim_reset(33); sim.fault = FAULT_INT_STUCK; sim.fault_step = step; clock_init(&c, 33);
        b = TRY(r = clock_set(&c, HW, 24));
        CHECK(!b && r == CLOCK_SWITCH_FAILED && (c.sw & SW_INT_STUCK) && sim_settled(), "stuck %d: %s", step, b);
        CHECK(sim.real_m == 33u - (unsigned)step, "stuck %d at x%u", step, sim.real_m);
    }
    sim_reset(33); sim.fault = FAULT_NO_SLEEP; clock_init(&c, 33);
    const char *b = TRY(r = clock_set(&c, HW, 31));
    CHECK(!b && r == CLOCK_SWITCH_FAILED && (c.sw & SW_NO_SLEEP) && !sim.steps && sim.real_m == 33, "no sleep: %s", b);
    sim_reset(33); sim.fault = FAULT_NO_WAKE; clock_init(&c, 33);
    b = TRY(r = clock_set(&c, HW, 31));
    if (HW == &SIM_ARM_HW)       /* nothing to go back to: it may only keep asking */
        CHECK(b && !strcmp(b, "the code never came back"), "no wake: %s", b);
    else
        CHECK(!b && r == CLOCK_SWITCH_FAILED && (c.sw & SW_NO_WAKE), "no wake: %s", b);
    sim_reset(33); sim.fault = FAULT_IGNORED; clock_init(&c, 33);
    b = TRY(r = clock_set(&c, HW, 31));
    CHECK(!b && r == CLOCK_NOT_REACHED, "the speed didn't follow: %s %d", b, r);
    CHECK(PLL_M(sim.pll) == 33 && sim_settled(), "register put back");
}

/* What the first run on a calculator met: a step that ends late, or a timer that ends early. */
static void t_late(void)
{
    Clock c;
    ClockResult r = CLOCK_OK;
    for (int step = 0; step < 9; step++) {
        sim_reset(24); sim.fault = FAULT_STEP_LOST; sim.fault_step = step; clock_init(&c, 33);
        const char *b = TRY(r = clock_set(&c, HW, 33));
        CHECK(!b && r == CLOCK_OK && sim.real_m == 33 && c.notes.lost == 1 && sim_settled(), "lost %d: %s %d", step, b, r);
        CHECK(c.notes.waited >= 1000 && !(c.notes.control & 0x100), "lost %d: notes", step);
        sim_reset(24); sim.fault = FAULT_BUSY; sim.fault_step = step; clock_init(&c, 33);
        b = TRY(r = clock_set(&c, HW, 33));
        CHECK(!b && r == CLOCK_SWITCH_FAILED && (c.sw & SW_STEP_LATE) && !c.notes.lost && sim_settled(), "busy %d: %s %d", step, b, r);
        CHECK(sim.real_m == 24u + (unsigned)step && PLL_M(sim.pll) == sim.real_m, "busy %d: x%u", step, sim.real_m);
    }
    sim_reset(24); sim.fault = FAULT_EARLY; clock_init(&c, 33);
    const char *b = TRY(r = clock_set(&c, HW, 33));
    CHECK(!b && r == CLOCK_OK && sim.real_m == 33 && c.notes.early >= 9 && !c.notes.lost && sim_settled(), "early: %s %d", b, r);
    /* hops */
    sim_reset(33); clock_init(&c, 33);
    CHECK(clock_hop(&c, HW, 31) == CLOCK_OS_CHANGED && !sim.writes, "a hop before any clock_set");
    CHECK(clock_set(&c, HW, 31) == CLOCK_OK, "there");
    for (int i = 0; i < 20; i++) {
        b = TRY(r = clock_hop(&c, HW, i % 2 ? 31 : 33));
        CHECK(!b && r == CLOCK_OK && sim.real_m == (i % 2 ? 31u : 33u) && sim_settled(), "hop %d: %s %d", i, b, r);
    }
    CHECK(clock_hop(&c, HW, 34) == CLOCK_REFUSED_CAP, "a hop over the cap");
    CHECK(clock_restore(&c, HW) == CLOCK_OK && sim.real_m == 33 && !c.owned, "back");
}

/* The cable goes in at every moment of a change: 1 us apart from just before the switch to
 * just after it, 2 ms apart in the long timing loops either side. */
static void cable(unsigned part)
{
    Clock c;
    ClockResult r = CLOCK_OK;
    sim_reset(33); clock_init(&c, 33);
    clock_set(&c, HW, 31);
    const uint64_t start = 5000000000ull, end = sim.ns;
    const uint64_t w0 = sim.first_write - 100000, w1 = sim.last_write + 100000;
    unsigned during = 0, seen = 0, runs = 0, turn = 0;
    for (uint64_t at = start; at < end; at += at >= w0 && at < w1 ? 1009
                                         : at < w0 && at + 2000003 > w0 ? w0 - at : 2000003) {
        if (turn++ % 4 != part) continue;
        runs++;
        sim_reset(33); sim.usb_at = at; clock_init(&c, 33);
        const char *b = TRY(r = clock_set(&c, HW, 31));
        CHECK(!b, "cable at %llu: %s", (unsigned long long)(at - start), b);
        CHECK(sim_settled(), "cable at %llu: not as it was", (unsigned long long)(at - start));
        CHECK(PLL_M(sim.pll) == sim.real_m, "the register lies");
        CHECK(r != CLOCK_OK || sim.real_m == 31 || sim.usb_done, "said OK at x%u", sim.real_m);
        if (sim.usb_done) during++;
        if (r == CLOCK_OS_CHANGED) seen++;
        /* then keep: at 31 again, and the way back is to the OS's own 288 */
        sim.usb_at = sim.usb_at > sim.ns ? 0 : sim.usb_at;
        if (r == CLOCK_OK && sim.usb_done) {
            b = TRY(r = clock_keep(&c, HW));
            CHECK(!b && r == CLOCK_OK && sim.real_m == 31 && c.found_m == 24, "keep: %s %d", b, r);
        }
        b = TRY(r = clock_restore(&c, HW));
        CHECK(!b && (sim.real_m == 24 || sim.real_m == 33) && sim_settled(), "restore: %s x%u", b, sim.real_m);
        CHECK(!sim.usb_done || sim.usb_done > sim.last_write || sim.real_m == 24, "back to 396 on USB, cable at %llu", (unsigned long long)(at - start));
    }
    CHECK(during > runs / 2 && seen > 250, "%u of %u, seen %u", during, runs, seen);
    printf("  cable: %u moments, %u where the OS cut in, %u noticed at once\n", runs, during, seen);
    /* and later, while a game runs */
    sim_reset(24); clock_init(&c, 33);
    CHECK(clock_set(&c, HW, 33) == CLOCK_OK, "396 on USB");
    const unsigned w = sim.writes;
    CHECK(clock_keep(&c, HW) == CLOCK_OK && sim.writes == w, "keep with nothing to do writes nothing");
    sim.usb_at = sim.ns + 1000000; HW->r.loop(1000000);
    CHECK(sim.real_m == 24, "the OS cut it");
    CHECK(clock_keep(&c, HW) == CLOCK_OK && sim.real_m == 33, "396 again");
    CHECK(clock_restore(&c, HW) == CLOCK_OK && sim.real_m == 24, "288 on the way out");
    /* the OS chose since: leave its choice alone */
    sim_reset(33); clock_init(&c, 33); clock_set(&c, HW, 30);
    sim.usb_at = sim.ns + 1; HW->r.loop(100000);
    const unsigned w2 = sim.writes;
    CHECK(clock_restore(&c, HW) == CLOCK_OS_CHANGED && sim.writes == w2, "left alone");
}

static void t_cable0(void) { cable(0); }
static void t_cable1(void) { cable(1); }
static void t_cable2(void) { cable(2); }
static void t_cable3(void) { cable(3); }

/* The simulator has to object to code that would hurt a calculator. */
static void t_strict(void)
{
    const ClockHw *h = &SIM_HW;
    #define BAD(what, code) do { sim_reset(33); h->mask(); const char *b_ = TRY(code); \
        CHECK(b_, "the simulator let through: " what); } while (0)
    #define SLEEP h->wr(MEMC_STATE, 4); while (h->r.rd(MEMC_STATE) & 4) {}
    BAD("D1 = 1", h->wr(PMU_PLL, 0x21010303));
    BAD("two steps at once", h->wr(PMU_PLL, 0x23020303));
    BAD("a switch with memory awake", h->wr(PMU_PLL, 0x22020303); h->wr(PMU_CONTROL, PMU_CMD_SWITCH));
    BAD("the power-off command", h->wr(PMU_CONTROL, 2));
    BAD("an unknown register", h->wr(0x90120010, 1));
    BAD("a halt nothing ends", h->wr(INT_DISABLE, ~0u); sim_wait_int());
    BAD("interrupts on, memory asleep", SLEEP h->unmask(0));
    BAD("waking without timings", SLEEP h->wr(PMU_PLL, 0x20020303); h->wr(PMU_CONTROL, PMU_CMD_SWITCH);
        sim_wait_int(); h->wr(MEMC_STATE, 8));
    BAD("waking too soon", SLEEP h->wr(INT_DISABLE, INT_TIMER2); h->wr(PMU_PLL, 0x20020303);
        h->wr(PMU_CONTROL, PMU_CMD_SWITCH); sim_wait_int();
        h->wr(MEMC_T74, 0x55); h->wr(MEMC_T1C, 0x502); h->wr(MEMC_STATE, 8));
    sim_reset(24); h->mask();
    CHECK(TRY(SLEEP h->wr(PMU_PLL, 0x19020303); h->wr(PMU_CONTROL, PMU_CMD_SWITCH); sim_wait_int();
              h->wr(MEMC_T74, 0x44); h->wr(MEMC_T1C, 0x502); h->r.loop(1000000); h->wr(MEMC_STATE, 8)),
          "288's timings at a faster clock");
    sim_reset(33);
    CHECK(TRY(h->wr(PMU_PLL, 0x22020303)), "a write with interrupts on");
    /* and the plain register write changes nothing, as measured on OS 6.4 */
    sim_reset(33); h->mask();
    CHECK(!TRY(h->wr(PMU_PLL, 0x22020303)) && sim.real_m == 33, "NoverII's write");
}

static void t_probe(void)
{
    static uint32_t sram[SRAM_BYTES / 4];
    static char buf[8192];
    ProbeResult res;
    for (unsigned m = 24; m <= 33; m += 9) {
        sim_reset(m);
        Text t = {buf, sizeof buf, 0};
        const char *b = TRY(probe_run(RO, &res, sram, &t));
        CHECK(!b && !sim.writes, "probe: %s, %u writes", b, sim.writes);
        CHECK(!res.odd && res.m == m && clock_near(res.khz, m) && res.khz_reg == m * 12000, "x%u", m);
        CHECK(sram[5] == (SRAM_START + 20) * 2654435761u, "the copy");
        CHECK(strstr(buf, "verdict: as expected"), "text");
        if (m == 24) printf("--- the probe's report on the simulator\n%s---\n", buf);
    }
    sim_reset(33); sim.model = 0x101;
    Text t = {buf, sizeof buf, 0};
    CHECK(!TRY(probe_run(RO, &res, sram, &t)) && res.odd == ODD_MODEL, "an older CX: only its id read");
    char small[64]; Text s = {small, sizeof small, 0};
    sim_reset(33); probe_run(RO, &res, sram, &s);
    CHECK(s.len < sizeof small && strlen(small) == s.len, "a full buffer stays whole");
}

/* Unfamiliar places: a change is refused and no register is written. */
static void t_place(void)
{
    Clock c;
    #define REFUSED(why, setup) do { sim_reset(33); setup; clock_init(&c, 33); \
        const ClockResult r_ = clock_set(&c, HW, 31); \
        CHECK(r_ == CLOCK_REFUSED_ODD && (c.odd & (why)) && !sim.steps && sim.real_m == 33, #setup ": %d", r_); } while (0)
    REFUSED(ODD_CODE, sim.other_code = 1);
    CHECK(!sim.writes, "wrote with an unknown OS");
    REFUSED(ODD_PLACE, sim.lcd = 0x11000000);
    CHECK(!sim.writes, "wrote with the screen in main memory");
    REFUSED(ODD_PLACE, sim.section = 0xA4000C11);
    REFUSED(ODD_PLACE, sim.section = 0xA4000C1E);
    CHECK(!sim.writes, "wrote with on-chip memory mapped otherwise");
    REFUSED(ODD_TIMER, sim.timer_dead = 1);
    CHECK(!(sim.memc & 0x40C) && sim.tick_control == 0xE6 && sim.tick_load == 20, "timer not as it was");
    REFUSED(ODD_TIMER, sim.tick_load = 320);
    REFUSED(ODD_TIMER, sim.tick_control = 0xE2);
    CHECK(!sim.writes, "wrote with a tick that isn't the OS's");
    REFUSED(ODD_TIMER, sim.tick_next = 0);              /* set right, but it never comes */
    for (int late = 0; late <= 20; late++) {            /* the real one: 4, now and then 5 or more */
        sim_reset(33); sim.timer_start = late; clock_init(&c, 33);
        CHECK(clock_set(&c, HW, 31) == CLOCK_OK && sim_settled(), "a timer that starts %d counts late: odd %03X", late, c.odd);
    }
    /* and on the way back too */
    sim_reset(33); clock_init(&c, 33);
    CHECK(clock_set(&c, HW, 31) == CLOCK_OK, "there");
    sim.lcd = 0x11000000;
    const unsigned w = sim.writes;
    CHECK(clock_restore(&c, HW) == CLOCK_REFUSED_ODD && sim.writes == w && c.owned, "back, refused");
    sim.lcd = 0xA8000000;
    CHECK(clock_restore(&c, HW) == CLOCK_OK && sim.real_m == 33 && sim_settled(), "back");
    for (unsigned m = 24; m <= 33; m += 9) {
        sim_reset(m); clock_init(&c, 33);
        ClockResult r = CLOCK_OK;
        const char *b = TRY(r = clock_rehearse(&c, HW));
        CHECK(!b && r == CLOCK_OK && !sim.steps && sim_settled() && sim.real_m == m, "rehearsal: %s %d", b, r);
    }
}

/* The real bytes against the C reference: the same end from the same start, faults included. */
static void t_same(void)
{
    for (int fault = FAULT_NONE; fault <= FAULT_IGNORED; fault++)
        for (int step = 0; step < 9; step += fault == FAULT_STEP_NEVER || fault == FAULT_INT_STUCK || fault == FAULT_STEP_LOST || fault == FAULT_BUSY ? 1 : 9)
            for (unsigned from = 24; from <= 33; from++)
                for (unsigned to = 24; to <= 33 && fault != FAULT_NO_WAKE; to++) {   /* (t_faults has it) */
                    Sim end[2];
                    SwitchNotes n[2] = {{0}, {0}};
                    uint32_t sw[2] = {0, 0};
                    for (int k = 0; k < 2; k++) {
                        sim_reset(from); sim.fault = fault; sim.fault_step = step;
                        SIM_HW.mask();
                        const char *b = TRY(sw[k] = (k ? switch_arm : switch_ref)(to, &n[k]));
                        /* the known limit: "done" without a change, down to 288 (switch_arm.S) */
                        const int limit = fault == FAULT_IGNORED && to == 24 && from > 24;
                        CHECK(limit ? b && strstr(b, "slower clock's timings") : !b, "fault %d.%d x%u to x%u %s: %s", fault, step, from, to, k ? "arm" : "C", b);
                        end[k] = sim;
                    }
                    #define EQ(f) (end[0].f == end[1].f)
                    CHECK((sw[0] == sw[1] || (fault == FAULT_IGNORED && to == 24)) && EQ(real_m) && EQ(pll) && EQ(t74) && EQ(t1c) && EQ(memc) && EQ(enabled) &&
                          EQ(tick_load) && EQ(tick_control) && EQ(steps) && EQ(flags) && EQ(writes) &&
                          ((fault == FAULT_IGNORED && to == 24) || !memcmp(&n[0], &n[1], sizeof n[0])),
                          "fault %d.%d x%u to x%u: C %03X, arm %03X", fault, step, from, to, sw[0], sw[1]);
                }
    unsigned ran = 0, words = arm_bytes / 4;
    for (unsigned i = 0; i < words; i++) ran += arm_ran[i];
    printf("  same: %u of %u words of the code ran\n", ran, words);
}

/* Does the checker notice broken code? Every instruction in turn becomes a nop. */
static void t_mutants(void)
{
    unsigned caught = 0, all = 0;
    t_same();                               /* marks what ever runs: constants don't */
    for (unsigned i = 0; i < arm_bytes / 4; i++) {
        const uint32_t was = arm_code[i];
        if (was == 0xE1A00000u || !arm_ran[i])
            continue;
        all++;
        arm_code[i] = 0xE1A00000u;
        int bad = 0;
        static const struct { int fault, step; unsigned from, to; } TRY_[] = {
            {FAULT_NONE, 0, 33, 31}, {FAULT_NONE, 0, 24, 33}, {FAULT_NONE, 0, 33, 24}, {FAULT_NONE, 0, 33, 33}, {FAULT_STEP_NEVER, 1, 33, 31},
            {FAULT_INT_STUCK, 1, 33, 31}, {FAULT_STEP_LOST, 1, 33, 31}, {FAULT_EARLY, 0, 33, 31}, {FAULT_BUSY, 1, 24, 33}, {FAULT_NO_SLEEP, 0, 33, 31}, {FAULT_NO_WAKE, 0, 33, 31}};
        for (unsigned k = 0; k < sizeof TRY_ / sizeof *TRY_ && !bad; k++) {
            uint32_t sw = 0, want = 0;
            sim_reset(TRY_[k].from); sim.fault = TRY_[k].fault; sim.fault_step = TRY_[k].step; SIM_HW.mask();
            SwitchNotes n1 = {0}, n2 = {0};
            want = switch_ref(TRY_[k].to, &n1);
            const Sim good = sim;
            sim_reset(TRY_[k].from); sim.fault = TRY_[k].fault; sim.fault_step = TRY_[k].step; SIM_HW.mask();
            if (TRY(sw = switch_arm(TRY_[k].to, &n2))) { bad = 1; break; }
            bad = memcmp(&n1, &n2, sizeof n1) || sw != want || sim.real_m != good.real_m || sim.pll != good.pll || sim.t74 != good.t74 || sim.t1c != good.t1c ||
                  sim.memc != good.memc || sim.enabled != good.enabled || sim.tick_control != good.tick_control ||
                  sim.tick_load != good.tick_load || sim.tick_raw != good.tick_raw || sim.flags != good.flags;
        }
        if (bad) caught++;
        else printf("  not noticed without the instruction at +%03X (%08X)\n", i * 4, (unsigned)was);
        arm_code[i] = was;
    }
    printf("  mutants: %u of %u noticed\n", caught, all);
    CHECK(caught + 6 >= all, "too many broken versions went unnoticed");
}

static unsigned saves, saved_badly;
static uint32_t trial_seed, hurt_after, fills;
static void tr_fill(uint32_t seed) { trial_seed = seed; fills++; }
static uint32_t tr_wrong(uint32_t seed) { return seed != trial_seed || (hurt_after && fills >= hurt_after) ? 3 : 0; }
static void tr_save(const Text *t) { saves++; if (sim.real_m > 33 || (hurt_after && fills >= hurt_after)) saved_badly += t->len > 60; }
static void trial(unsigned part)
{
    static const TrialHw T = {tr_fill, tr_wrong, tr_save};
    static char buf[16384];
    static const struct { unsigned m; int fault, step; uint32_t hurt; int want; const char *text; } CASES[] = {
        {33, FAULT_NONE, 0, 0, 0, "result: passed"}, {24, FAULT_NONE, 0, 0, 0, "result: passed"},
        {33, FAULT_NO_SLEEP, 0, 0, 2, "NOT PASSED"}, {33, FAULT_STEP_NEVER, 0, 0, 3, "NOT PASSED"},
        {24, FAULT_STEP_NEVER, 5, 0, 4, "NOT PASSED"}, {33, FAULT_IGNORED, 0, 0, 3, "NOT PASSED"},
        {33, FAULT_NONE, 0, 12, 3, "NOT PASSED"}, {24, FAULT_NONE, 0, 30, 6, "NOT PASSED"}, {33, FAULT_STEP_LOST, 150, 0, 0, "given again 1;"},
        {33, FAULT_EARLY, 0, 0, 0, "result: passed"},
        {36, FAULT_NONE, 0, 0, 1, "nothing done"}};
    for (unsigned k = 0; k < sizeof CASES / sizeof *CASES; k++) {
        if (k % 2 != part) continue;
        Text t = {buf, sizeof buf, 0};
        sim_reset(CASES[k].m); sim.fault = CASES[k].fault; sim.fault_step = CASES[k].step;
        hurt_after = CASES[k].hurt, fills = 0, saves = 0, saved_badly = 0;
        int bad = -1;
        const char *b = TRY(bad = trial_run(&SIM_ARM_HW, &T, &t));
        CHECK(!b && bad == CASES[k].want && strstr(buf, CASES[k].text), "case %u: %s, stage %d\n%s", k, b, bad, buf);
        CHECK(!saved_badly && saves, "case %u: a file written too fast or after memory changed", k);
        CHECK(sim.highest_m <= (CASES[k].m == 36 ? 36u : 33u) && sim.real_m == (k == 4 ? 27 : CASES[k].m) && sim_settled(), "case %u: left at x%u", k, sim.real_m);
        CHECK(t.len + 1 < sizeof buf, "report cut short");
        if (k < 2) printf("--- the trial's report on the simulator\n%s---\n", buf);
    }
}
static void t_trial0(void) { trial(0); }
static void t_trial1(void) { trial(1); }

static void on_arm(void (*f)(void)) { HW = &SIM_ARM_HW; f(); HW = &SIM_HW; }
static void a_change(void) { on_arm(t_change); }
static void a_faults(void) { on_arm(t_faults); }
static void a_late(void) { on_arm(t_late); }
static void a_place(void) { on_arm(t_place); }
static void a_cable0(void) { on_arm(t_cable0); }
static void a_cable1(void) { on_arm(t_cable1); }
static void a_cable2(void) { on_arm(t_cable2); }
static void a_cable3(void) { on_arm(t_cable3); }

int main(int argc, char **argv)
{
    static const struct { void (*run)(void); const char *name; } G[] = {
        {t_reading, "reading"}, {t_judge, "judge"}, {t_strict, "strict"}, {t_probe, "probe"},
        {t_change, "change"}, {t_faults, "faults"}, {t_place, "place"}, {t_late, "late"}, {a_late, "late, real bytes"},
        {t_cable0, "cable 1/4"}, {t_cable1, "cable 2/4"}, {t_cable2, "cable 3/4"}, {t_cable3, "cable 4/4"},
        {a_change, "change, real bytes"}, {a_faults, "faults, real bytes"}, {a_place, "place, real bytes"},
        {a_cable0, "cable 1/4, real bytes"}, {a_cable1, "cable 2/4, real bytes"},
        {a_cable2, "cable 3/4, real bytes"}, {a_cable3, "cable 4/4, real bytes"},
        {t_same, "same"}, {t_mutants, "mutants"}, {t_trial0, "trial 1/2"}, {t_trial1, "trial 2/2"}};
    FILE *f = fopen("build/switch_arm.bin", "rb");
    arm_bytes = f ? (uint32_t)fread(arm_code, 1, sizeof arm_code, f) : 0;
    if (!arm_bytes || arm_bytes == sizeof arm_code) { puts("FAILED: no build/switch_arm.bin"); return 1; }
    fclose(f);
    const int n = sizeof G / sizeof *G;
    if (argc > 1 && !strcmp(argv[1], "groups")) { printf("%d\n", n); return 0; }
    for (int i = 0; i < n; i++) {
        if (argc > 1 && atoi(argv[1]) != i) continue;
        const unsigned c0 = checks, f0 = failed;
        G[i].run();
        printf("%s: %u checks, %u failed\n", G[i].name, checks - c0, failed - f0);
    }
    return failed != 0;
}
