/* The guard's rules on the simulator: made-up programs making calls to the OS, with the real switching
 * code's bytes. test_guard N runs group N. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../src/guard.h"

static unsigned checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; if (failed < 30) { \
    printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } } while (0)
#define TRY(...) ({ jmp_buf out_; sim.out = &out_; if (!setjmp(out_)) { __VA_ARGS__; } sim.out = 0; sim.broke; })

static Clock c;
static unsigned fast_calls, slow_harmless;
static int irq_off;
static int touches(uint32_t n)           /* the calls that may never be made fast: every one that isn't plainly in memory */
{
    static const unsigned char MEMORY[] = {5, 6, 7, 8, 9, 11, 13, 14, 26, 27, 28, 29, 31, 32, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
        49, 50, 51, 55, 56, 57, 58, 59, 61, 62, 63, 64, 66, 67, 68, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87};
    if (n >= CALL_VAR && n < CALL_VAR + CALL_EXT) return 0;
    if (n >= CALL_EXT && n < CALL_EXT + 16) return n == CALL_EXEC;
    for (unsigned i = 0; i < sizeof MEMORY; i++) if (MEMORY[i] == n) return 0;
    return 1;
}
static void call(uint32_t number, uint32_t arg0, void (*inside)(void))
{
    const int after = guard_before(number, arg0);
    const int fast = sim.real_m > M_RATED;
    if (touches(number) && fast) fast_calls++;
    if (!touches(number) && number != CALL_INTERRUPTS && !fast && !guard.held && guard.state == GUARD_ON) slow_harmless++;
    if (inside) inside();
    if (after) guard_after(number, irq_off);
}
static void load_it(void) { call(0, 1, 0); for (int i = 0; i < 20; i++) call(1, 1, 0); call(3, 1, 0); call(5, 100, 0); call(CALL_INTERRUPTS, 0xFFFFFFFFu, 0); }
static void begin(unsigned m, uint32_t lcd)
{
    sim_reset(33);
    clock_init(&c, 42);
    fast_calls = slow_harmless = 0, irq_off = 1;
    CHECK(clock_set(&c, &SIM_ARM_HW, m) == CLOCK_OK && clock_hop(&c, &SIM_ARM_HW, 33) == CLOCK_OK, "x%u", m);
    guard_begin(&SIM_ARM_HW, &c, m);
    load_it();
    if (lcd) { SIM_ARM_HW.mask(); sim_wr(LCD_BASE, lcd); SIM_ARM_HW.unmask(0); }
}
static void play(int frames) { for (int i = 0; i < frames; i++) { SIM_ARM_HW.r.loop(500000); call(75, 0, 0); } }

static void t_rules(void)
{
    for (unsigned m = 34; m <= 38; m++)
        for (int far = 0; far < 2; far++) {
            begin(m, far ? 0x13000000u : 0);
            CHECK(sim.real_m == m && guard.notes.raised == 1 && !fast_calls, "loaded at 396, then x%u: x%u", m, sim.real_m);
            play(5);
            CHECK(sim.real_m == m && guard.notes.raised == 1, "playing changes nothing");
            /* every call there is, and numbers there aren't */
            const char *b = TRY(for (uint32_t n = 0; n < 400; n++) { call(n, 0, 0); play(1); SIM_ARM_HW.r.loop(8000000); play(1);
                CHECK(sim.real_m == m, "x%u after call %u", sim.real_m, (unsigned)n); }
                for (uint32_t n = 0; n < 20; n++) { call(CALL_EXT | n, 0, 0); call(CALL_EMU | n, 0, 0); call(CALL_VAR | n, 0, 0); });
            CHECK(!b && !fast_calls && !slow_harmless, "%s: %u fast, %u needlessly slow", b, fast_calls, slow_harmless);
            CHECK(!guard.notes.gave_up && !guard.notes.not_lowered && (guard.notes.screen_moved > 0) == far, "%d", guard.notes.gave_up);
            CHECK(guard_end() && sim.real_m == 33 && sim_settled() && sim.lcd == (far ? 0x13000000u : 0xA8000000u), "the end: x%u, screen %08X", sim.real_m, (unsigned)sim.lcd);
            const unsigned w = sim.writes; call(0, 0, 0); call(5, 0, 0); CHECK(sim.writes == w, "off is off");
        }
}

