#include "trial.h"

static const char *const RESULT[] = {"ok", "refused: something is unfamiliar", "refused: over the limit",
    "FAILED: the change didn't finish", "FAILED: the speed didn't follow",
    "the OS changed the speed meanwhile", "FAILED: an earlier step never finished"};

typedef struct {
    Clock c;
    const ClockHw *hw;
    const TrialHw *t;
    Text *out;
    int hurt;                            /* main memory changed: no more files */
    uint32_t seed, low, high;            /* kHz off target, lowest and highest, as 1000 + per mille */
} Trial;

static void say_result(Trial *x, const char *what, ClockResult r, uint32_t wrong)
{
    x->hurt |= wrong != 0;
    text_add(x->out, "  %s: %s; %u kHz, x%u, steps %u, flags %03X, memory words wrong %u\n", what, RESULT[r],
             (unsigned)x->c.khz, (unsigned)PLL_M(x->hw->r.rd(PMU_PLL)), (unsigned)(x->c.sw & SW_STEPS),
             (unsigned)(x->c.sw & SW_BAD), (unsigned)wrong);
    if (r == CLOCK_REFUSED_ODD)
        for (int i = 0; i < ODD_BITS; i++)
            if (x->c.odd & (1u << i))
                text_add(x->out, "    - %s\n", ODD_TEXT[i]);
}

/* m 0: back to the speed found. The pattern is written before and read after the change. */
static int change(Trial *x, unsigned m, const char *what, int quiet)
{
    x->t->fill(++x->seed);
    const ClockResult r = m ? clock_set(&x->c, x->hw, m) : clock_restore(&x->c, x->hw);
    const uint32_t wrong = x->t->wrong(x->seed);
    const unsigned aim = m ? m : x->c.found_m;
    const uint32_t off = x->c.khz / (aim * 12);          /* 1000: exactly on target */
    if (off < x->low) x->low = off;
    if (off > x->high) x->high = off;
    const int ok = r == CLOCK_OK && !wrong;
    if (!quiet || !ok)
        say_result(x, what, r, wrong);
    return ok;
}

static void say_notes(Trial *x)
{
    const SwitchNotes *n = &x->c.notes;
    text_add(x->out, "  so far: longest step %u us; commands given again %u; timer early %u times\n",
             (unsigned)(n->longest * 15625u / 512), (unsigned)n->lost, (unsigned)n->early);
    if (n->early)
        text_add(x->out, "    last early one: %u us after the command, step %u, timer value %08X, control %08X\n",
                 (unsigned)(n->early_at * 15625u / 512), (unsigned)n->early_step + 1, (unsigned)n->early_value, (unsigned)n->early_control);
    if (n->waited)
        text_add(x->out, "    last late step: waited %u us, raised %08X, flags %08X, control %08X\n",
                 (unsigned)(n->waited * 15625u / 512), (unsigned)n->raw, (unsigned)n->flags, (unsigned)n->control);
}

static void stage(Trial *x, int n, const char *what)
{
    if (n > 2)
        say_notes(x);
    text_add(x->out, "stage %d: %s\n", n, what);
    x->t->save(x->out);
}

/* From 396 down to 288 as well as from 288 up to 396: the same steps and memory timings either
 * way, whichever the calculator is at. 288 is only gone to once smaller changes were measured. */
