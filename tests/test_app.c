/* The app on the simulator: keys, freeze marker, history, picture. test_app N runs group N. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../src/app.h"
#include "../src/paint.h"

static unsigned checks, failed;
#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; \
    printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* a calculator that can freeze: at any call the app makes, or part-way through writing a file */
static struct { char name[40], data[4096]; int len; } files[6];
static int hurt_once, writes_left, cut = -1, calls, freeze_at, writable = 1, hurt_at, fills, shows, fast_writes;
static uint32_t seeded;
static jmp_buf frozen;
static void called(void) { if (freeze_at && ++calls == freeze_at) longjmp(frozen, 1); }

static int find(const char *name) { for (int i = 0; i < 6; i++) if (!strcmp(files[i].name, name)) return i; return -1; }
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
    if (!writable) return 0;
    int i = find(name);
    if (i < 0) for (i = 0; files[i].name[0]; i++) ;
    fast_writes += sim.real_m > M_RATED || (hurt_at && fills >= hurt_at);
    snprintf(files[i].name, sizeof files[i].name, "%s", name);
    files[i].len = len;
    memcpy(files[i].data, buf, (size_t)len);
    if (cut >= 0 && !writes_left--) {
        files[i].len = cut < len ? cut : len;
        longjmp(frozen, 1);
    }
    called();
    return 1;
}
static void fill(uint32_t s) { called(); seeded = s; fills++; }
static uint32_t wrong(uint32_t s) { called(); return s != seeded || (hurt_at && fills >= hurt_at) || (hurt_once && fills == hurt_once); }
static void show(const App *a) { static uint16_t p[PW * PH]; called(); shows++; app_draw(a, p); }
/* programs: made-up ones; running one goes up and down as the guard does */
static enum { RUN_WELL, RUN_DEAD, RUN_GAVE_UP, RUN_FAST_FILE, RUN_STUCK, RUN_MEMORY, RUN_SLOWER, RUN_UNSEEN, RUN_MOVED } how;
static uint64_t play_s = 1;
static int runs, known = 1, marked_right, present = 4;
static char ran_path[PATH_MAX_];
static const char *text(int i);
static int list(Program *p, int max)
{
    static const char *const P[] = {"/games/foxtrot.tns", "/games/my game 2.tns", "/games/terrane.tns", "/nm-test/a program whose name goes on and on and never fits on a line.tns"};
    called();
    for (int i = 0; i < present && i < max; i++) snprintf(p[i].path, sizeof p[i].path, "%s", P[i % 4]);
    return present < max ? present : max;
}
static int is_known(void) { return known; }
static int run(const char *path, Clock *c, unsigned m, GuardNotes *n)
{
    char want[30];
    runs++;
    snprintf(ran_path, sizeof ran_path, "%s", path);
    snprintf(want, sizeof want, "trying %u\n", m > 33 ? m : 0);
    const int st = find(STATE_FILE);
    marked_right = st < 0 ? m <= 33 : strstr(text(st), want) != 0;
    *n = (GuardNotes){0};
    if (how == RUN_DEAD) return 0xDEAD;
    sim.ns += play_s * 1000000000ull;
    if (m <= 33) { if (how == RUN_SLOWER) clock_set(c, &SIM_ARM_HW, 26); return 0; }
    if (how == RUN_UNSEEN) return 0;
    called();
    if (sim.real_m != 33 || clock_hop(c, &SIM_ARM_HW, m) != CLOCK_OK || sim.real_m != m) { marked_right = 0; return 0; }
    n->raised = 3, n->lowered = 3, n->calls = 100, n->fast = 900000, n->slow = 100000;
    if (how == RUN_MOVED) n->moved = 1;
    called();
    if (how == RUN_MEMORY) hurt_at = 1;
    if (how == RUN_STUCK) { sim.fault = FAULT_NO_SLEEP; return 0; }
    if (how == RUN_FAST_FILE) n->not_lowered = 2, n->gave_up = GAVE_SWITCH;
    if (how == RUN_GAVE_UP) n->gave_up = GAVE_OS_MOVED;
    clock_hop(c, &SIM_ARM_HW, 33);
    called();
    return 0;
}
/* work that takes as long as the speed says: a picture a loop, a copy partly waiting for memory */
static int jobs_at[2][JOBS], unplug_at;
static void job(Job j)
{
    called();
    jobs_at[sim.real_m == 33][j]++;
    SIM_ARM_HW.r.loop(j == JOB_DRAW ? 2000000 : 500000);
    if (j == JOB_COPY) sim.ns += 1000000;
    if (unplug_at && !--unplug_at) sim.real_m = 24, sim.pll = PLL_WITH_M(sim.pll, 24), sim.t74 = T74_USB;
}
static const AppHw HW = {&SIM_ARM_HW, fill, wrong, load, store, show, list, is_known, run, job};
static void start_program(App *a) { app_key(a, K_SET); if (a->summary_open) app_key(a, K_LEAVE); }

static void fresh(unsigned m)
{
    memset(files, 0, sizeof files);
    sim_reset(m);
    cut = -1, freeze_at = calls = hurt_at = fills = shows = fast_writes = runs = 0, writable = known = 1, how = RUN_WELL, present = 4, play_s = 1, unplug_at = 0;
    memset(jobs_at, 0, sizeof jobs_at);
}
/* what the simulator objected to, or 0; "frozen" if the made-up freeze came */
#define TRY(code) ({ jmp_buf out_; const char *r_ = 0; sim.out = &out_; \
    if (setjmp(frozen)) r_ = "frozen"; else if (!setjmp(out_)) { code; } sim.out = 0; r_ ? r_ : sim.broke; })