/* a save of 300 pieces: down once, up once */
static void inner(void) { call(5, 1, 0); call(1, 1, 0); call(CALL_INTERRUPTS, 0xFFFFFFFFu, 0); }
static void t_rows(void)
{
    begin(38, 0x13000000u);
    const char *b = TRY(call(0, 0, 0); for (int i = 0; i < 300; i++) call(2, 0, 0), call(6, 0, 0); call(3, 0, 0));
    CHECK(!b && !fast_calls && sim.real_m == 38 && guard.notes.lowered == 2 && guard.notes.raised == 3, "%s: lowered %u, raised %u", b, guard.notes.lowered, guard.notes.raised);
    /* a file left open: up again by itself, at the first harmless call a while later */
    b = TRY(call(1, 0, 0)); CHECK(!b && sim.real_m == 33, "stays down in a row");
    SIM_ARM_HW.r.loop(1000000); call(5, 0, 0); CHECK(sim.real_m == 33, "10 ms isn't a while");
    SIM_ARM_HW.r.loop(5000000); call(5, 0, 0); CHECK(sim.real_m == 38, "50 ms is");
    /* calls inside a call: a program that starts another */
    b = TRY(call(CALL_EXEC, 0, inner)); CHECK(!b && !fast_calls && sim.real_m == 38 && !guard.depth, "%s", b);
    /* a program that turns interrupts on for a message box, and off again */
    irq_off = 0; b = TRY(call(CALL_INTERRUPTS, 0, 0)); CHECK(!b && sim.real_m == 33, "interrupts on: 396");
    call(30, 0, 0); call(5, 0, 0); CHECK(sim.real_m == 33, "until they are off");
    irq_off = 1; call(CALL_INTERRUPTS, 0xC0, 0); CHECK(sim.real_m == 38, "then up again");
    const unsigned r = guard.notes.raised; call(CALL_INTERRUPTS, 0xC0, 0); CHECK(guard.notes.raised == r, "off when off: nothing");
    /* it never says it is loaded: stays at 396 */
    sim_reset(33); clock_init(&c, 42); clock_set(&c, &SIM_ARM_HW, 38); clock_hop(&c, &SIM_ARM_HW, 33); guard_begin(&SIM_ARM_HW, &c, 38);
    for (int i = 0; i < 50; i++) call((uint32_t)i, 7, 0);
    CHECK(sim.real_m == 33 && !guard.notes.raised && guard_end(), "not seen to start");
}

