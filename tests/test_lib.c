/* The library other programs link (build/lib/tempo.c), on the simulator, with the change by
 * switch_arm.S's own bytes. test_lib N runs group N. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../lib/tempo.h"

static unsigned checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; if (failed < 12) { \
    printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } } while (0)
#define TRY(...) ({ jmp_buf out_; sim.out = &out_; if (!setjmp(out_)) { __VA_ARGS__; } sim.out = 0; sim.broke; })
#define MINE 0x13166F40u                 /* a picture in main memory, as Terrane's */

static void pass(unsigned ms) { const uint64_t end = sim.ns + ms * 1000000ull; while (sim.ns < end) sim_rd(0xC0000020u); }
static void drop(void) { sim.real_m = 24; sim.pll = PLL_WITH_M(sim.pll, 24); sim.t74 = T74_USB; }

static void t_plain(void)
{
    static int r;
    const char *b;
    sim_reset(24); b = TRY(r = tempo_keep(); tempo_stop()); CHECK(!b && !r && !sim.writes && sim.real_m == 24, "before any start");
    sim_reset(24); b = TRY(r = tempo_start());
    CHECK(!b && r == 1 && sim.real_m == 33 && sim_settled() && sim.steps == 9 && sim.highest_m == 33, "288: %s, x%u, %s", b, sim.real_m, tempo_info());
    CHECK(strstr(tempo_info(), "raised to 396, measured 39") && tempo_raises() == 1, "%s", tempo_info());
    b = TRY(for (int i = 0; i < 50; i++) { pass(100); r = tempo_keep(); if (r) break; });
    CHECK(!b && !r && sim.steps == 9, "nothing happened, but keep did something: %s", tempo_info());
    b = TRY(tempo_stop()); CHECK(!b && sim.real_m == 24 && sim_settled() && sim.steps == 18, "back: %s x%u", b, sim.real_m);
    b = TRY(tempo_stop(); r = tempo_keep()); CHECK(!b && !r && sim.real_m == 24 && sim.steps == 18, "after the end: nothing");
    /* every other speed is left alone: 396, what a user set, an overclock by Tempo's app */
    for (unsigned m = 20; m <= 42; m++) {
        if (m == 24) continue;
        sim_reset(m); b = TRY(r = tempo_start(); if (!r) r = tempo_keep(); tempo_stop());
        CHECK(!b && !r && !sim.writes && sim.real_m == m, "x%u was touched: %s, %s", m, b, tempo_info());
        CHECK(strstr(tempo_info(), "left alone"), "%s", tempo_info());
    }
    /* looking costs one register read */
    sim_reset(24); b = TRY(r = tempo_start());
    const unsigned was = sim.accesses; b = TRY(tempo_keep()); CHECK(sim.accesses - was == 1, "%u reads", sim.accesses - was);
    /* before the start, and a second run in the same program */
    b = TRY(tempo_stop()); sim_reset(24); b = TRY(r = tempo_keep()); CHECK(!b && !r && !sim.writes, "not started");
    b = TRY(r = tempo_start(); tempo_stop()); CHECK(!b && r == 1 && sim.real_m == 24 && sim_settled(), "a second run");
}