static App a;
static void restart(unsigned m) { sim_reset(m); freeze_at = calls = hurt_at = fills = 0, cut = -1; app_start(&a, &HW); }
static const char *text(int i) { files[i].data[files[i].len] = 0; return files[i].data; }

static void t_keys(void)
{
    fresh(24); app_start(&a, &HW);
    CHECK(a.now == 24 && a.chosen == 33 && !a.locked && !sim.writes && !files[0].name[0], "start only looks");
    app_key(&a, K_RIGHT); CHECK(a.chosen == 33, "not above 396");
    const char *b = TRY(app_key(&a, K_SET));
    CHECK(!b && a.now == 33 && sim.real_m == 33 && shows == 1 && a.lines == 1 && a.history[0].kind == H_OK &&
          a.history[0].from == 288 && a.history[0].to == 396 && !a.trying && !a.bad_news, "%s: %s", b, a.message);
    CHECK(strstr(text(find(STATE_FILE)), "trying 0\nblocked 0\nend\n"), "%s", text(find(STATE_FILE)));
    for (int i = 0; i < 20; i++) app_key(&a, K_LEFT);
    CHECK(a.chosen == 24, "not below 288");
    /* every speed from every speed, up and down, left as it is when Tempo is opened again */
    for (unsigned from = 24; from <= 33; from++)
        for (unsigned to = 24; to <= 33; to++) {
            fresh(from);
            b = TRY(app_start(&a, &HW); a.chosen = to; app_key(&a, K_SET); app_key(&a, K_LEAVE));
            CHECK(!b && !a.locked && a.now == to && sim.real_m == to && a.leave && sim_settled() && a.lines == (from != to), "x%u to x%u: %s %s", from, to, b, a.message);
            CHECK(sim.highest_m <= (from > to ? from : to), "went higher");
        }
    fresh(33); app_start(&a, &HW);
    app_key(&a, K_HISTORY); CHECK(a.history_open, "opens");
    app_key(&a, K_LEAVE); CHECK(!a.history_open && !a.leave, "Esc closes the history first");
    app_key(&a, K_HISTORY); app_key(&a, K_SET); CHECK(!a.history_open && !sim.writes, "Enter there changes nothing");
    app_key(&a, K_SET); CHECK(!sim.writes && strstr(a.message, "already"), "%s", a.message);
}

/* the calculator freezes at every moment of a change up, and at every byte of every file written */
static void t_freeze(void)
{
    unsigned marked = 0, clean = 0;
    const char *b;
    for (int at = 1; at < 200; at++) {
        fresh(24); app_start(&a, &HW);
        freeze_at = at;
        b = TRY(app_key(&a, K_SET));
        const int done = !b, tried = sim.writes > 0, moment = a.trying != 0;
        CHECK(done || !strcmp(b, "frozen"), "%s", b);
        restart(24);
        if (done) { CHECK(!a.blocked && a.lines == 1, "after a clean one"); CHECK(at > 15, "only %d moments", at); break; }
        CHECK(!tried || !moment || a.blocked == 33, "moment %d: tried 396, froze, and it isn't blocked", at);
        CHECK(!a.locked && !a.trying, "moment %d", at);
        if (a.blocked) {
            marked++;
            CHECK(a.blocked == 33 && a.bad_news && strstr(a.message, "396") && a.history[a.lines - 1].kind == H_FROZE && a.chosen == 24, "moment %d: %s", at, a.message);
            app_key(&a, K_RIGHT); while (a.chosen < 33) app_key(&a, K_RIGHT);
            app_key(&a, K_SET); CHECK(!sim.writes && a.now == 24 && strstr(a.message, "Del"), "blocked is blocked: %s", a.message);
            restart(24); CHECK(a.blocked == 33 && !a.message[0], "blocked the time after too, without the news");
            a.chosen = 32; b = TRY(app_key(&a, K_SET)); CHECK(!b && a.now == 32 && a.blocked == 33, "below it is allowed: %s", a.message);
            app_key(&a, K_ALLOW); CHECK(!a.blocked, "allowed again");
            restart(32); CHECK(!a.blocked && a.history[a.lines - 1].kind == H_ALLOWED, "and stays so");
            a.chosen = 33; b = TRY(app_key(&a, K_SET)); CHECK(!b && a.now == 33, "%s", a.message);
        } else
            clean++;
    }
    CHECK(marked > 10 && clean >= 1, "%u marked, %u clean", marked, clean);
    printf("  froze at %u moments: %u blocked the speed, %u were before or after the danger\n", marked + clean, marked, clean);
    for (int w = 0; w < 3; w++)
        for (int n = 0; n < 160; n++) {
            fresh(24); app_start(&a, &HW);
            app_key(&a, K_LEFT);             /* 384 first, so that a file with other contents is there */
            app_key(&a, K_SET); app_key(&a, K_RIGHT);
            writes_left = w, cut = n;
            b = TRY(app_key(&a, K_SET));
            CHECK(b && !strcmp(b, "frozen"), "cut");
            const int state = find(STATE_FILE), whole = strstr(text(state), "\nend") != 0;
            restart(32);
            CHECK(!a.locked && !a.trying, "write %d cut at %d", w, n);
            if (w == 0) CHECK(a.blocked == (whole ? 33 : 25), "marker cut at %d: blocked %u", n, a.blocked);
            if (w == 1) CHECK(a.blocked == (whole ? 0 : 25), "clearing cut at %d: blocked %u", n, a.blocked);
            if (w == 2) CHECK(!a.blocked && a.lines <= 2, "history cut at %d", n);
        }
}