/* its count of the time at each speed, against the simulator's */
static void t_time(void)
{
    static const unsigned MS[] = {5, 300, 999, 1000, 1500, 1999, 2000, 2001, 3000, 5000, 61000, 3600000};
    for (unsigned i = 0; i < sizeof MS / sizeof *MS; i++)
        for (unsigned k = 0; k < sizeof MS / sizeof *MS; k++)
            for (int off = 0; off < 4; off++) {
                begin(38, 0);
                const uint32_t f0 = guard.notes.fast, s0 = guard.notes.slow;
                sim.ns += (uint64_t)off * 250000000u;
                sim.ns += MS[i] * 1000000ull; call(0, 0, 0);     /* fast, then a file is opened */
                call(1, 0, 0); sim.ns += MS[k] * 1000000ull; call(5, 0, 0); call(3, 0, 0);
                const double fast = (guard.notes.fast - f0) / 32768.0 * 1000, slow = (guard.notes.slow - s0) / 32768.0 * 1000;
                CHECK(fast > MS[i] + off * 250 - 1 && fast < MS[i] + off * 250 + 80, "%u ms fast: %.1f", MS[i] + (unsigned)off * 250, fast);
                CHECK(slow > MS[k] - 1 && slow < MS[k] + 200, "%u ms slow: %.1f", MS[k], slow);
                CHECK(guard_end() && !guard.notes.moved, "not moved");
            }
    begin(38, 0); play(3); sim.real_m = 24, sim.pll = PLL_WITH_M(sim.pll, 24), sim.t74 = T74_USB;
    CHECK(guard_end() && guard.notes.moved, "the OS slowed it and no call came after: owned up to");
    begin(38, 0); play(3); CHECK(guard_end() && guard.notes.fast && !guard.notes.moved, "a plain end");
    const uint32_t f = guard.notes.fast; call(0, 0, 0); play(2); CHECK(guard.notes.fast == f, "nothing is counted afterwards");
    begin(38, 0); call(1, 0, 0); const uint32_t s = guard.notes.slow; sim.ns += 3000000000ull; guard_end(); CHECK(guard.notes.slow - s > 3 * 32768 - 40, "the last stretch at 396 counts too: %u", (unsigned)(guard.notes.slow - s));
    /* a clock set back or forward by a program */
    begin(38, 0); guard.mark_s += 1000; call(0, 0, 0); CHECK(guard.notes.fast < 4 * 32768, "%u", (unsigned)guard.notes.fast); guard_end();
}

static void os_moves(void) { sim.real_m = 24, sim.pll = PLL_WITH_M(sim.pll, 24), sim.t74 = T74_USB; }
static int part, parts = 1;             /* the long groups in parts, to run side by side */
static void t_faults(void)
{
    static const int F[] = {FAULT_NO_SLEEP, FAULT_STEP_NEVER, FAULT_INT_STUCK, FAULT_IGNORED, FAULT_BUSY, FAULT_STEP_LOST, FAULT_EARLY, FAULT_SCREEN};
    unsigned slow = 0, stuck = 0;
    for (unsigned k = 0; k < sizeof F / sizeof *F; k++)
        for (int step = part; step < 6; step += parts)
            for (int up = 0; up < 2; up++)
                for (int far = 0; far < 2; far++) {
                    begin(38, far ? 0x13000000u : 0);
                    if (up) { call(1, 0, 0); SIM_ARM_HW.r.loop(5000000); }       /* down; the fault meets the raise */
                    const unsigned s = sim.steps;
                    sim.fault = F[k], sim.fault_step = (int)s + step;
                    const char *b = TRY(for (int i = 0; i < 30; i++) { call(5, 0, 0); SIM_ARM_HW.r.loop(5000000); call(2, 0, 0); call(3, 0, 0); });
                    if (F[k] == FAULT_IGNORED) continue;                         /* (ruled out by the app: it measures the speed first) */
                    CHECK(!b, "fault %d, step %d, up %d: %s", F[k], step, up, b);
                    CHECK((fast_calls > 0) == (guard.notes.not_lowered > 0), "fault %d: %u fast calls, %u owned up to", F[k], fast_calls, guard.notes.not_lowered);
                    if (F[k] == FAULT_STEP_LOST || F[k] == FAULT_EARLY)
                        CHECK(!guard.notes.gave_up && !fast_calls, "fault %d is got over: %d", F[k], guard.notes.gave_up);
                    else
                        CHECK(guard.notes.gave_up, "fault %d, step %d is noticed", F[k], step);
                    sim.fault = 0;
                    if (guard_end()) slow++; else stuck++;
                    CHECK(sim.lcd == (far ? 0x13000000u : 0xA8000000u), "the screen is the program's again");
                }
    /* a raise that stops half way: down again at once, not at the next file */
    for (volatile int step = 1; step < 5; step++) {        /* (volatile: TRY jumps) */
        begin(38, 0); call(1, 0, 0); SIM_ARM_HW.r.loop(5000000);
        sim.fault = FAULT_STEP_THRICE, sim.fault_step = (int)sim.steps + step;
        const char *b = TRY(call(5, 0, 0));
        CHECK(!b && sim.real_m == 33 && guard.notes.gave_up == GAVE_SWITCH, "step %d: %s x%u", step, b, sim.real_m);
        sim.fault = 0; guard_end();
    }
    printf("  after faults: %u back at 396, %u stuck above and said so\n", slow, stuck);
    /* the OS sets another speed inside a call: it isn't fought */
    begin(38, 0);
    const char *b = TRY(call(30, 0, os_moves));
    CHECK(!b && sim.real_m == 24 && guard.notes.gave_up == GAVE_OS_MOVED, "%s", b);
    b = TRY(call(1, 0, 0); play(3)); CHECK(!b && sim.real_m == 24 && guard_end() && sim.real_m == 24, "%s", b);
    /* the program itself does, while fast */
    begin(38, 0); os_moves(); b = TRY(call(3, 0, 0); play(2));
    CHECK(!b && sim.real_m == 24 && guard.notes.gave_up == GAVE_OS_MOVED, "%s x%u", b, sim.real_m);
}

