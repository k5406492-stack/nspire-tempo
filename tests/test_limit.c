/* The limit search on the simulator. test_limit N runs group N. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../src/limit.h"
#include "../src/paint.h"

static unsigned checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; \
    printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static struct { char name[40], data[9000]; int len; } files[3];
static int calls, freeze_at, writable = 1, writes, bad_writes, after_wrong, cut, cut_at, cut_n;
static unsigned freezes_from, wrong_from;        /* this calculator: freezes, or makes mistakes, from here up */
static int wrong_call, rounds, learns_bad, os_bad, misreads, misread_left, quiet_rounds;
static jmp_buf frozen;
static void called(void)
{
    if ((freeze_at && ++calls == freeze_at) || (freezes_from && sim.real_m >= freezes_from)) longjmp(frozen, 1);
}
static int find(const char *n) { for (int i = 0; i < 3; i++) if (!strcmp(files[i].name, n)) return i; return -1; }
static int load(const char *name, char *buf, int size)
{
    const int i = find(name);
    if (i < 0) return -1;
    const int n = files[i].len < size ? files[i].len : size;
    memcpy(buf, files[i].data, (size_t)n);
    return n;
}
static int store(const char *name, const char *buf, int len)
{
    called();
    writes++;
    bad_writes += sim.real_m > M_RATED || after_wrong;
    if (!writable || (writable == 2 && !strcmp(name, LIMIT_STATE))) return 0;
    int i = find(name);
    for (int k = 0; i < 0; k++) if (!files[k].name[0]) i = k;
    snprintf(files[i].name, sizeof files[i].name, "%s", name);
    memcpy(files[i].data, buf, (size_t)len);
    files[i].len = len;
    if (cut && !--cut_at) { files[i].len = cut_n < len ? cut_n : len; longjmp(frozen, 1); }
    called();
    return 1;
}
static void put(const char *name, const char *text) { const int w = writable, f = freeze_at; const unsigned ff = freezes_from; const int c = cut, a_ = after_wrong;
    writable = 1, freeze_at = 0, freezes_from = 0, cut = 0, after_wrong = 0; store(name, text, (int)strlen(text)); writable = w, freeze_at = f, freezes_from = ff, cut = c, after_wrong = a_; }
static void show(const Limit *l) { (void)l; called(); }
static uint32_t seconds(void) { return (uint32_t)(sim.ns / 1000000000u); }
static int learn(Text *t) { text_add(t, "answers\n"); called(); CHECK(sim.real_m == M_RATED, "answers learnt at x%u", sim.real_m); return learns_bad; }
static int one_round(int i, Wrong *w)
{
    (void)i;
    called();
    sim.ns += 1000000000u;
    called();
    rounds++;
    if ((wrong_from && sim.real_m >= wrong_from && ++quiet_rounds > 3) || rounds == wrong_call) {
        after_wrong = 1;
        misread_left = misreads;
        *w = (Wrong){W_CODE, 2, 3, 4, 5};
        return 0;
    }
    return 1;
}
static void os_note_(void) { called(); }
static unsigned os_settle_(void) { return os_bad == 1 ? 3 : OS_BLOCKS - 5; }
static int os_same_(Wrong *w) { if (os_bad == 2 && sim.steps) { after_wrong = 1; *w = (Wrong){W_OS, 1, 2, 3, 4}; return 0; } return 1; }
/* reads that go wrong for a while after a mistake: the check of the OS's code then refuses */
static uint32_t rd(uint32_t a)
{
    const uint32_t v = SIM_ARM_HW.r.rd(a);
    if (a == OSCODE_START + 64 && misread_left > 0) return misread_left--, v ^ 1;
    return v;
}
static ClockHw CLOCK;
static LimitHw HW;
static Limit l;
static char log_[8000];

static void fresh(unsigned m)
{
    memset(files, 0, sizeof files);
    sim_reset(m);
    calls = freeze_at = writes = bad_writes = after_wrong = cut = rounds = wrong_call = learns_bad = os_bad = misreads = misread_left = quiet_rounds = 0;
    freezes_from = wrong_from = 0, writable = 1;
    CLOCK = SIM_ARM_HW, CLOCK.r.rd = rd;
    HW = (LimitHw){&CLOCK, load, store, show, seconds, learn, one_round, os_note_, os_settle_, os_same_, 0};
}
#define FROZE 100
static const char *said;
static int go(void)
{
    jmp_buf out;
    volatile int r = -1;
    said = 0;
    sim.out = &out;
    if (setjmp(frozen)) r = FROZE;
    else if (!setjmp(out)) r = limit_run(&l, &HW, log_, sizeof log_);
    sim.out = 0;
    said = sim.broke;
    return r;
}
static int run(unsigned m, unsigned s) { char t[60]; snprintf(t, sizeof t, "run %u %u\nend\n", m, s); put(LIMIT_SCRIPT, t); rounds = quiet_rounds = 0; sim.steps = 0; return go(); }
static int begin(void) { put(LIMIT_SCRIPT, "new\nend\n"); return go(); }
static void restart(unsigned m) { const unsigned f = freezes_from, w = wrong_from; sim_reset(m); calls = freeze_at = after_wrong = cut = misread_left = 0; freezes_from = f, wrong_from = w; }
static const char *text(const char *n) { const int i = find(n); if (i < 0) return "(none)"; files[i].data[files[i].len] = 0; return files[i].data; }

