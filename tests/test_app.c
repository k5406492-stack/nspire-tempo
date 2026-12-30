/* The app on the simulator: keys, freeze marker, history, picture. test_app N runs group N. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../src/app.h"
#include "../src/held.h"
#include "../src/paint.h"
#include "../src/shortcut.h"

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
/* shortcuts: what was written last, and what is in its way */
static struct { char at[2 * PATH_MAX_], path[PATH_MAX_]; unsigned m; int n; } made;
static int gone;
static ShortcutMade way;
static int there(const char *path) { (void)path; called(); return !gone; }
static ShortcutMade shortcut(const char *at, const char *path, unsigned m)
{
    called();
    if (way == SHORT_MADE) {
        fast_writes += sim.real_m > M_RATED;
        snprintf(made.at, sizeof made.at, "%s", at), snprintf(made.path, sizeof made.path, "%s", path);
        made.m = m, made.n++;
    }
    return way;
}
static const AppHw HW = {&SIM_ARM_HW, fill, wrong, load, store, show, list, is_known, run, job, there, shortcut};
static void start_program(App *a) { app_key(a, K_SET); if (a->summary_open) app_key(a, K_LEAVE); }

static void fresh(unsigned m)
{
    memset(files, 0, sizeof files);
    sim_reset(m);
    cut = -1, freeze_at = calls = hurt_at = fills = shows = fast_writes = runs = 0, writable = known = 1, how = RUN_WELL, present = 4, play_s = 1, unplug_at = 0, gone = 0, way = SHORT_MADE;
    memset(&made, 0, sizeof made);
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
static void ready(unsigned m) { fresh(m); LIMIT(40, 41); app_start(&a, &HW); app_key(&a, K_PROGRAMS); while (strcmp(a.programs[a.at].path, "/games/terrane.tns")) app_key(&a, K_DOWN); }
static unsigned speed_of(char c) { for (int i = 0; i < a.total; i++) if (strrchr(a.programs[i].path, '/')[1] == c) return a.programs[i].m; return 0; }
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
    ready(33); CHECK(a.programs_open && a.count == 4 && a.at == 3, "open"); app_key(&a, K_DOWN); app_key(&a, K_DOWN); CHECK(a.at == 3, "the last");
    to(24); app_key(&a, K_LEFT); CHECK(speed_of('t') == 24, "not below 288"); for (int i = 0; i < 30; i++) app_key(&a, K_RIGHT); CHECK(speed_of('t') == 38, "not above 456");
    app_key(&a, K_UP); to(30); app_key(&a, K_LEAVE); CHECK(!a.programs_open && !a.leave && !sim.writes, "Esc goes back");
    restart(33); CHECK(!a.listed, "not looked for until asked"); app_key(&a, K_PROGRAMS); CHECK(speed_of('t') == 38 && speed_of('m') == 30 && speed_of('f') == 33 && speed_of('a') == 33, "remembered: %s", text(find(PROGRAMS_FILE)));
    LIMIT(37, 38); restart(33); app_key(&a, K_PROGRAMS); CHECK(speed_of('t') == 33 && speed_of('m') == 30, "too fast for a lower limit: 396");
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

/* the list's order, letters, hiding */
static char *order(void)
{
    static char s[400];
    int n = 0;
    s[0] = 0;
    for (int i = 0; i < a.count; i++) n += snprintf(s + n, sizeof s - (size_t)n, "%c%s%d ", strrchr(a.programs[i].path, '/')[1], a.programs[i].hidden ? "-" : "", a.programs[i].used);
    return s;
}
#define ORDER(want) CHECK(!strcmp(order(), want), "%s, not %s", order(), want)
static void go(char c) { for (a.at = 0; strrchr(a.programs[a.at].path, '/')[1] != c; a.at++) ; }
static void again(void) { restart(33); app_key(&a, K_PROGRAMS); }
static void choose(int i) { app_key(&a, K_MENU); while (i--) app_key(&a, K_DOWN); app_key(&a, K_SET); }
static void t_list(void)
{
    ready(33); ORDER("a0 f0 m0 t0 ");
    go('t'); start_program(&a); ORDER("t1 a0 f0 m0 "); CHECK(a.at == 0, "the cursor goes with it");
    go('f'); start_program(&a); ORDER("f1 t2 a0 m0 ");
    go('t'); start_program(&a); ORDER("t1 f2 a0 m0 ");
    start_program(&a); ORDER("t1 f2 a0 m0 ");
    again(); ORDER("t1 f2 a0 m0 "); CHECK(a.programs[0].m == 33, "speeds are as they were");
    how = RUN_DEAD; go('m'); app_key(&a, K_SET); ORDER("t1 f2 a0 m0 "); how = RUN_WELL;
    writable = 0; go('m'); start_program(&a); ORDER("m1 t2 f3 a0 "); start_program(&a); CHECK(runs == 7, "not being able to save the order stops nothing: %d, %s", runs, a.message); writable = 1;
    go('a'); start_program(&a); to(30); go('m'); to(36); app_key(&a, K_LEAVE); again(); ORDER("a1 m2 t3 f4 "); CHECK(a.programs[0].m == 30 && a.programs[1].m == 36 && a.programs[2].m == 33, "with its speeds");
    /* letters: on to the next with that letter, and round */
    app_key(&a, K_A + 't' - 'a'); CHECK(a.at == 2, "t"); app_key(&a, K_A + 't' - 'a'); CHECK(a.at == 2, "only one"); app_key(&a, K_A); CHECK(a.at == 0, "round to a");
    app_key(&a, K_A + 'q' - 'a'); CHECK(a.at == 0 && a.programs_open, "none with q");
    app_key(&a, K_A + 'p' - 'a'); app_key(&a, K_A + 'h' - 'a'); app_key(&a, K_A + 'c' - 'a'); CHECK(a.programs_open && !a.history_open && !a.compare_open, "p, h and c are letters here");
    snprintf(a.programs[1].path, sizeof a.programs[1].path, "/x/Tetris.tns"); a.at = 0; app_key(&a, K_A + 't' - 'a'); CHECK(a.at == 1, "capitals too"); app_key(&a, K_A + 't' - 'a'); CHECK(a.at == 2, "the next t"); app_key(&a, K_A + 't' - 'a'); CHECK(a.at == 1, "round");
    fresh(33); app_start(&a, &HW); app_key(&a, K_A + 'h' - 'a'); CHECK(a.history_open, "h"); app_key(&a, K_A + 'z' - 'a'); CHECK(a.history_open, "z is nothing"); app_key(&a, K_A + 'h' - 'a'); CHECK(!a.history_open, "h again");
    app_key(&a, K_A + 'c' - 'a'); CHECK(a.compare_open, "c"); app_key(&a, K_LEAVE); app_key(&a, K_A + 'p' - 'a'); CHECK(a.programs_open, "p");
    /* six in a row: the first of them is no longer among the last five */
    fresh(33); present = 4; app_start(&a, &HW); app_key(&a, K_PROGRAMS);
    for (int i = 4; i < 9; i++) a.programs[i] = (Program){"", 33, 0, 0}, snprintf(a.programs[i].path, sizeof a.programs[i].path, "/%c.tns", 'p' + i - 4);
    a.total = a.count = 9;
    for (const char *c = "tpqrsm"; *c; c++) { go(*c); start_program(&a); }
    ORDER("m1 s2 r3 q4 p5 a0 f0 t0 t0 ");
    /* hiding */
    ready(33); go('f'); start_program(&a); go('t'); start_program(&a); ORDER("t1 f2 a0 m0 ");
    choose(1); ORDER("f1 a0 m0 "); CHECK(a.at == 0 && a.total == 4 && a.unsaved && !a.more_open && !a.bad_news && strstr(a.message, "terrane"), "%s", a.message);
    app_key(&a, K_LEAVE); again(); ORDER("f1 a0 m0 ");
    choose(2); ORDER("f1 a0 m0 t-0 "); CHECK(a.at == 3 && a.show_hidden, "shown, and there");
    start_program(&a); ORDER("f1 a0 m0 t-0 "); CHECK(a.at == 3 && !strcmp(ran_path, "/games/terrane.tns"), "a hidden one runs and stays hidden");
    choose(1); ORDER("f1 a0 m0 t0 "); CHECK(a.at == 3 && !a.show_hidden, "back, none are hidden now");
    app_key(&a, K_LEAVE); again(); ORDER("f1 a0 m0 t0 ");
    while (a.count) choose(1);
    CHECK(a.total == 4, "all are hidden"); app_draw(&a, (uint16_t[PW * PH]){0});
    for (AppKey k = K_NONE; k < K_MENU; k++) if (k != K_LEAVE && k != K_PROGRAMS && k != K_HISTORY) app_key(&a, k);
    app_key(&a, K_A + 't' - 'a'); CHECK(!a.count && a.programs_open, "nothing to do with an empty list");
    app_key(&a, K_LEAVE); again(); CHECK(!a.count, "and stays so");
    choose(0); ORDER("a-0 f-0 m-0 t-0 "); choose(2); CHECK(!a.count && !a.show_hidden, "left out again");
    choose(0); choose(1); ORDER("a0 f-0 m-0 t-0 "); CHECK(a.at == 0, "one back");
    /* the menu's own keys */
    ready(33); const int at = a.at; app_key(&a, K_MENU); CHECK(a.more_open && a.more_at == 0, "open"); app_key(&a, K_UP); CHECK(a.more_at == 0, "top");
    for (int i = 0; i < 5; i++) app_key(&a, K_DOWN);
    CHECK(a.more_at == 1, "two, none are hidden"); app_key(&a, K_RIGHT); app_key(&a, K_LEFT); app_key(&a, K_ALLOW); app_key(&a, K_A); app_key(&a, K_COMPARE); app_key(&a, K_PROGRAMS);
    CHECK(a.more_open && a.at == at && a.programs[at].m == 33 && !a.unsaved, "other keys do nothing"); app_key(&a, K_LEAVE); CHECK(!a.more_open && a.programs_open && !runs, "Esc goes back to the list");
    app_key(&a, K_MENU); app_key(&a, K_MENU); CHECK(!a.more_open, "Menu too");
    fresh(33); present = 0; app_start(&a, &HW); app_key(&a, K_PROGRAMS); app_key(&a, K_MENU); CHECK(!a.more_open, "no programs, no menu"); app_key(&a, K_A);
    fresh(33); app_start(&a, &HW); app_key(&a, K_MENU); CHECK(!a.more_open && !a.programs_open && !a.leave, "nothing on the first screen");
    /* 1.1's file, and rubbish */
    fresh(33); LIMIT(40, 41); const char *const old = "Tempo programs 1: speed / 12 MHz, program\n38 /games/terrane.tns\n30 /games/foxtrot.tns\n"; store(PROGRAMS_FILE, old, (int)strlen(old));
    again(); ORDER("a0 f0 m0 t0 "); CHECK(a.programs[3].m == 38 && a.programs[1].m == 30, "1.1's speeds");
    srand(3);
    for (int i = 0; i < 1500; i++) {
        static const char *const W[] = {"used ", "hidden ", "38 ", "/games/terrane.tns", "/games/foxtrot.tns", "/games/my game 2.tns", "\n", "\n", "x"};
        char d[900];
        int n = 0;
        while (n < 700) n += snprintf(d + n, sizeof d - (size_t)n, "%s", W[rand() % 9]);
        fresh(33); LIMIT(40, 41); store(PROGRAMS_FILE, d, n); app_start(&a, &HW); app_key(&a, K_PROGRAMS);
        int seen = 0;
        for (int k = 0; k < a.total; k++) { const Program *p = &a.programs[k]; CHECK(p->used <= USED_KEPT && !(p->used && p->hidden) && p->hidden == (k >= a.count), "line %d", k); if (p->used) CHECK(p->used == ++seen, "ranks: %s", order()); }
        app_key(&a, K_MENU); app_draw(&a, (uint16_t[PW * PH]){0});
    }
    /* the longest file there can be fits (the calculator reads it back in 24576 bytes) */
    fresh(33); present = 60; app_start(&a, &HW); app_key(&a, K_PROGRAMS);
    int most = 60;
    for (int i = 0; i < 60; i++) most += 2 * PATH_MAX_ + 14;
    CHECK(most + USED_KEPT * (PATH_MAX_ + 8) <= 24576, "%d", most);
}

/* shortcuts: making them, and Tempo started by one */
static void t_shortcut(void)
{
    const char *b;
    int good = 0;
    ready(33); to(38); choose(0);
    CHECK(made.n == 1 && !strcmp(made.at, "/games/terrane_456.tns") && !strcmp(made.path, "/games/terrane.tns") && made.m == 38 && !a.bad_news && strstr(a.message, "Made terrane_456") && !sim.writes && !runs && !a.more_open, "%s: %s", made.at, a.message);
    to(24); choose(0); CHECK(!strcmp(made.at, "/games/terrane_288.tns") && made.m == 24, "%s", made.at);
    way = SHORT_TAKEN; choose(0); CHECK(made.n == 2 && a.bad_news && strstr(a.message, "another terrane_288"), "%s", a.message);
    way = SHORT_FAILED; choose(0); CHECK(made.n == 2 && a.bad_news && strstr(a.message, "couldn't"), "%s", a.message); way = SHORT_MADE;
    a.blocked = 24; choose(0); CHECK(made.n == 2 && a.bad_news && strstr(a.message, "blocked"), "%s", a.message);
    ready(33); a.hurt = 1; choose(0); CHECK(!made.n && a.bad_news, "nothing is written after memory changed");
    ready(33); snprintf(a.programs[a.at].path, PATH_MAX_, "/top.tns"); choose(0); CHECK(!strcmp(made.at, "/top_396.tns"), "%s", made.at);
    for (int n = 140; n < PATH_MAX_; n++) {      /* the longest names */
        ready(33); char *const q = a.programs[a.at].path; memset(q, 'n', (size_t)n); q[0] = '/'; strcpy(q + n - 4, ".tns"); const int before = made.n; choose(0);
        CHECK(n + 4 < PATH_MAX_ ? made.n == before + 1 && (int)strlen(made.at) == n + 4 : made.n == before && a.bad_news && strstr(a.message, "too long"), "%d: %s", n, a.message);
    }
    /* started by one: from every speed, at every speed */
    for (unsigned from = 24; from <= 33; from += 3)
        for (unsigned m = 24; m <= 38; m++) {
            fresh(from); LIMIT(40, 41); app_start(&a, &HW);
            b = TRY(good = app_shortcut(&a, "/games/terrane.tns", m));
            CHECK(!b && good && runs == 1 && !strcmp(ran_path, "/games/terrane.tns") && marked_right && sim.real_m == 33 && !fast_writes && sim_settled() && !a.blocked && !a.summary_open && sim.highest_m == (m > 33 ? m : 33),
                  "x%u from x%u: %s, %s", m, from, b, a.message);
            CHECK(find(PROGRAMS_FILE) < 0, "the list's file is left alone");
            app_draw_fix(&a, (uint16_t[PW * PH]){0});
            restart(33); CHECK(!a.blocked && !a.trying, "no marker left");
        }
#define FROM(path, m) ({ b = TRY(good = app_shortcut(&a, path, m)); CHECK(!b && !fast_writes, "%s", b); good; })
    fresh(33); app_start(&a, &HW); CHECK(!FROM("/games/terrane.tns", 38) && !runs && !sim.writes && strstr(a.message, "tempo_limit"), "no limit known here: %s", a.message);
    fresh(33); LIMIT(40, 41); app_start(&a, &HW); CHECK(!FROM("/games/terrane.tns", 39) && !FROM("/games/terrane.tns", 0) && !FROM("/games/terrane.tns", 23) && !FROM("/games/terrane.tns", 4000000000u) && !runs && !sim.writes, "%s", a.message);
    gone = 1; CHECK(!FROM("/games/terrane.tns", 38) && !runs && !sim.writes && strstr(a.message, "terrane isn't where it was"), "%s", a.message); gone = 0;
    char far[400]; memset(far, 'x', sizeof far); far[0] = '/', far[399] = 0; CHECK(!FROM(far, 33) && !runs, "%s", a.message);
    fresh(33); LIMIT(40, 41); known = 0; app_start(&a, &HW); CHECK(!FROM("/games/terrane.tns", 38) && !runs && !sim.writes && strstr(a.message, "Ndless"), "%s", a.message);
    fresh(33); LIMIT(40, 41); app_start(&a, &HW); writable = 0; CHECK(!FROM("/games/terrane.tns", 38) && !runs && !sim.writes, "%s", a.message);
    fresh(33); sim.other_code = 1; app_start(&a, &HW); CHECK(!FROM("/games/terrane.tns", 33) && !runs && !sim.writes && a.message[0], "%s", a.message);
    static const struct { int how; const char *says; } W[] = {{RUN_DEAD, "couldn't be started"}, {RUN_GAVE_UP, "didn't stay at 456"}, {RUN_FAST_FILE, "check its files"}, {RUN_STUCK, "stuck at 456"}, {RUN_MEMORY, "Memory changed"}, {RUN_UNSEEN, "wasn't seen"}};
    for (unsigned i = 0; i < sizeof W / sizeof *W; i++) {
        fresh(33); LIMIT(40, 41); app_start(&a, &HW); how = (__typeof__(how))W[i].how;
        CHECK(!FROM("/games/terrane.tns", 38) && a.bad_news && strstr(a.message, W[i].says), "%u: %s", i, a.message);
    }
    /* it froze: the next time that shortcut starts nothing, whenever that was */
    unsigned marked = 0;
    for (int at = 1; at < 200; at++) {
        fresh(33); LIMIT(40, 41); app_start(&a, &HW); calls = 0, freeze_at = at;
        b = TRY(good = app_shortcut(&a, "/games/terrane.tns", 38));
        const int was_fast = sim.highest_m > 33, over = runs && sim.real_m == 33;
        CHECK(!fast_writes, "moment %d", at);
        restart(33);
        if (!b) { CHECK(!a.blocked && good && at > 20, "%d moments", at); break; }
        CHECK(!was_fast || over || a.blocked == 38, "moment %d: was fast, froze, isn't blocked", at);
        if (a.blocked) {
            marked++, runs = 0;
            CHECK(!FROM("/games/terrane.tns", 38) && !runs && !sim.writes && strstr(a.message, "Open tempo"), "%s", a.message);
            CHECK(FROM("/games/terrane.tns", 37) && runs == 1, "a slower one goes: %s", a.message);
        }
    }
    CHECK(marked > 10, "%u", marked);
    /* the file itself: the real one, filled in */
    static uint8_t f[20000], was[20000];
    FILE *h = fopen("build/shortcut.tns", "rb");
    const int len = h ? (int)fread(f, 1, sizeof f, h) : 0;
    if (h) fclose(h);
    memcpy(was, f, sizeof f);
    CHECK(len > 1000 && !memcmp(f, "PRG", 4) && !memcmp(f + len - (int)sizeof SHORTCUT_END + 1, SHORTCUT_END, sizeof SHORTCUT_END - 1), "%d bytes", len);
    CHECK(!shortcut_fill(f, len, far, "/a", 38) && !shortcut_fill(f, len, "/a", far, 38) && !shortcut_fill(f, len, "/a", "/b", 100) && !memcmp(f, was, sizeof f), "refused, untouched");
    CHECK(!shortcut_fill(f, 1000, "/a", "/b", 38), "no place for it");
    for (int k = 0; k < 2; k++) {            /* (the second over the first, as one made again is) */
        char t[SHORTCUT_PATH], p[SHORTCUT_PATH]; memset(t, 'T', sizeof t); memset(p, 'P', sizeof p); t[0] = p[0] = '/', t[k ? 5 : SHORTCUT_PATH - 1] = p[k ? 9 : SHORTCUT_PATH - 1] = 0;
        CHECK(shortcut_fill(f, len, t, p, 38), "filled in");
        int at = 0, differ = 0; while (memcmp(f + at, SHORTCUT_MARK, sizeof SHORTCUT_MARK)) at++;
        const Shortcut *const s = (const Shortcut *)(f + at);
        CHECK(!strcmp(s->tempo, t) && !strcmp(s->program, p) && !strcmp(s->m, "38"), "%s %s %s", s->tempo, s->program, s->m);
        for (int i = 0; i < len; i++) if (i < at || i >= at + (int)sizeof *s) differ += f[i] != was[i];
        CHECK(!differ, "%d bytes elsewhere", differ);
    }
    memcpy(f + len, f, 5000); CHECK(!shortcut_fill(f, len + 5000, "/a", "/b", 38), "two places: which one?");
}

/* what is held down, look after look (every 20 ms): bits 0-3 repeat, 2-4 are the touchpad's */
static const char *held(const char *looks)
{
    static char out[200];
    Keys k = {KEYS_HELD, 0, 0};
    char *o = out;
    for (const char *s = looks; *s; s++) {   /* a digit for one key, letters for two; '.' none; '!' something long */
        if (*s == '!') { k.down = KEYS_HELD; continue; }
        const uint64_t p = *s == '.' ? 0 : *s >= 'a' ? (1ull << (*s - 'a')) | 1ull << 38 : 1ull << (*s - '0');
        const int n = keys_next(&k, p, 15, 28);
        *o++ = n < 0 ? '-' : n == 38 ? 'Z' : (char)('0' + n);
    }
    *o = 0;
    return out;
}
#define HELD(looks, want) CHECK(!strcmp(held(looks), want), "%s: %s, not %s", looks, held(looks), want)
static void t_held(void)
{
    HELD("666..6", "-----6");                /* held since before the start */
    HELD("00000000000000000000000000.0", "---------------------------0");
    HELD(".666666666666666666666666..6", "-6-------------------------6");
    HELD(".0000000000000000000000000.", "-0---------------0---0---0-");
    HELD(".6g66.", "-6Z---");            /* another before the first is up; the first doesn't count again */
    HELD(".6g88", "-6Z8-");
    HELD(".g..", "-6--");                  /* both at the same look and gone at the next: only one */
    HELD(".gg.", "-6Z-");
    HELD(".2224.4", "-2----4");            /* the finger slides over the touchpad: no press */
    HELD(".22233333333333333333333.3", "-2-----------------------3");
    HELD(".2d.", "-2Z-");
    HELD(".6!88.8", "-6---8");             /* pressed while a program ran */
    HELD(".0!00000000000000000000000.0", "-0------------------------0");
    /* one key at a time: as 1.2 did it */
    srand(5);
    for (int n = 0; n < 400; n++) {
        Keys k = {KEYS_HELD, 0, 0};
        int was = 1, count = 0, last = 0;
        for (int i = 0; i < 300;) {
            const int key = rand() % 3 ? -1 : last ? last - 1 : rand() % 39;
            last = key + 1;
            for (int j = rand() % 60; j >= 0; j--, i++) {
                int old = -1;
                if (key < 0) was = 0;
                else if (!was) was = 1, count = 0, old = key;
                else if (key < 4 && ++count > 15 && count % 4 == 0) old = key;
                const int now = keys_next(&k, key < 0 ? 0 : 1ull << key, 15, 28);
                CHECK(now == old || i < 60, "look %d, key %d: %d, was %d", i, key, now, old);
            }
            last = 0;
            for (int j = 0; j < 2; j++) keys_next(&k, 0, 15, 28), was = 0;
        }
    }
}

/* 1.2.1 */
static void t_polish(void)
{
    /* Tempo closes by itself with something chosen: it is kept */
    ready(33); to(38); app_end(&a); again(); CHECK(speed_of('t') == 38, "the speed is kept");
    ready(33); go('m'); choose(1); app_end(&a); again(); CHECK(a.count == 3 && a.total == 4, "and what was hidden");
    ready(33); const int s = find(PROGRAMS_FILE); app_end(&a); CHECK(s < 0 && find(PROGRAMS_FILE) < 0, "nothing chosen, nothing written");
    ready(33); to(38); a.hurt = 1; app_end(&a); CHECK(find(PROGRAMS_FILE) < 0, "never after memory changed");
    ready(33); to(38); writable = 0; app_end(&a); CHECK(!a.leave, "no way to save"); writable = 1;
    /* messages go when another speed is chosen, unless nothing can be done any more */
    fresh(24); app_start(&a, &HW); app_key(&a, K_SET); CHECK(a.message[0], "said"); app_key(&a, K_NONE); CHECK(a.message[0], "stays"); app_key(&a, K_LEFT); CHECK(!a.message[0] && a.chosen == 32, "gone");
    app_key(&a, K_RIGHT); app_key(&a, K_SET); app_key(&a, K_RIGHT); CHECK(!a.message[0] && a.chosen == 33, "at the end too");
    fresh(24); app_start(&a, &HW); hurt_at = 1; app_key(&a, K_SET); CHECK(a.locked, "locked"); app_key(&a, K_LEFT); CHECK(strstr(a.message, "reset"), "stays: %s", a.message);
    /* the history up and down */
    for (int n = 0; n <= HISTORY_KEPT; n++) {
        fresh(33); app_start(&a, &HW);
        for (int i = 0; i < n; i++) a.history[i] = (HistoryLine){(unsigned)i + 1, 288, 396, 395987, H_OK};
        a.lines = n; app_key(&a, K_HISTORY); app_key(&a, K_UP); CHECK(a.history_open && !a.history_at, "top");
        for (int i = 0; i < 50; i++) app_key(&a, K_DOWN), app_draw(&a, (uint16_t[PW * PH]){0});
        CHECK(a.history_open && a.history_at == (n > HISTORY_ROWS ? n - HISTORY_ROWS : 0), "%d lines: %d", n, a.history_at);
        app_key(&a, K_UP); CHECK(a.history_at == (n > HISTORY_ROWS ? n - HISTORY_ROWS - 1 : 0), "one up");
        app_key(&a, K_LEAVE); CHECK(!a.history_open && !a.leave, "closed"); app_key(&a, K_HISTORY); CHECK(a.history_open && !a.history_at, "from the top again");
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
    snprintf(a.programs[a.at].path, sizeof a.programs[a.at].path, "/games/a program whose name goes on and on and never fits.tns"); a.sum.seconds = 7260, a.sum.downs = 0, a.sum.percent = 100; picture("summary_long");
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
    app_key(&a, K_PROGRAMS); go('t'); app_key(&a, K_SET); picture("program_blocked");
    ready(33); go('t'); to(38); start_program(&a); go('f'); start_program(&a); go('m'); picture("list");
    go('t'); choose(0); picture("made"); app_key(&a, K_MENU); picture("menu"); app_key(&a, K_LEAVE);
    go('m'); choose(1); picture("hid"); app_key(&a, K_MENU); app_key(&a, K_DOWN); app_key(&a, K_DOWN); picture("menu3"); app_key(&a, K_SET); picture("hidden"); app_key(&a, K_MENU); picture("menu_hidden"); app_key(&a, K_LEAVE);
    go('a'); app_key(&a, K_MENU); picture("menu_long"); app_key(&a, K_LEAVE); app_key(&a, K_UP); app_key(&a, K_DOWN); a.blocked = 38; picture("list_del"); a.blocked = 0;
    app_key(&a, K_MENU); app_key(&a, K_DOWN); app_key(&a, K_DOWN); app_key(&a, K_SET); while (a.count) choose(1); a.message[0] = 0; picture("all_hidden"); app_key(&a, K_MENU); picture("menu_empty");
    fresh(33); LIMIT(40, 41); app_start(&a, &HW); how = RUN_GAVE_UP; app_shortcut(&a, "/games/terrane.tns", 38); picture_of("shortcut_bad", app_draw_fix); how = RUN_WELL;
    a.busy = 1, a.bad_news = 0; snprintf(a.message, sizeof a.message, "Starting terrane..."); picture_of("shortcut", app_draw_fix); a.busy = 0;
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
    for (int i = 0; i < HISTORY_KEPT; i++) a.history[i].number = 961u + (unsigned)i;
    a.history_at = 12; picture("history_middle"); a.history_at = 31; picture("history_end");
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
    static void (*const G[])(void) = {t_keys, t_freeze, t_faults, t_files, t_pictures, t_programs, t_summary, t_compare, t_fix, t_list, t_shortcut, t_held, t_polish};
    static const char *const N[] = {"app: keys", "app: freezes", "app: faults", "app: files", "app: pictures", "app: programs", "app: summary", "app: comparison", "app: tempo_396", "app: list", "app: shortcuts", "app: keys held", "app: 1.2.1"};
    FILE *f = fopen("build/switch_arm.bin", "rb");
    arm_bytes = f ? (uint32_t)fread(arm_code, 1, sizeof arm_code, f) : 0;
    if (!arm_bytes) { puts("FAILED: no build/switch_arm.bin"); return 1; }
    fclose(f);
    if (argc > 1 && !strcmp(argv[1], "groups")) { puts("13"); return 0; }
    for (int i = 0; i < 13; i++) {
        if (argc > 1 && atoi(argv[1]) != i) continue;
        const unsigned c0 = checks, f0 = failed;
        G[i]();
        printf("%s: %u checks, %u failed\n", N[i], checks - c0, failed - f0);
    }
    return failed != 0;
}