static void t_faults(void)
{
    static const struct { int fault, step; unsigned left; int locked; } F[] = {
        {FAULT_NO_SLEEP, 0, 24, 0}, {FAULT_STEP_NEVER, 3, 27, 1}, {FAULT_IGNORED, 0, 24, 1}, {FAULT_INT_STUCK, 0, 24, 1}};
    const char *b;
    for (unsigned k = 0; k < sizeof F / sizeof *F; k++) {
        fresh(24); app_start(&a, &HW);
        sim.fault = F[k].fault, sim.fault_step = F[k].step;
        b = TRY(app_key(&a, K_SET));
        CHECK(!b && sim.real_m == F[k].left && a.locked == F[k].locked && a.bad_news && a.blocked == 33 && a.history[0].kind == H_FAILED, "fault %u: %s x%u %s", k, b, sim.real_m, a.message);
        const unsigned w = sim.writes;
        app_key(&a, K_SET); CHECK(sim.writes == w, "pressed again: nothing");
        restart(24); CHECK(a.blocked == 33, "blocked next time");
    }
    /* memory changes: at the change, or in the test. No file afterwards; the marker blocks it next time */
    for (int h = 1; h <= 1 + APP_TESTS; h++) {
        fresh(24); app_start(&a, &HW); hurt_at = h;
        b = TRY(app_key(&a, K_SET));
        CHECK(!b && a.locked && a.hurt && sim.real_m == 24 && !fast_writes && strstr(a.message, "damaged"), "%s, %d written: %s", b, fast_writes, a.message);
        app_key(&a, K_ALLOW); app_key(&a, K_HISTORY); app_draw(&a, (uint16_t[PW * PH]){0});
        CHECK(!fast_writes && a.blocked == 33, "nothing more is written");
        restart(24); CHECK(a.blocked == 33 && a.history[a.lines - 1].kind == H_FROZE, "%s", a.message);
    }
    /* memory wrong once, right after the change, and never again */
    fresh(24); app_start(&a, &HW); hurt_once = 1;
    b = TRY(app_key(&a, K_SET)); hurt_once = 0;
    CHECK(!b && a.locked && a.hurt && sim.real_m == 24, "%s: %s", b, a.message);
    /* nowhere to write: no raise, but going down is all right */
    fresh(24); app_start(&a, &HW); writable = 0;
    app_key(&a, K_SET); CHECK(!sim.writes && a.now == 24 && strstr(a.message, "can't save"), "%s", a.message);
    fresh(33); app_start(&a, &HW); writable = 0; a.chosen = 30;
    b = TRY(app_key(&a, K_SET)); CHECK(!b && a.now == 30 && !a.bad_news, "%s", a.message);
    /* somewhere unfamiliar: the speed is shown, nothing is written */
    for (int k = 0; k < 6; k++) {
        fresh(k == 3 ? 36 : 33);
        if (k == 0) sim.other_code = 1;
        if (k == 1) sim.model = 0x101;
        if (k == 2) sim.pll = 0x29020303;
        if (k == 4) sim.lcd = 0x13000000u;
        if (k == 5) sim.t74 = 0x33;
        b = TRY(app_start(&a, &HW); app_key(&a, K_LEFT); app_key(&a, K_SET));
        CHECK(!b && !sim.writes && a.now == PLL_M(sim.pll) && a.message[0] && a.bad_news, "case %d: %s %s", k, b, a.message);
    }
}

static void t_files(void)
{
    static const char *const BAD[] = {"", "x", "Tempo state 1\ntrying 0\nblocked 0\n", "Tempo state 1\ntrying 99\nblocked 0\nend\n",
        "Tempo state 1\ntrying 0\nblocked 24\nend\n", "Tempo state 1\ntrying -1\nblocked 0\nend\n", "Tempo state 2\ntrying 0\nblocked 0\nend\n"};
    for (unsigned i = 0; i < sizeof BAD / sizeof *BAD; i++) {
        fresh(24); store(STATE_FILE, BAD[i], (int)strlen(BAD[i])); app_start(&a, &HW);
        CHECK(a.blocked == 25 && a.bad_news && a.chosen == 24, "state %u", i);
        app_key(&a, K_ALLOW); CHECK(!a.blocked, "can be allowed");
    }
    /* every kind of rubbish in the history */
    srand(1);
    for (int i = 0; i < 3000; i++) {
        char r[4000];
        fresh(33);
        const int n = rand() % (int)sizeof r;
        for (int k = 0; k < n; k++) r[k] = (char)(rand() % 4 ? "0123456789 \nok"[rand() % 14] : rand());
        store(HISTORY_FILE, r, n); store(STATE_FILE, r, n % 70); app_start(&a, &HW);
        CHECK(a.lines <= HISTORY_KEPT, "lines");
        a.history_open = 1; app_draw(&a, (uint16_t[PW * PH]){0});
    }
    /* long use: the newest lines are kept, numbers go on */
    fresh(24); app_start(&a, &HW);
    for (int i = 0; i < 60; i++) { a.chosen = i % 2 ? 24 : 33; app_key(&a, K_SET); }
    restart(24);
    CHECK(a.lines == HISTORY_KEPT && a.history[HISTORY_KEPT - 1].number == 60 && a.history[0].number == 21, "%d lines, last %u", a.lines, a.history[a.lines - 1].number);
    CHECK(a.history[HISTORY_KEPT - 1].kind == H_OK && a.history[HISTORY_KEPT - 1].khz > 280000, "read back");
}