static void t_ladder(void)
{
    fresh(33);
    CHECK(go() == LIMIT_NOTHING && !sim.writes && !writes, "no script: nothing");
    for (unsigned m = 0; m < 70; m++) {
        fresh(33);
        const int r = run(m, 10);
        if (m == 33) CHECK(r == LIMIT_PASSED && !sim.steps && strstr(text(LIMIT_STATE), "passed 33\nfailed 0"), "rehearsal: %d %s", r, l.message);
        else if (m == 34) CHECK(r == LIMIT_PASSED && sim.highest_m == 34, "first: %d %s", r, l.message);
        else CHECK(r == LIMIT_REFUSED && !sim.writes, "x%u straight away: %d", m, r);
        CHECK(!said && !strcmp(text(LIMIT_SCRIPT), "used\n") && sim.real_m == 33 && !bad_writes, "x%u: %s", m, said);
        const unsigned w = sim.writes;
        CHECK(go() == LIMIT_NOTHING && sim.writes == w, "opened again: nothing");
    }
    for (unsigned from = 24; from <= 33; from += 3) {        /* up to the cap, found at any rated speed */
        fresh(from);
        for (unsigned m = 34; m <= 44; m++) {
            if (from != 33) restart(from);
            const int r = run(m, 5);
            CHECK(!said && !bad_writes && sim.real_m <= 33, "%s", said);
            CHECK(r == (m <= LIMIT_CAP ? LIMIT_PASSED : LIMIT_REFUSED), "x%u: %d %s", m, r, l.message);
            CHECK(sim.highest_m <= (m <= LIMIT_CAP ? m : LIMIT_CAP), "went to x%u for x%u", sim.highest_m, m);
            if (m <= LIMIT_CAP) CHECK(l.rounds >= 4 && l.done >= 5 && l.passed == m && !l.trying && sim_settled() && sim.real_m == 33, "x%u: %d rounds", m, l.rounds);
        }
        CHECK(run(35, 5) == LIMIT_PASSED && l.passed == LIMIT_CAP, "a lower one again keeps the record");
    }
    fresh(33); CHECK(run(34, 0) == LIMIT_REFUSED && run(34, 3601) == LIMIT_REFUSED && run(34, 99999) == LIMIT_REFUSED && !sim.writes, "times");
    static const char *const BAD[] = {"run 34 10", "run 34\nend\n", "run -1 10\nend\n", "", "x", "new", "run 34 10 end", "used\n"};
    for (unsigned i = 0; i < sizeof BAD / sizeof *BAD; i++) { fresh(33); put(LIMIT_SCRIPT, BAD[i]); const int r = go(); CHECK((r == LIMIT_NOTHING || r == LIMIT_REFUSED) && !sim.writes, "script %u: %d", i, r); }
}

/* whole searches, twice each, as the PC's tool drives them */
static void t_search(void)
{
    for (unsigned lim = 34; lim <= 43; lim++)
        for (int kind = 0; kind < 3; kind++) {
            fresh(33);
            unsigned found[2];
            for (int turn = 0; turn < 2; turn++) {
                begin();
                freezes_from = kind == 0 ? lim : kind == 2 ? lim + 1 : 0, wrong_from = kind ? lim : 0;
                misreads = kind == 2 ? 7 : 0;
                found[turn] = 33;
                for (unsigned m = 34; m <= LIMIT_CAP; m++) {
                    const int r = run(m, 20);
                    CHECK(!said && !bad_writes, "x%u: %s, %d writes too fast or after a mistake", m, said, bad_writes);
                    if (r == LIMIT_PASSED) { found[turn] = m; continue; }
                    CHECK(r == FROZE || (r == LIMIT_FAILED && l.hurt && !l.trapped && sim.real_m == 33), "x%u: %d %s", m, r, l.message);
                    CHECK(sim.highest_m == lim, "x%u", sim.highest_m);
                    restart(33);
                    const unsigned w = sim.writes;
                    CHECK(run(m, 20) == LIMIT_REFUSED && l.failed == lim && l.passed == lim - 1 && sim.writes == w, "again after failing: %s", l.message);
                    CHECK(run(m + 1, 20) == LIMIT_REFUSED && sim.writes == w, "the next one");
                    CHECK(m == 34 || run(m - 1, 20) == LIMIT_PASSED, "the one below, for the long run: %s", l.message);
                    break;
                }
            }
            const unsigned want = lim > LIMIT_CAP ? LIMIT_CAP : lim - 1;
            CHECK(found[0] == want && found[1] == want, "limit x%u kind %d: found %u, %u", lim, kind, found[0], found[1]);
        }
}