/* any calls in any order, pauses, screens moved, calls within calls */
static void random_inside(void) { for (int i = rand() % 4; i; i--) call((uint32_t)(rand() % 100), (uint32_t)rand(), 0); }
static void t_random(void)
{
    unsigned total = 0;
    for (int run = part; run < 150; run += parts) {
        srand((unsigned)run);
        begin(34 + (unsigned)rand() % 5, 0);
        const unsigned m = guard.m;
        const char *b = TRY(for (int i = 0; i < 300; i++) {
            const int k = rand() % 20;
            if (!k) { SIM_ARM_HW.mask(); sim_wr(LCD_BASE, rand() % 2 ? 0xA8000000u : 0x13000000u + (uint32_t)(rand() % 3) * 0x25800u); SIM_ARM_HW.unmask(0); }
            else if (k < 8) SIM_ARM_HW.r.loop((uint32_t)rand() % 3000000);
            else { const uint32_t n = (uint32_t)(rand() % 380); call(k == 9 ? CALL_EXT | (n & 15) : k == 10 ? CALL_VAR | n : n, (uint32_t)rand() << 1, rand() % 5 ? 0 : random_inside); total++; }
        });
        CHECK(!b && !fast_calls && !guard.depth && !guard.notes.gave_up, "run %d: %s, %u fast", run, b, fast_calls);
        CHECK(sim.highest_m <= m && guard_end() && sim.real_m == 33 && sim_settled(), "run %d ends at 396", run);
    }
    printf("  %u random calls\n", total);
}

int main(int argc, char **argv)
{
    static const struct { void (*run)(void); const char *name; int part, parts; } G[] = {
        {t_rules, "guard: every call", 0, 1}, {t_rows, "guard: rows and calls in calls", 0, 1}, {t_time, "guard: time", 0, 1},
        {t_faults, "guard: faults 1/3", 0, 3}, {t_faults, "guard: faults 2/3", 1, 3}, {t_faults, "guard: faults 3/3", 2, 3},
        {t_random, "guard: random 1/3", 0, 3}, {t_random, "guard: random 2/3", 1, 3}, {t_random, "guard: random 3/3", 2, 3}};
    const int groups = (int)(sizeof G / sizeof *G);
    FILE *f = fopen("build/switch_arm.bin", "rb");
    arm_bytes = f ? (uint32_t)fread(arm_code, 1, sizeof arm_code, f) : 0;
    if (!arm_bytes) { puts("FAILED: no build/switch_arm.bin"); return 1; }
    fclose(f);
    if (argc > 1 && !strcmp(argv[1], "groups")) { printf("%d\n", groups); return 0; }
    for (int i = 0; i < groups; i++) {
        if (argc > 1 && atoi(argv[1]) != i) continue;
        const unsigned c0 = checks, f0 = failed;
        part = G[i].part, parts = G[i].parts;
        G[i].run();
        printf("%s: %u checks, %u failed\n", G[i].name, checks - c0, failed - f0);
    }
    return failed != 0;
}