#define LIMIT(p, f) ({ char b_[80]; store(LIMIT_FILE, b_, snprintf(b_, sizeof b_, "Tempo limit 1\ntrying 0\npassed %d\nfailed %d\nend\n", p, f)); })
static void ready(unsigned m) { fresh(m); LIMIT(40, 41); app_start(&a, &HW); app_key(&a, K_PROGRAMS); app_key(&a, K_DOWN); app_key(&a, K_DOWN); }
static void to(unsigned m) { while (a.programs[a.at].m < m) app_key(&a, K_RIGHT); while (a.programs[a.at].m > m) app_key(&a, K_LEFT); }

static void t_programs(void)
{
    const char *b;
    /* how fast programs may go */
    static const struct { int p, f; unsigned fastest; } L[] = {{40, 41, 38}, {42, 0, 38}, {39, 40, 37}, {36, 37, 34}, {35, 36, 33}, {34, 35, 33}, {33, 34, 33}, {33, 0, 33}, {40, 40, 33}, {60, 61, 33}, {0, 0, 33}};
    for (unsigned i = 0; i < sizeof L / sizeof *L; i++) { fresh(33); LIMIT(L[i].p, L[i].f); app_start(&a, &HW); CHECK(a.fastest == L[i].fastest, "passed %d, failed %d: up to x%u", L[i].p, L[i].f, a.fastest); }
    fresh(33); app_start(&a, &HW); CHECK(a.fastest == 33, "no limit found: 396");
    store(LIMIT_FILE, "Tempo limit 1\ntrying 0\npassed 40\nfailed 41\n", 43); app_start(&a, &HW); CHECK(a.fastest == 33, "a cut limit file");
    ready(33); app_key(&a, K_LEAVE); for (int i = 0; i < 20; i++) app_key(&a, K_RIGHT);
    CHECK(a.chosen == 33 && !a.leave && !a.programs_open, "the slider stays at 396 at most");
    /* choosing, and keeping what was chosen */
    ready(33); CHECK(a.programs_open && a.count == 4 && a.at == 2, "open"); app_key(&a, K_DOWN); app_key(&a, K_DOWN); CHECK(a.at == 3, "the last");
    app_key(&a, K_UP); to(24); app_key(&a, K_LEFT); CHECK(a.programs[2].m == 24, "not below 288"); for (int i = 0; i < 30; i++) app_key(&a, K_RIGHT); CHECK(a.programs[2].m == 38, "not above 456");
    app_key(&a, K_UP); to(30); app_key(&a, K_LEAVE); CHECK(!a.programs_open && !a.leave && !sim.writes, "Esc goes back");
    restart(33); CHECK(!a.listed, "not looked for until asked"); app_key(&a, K_PROGRAMS); CHECK(a.programs[2].m == 38 && a.programs[1].m == 30 && a.programs[0].m == 33 && a.programs[3].m == 33, "remembered: %s", text(find(PROGRAMS_FILE)));
    LIMIT(37, 38); restart(33); app_key(&a, K_PROGRAMS); CHECK(a.programs[2].m == 33 && a.programs[1].m == 30, "too fast for a lower limit: 396");
    /* every speed, from every speed found */
    for (unsigned from = 24; from <= 33; from += 3)
        for (unsigned m = 24; m <= 38; m++) {
            ready(from); to(m);
            b = TRY(app_key(&a, K_SET));
            CHECK(!b && runs == 1 && !strcmp(ran_path, "/games/terrane.tns") && marked_right && sim.real_m == 33 && a.now == 33 && !a.locked && !a.bad_news && !fast_writes && sim_settled() && !a.blocked,
                  "x%u from x%u: %s, %s", m, from, b, a.message);
            CHECK(a.history[a.lines - 1].kind == (m < 33 ? H_OK : H_RAN) || a.history[a.lines - 1].kind == H_RAN, "history");
            CHECK(m == 33 || (find(PROGRAMS_FILE) >= 0 && strstr(text(find(PROGRAMS_FILE)), "terrane")), "its speed is saved before it starts");
            CHECK(sim.highest_m == (m > 33 ? m : 33), "highest x%u", sim.highest_m);
            restart(33); CHECK(!a.blocked && !a.trying, "no marker left");
        }
    /* many times over */
    ready(33); to(38); for (int i = 0; i < 25; i++) { b = TRY(start_program(&a)); CHECK(!b && sim.real_m == 33 && !a.bad_news, "time %d", i); } CHECK(runs == 25, "%d", runs);
    /* what can go wrong */
    static const struct { int how; int locked; const char *says; unsigned blocked_next; } W[] = {
        {RUN_DEAD, 0, "couldn't be started", 0}, {RUN_GAVE_UP, 0, "didn't stay at 456", 0}, {RUN_FAST_FILE, 0, "check its files", 0},
        {RUN_MOVED, 0, "didn't stay at 456 MHz: it or", 0}, {RUN_STUCK, 1, "stuck at 456", 38}, {RUN_MEMORY, 1, "Memory changed", 38}, {RUN_UNSEEN, 0, "wasn't seen", 0}};
    for (unsigned i = 0; i < sizeof W / sizeof *W; i++) {
        ready(33); to(38); how = (__typeof__(how))W[i].how;
        b = TRY(app_key(&a, K_SET));
        CHECK(!b && a.bad_news && a.locked == W[i].locked && strstr(a.message, W[i].says) && !fast_writes, "%u: %s, %s", i, b, a.message);
        app_key(&a, K_ALLOW); app_key(&a, K_SET); app_key(&a, K_LEAVE); CHECK(!fast_writes && (runs == 1 || !W[i].locked), "%u: afterwards", i);
        how = RUN_WELL; restart(33); CHECK(a.blocked == W[i].blocked_next, "%u: next time x%u is blocked", i, a.blocked);
    }
    ready(33); how = RUN_SLOWER; b = TRY(app_key(&a, K_SET)); CHECK(!b && sim.real_m == 33 && a.now == 33, "a program that slows the calculator: %s", a.message);
    ready(33); known = 0; to(38); app_key(&a, K_SET); CHECK(!runs && a.bad_news && strstr(a.message, "Ndless"), "%s", a.message);
    ready(33); to(38); writable = 0; app_key(&a, K_SET); CHECK(!runs && !sim.writes && a.bad_news, "%s", a.message);
    app_key(&a, K_LEAVE); CHECK(a.programs_open && a.bad_news, "says that it can't save"); app_key(&a, K_LEAVE); CHECK(!a.programs_open, "and can be left");
    ready(33); to(38); sim.fault = FAULT_NO_SLEEP; b = TRY(app_key(&a, K_SET)); CHECK(!b && !runs && a.blocked == 38 && a.bad_news && sim.real_m == 33, "%s", a.message);
    sim.fault = 0; app_key(&a, K_SET); CHECK(!runs && strstr(a.message, "Del"), "%s", a.message);
    to(37); b = TRY(start_program(&a)); CHECK(!b && runs == 1, "below it goes: %s", a.message);
    app_key(&a, K_ALLOW); CHECK(!a.blocked && a.programs_open && strstr(a.message, "456"), "%s", a.message);
    ready(33); hurt_at = 1; to(38); b = TRY(app_key(&a, K_SET)); CHECK(!b && !runs && a.locked && !fast_writes && sim.real_m == 33, "memory wrong in the test before: %s", a.message);
    fresh(33); present = 0; app_start(&a, &HW); app_key(&a, K_PROGRAMS); app_key(&a, K_SET); app_key(&a, K_RIGHT); app_key(&a, K_DOWN); CHECK(!runs && !a.unsaved, "no programs");
    fresh(33); present = 200; app_start(&a, &HW); app_key(&a, K_PROGRAMS); for (int i = 0; i < 300; i++) app_key(&a, K_DOWN); CHECK(a.at == PROGRAMS_MAX - 1, "too many"); app_draw(&a, (uint16_t[PW * PH]){0});
    /* it freezes at every moment, from the choice to the end of the program */
    unsigned marked = 0, clean = 0;
    for (int at = 1; at < 200; at++) {
        ready(33); to(38); calls = 0, freeze_at = at;
        b = TRY(app_key(&a, K_SET));
        const int was_fast = sim.highest_m > 33, over = runs && sim.real_m == 33;
        CHECK(!fast_writes, "moment %d", at);
        restart(33);
        if (!b) { CHECK(!a.blocked && at > 20, "%d moments", at); break; }
        CHECK(!strcmp(b, "frozen"), "%s", b);
        CHECK(!was_fast || over || a.blocked == 38, "moment %d: was fast, froze, isn't blocked", at);
        CHECK(!a.blocked || a.blocked == 38, "moment %d: x%u", at, a.blocked);
        if (a.blocked) marked++; else clean++;
    }
    CHECK(marked > 10, "%u", marked);
    printf("  froze at %u moments around a program: %u blocked its speed, %u were before or after the danger\n", marked + clean, marked, clean);
    /* rubbish in the programs' file */
    srand(2);
    for (int i = 0; i < 1500; i++) {
        char d[900];
        const int n = rand() % (int)sizeof d;
        for (int k = 0; k < n; k++) d[k] = rand() % 6 ? "38 /games/terrane.tns\n24"[rand() % 24] : (char)rand();
        fresh(33); LIMIT(40, 41); store(PROGRAMS_FILE, d, n); app_start(&a, &HW); app_key(&a, K_PROGRAMS);
        for (int k = 0; k < a.count; k++) CHECK(a.programs[k].m >= 24 && a.programs[k].m <= 38, "x%u", a.programs[k].m);
        app_draw(&a, (uint16_t[PW * PH]){0});
    }
}