static int stages(Trial *x, unsigned found)
{
    static const unsigned DOWN[] = {32, 31, M_USB}, UP[] = {25, 27, M_RATED};
    const unsigned *const go = found == M_USB ? UP : DOWN, far = go[2];
    const ClockHw *const hw = x->hw;
    char what[64];
    Text w;

    stage(x, 1, "is everything where a change needs it");
    x->c.odd = clock_place(hw);
    if (!x->c.odd && !clock_timer_works(hw))
        x->c.odd = ODD_TIMER;
    if (x->c.odd) {
        say_result(x, "looked", CLOCK_REFUSED_ODD, 0);
        return 1;
    }
    text_add(x->out, "  it is\n");

    stage(x, 2, "memory asleep and awake again, same speed, 10 times");
    for (int i = 0; i < 10; i++) {
        x->t->fill(++x->seed);
        const ClockResult r = clock_rehearse(&x->c, hw);
        const uint32_t wrong = x->t->wrong(x->seed);
        if (!i || i == 9 || r != CLOCK_OK || wrong)
            say_result(x, "slept", r, wrong);
        if (r != CLOCK_OK || wrong)
            return 2;
    }

    for (int s = 3; s <= 5; s++) {
        const unsigned m = go[s - 3];
        w = (Text){what, sizeof what, 0};
        text_add(&w, "%u to %u MHz and back", M_MHZ(found), M_MHZ(m));
        stage(x, s, what);
        if (!change(x, m, "there", 0))
            return s;
        text_add(x->out, "  memory: %u KB read in %u us\n", WALK_BYTES / 1024, (unsigned)memory_measure_us(&hw->r));
        if (!change(x, 0, "back", 0))
            return s;
    }

    w = (Text){what, sizeof what, 0};
    text_add(&w, "the last one %d times, %d changes", TRIAL_TRIPS, TRIAL_TRIPS * 2);
    stage(x, 6, what);
    x->low = 0xFFFFFFFFu, x->high = 0;
    for (int i = 0; i < TRIAL_TRIPS; i++)
        if (!change(x, far, "there", 1) || !change(x, 0, "back", 1)) {
            text_add(x->out, "  after %d round trips\n", i);
            return 6;
        }
    text_add(x->out, "  all ok; measured speeds from %u to %u thousandths of the target\n",
             (unsigned)x->low, (unsigned)x->high);

    w = (Text){what, sizeof what, 0};
    text_add(&w, "%d changes without measuring each", TRIAL_QUICK * 2);
    stage(x, 7, what);
    x->t->fill(++x->seed);
    for (int i = 0; i < TRIAL_QUICK * 2; i++) {
        const ClockResult r = clock_hop(&x->c, hw, i % 2 ? found : far);
        if (r != CLOCK_OK) {
            x->c.khz = clock_measure_khz(&hw->r);
            text_add(x->out, "  after %d changes\n", i);
            say_result(x, "quick", r, x->t->wrong(x->seed));
            return 7;
        }
    }
    x->c.khz = clock_measure_khz(&hw->r);
    const uint32_t bad = x->t->wrong(x->seed);
    say_result(x, "all made", clock_near(x->c.khz, found) ? CLOCK_OK : CLOCK_NOT_REACHED, bad);
    if (bad || !clock_near(x->c.khz, found))
        return 7;

    stage(x, 8, "holding the new speed");
    if (!change(x, far, "there", 0))
        return 8;
    unsigned again = 0;
    for (int i = 0; i < TRIAL_HOLD; i++) {
        x->t->fill(++x->seed);
        const uint32_t khz = clock_measure_khz(&hw->r), wrong = x->t->wrong(x->seed);
        const int moved = PLL_M(hw->r.rd(PMU_PLL)) != far;
        const ClockResult r = clock_keep(&x->c, hw);
        again += (unsigned)moved;
        if (r != CLOCK_OK || wrong || (!moved && !clock_near(khz, far))) {
            text_add(x->out, "  look %d: measured %u kHz\n", i, (unsigned)khz);
            say_result(x, "held", r, wrong);
            return 8;
        }
    }
    text_add(x->out, "  held; set again %u times\n", again);
    return change(x, 0, "back", 0) ? 0 : 8;
}

int trial_run(const ClockHw *hw, const TrialHw *t, Text *out)
{
    Trial x = {.hw = hw, .t = t, .out = out, .low = 0xFFFFFFFFu};
    clock_init(&x.c, M_RATED);
    if (hw->r.rd(MODEL_ID) != MODEL_CX2) {
        text_add(out, "not a CX II: nothing done\n");
        t->save(out);
        return 1;
    }
    const unsigned found = PLL_M(hw->r.rd(PMU_PLL));
    text_add(out, "found at %u MHz (x%u)\n", M_MHZ(found), found);
    if (found != M_USB && found != M_RATED) {
        text_add(out, "neither 288 nor 396: nothing done\n");
        t->save(out);
        return 1;
    }
    const int bad = stages(&x, found);
    if (bad)
        say_result(&x, "put back", clock_restore(&x.c, hw), 0);
    say_notes(&x);
    text_add(out, "speed at the end: x%u, measured %u kHz\n", (unsigned)PLL_M(hw->r.rd(PMU_PLL)),
             (unsigned)clock_measure_khz(&hw->r));
    text_add(out, "result: %s\nend: done\n", bad ? "NOT PASSED" : "passed");
    /* a file only at a rated speed and with sound memory: flash holds the user's files too */
    if (PLL_M(hw->r.rd(PMU_PLL)) <= M_RATED && !x.hurt)
        t->save(out);
    return bad;
}
