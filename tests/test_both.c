/* Tempo's guard (456 MHz, 396 for files) and the library inside the program it runs, together, while the
 * OS drops the speed to 288 at random moments. test_both N plays group N of 4. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../src/guard.h"
#include "../lib/tempo.h"

static unsigned checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; if (failed < 12) { \
    printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } } while (0)
#define TRY(...) ({ jmp_buf out_; sim.out = &out_; if (!setjmp(out_)) { __VA_ARGS__; } sim.out = 0; sim.broke; })
#define FAR 0x13166F40u
static Clock c;
static unsigned fast_files;

static void call(uint32_t n)
{
    const int after = guard_before(n, 0);
    if (n < 5 && sim.real_m > M_RATED) fast_files++;
    if (after) guard_after(n, 1);
}
static void ready(unsigned m)
{
    sim_reset(33); clock_init(&c, 42);
    CHECK(clock_set(&c, &SIM_ARM_HW, m) == CLOCK_OK && clock_hop(&c, &SIM_ARM_HW, 33) == CLOCK_OK, "x%u", m);
    guard_begin(&SIM_ARM_HW, &c, m);
    const int after = guard_before(CALL_INTERRUPTS, 0xFFFFFFFFu);
    if (after) guard_after(CALL_INTERRUPTS, 1);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "groups")) return puts("4"), 0;
    const unsigned g = argc > 1 ? (unsigned)atoi(argv[1]) : 0;
    FILE *f = fopen("build/switch_arm.bin", "rb");
    if (!f) return puts("no build/switch_arm.bin"), 2;
    arm_bytes = (uint32_t)fread(arm_code, 1, sizeof arm_code, f), fclose(f);
    static unsigned back_up, stayed, to_288, quiet;
    for (unsigned seed = g * 100000 + 1; seed <= g * 100000 + 150; seed++) {
        srand(seed);
        const unsigned m = 34 + seed % 5;
        static int drops, i, r; static unsigned before;
        ready(m); fast_files = 0; drops = 0; before = 0;
        const char *b = TRY(
            call(0); r = tempo_start(); CHECK(!r, "the library acted under Tempo's own speed: %s", tempo_info());
            SIM_ARM_HW.mask(); sim_wr(LCD_BASE, FAR); SIM_ARM_HW.unmask(0);
            for (i = 0; i < 12; i++) {       /* a second each */
                for (int k = rand() % 6; k-- > 0;) { call((uint32_t[]){0, 1, 2, 3, 5, 6, 75, 89}[rand() % 8]); SIM_ARM_HW.r.loop((uint32_t)rand() % 9000000); }
                if (seed % 5 && rand() % 4 == 0) {
                    if (rand() % 3) sim.real_m = 24, sim.pll = PLL_WITH_M(sim.pll, 24), sim.t74 = T74_USB;      /* at rest */
                    else sim.usb_at = sim.ns + (uint64_t)rand() % 20000 * 10000 + 1, sim.usb_done = 0;            /* or in the middle of something */
                    drops++;
                }
                for (int k = rand() % 3; k-- > 0;) call((uint32_t[]){0, 2, 3, 5, 75}[rand() % 5]);
                before = sim.real_m;
                r = tempo_keep();
                CHECK(before != 24 || !sim.usb_done || (sim.real_m == 33 || sim.real_m == 24), "x%u", sim.real_m);
                if (before == 24 && sim.real_m == 24) { r = tempo_keep(); }        /* the cable went in during the raise itself */
                CHECK(sim.real_m != 24 || (sim.usb_at && sim.ns > sim.usb_at), "second %d: left at x%u, %s", i, sim.real_m, tempo_info());
                if (before == 24 && sim.real_m == 33) { call(0); call(3); if (sim.real_m == m) back_up++; else stayed++; }
            }
            sim.usb_at = 0;
            SIM_ARM_HW.mask(); sim_wr(LCD_BASE, 0xA8000000u); SIM_ARM_HW.unmask(0);
            tempo_stop(); call(3); call(1); r = guard_end());
        CHECK(!b, "seed %u, x%u, second %d: %s; %s", seed, m, i, b, tempo_info());
        CHECK(r && sim.real_m <= 33 && sim_settled(), "seed %u: ends at x%u", seed, sim.real_m);
        CHECK(!fast_files, "seed %u: %u file calls made above 396", seed, fast_files);
        if (!drops) { quiet++; CHECK(sim.real_m == 33 && !tempo_raises() && !guard.notes.gave_up, "seed %u: nothing happened, but x%u, %s", seed, sim.real_m, tempo_info()); }
        to_288 += sim.real_m == 24;
    }
    printf("both: group %u: %u checks, %u failed; after a drop %u times back at Tempo's speed, %u times at 396; %u ended at 288; %u games without a drop\n", g, checks, failed, back_up, stayed, to_288, quiet);
    return failed != 0;
}