static void t_drops(void)
{
    static int r;
    static unsigned hit;
    const char *b;
    /* the cable goes in during play: found at 396 or at 288; the picture in its own or in main memory */
    for (unsigned from = 24; from <= 33; from += 9)
        for (int mine = 0; mine < 2; mine++)
            for (unsigned at = 0; at < 40; at++) {
                sim_reset(from); b = TRY(r = tempo_start()); CHECK(!b && sim.real_m == 33, "x%u", from);
                if (mine) sim.lcd = MINE + at % 3 * 0x25800;
                const uint32_t shown = sim.lcd;
                b = TRY(pass(30 + at); drop(); pass(at); r = tempo_keep(); pass(60));
                CHECK(!b && r == 1 && sim.real_m == 33 && sim_settled() && sim.lcd == shown && sim.lcd_shown == shown, "from x%u, %d, %u: %s, x%u, %08X, %s", from, mine, at, b, sim.real_m, sim.lcd, tempo_info());
                CHECK(sim.lcd_raw & 4, "the program doesn't see its picture taken up");
                sim.lcd = 0xA8000000u; b = TRY(tempo_stop());
                CHECK(!b && sim.real_m == 24 && sim_settled(), "the OS's last word was 288: x%u", sim.real_m);
            }
    /* at every moment of a raise, the first and a later one */
    for (unsigned later = 0; later < 2; later++)
        for (unsigned us = 0; us < 700000; us += 1511) {
            sim_reset(24);
            if (later) { b = TRY(tempo_start()); drop(); sim.lcd = MINE; }
            sim.usb_at = sim.ns + us * 1000ull + 1;
            b = TRY(r = later ? tempo_keep() : tempo_start());
            CHECK(!b && (sim.real_m == 33 || sim.real_m == 24) && sim_settled() && sim.lcd == (later ? MINE : 0xA8000000u), "%u us: %s x%u", us, b, sim.real_m);
            hit += sim.usb_done && sim.real_m == 24;
            b = TRY(pass(800); r = tempo_keep());
            CHECK(!b && sim.real_m == 33 && sim_settled(), "%u us, the next look: %s x%u %s", us, b, sim.real_m, tempo_info());
        }
    CHECK(hit > 50, "%u", hit);
    /* and pulled out at every moment of one; put in again later it is still held */
    for (unsigned us = 0; us < 700000; us += us > 170000 && us < 230000 ? 41 : 1511) {
        sim_reset(24); sim.lcd = 0xA8000000u;
        sim.out_at = sim.ns + us * 1000ull + 1;
        b = TRY(r = tempo_start());
        CHECK(!b && sim.real_m == 33 && sim_settled(), "out at %u us: %s x%u, %s", us, b, sim.real_m, tempo_info());
        sim.out_at = 0; drop(); sim.lcd = MINE; b = TRY(r = tempo_keep());
        CHECK(!b && r == 1 && sim.real_m == 33 && sim_settled(), "out at %u us, in again: %s x%u, %s", us, b, sim.real_m, tempo_info());
    }
    /* in the last moments before the change, when the look has just been fine */
    sim_reset(24); const uint64_t t0 = sim.ns; b = TRY(r = tempo_start()); const uint64_t change = sim.first_write - t0;
    unsigned just = 0;
    for (uint64_t ns = change - 3000; ns < change + 200; ns += 10) {
        sim_reset(24); sim.out_at = sim.ns + ns; b = TRY(r = tempo_start());
        CHECK(!b && sim.real_m == 33 && sim_settled(), "out just then: %s x%u, %s", b, sim.real_m, tempo_info());
        just += !sim.steps;
        sim.out_at = 0; drop(); b = TRY(r = tempo_keep());
        CHECK(!b && r == 1 && sim.real_m == 33, "out just then, in again: %s x%u, %s", b, sim.real_m, tempo_info());
    }
    CHECK(just > 20, "%u", just);
    /* an OS that insists */
    sim_reset(24); b = TRY(r = tempo_start());
    for (int i = 0; i < 40; i++) { drop(); b = TRY(pass(50); r = tempo_keep()); CHECK(!b && sim_settled(), "%s", b); }
    CHECK(sim.real_m == 24 && tempo_raises() == 20 && strstr(tempo_info(), "again after 20"), "%u raises, x%u: %s", tempo_raises(), sim.real_m, tempo_info());
    const unsigned w = sim.writes; b = TRY(r = tempo_keep(); tempo_stop()); CHECK(!r && sim.writes == w, "gives in for good");
    printf("  the cable went in at %u moments of a raise that left it at 288\n", hit);
}