/* froze at every moment, and at every byte of every file: a speed tried and not finished has failed */
static void t_freeze(void)
{
    unsigned marked = 0, clean = 0;
    for (int at = 1; at < 300; at++) {
        fresh(33); begin();
        put(LIMIT_SCRIPT, "run 34 6\nend\n"); calls = 0, freeze_at = at;
        const int r = go(), tried = sim.steps > 0;
        const int done = r != FROZE, noted = strstr(text(LIMIT_STATE), "passed 34") != 0;
        restart(33);
        CHECK(tried || run(35, 5) == LIMIT_REFUSED, "x35 after freezing at %d", at);
        if (done) { CHECK(r == LIMIT_PASSED && at > 20, "%d moments only", at); break; }
        run(33, 1);
        CHECK(!tried || noted || (l.failed == 34 && l.passed == 33), "moment %d: x34 was tried and froze, but failed is %u", at, l.failed);
        l.failed ? marked++ : clean++;
        CHECK(!said && !bad_writes, "%s", said);
    }
    CHECK(marked > 8 && clean > 2, "%u %u", marked, clean);
    printf("  froze at %u moments: %u failed the speed, %u were before or after the danger\n", marked + clean, marked, clean);
    for (int w = 1; w <= 5; w++)
        for (int n = 0; n < 70; n++) {
            fresh(33); begin();
            put(LIMIT_SCRIPT, "run 34 3\nend\n"); cut = 1, cut_at = w, cut_n = n;
            const int r = go(), tried = sim.steps > 0;
            CHECK(r == FROZE, "write %d at %d: %d", w, n, r);
            const int whole = strstr(text(LIMIT_STATE), "\nend") != 0, noted = strstr(text(LIMIT_STATE), "passed 34\nfailed 0\nend") != 0;
            restart(33);
            const int again = run(34, 3);
            if (!whole) CHECK(again == LIMIT_REFUSED && !sim.writes && strstr(l.message, "damaged"), "%d %s", again, l.message);
            else CHECK(!tried || noted || again == LIMIT_REFUSED, "write %d at %d", w, n);
            CHECK(begin() == LIMIT_PASSED && run(34, 3) == LIMIT_PASSED, "a new search after it: %s", l.message);
        }
}