/* how a program went */
static void t_summary(void)
{
    const char *b;
    static const struct { unsigned m; int how; uint64_t s; int percent; unsigned downs, end; } S[] = {
        {38, RUN_WELL, 754, 90, 2, 33}, {33, RUN_WELL, 5, -1, 0, 33}, {28, RUN_WELL, 4000, -1, 0, 28}, {33, RUN_SLOWER, 9, -1, 0, 26},
        {38, RUN_MOVED, 60, -1, 2, 33}, {38, RUN_UNSEEN, 60, -1, 0, 33}, {38, RUN_GAVE_UP, 60, 90, 2, 33}};
    for (unsigned i = 0; i < sizeof S / sizeof *S; i++) {
        ready(33); to(S[i].m); how = (__typeof__(how))S[i].how, play_s = S[i].s;
        b = TRY(app_key(&a, K_SET));
        CHECK(!b && a.summary_open && a.sum.m == S[i].m && a.sum.seconds >= S[i].s && a.sum.seconds <= S[i].s + 1 && a.sum.percent == S[i].percent && a.sum.downs == S[i].downs && a.sum.end_m == S[i].end,
              "%u: %s, %u s, %d%%, %u downs, end x%u: %s", i, b, a.sum.seconds, a.sum.percent, a.sum.downs, a.sum.end_m, a.message);
        app_draw(&a, (uint16_t[PW * PH]){0});
        app_key(&a, K_NONE); CHECK(a.summary_open, "stays");
        const int bad = a.bad_news;
        app_key(&a, i % 2 ? K_SET : K_LEAVE);
        CHECK(!a.summary_open && a.programs_open && !a.leave && runs == 1 && (a.message[0] != 0) == bad, "%u: back to the list, nothing started: %s", i, a.message);
    }
    ready(33); how = RUN_DEAD; app_key(&a, K_SET); CHECK(!a.summary_open, "none for a program that didn't start");
    ready(33); to(38); how = RUN_MEMORY; b = TRY(app_key(&a, K_SET)); CHECK(!b && !a.summary_open && a.locked, "none when memory changed");
}