static void t_odd(void)
{
    static int r, k;
    const char *b;
    for (k = 0; k < 14; k++) {
        sim_reset(24);
        const char *says = 0;
        switch (k) {
        case 0: sim.model = 0x101; says = "not a CX II"; break;
        case 1: sim.source = 0x101; says = "PLL"; break;
        case 2: sim.pll = 0x18010303; says = "unusual"; break;
        case 3: sim.control = 0x10100000; says = "divider"; break;
        case 4: sim.control = 0x10000100; says = "command"; break;
        case 5: sim.memc = 0x400; says = "memory"; break;
        case 6: sim.t74 = T74_FAST; says = "memory"; break;
        case 7: sim.t1c = 0x528; says = "memory"; break;
        case 8: sim.other_code = 1; says = "clock code"; break;
        case 9: sim.section = 0; says = "laid out"; break;
        case 10: sim.lcd = MINE; says = "other memory"; break;
        case 11: sim.tick_load = 100; says = "tick timer"; break;
        case 12: sim.timer_dead = 1; says = "tick timer"; break;
        case 13: sim.real_m = 30; says = "measured speed"; break;
        }
        const unsigned real = sim.real_m;
        b = TRY(r = tempo_start());
        CHECK(!r && sim.real_m == real && !sim.steps && strstr(tempo_info(), says), "%d: %s, %s", k, b, tempo_info());
        if (k == 5) continue;            /* (the screen's take-up can't be simulated asleep) */
        b = TRY(r = tempo_keep(); tempo_stop()); CHECK(!r && !sim.steps, "%d: tried again", k);
    }
    /* the same found out during play */
    sim_reset(24); b = TRY(r = tempo_start()); drop(); sim.other_code = 1; sim.lcd = MINE; b = TRY(r = tempo_keep());
    CHECK(!b && r == 1 && sim.real_m == 24 && sim.lcd == MINE && strstr(tempo_info(), "clock code") && sim_settled(), "%s, %s", b, tempo_info());
    b = TRY(r = tempo_keep()); CHECK(!r, "once is enough");
}

static void t_faults(void)
{
    static const int F[] = {FAULT_STEP_NEVER, FAULT_NO_SLEEP, FAULT_INT_STUCK, FAULT_STEP_LOST, FAULT_STEP_THRICE, FAULT_EARLY, FAULT_BUSY, FAULT_SCREEN, FAULT_IGNORED};
    static int r, play, step;
    static unsigned f;
    const char *b;
    for (play = 0; play < 2; play++)
        for (f = 0; f < sizeof F / sizeof *F; f++)
            for (step = 0; step < 9; step++) {
                sim_reset(24);
                if (play) { b = TRY(tempo_start()); drop(); sim.lcd = MINE; }
                sim.fault = F[f], sim.fault_step = (int)sim.steps + step; sim.lost = 0;
                b = TRY(r = play ? tempo_keep() : tempo_start());
                const int fine = F[f] == FAULT_STEP_LOST || F[f] == FAULT_EARLY;
                CHECK(!b && sim.highest_m <= 33 && sim.lcd == (play ? MINE : 0xA8000000u), "fault %d step %d: %s", F[f], step, b);
                CHECK(!fine || (sim.real_m == 33 && strstr(tempo_info(), "raised to")), "fault %d step %d should only be a hiccup: %s", F[f], step, tempo_info());
                CHECK(fine || (sim.real_m < 33 && !strstr(tempo_info(), "raised to")), "fault %d step %d: says %s at x%u", F[f], step, tempo_info(), sim.real_m);
                CHECK(PLL_M(sim.pll) == sim.real_m || F[f] == FAULT_BUSY, "fault %d step %d: the register lies: x%u, is x%u", F[f], step, PLL_M(sim.pll), sim.real_m);
                if (fine) continue;
                const unsigned w = sim.writes;
                b = TRY(r = tempo_keep()); CHECK(!b && !r && sim.writes == w, "fault %d step %d: tried again", F[f], step);
                sim.fault = 0; sim.lcd = 0xA8000000u; b = TRY(tempo_stop());
                CHECK(!b && (sim.real_m == 24 || F[f] == FAULT_BUSY), "fault %d step %d: at the end x%u, %s", F[f], step, sim.real_m, b);
            }
}

int main(int argc, char **argv)
{
    static void (*const G[])(void) = {t_plain, t_drops, t_odd, t_faults};
    static const char *const N[] = {"library: plain", "library: drops", "library: unfamiliar", "library: faults"};
    if (argc > 1 && !strcmp(argv[1], "groups")) { puts("4"); return 0; }
    FILE *f = fopen("build/switch_arm.bin", "rb");
    if (!f || !(arm_bytes = (uint32_t)fread(arm_code, 1, ARM_CODE_MAX, f))) { puts("FAILED: build/switch_arm.bin"); return 1; }
    fclose(f);
    unsigned bad = 0;
    for (int i = 0; i < 4; i++) {
        if (argc > 1 && atoi(argv[1]) != i) continue;
        checks = failed = 0; G[i]();
        printf("%s: %u checks, %u failed\n", N[i], checks, failed); bad += failed;
    }
    return bad != 0;
}
