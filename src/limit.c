#include "limit.h"
#include <stdio.h>
#include <string.h>

static int save_state(Limit *l)
{
    char buf[96];
    Text t = {buf, sizeof buf, 0};
    if (l->hurt)
        return 0;
    text_add(&t, "Tempo limit 1\ntrying %u\npassed %u\nfailed %u\nend\n", l->trying, l->passed, l->failed);
    return l->hw->store(LIMIT_STATE, buf, (int)t.len);
}

static int fine(unsigned m) { return m == 0 || (m > M_RATED && m <= LIMIT_CAP); }

/* 1: read, or there is none; 0: damaged */
static int load_state(Limit *l)
{
    char buf[96];
    unsigned t, p, f;
    int end = 0;
    const int n = l->hw->load(LIMIT_STATE, buf, sizeof buf - 1);
    l->passed = M_RATED;
    if (n < 0)
        return 1;
    buf[n] = 0;
    if (sscanf(buf, "Tempo limit 1\ntrying %3u\npassed %3u\nfailed %3u\nend%n", &t, &p, &f, &end) != 3 || !end ||
        !fine(t) || !fine(f) || p < M_RATED || p > LIMIT_CAP || (f && p >= f))
        return 0;
    l->trying = t, l->passed = p, l->failed = f;
    return 1;
}

static void save_log(Limit *l)
{
    if (!l->hurt)
        l->hw->store(LIMIT_LOG, l->log.buf, (int)l->log.len);
}

static int refuse(Limit *l, const char *why)
{
    snprintf(l->message, sizeof l->message, "Nothing was tried: %s.", why);
    text_add(&l->log, "%s\nend: refused\n", l->message);
    save_log(l);
    return LIMIT_REFUSED;
}

/* the first unfamiliar thing the clock's core saw */
static const char *why(const Limit *l, const char *otherwise)
{
    for (int i = 0; i < ODD_BITS; i++)
        if (l->c.odd & (1u << i))
            return ODD_TEXT[i];
    return otherwise;
}

static unsigned now_m(const Limit *l) { return PLL_M(l->hw->clock->r.rd(PMU_PLL)); }
static int at_rated(Limit *l)
{
    return now_m(l) == M_RATED && clock_near(l->c.khz = clock_measure_khz(&l->hw->clock->r), M_RATED);
}

/* Down again, however often it takes: at a speed that makes mistakes a check can fail by itself. */
static int back(Limit *l)
{
    for (int i = 0; i < 50; i++) {
        clock_restore(&l->c, l->hw->clock);
        if (at_rated(l))
            return 1;
    }
    return 0;
}

static void say_wrong(Limit *l, const char *when)
{
    const Wrong *w = &l->wrong;
    text_add(&l->log, "%s: WRONG %s, part %u, at %08X: %08X, should be %08X\n", when, WRONG_TEXT[w->kind], w->part,
             (unsigned)w->at, (unsigned)w->got, (unsigned)w->want);
}

static int work(Limit *l, int i)
{
    const uint32_t khz = i % 4 ? 0 : clock_measure_khz(&l->hw->clock->r);
    if (khz && !clock_near(khz, now_m(l)))
        return l->wrong = (Wrong){W_SPEED, 0, 0, khz, M_MHZ(now_m(l)) * 1000}, 0;
    return l->hw->round(i, &l->wrong) && (i % 4 || l->hw->os_same(&l->wrong));
}

static int test(Limit *l)
{
    const uint32_t t0 = l->hw->seconds();
    int right = 1;
    l->testing = 1;
    do {
        l->hw->show(l);
        right = work(l, l->rounds);
        l->rounds += right;
        l->done = l->hw->seconds() - t0;
        l->stopped = right && l->done < l->seconds && l->hw->stop && l->hw->stop();
    } while (right && l->done < l->seconds && !l->stopped);
    l->testing = 0;
    return right;
}