static void t_compare(void)
{
    const char *b;
    for (unsigned was = 24; was <= 33; was++) {
        fresh(was); app_start(&a, &HW);
        b = TRY(app_key(&a, K_COMPARE));
        CHECK(!b && a.compare_open && !a.bad_news && sim.real_m == was && a.now == was && !a.trying && !a.blocked && sim_settled() && !fast_writes, "from x%u: %s, x%u: %s", was, b, sim.real_m, a.message);
        CHECK(jobs_at[0][0] && jobs_at[1][0] && jobs_at[0][1] && jobs_at[1][1] && sim.highest_m == 33, "both done at both");
        const double draw = (double)a.compared.full[0] / a.compared.slow[0], copy = (double)a.compared.full[1] / a.compared.slow[1];
        CHECK(draw > 1.36 && draw < 1.39 && copy > 1.1 && copy < draw - 0.02, "drawing %.3f, copying %.3f", draw, copy);
        CHECK(a.lines == (was == 24 || was == 33 ? 2 : 3), "%d changes from x%u", a.lines, was);
        app_draw(&a, (uint16_t[PW * PH]){0});
        const unsigned w = sim.writes;
        app_key(&a, K_NONE); CHECK(a.compare_open, "stays");
        app_key(&a, K_LEAVE); CHECK(!a.compare_open && !a.leave && !a.message[0] && sim.writes == w, "Esc goes back");
        restart(was); CHECK(!a.blocked && !a.message[0], "no marker left");
    }
    fresh(24); app_start(&a, &HW); app_key(&a, K_COMPARE); const int n = a.lines; b = TRY(app_key(&a, K_SET)); CHECK(!b && a.compare_open && a.lines == n + 2, "again");
    app_key(&a, K_RIGHT); CHECK(!a.compare_open && a.chosen == 33, "any other key goes back");
    /* not from elsewhere, not when nothing may be changed */
    fresh(33); app_start(&a, &HW); app_key(&a, K_PROGRAMS); app_key(&a, K_COMPARE); CHECK(!a.compare_open && !sim.writes && a.programs_open, "not in the programs");
    fresh(33); app_start(&a, &HW); app_key(&a, K_HISTORY); app_key(&a, K_COMPARE); CHECK(!a.compare_open && !sim.writes, "not in the history");
    fresh(33); sim.other_code = 1; app_start(&a, &HW); app_key(&a, K_COMPARE); CHECK(!a.compare_open && !sim.writes, "not when locked");
    fresh(33); app_start(&a, &HW); a.blocked = 33; app_key(&a, K_COMPARE); CHECK(!a.compare_open && !sim.writes && a.bad_news && strstr(a.message, "Del"), "%s", a.message);
    fresh(33); app_start(&a, &HW); writable = 0; app_key(&a, K_COMPARE); CHECK(!a.compare_open && !sim.writes && a.bad_news && sim.real_m == 33, "can't save, so it doesn't go down either: %s", a.message);
    /* the cable goes in in the middle */
    int told = 0;
    for (int at = 1; at < 80; at++) {
        fresh(33); app_start(&a, &HW); unplug_at = at;
        b = TRY(app_key(&a, K_COMPARE));
        CHECK(!b && !a.blocked && !a.locked, "%d: %s %s", at, b, a.message);
        CHECK(a.compare_open || a.bad_news, "%d: neither a result nor a word", at);
        if (!a.compare_open) told++;
        else CHECK(a.compared.full[0] > a.compared.slow[0] * 1.3, "%d: %u and %u", at, a.compared.slow[0], a.compared.full[0]);
    }
    CHECK(told > 10, "%d", told);
    /* a fault on the way up, and a freeze at every moment */
    fresh(24); app_start(&a, &HW); sim.fault = FAULT_NO_SLEEP; b = TRY(app_key(&a, K_COMPARE)); CHECK(!b && !a.compare_open && a.bad_news && a.blocked == 33 && sim.real_m == 24, "%s", a.message);
    fresh(24); app_start(&a, &HW); hurt_at = 1; b = TRY(app_key(&a, K_COMPARE)); CHECK(!b && !a.compare_open && a.locked && !fast_writes, "%s", a.message);
    unsigned marked = 0;
    for (int at = 1; at < 400; at++) {
        fresh(24); app_start(&a, &HW); calls = 0, freeze_at = at;
        b = TRY(app_key(&a, K_COMPARE));
        const int tried = sim.writes > 0, trying = a.trying != 0;
        restart(24);
        if (!b) { CHECK(!a.blocked && at > 60, "%d moments", at); break; }
        CHECK(!strcmp(b, "frozen") && (!tried || !trying || a.blocked == 33), "moment %d: %s, blocked x%u", at, b, a.blocked);
        marked += a.blocked != 0;
    }
    CHECK(marked > 10 && marked < 40, "%u", marked);
}