static void t_faults(void)
{
    /* a mistake in each round: 1 and 2 at 396 before, the test's own, and the look afterwards */
    for (int k = 1; k <= 14; k++) {
        fresh(33); put(LIMIT_SCRIPT, "run 34 8\nend\n"); wrong_call = k;
        after_wrong = 0;
        const int r = go();
        const int before = k <= 2;
        if (before) CHECK(r == LIMIT_REFUSED && !sim.steps, "round %d: %d", k, r);
        else if (k <= 11) CHECK(r == LIMIT_FAILED && l.hurt && !bad_writes && sim.real_m == 33 && strstr(text(LIMIT_STATE), "trying 34"), "round %d: %d %s", k, r, l.message);
        else CHECK(r == LIMIT_PASSED, "round %d: %d", k, r);
        CHECK(!said && l.trapped == (k == 11), "round %d: trapped %d", k, l.trapped);
    }
    fresh(33); learns_bad = 1; CHECK(run(34, 5) == LIMIT_REFUSED && !sim.steps && strstr(text(LIMIT_LOG), "agree"), "%s", l.message);
    fresh(33); os_bad = 1; CHECK(run(34, 5) == LIMIT_REFUSED && !sim.steps, "the OS's memory moves");
    fresh(33); os_bad = 2; CHECK(run(34, 5) == LIMIT_FAILED && l.trapped && !bad_writes && sim.real_m == 33, "the OS's memory damaged: %s", l.message);
    fresh(33); writable = 0; CHECK(run(34, 5) == LIMIT_REFUSED && !sim.writes, "nowhere to write");
    fresh(33); writable = 2; CHECK(run(34, 5) == LIMIT_REFUSED && !sim.steps && strstr(l.message, "notes"), "the marker can't be saved: %s", l.message);
    fresh(33); wrong_from = 34, misreads = 100000;           /* never home again: stay away from the OS */
    CHECK(run(34, 9) == LIMIT_FAILED && l.trapped && !bad_writes && !said, "%d %s %s", l.trapped, l.message, said);
    static const struct { int fault, step; } F[] = {{FAULT_NO_SLEEP, 0}, {FAULT_STEP_NEVER, 0}, {FAULT_IGNORED, 0}, {FAULT_INT_STUCK, 0}, {FAULT_STEP_LOST, 0}, {FAULT_EARLY, 0}};
    for (unsigned k = 0; k < sizeof F / sizeof *F; k++) {
        fresh(33); sim.fault = F[k].fault; const int r = run(34, 4);
        CHECK(!said && !bad_writes && sim.real_m == 33 && (k >= 4 ? r == LIMIT_PASSED : r == LIMIT_FAILED), "fault %u: %d x%u %s %s", k, r, sim.real_m, said, l.message);
        if (k < 4) { restart(33); CHECK(run(34, 4) == LIMIT_REFUSED, "failed next time"); }
    }
    for (int k = 0; k < 5; k++) {                            /* somewhere unfamiliar */
        fresh(k == 3 ? 36 : 33);
        if (k == 0) sim.other_code = 1;
        if (k == 1) sim.model = 0x101;
        if (k == 2) sim.pll = 0x29020303;
        if (k == 4) sim.t74 = 0x33;
        CHECK(run(34, 4) == LIMIT_REFUSED && !sim.steps && !said, "case %d: %s %s", k, l.message, said);
    }
}