static int run(Limit *l)
{
    const ClockHw *const hw = l->hw->clock;
    const unsigned m = l->m;
    if (m < M_RATED || m > LIMIT_CAP || !l->seconds || l->seconds > LIMIT_SECONDS)
        return refuse(l, "only 396 to 492 MHz can be asked for, and an hour at most");
    if (l->failed && m >= l->failed)
        return refuse(l, "that speed or a lower one has failed");
    if (m > l->passed + 1)
        return refuse(l, "the speed below it hasn't passed yet");

    clock_init(&l->c, M_RATED);                  /* the right answers come from 396 */
    l->c.between = 1;
    ClockResult r = clock_set(&l->c, hw, M_RATED);
    if (r != CLOCK_OK || !at_rated(l)) {
        text_add(&l->log, "to 396: result %d, odd %03X, %u kHz\n", r, (unsigned)l->c.odd, (unsigned)l->c.khz);
        return refuse(l, why(l, "396 MHz couldn't be set first"));
    }
    if (l->hw->learn(&l->log) || !l->hw->round(0, &l->wrong))
        return refuse(l, "the test doesn't agree with itself at 396 MHz");
    if (m > M_RATED) {
        l->trying = m;
        text_add(&l->log, "marked %u MHz as being tried\n", M_MHZ(m));
        save_log(l);
        if (!save_state(l)) {
            l->trying = 0;
            save_state(l);
            return refuse(l, "the notes can't be saved");
        }
    }
    /* the OS's memory, after the last file and until the next: nothing should move in it */
    l->hw->os_note();
    int good = l->hw->round(1, &l->wrong);
    const unsigned still = l->hw->os_settle();
    text_add(&l->log, "%u of %u blocks of the OS's memory stand still\n", still, OS_BLOCKS);
    if (!good || still < OS_BLOCKS / 2) {
        l->trying = 0;
        save_state(l);
        return refuse(l, "the test isn't steady at 396 MHz");
    }

    clock_init(&l->c, (int)m);                   /* the cap: exactly what was asked for */
    l->c.between = 1;
    r = m > M_RATED ? clock_set(&l->c, hw, m) : CLOCK_OK;
    const uint32_t khz = m > M_RATED ? l->c.khz : clock_measure_khz(&hw->r), sw = l->c.sw;
    if (r == CLOCK_REFUSED_ODD || r == CLOCK_OS_CHANGED) {
        text_add(&l->log, "the change: result %d, odd %03X\n", r, (unsigned)l->c.odd);
        l->trying = 0;
        save_state(l);
        return refuse(l, why(l, "the calculator changed the speed itself"));
    }
    good = r == CLOCK_OK;
    const int counted = good && !(good = test(l));
    const int home = back(l);
    text_add(&l->log, "%u MHz: change result %d, flags %03X, measured %u kHz; %d rounds in %u of %u s\n", M_MHZ(m), r,
             (unsigned)sw, (unsigned)khz, l->rounds, l->done, l->seconds);
    if (counted)
        say_wrong(l, "in the test");
    l->hurt = counted;
    /* at 396 again: is everything still as it was? */
    if (home) {
        const Wrong first = l->wrong;
        if (!l->hw->round(2, &l->wrong) || !l->hw->os_same(&l->wrong)) {
            say_wrong(l, "back at 396");
            l->hurt = l->trapped = 1;
        }
        if (counted)
            l->wrong = first;
    } else
        l->hurt = l->trapped = 1;
    good &= !l->hurt;
    if (l->hurt) {
        const Wrong *w = &l->wrong;
        snprintf(l->message, sizeof l->message, "%u MHz FAILED after %u s: %s, part %u, at %08X, %08X not %08X. %s", M_MHZ(m), l->done,
                 home || counted ? WRONG_TEXT[w->kind] : "no way back to 396", w->part, (unsigned)w->at, (unsigned)w->got, (unsigned)w->want,
                 l->trapped ? "Press the reset button now." : "Back at 396 MHz. Please press reset, save nothing.");
        return LIMIT_FAILED;                     /* no file: the marker stays and says so */
    }
    l->trying = 0;
    if (m > M_RATED) {
        if (good && m > l->passed && !l->stopped)
            l->passed = m;
        if (!good)
            l->failed = m, l->passed = l->passed < m ? l->passed : m - 1;
    }
    snprintf(l->message, sizeof l->message, l->stopped ? "The test at %u MHz was stopped." : good ? "%u MHz passed." : "%u MHz couldn't be set.", M_MHZ(m));
    const int kept = save_state(l);
    text_add(&l->log, "back at 396: all as before%s\nend: %s\n", kept ? "" : "; THE NOTES COULDN'T BE SAVED", l->stopped ? "stopped" : good ? "passed" : "failed");
    save_log(l);
    return l->stopped ? LIMIT_STOPPED : good ? LIMIT_PASSED : LIMIT_FAILED;
}