/* tempo_396 */
static void t_fix(void)
{
    const char *b;
    for (unsigned was = 24; was <= 33; was++) {
        fresh(was); app_start(&a, &HW);
        int good = 0;
        b = TRY(good = app_fix(&a));
        CHECK(!b && good && !a.bad_news && sim.real_m == 33 && a.now == 33 && !a.trying && sim_settled() && a.lines == (was != 33) && strstr(a.message, was == 33 ? "already" : "Now at 396"), "from x%u: %s %s", was, b, a.message);
        app_draw_fix(&a, (uint16_t[PW * PH]){0});
        restart(33); CHECK(!a.blocked && !a.message[0], "no marker left");
    }
    fresh(24); store(STATE_FILE, "Tempo state 1\ntrying 0\nblocked 33\nend\n", 39); app_start(&a, &HW);
    CHECK(!app_fix(&a) && !sim.writes && a.bad_news && strstr(a.message, "Open tempo"), "%s", a.message);
    fresh(24); store(STATE_FILE, "Tempo state 1\ntrying 38\nblocked 0\nend\n", 39); app_start(&a, &HW);
    b = TRY(CHECK(app_fix(&a) && a.blocked == 38 && sim.real_m == 33, "456 stopped it, 396 is still all right: %s", a.message)); CHECK(!b, "%s", b);
    fresh(24); sim.other_code = 1; app_start(&a, &HW); CHECK(!app_fix(&a) && !sim.writes && a.bad_news && a.message[0], "%s", a.message);
    fresh(24); app_start(&a, &HW); writable = 0; CHECK(!app_fix(&a) && !sim.writes && a.bad_news, "%s", a.message);
    fresh(24); app_start(&a, &HW); sim.fault = FAULT_NO_SLEEP; int good = 1; b = TRY(good = app_fix(&a)); CHECK(!b && !good && a.bad_news && a.blocked == 33, "%s", a.message);
    for (int at = 1; at < 200; at++) {
        fresh(24); app_start(&a, &HW); calls = 0, freeze_at = at;
        b = TRY(app_fix(&a));
        const int tried = sim.writes > 0, trying = a.trying != 0;
        restart(24);
        if (!b) { CHECK(!a.blocked && at > 15, "%d moments", at); break; }
        CHECK(!tried || !trying || a.blocked == 33, "moment %d", at);
    }
}