/* by hand: what the keys do, each step as limit_step does it; the pictures in build/limit_*.ppm */
static int hand_m, hand_s, stop_at;
static int stop(void) { return stop_at && l.rounds >= stop_at; }
static int hand(int what)
{
    jmp_buf out;
    volatile int r = -1;
    said = 0, sim.out = &out, quiet_rounds = rounds = 0;
    if (setjmp(frozen)) r = FROZE;
    else if (!setjmp(out)) {
        if (what == 0) limit_open(&l, &HW, log_, sizeof log_), r = 0;
        else r = what == 1 ? limit_new(&l) : limit_step(&l, (unsigned)hand_m, (unsigned)hand_s);
    }
    sim.out = 0, said = sim.broke;
    return r;
}
static int step(unsigned m, unsigned s) { hand_m = (int)m, hand_s = (int)s; sim.steps = 0; return hand(2); }
static void keep(const char *name)
{
    static uint16_t p[PW * PH];
    char f[60];
    limit_draw(&l, p);
    snprintf(f, sizeof f, "build/limit_%s.ppm", name);
    FILE *o = fopen(f, "wb");
    fprintf(o, "P6\n%d %d\n255\n", PW, PH);
    for (int i = 0; i < PW * PH; i++) { const int c = p[i]; fputc((c >> 11) * 255 / 31, o), fputc((c >> 5 & 63) * 255 / 63, o), fputc((c & 31) * 255 / 31, o); }
    fclose(o);
}
static void t_hand(void)
{
    for (unsigned lim = 34; lim <= 43; lim++)                /* whole searches */
        for (int kind = 0; kind < 2; kind++) {
            fresh(24); HW.stop = stop; stop_at = 0;
            hand(0);
            CHECK(!sim.writes && !writes && !l.message[0] && limit_next(&l) == 34, "opened: %s", l.message);
            if (lim == 34 && !kind) keep("start");
            if (kind) wrong_from = lim; else freezes_from = lim;
            for (unsigned m; (m = limit_next(&l));) {
                CHECK(m <= LIMIT_ENOUGH && m <= lim, "x%u offered with the limit at x%u", m, lim);
                const int r = step(m, 20);
                CHECK(!said && !bad_writes, "x%u: %s", m, said);
                if (r == LIMIT_PASSED) { CHECK(m < lim && l.passed == m && sim.real_m == 33, "x%u", m); if (lim == 43 && m == 36 && kind) keep("some"); continue; }
                CHECK(m == lim && (r == FROZE || (r == LIMIT_FAILED && l.hurt && l.over && !limit_next(&l))), "x%u: %d", m, r);
                if (kind) { if (lim == 40) keep("mistake"); const unsigned w = sim.writes; CHECK(step(34, 5) == LIMIT_NOTHING && sim.writes == w, "after a mistake: nothing"); }
                restart(33); hand(0);
                CHECK(l.failed == lim && l.passed == lim - 1 && l.bad_news && strstr(l.message, "failed last time") && !limit_next(&l), "x%u at the next start: %s", m, l.message);
                if (lim == 40 && !kind) keep("failed");
                if (lim == 34 && !kind) keep("none");
            }
            const unsigned want = lim > LIMIT_ENOUGH ? LIMIT_ENOUGH : lim - 1;
            CHECK(l.passed == want && sim.highest_m <= LIMIT_ENOUGH, "limit x%u: x%u, went to x%u", lim, l.passed, sim.highest_m);
            const unsigned most = clock_fastest(l.passed);
            CHECK(most == (want < 35 ? 33 : want - 2) && most <= 38, "programs x%u", most);
            if (lim == 42 && kind) keep("done");
            if (most > 33) {
                CHECK(step(most, 1800) == LIMIT_PASSED && l.passed == want && l.done >= 1800, "the long test: %s", l.message);
                if (lim == 42 && kind) keep("long");
            }
            hand(1);
            CHECK(l.passed == 33 && !l.failed && limit_next(&l) == 34, "a new search");
        }
    for (int at = 1; at < 6; at++) {                         /* stopped by hand: as if it had never been tried */
        fresh(33); HW.stop = stop; stop_at = at; hand(0);
        CHECK(step(34, 30) == LIMIT_STOPPED && !said && !bad_writes && sim.real_m == 33 && l.passed == 33 && !l.failed && l.rounds == at, "%d %s", l.rounds, l.message);
        CHECK(strstr(text(LIMIT_STATE), "trying 0\npassed 33\nfailed 0\n"), "%s", text(LIMIT_STATE));
        if (at == 1) keep("stopped");
        hand(0); CHECK(!l.message[0] && limit_next(&l) == 34, "%s", l.message);
        stop_at = 0; CHECK(step(34, 5) == LIMIT_PASSED && step(35, 5) == LIMIT_PASSED, "%s", l.message);
        stop_at = at; CHECK(step(33, 30) == LIMIT_STOPPED && l.passed == 35, "stopped at 396");
    }
    stop_at = 0;
    fresh(33); put(LIMIT_STATE, "Tempo limit 1\ntrying 0\npassed 3"); hand(0);
    CHECK(l.damaged && l.bad_news && !limit_next(&l) && step(34, 5) == LIMIT_NOTHING && !sim.writes, "damaged notes: %s", l.message);
    keep("damaged");
    CHECK(hand(1) == LIMIT_PASSED && !l.damaged && limit_next(&l) == 34 && step(34, 5) == LIMIT_PASSED, "%s", l.message);
    fresh(33); put(LIMIT_STATE, "Tempo limit 1\ntrying 36\npassed 35\nfailed 0\nend\n"); writable = 0; hand(0);
    CHECK(l.over && !limit_next(&l) && step(34, 5) == LIMIT_NOTHING && !sim.writes, "nowhere to write: %s", l.message);
    keep("nowhere");
    fresh(33); sim.other_code = 1; hand(0);
    CHECK(step(34, 5) == LIMIT_REFUSED && !sim.writes && l.bad_news, "another OS: %s", l.message);
    keep("other_os");
    fresh(33); sim.fault = FAULT_STEP_NEVER; hand(0);
    CHECK(step(34, 5) == LIMIT_FAILED && l.over && !l.hurt && step(33, 5) == LIMIT_NOTHING, "a step that never ends: %s", l.message);
    keep("not_set");
}

int main(int argc, char **argv)
{
    static void (*const G[])(void) = {t_ladder, t_search, t_freeze, t_faults, t_hand};
    static const char *const N[] = {"limit: ladder", "limit: searches", "limit: freezes", "limit: faults", "limit: by hand"};
    FILE *f = fopen("build/switch_arm.bin", "rb");
    arm_bytes = f ? (uint32_t)fread(arm_code, 1, sizeof arm_code, f) : 0;
    if (!arm_bytes) { puts("FAILED: no build/switch_arm.bin"); return 1; }
    fclose(f);
    if (argc > 1 && !strcmp(argv[1], "groups")) { puts("5"); return 0; }
    for (int i = 0; i < 5; i++) {
        if (argc > 1 && atoi(argv[1]) != i) continue;
        const unsigned c0 = checks, f0 = failed;
        G[i]();
        printf("%s: %u checks, %u failed\n", N[i], checks - c0, failed - f0);
    }
    return failed != 0;
}