/* The notes; a speed still in them from last time failed. 1: they can't be saved. */
static int open_notes(Limit *l)
{
    l->damaged = !load_state(l);
    if (l->trying) {
        text_add(&l->log, "last time %u MHz was being tried and never passed: it failed\n", M_MHZ(l->trying));
        if (!l->failed || l->trying < l->failed)
            l->failed = l->trying;
        if (l->passed >= l->failed)
            l->passed = l->failed - 1;
        l->trying = 0;
        return !save_state(l);
    }
    return 0;
}

/* ---- by hand ---- */
void limit_open(Limit *l, const LimitHw *hw, char *log, uint32_t size)
{
    memset(l, 0, sizeof *l);
    l->hw = hw;
    l->log = (Text){log, size, 0};
    text_add(&l->log, "Tempo limit, by hand\n");
    const int stuck = open_notes(l);
    text_add(&l->log, "so far: passed %u, failed %u MHz%s\n", M_MHZ(l->passed), M_MHZ(l->failed), l->damaged ? " (the notes are damaged)" : "");
    if (stuck)
        l->over = 1, snprintf(l->message, sizeof l->message, "The notes can't be saved in this folder.");
    else if (l->damaged)
        snprintf(l->message, sizeof l->message, "The notes are damaged. Press N for a new search.");
    else if (strstr(log, "last time"))
        snprintf(l->message, sizeof l->message, "%u MHz failed last time.", M_MHZ(l->failed));
    l->bad_news = l->message[0] != 0;
}

int limit_new(Limit *l)
{
    text_add(&l->log, "a new search; before it: passed %u, failed %u MHz\n", M_MHZ(l->passed), M_MHZ(l->failed));
    l->passed = M_RATED, l->failed = 0;
    if (!save_state(l))
        return l->bad_news = 1, refuse(l, "the notes can't be saved");
    l->damaged = l->bad_news = 0;
    snprintf(l->message, sizeof l->message, "A new search is ready.");
    text_add(&l->log, "end: new\n");
    save_log(l);
    return LIMIT_PASSED;
}

unsigned limit_next(const Limit *l)
{
    const unsigned m = l->passed + 1;
    return l->over || l->damaged || m > LIMIT_ENOUGH || (l->failed && m >= l->failed) ? 0 : m;
}

int limit_step(Limit *l, unsigned m, unsigned seconds)
{
    if (l->over || l->damaged)
        return LIMIT_NOTHING;
    l->m = m, l->seconds = seconds;
    l->done = 0, l->rounds = l->stopped = 0;
    memset(&l->wrong, 0, sizeof l->wrong);
    text_add(&l->log, "%u MHz for %u s\n", M_MHZ(m), seconds);
    const int r = run(l);
    l->over = r == LIMIT_FAILED;
    l->bad_news = r == LIMIT_FAILED || r == LIMIT_REFUSED;
    return r;
}

/* ---- by script ---- */

int limit_run(Limit *l, const LimitHw *hw, char *log, uint32_t size)
{
    static const char USED[] = "used\n";
    char script[64];
    memset(l, 0, sizeof *l);
    l->hw = hw;
    l->log = (Text){log, size, 0};
    const int n = hw->load(LIMIT_SCRIPT, script, sizeof script - 1);
    script[n > 0 ? n : 0] = 0;
    const int fresh = !strcmp(script, "new\nend\n");
    char same[64] = "";                          /* exactly as the PC writes it */
    if (sscanf(script, "run %3u %5u", &l->m, &l->seconds) == 2)
        snprintf(same, sizeof same, "run %u %u\nend\n", l->m, l->seconds);
    if (!fresh && (!same[0] || strcmp(script, same))) {
        snprintf(l->message, sizeof l->message, "This is run from the PC, with a script. Nothing was done.");
        return LIMIT_NOTHING;
    }
    text_add(&l->log, "Tempo limit: %.*s\n", (int)strcspn(script, "\n"), script);
    if (!hw->store(LIMIT_SCRIPT, USED, sizeof USED - 1))         /* once only */
        return refuse(l, "the script can't be marked as used");
    if (open_notes(l))
        return refuse(l, "the notes can't be saved");
    if (fresh)
        return limit_new(l);
    if (l->damaged)
        return refuse(l, "the notes are damaged");
    text_add(&l->log, "so far: passed %u, failed %u MHz\n", M_MHZ(l->passed), M_MHZ(l->failed));
    return run(l);
}