static void picture_of(const char *name, void (*draw)(const App *, uint16_t *))
{
    static uint16_t p[PW * PH];
    char path[80];
    snprintf(path, sizeof path, "build/app_%s.ppm", name);
    draw(&a, p);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 320 240 255\n");
    for (int i = 0; i < PW * PH; i++) {
        const unsigned v = p[i];
        fputc((int)(v >> 11) * 255 / 31, f), fputc((int)(v >> 5 & 63) * 255 / 63, f), fputc((int)(v & 31) * 255 / 31, f);
    }
    fclose(f);
}
static void picture(const char *name) { picture_of(name, app_draw); }
static void sample(const App *a, uint16_t *p) { (void)a; app_draw_sample(p); }
static void t_pictures(void)
{
    fresh(24); app_start(&a, &HW); app_fix(&a); picture_of("fix", app_draw_fix);
    a.busy = 1; snprintf(a.message, sizeof a.message, "Setting 396 MHz and testing it..."); picture_of("fix_busy", app_draw_fix); a.busy = 0;
    fresh(24); store(STATE_FILE, "Tempo state 1\ntrying 0\nblocked 33\nend\n", 39); app_start(&a, &HW); app_fix(&a); picture_of("fix_blocked", app_draw_fix);
    fresh(24); sim.other_code = 1; app_start(&a, &HW); app_fix(&a); picture_of("fix_odd", app_draw_fix);
    picture_of("sample", sample);
    fresh(24); app_start(&a, &HW); app_key(&a, K_COMPARE); picture("compare");
    a.compared = (Compared){{34777, 345578}, {47827, 475130}}; snprintf(a.message, sizeof a.message, "It runs at 396 MHz."); picture("compare_real");
    a.compared = (Compared){{4294967295u, 0}, {1, 0}}; picture("compare_odd");
    ready(33); to(38); play_s = 754; app_key(&a, K_SET); picture("summary");
    snprintf(a.programs[2].path, sizeof a.programs[2].path, "/games/a program whose name goes on and on and never fits.tns"); a.sum.seconds = 7260, a.sum.downs = 0, a.sum.percent = 100; picture("summary_long");
    ready(33); to(33); how = RUN_SLOWER; app_key(&a, K_SET); picture("summary_slowed");
    ready(33); to(38); how = RUN_FAST_FILE; app_key(&a, K_SET); picture("summary_bad");
    ready(33); to(38); how = RUN_MOVED; app_key(&a, K_SET); picture("summary_moved"); how = RUN_WELL;
    fresh(33); app_start(&a, &HW); a.blocked = 38; picture("keys_del"); a.blocked = 0;
    fresh(24); app_start(&a, &HW); picture("start");
    app_key(&a, K_SET); picture("set");
    a.chosen = 28; app_key(&a, K_SET); picture("middle");
    a.chosen = 33, a.trying = 33; store(STATE_FILE, "Tempo state 1\ntrying 31\nblocked 0\nend\n", 39); restart(24); picture("froze");
    a.chosen = 32; app_key(&a, K_SET); picture("blocked");
    app_key(&a, K_HISTORY); picture("history");
    fresh(33); sim.other_code = 1; app_start(&a, &HW); picture("odd");
    fresh(24); app_start(&a, &HW); hurt_at = 1; app_key(&a, K_SET); picture("memory");
    ready(33); to(38); app_key(&a, K_UP); app_key(&a, K_UP); to(36); app_key(&a, K_DOWN); picture("programs");
    app_key(&a, K_DOWN); app_key(&a, K_SET); picture("ran");
    how = RUN_FAST_FILE; app_key(&a, K_SET); picture("ran_badly");
    ready(33); to(38); hurt_at = 1; app_key(&a, K_SET); picture("ran_memory");
    ready(33); to(38); store(STATE_FILE, "Tempo state 1\ntrying 38\nblocked 0\nend\n", 39); app_key(&a, K_LEAVE); restart(33); picture("game_froze");
    app_key(&a, K_PROGRAMS); a.at = 2; app_key(&a, K_SET); picture("program_blocked");
    ready(33); snprintf(a.programs[0].path, sizeof a.programs[0].path, "/documents/nm-test/terrane/terrane.tns"); a.at = 0; picture("same_name");
    snprintf(a.programs[0].path, sizeof a.programs[0].path, "/a folder whose name is far too long to fit on this line at all, ever/terrane.tns"); picture("same_name_long");
    snprintf(a.programs[0].path, sizeof a.programs[0].path, "/terrane.tns"); picture("same_name_top");
    /* the extremes: the longest message, a long list at its end, names of any length, a full history, busy, stuck */
    ready(33); a.fastest = 38; picture("ready");
    a.programs_open = 0; picture("ready_speed");
    for (int i = 0; i < 199; i++) a.message[i] = i % 7 == 6 ? ' ' : 'm';
    a.message[199] = 0, a.bad_news = 1; picture("long_message");
    memset(a.message, 'W', 199); picture("one_long_word");
    snprintf(a.message, sizeof a.message, "Setting 360 MHz and testing it..."); a.busy = 1, a.bad_news = 0, a.chosen = 30; picture("busy"); a.busy = 0;
    a.now = 38, a.khz = 455987, a.locked = a.bad_news = 1; snprintf(a.message, sizeof a.message, "It is stuck at 456 MHz. Press reset now and don't save anything."); picture("stuck");
    fresh(33); present = 60; app_start(&a, &HW); app_key(&a, K_PROGRAMS);
    for (int i = 0; i < a.count; i++) { memset(a.programs[i].path, i % 3 ? 'i' : 'W', (size_t)i * 2 + 1); a.programs[i].path[0] = '/', a.programs[i].path[i * 2 + 1] = 0; a.programs[i].m = 24 + (unsigned)i % 15; }
    a.at = 57; picture("many");
    for (int i = 0; i < HISTORY_KEPT; i++) a.history[i] = (HistoryLine){999999960u + (unsigned)i, i % H_KINDS > 2 && i % H_KINDS < 5 ? 0 : 456, 396, 395987, (HistoryKind)(i % H_KINDS)};
    a.lines = HISTORY_KEPT; a.history_open = 1; picture("full_history");
    fresh(33); app_start(&a, &HW); a.history_open = 1; picture("no_history");
    fresh(33); present = 0; app_start(&a, &HW); app_key(&a, K_PROGRAMS); picture("no_programs");
    /* no message is lost, whatever a program is called: all its letters are in the lines, which aren't too wide */
    for (int n = 1; n < 199; n++) {
        char t[200];
        for (int i = 0; i < n; i++) t[i] = i && i % 61 == n % 61 && n % 3 ? ' ' : 'M';
        t[n] = 0;
        const int y = paint_lines(0, &FONT_SMALL, 0, 0, 280, t, 0), least = text_width(&FONT_SMALL, t) / 280;
        CHECK(y >= least * (FONT_SMALL.height + 1) && y > 0 && y <= (least * 2 + 5) * (FONT_SMALL.height + 1), "%d letters: %d high", n, y);
    }
}

int main(int argc, char **argv)
{
    static void (*const G[])(void) = {t_keys, t_freeze, t_faults, t_files, t_pictures, t_programs, t_summary, t_compare, t_fix};
    static const char *const N[] = {"app: keys", "app: freezes", "app: faults", "app: files", "app: pictures", "app: programs", "app: summary", "app: comparison", "app: tempo_396"};
    FILE *f = fopen("build/switch_arm.bin", "rb");
    arm_bytes = f ? (uint32_t)fread(arm_code, 1, sizeof arm_code, f) : 0;
    if (!arm_bytes) { puts("FAILED: no build/switch_arm.bin"); return 1; }
    fclose(f);
    if (argc > 1 && !strcmp(argv[1], "groups")) { puts("9"); return 0; }
    for (int i = 0; i < 9; i++) {
        if (argc > 1 && atoi(argv[1]) != i) continue;
        const unsigned c0 = checks, f0 = failed;
        G[i]();
        printf("%s: %u checks, %u failed\n", N[i], checks - c0, failed - f0);
    }
    return failed != 0;
}
