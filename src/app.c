#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "probe.h"

/* ---- files ---- */
/* The state file holds the freeze marker. It is written before every raise with the speed being
 * tried, and again once that speed has passed its test; a speed still in it at the next start
 * froze the calculator, or somebody pressed reset. "end" shows that all of it was written. */
static int may_write(const App *a) { return !a->hurt && PLL_M(a->hw->clock->r.rd(PMU_PLL)) <= M_RATED; }

static int save_state(App *a)
{
    char buf[80];
    Text t = {buf, sizeof buf, 0};
    if (!may_write(a))
        return 0;
    text_add(&t, "Tempo state 1\ntrying %u\nblocked %u\nend\n", a->trying, a->blocked);
    return a->hw->store(STATE_FILE, buf, (int)t.len);
}

static int in_range(unsigned m) { return m == 0 || (m > M_USB && m <= M_HARD_CAP); }

/* 1: read; 0: there is none; -1: damaged */
static int load_state(App *a)
{
    char buf[80];
    unsigned trying, blocked;
    int end = 0;
    const int n = a->hw->load(STATE_FILE, buf, sizeof buf - 1);
    if (n < 0)
        return 0;
    buf[n] = 0;
    if (sscanf(buf, "Tempo state 1\ntrying %3u\nblocked %3u\nend%n", &trying, &blocked, &end) != 2 || !end ||
        !in_range(trying) || !in_range(blocked))
        return -1;
    a->trying = trying, a->blocked = blocked;
    return 1;
}

static const char *const KIND[H_KINDS] = {"ok", "failed", "memory", "froze", "allowed", "ran"};

static void save_history(const App *a)
{
    static char buf[HISTORY_KEPT * 48 + 40];
    Text t = {buf, sizeof buf, 0};
    if (!may_write(a))
        return;
    text_add(&t, "Tempo history 1: number, from MHz, to MHz, measured kHz\n");
    for (int i = 0; i < a->lines; i++) {
        const HistoryLine *h = &a->history[i];
        text_add(&t, "%u %u %u %u %s\n", h->number, h->from, h->to, h->khz, KIND[h->kind]);
    }
    a->hw->store(HISTORY_FILE, buf, (int)t.len);
}

static void add_history(App *a, const HistoryLine *h)
{
    if (a->lines == HISTORY_KEPT)
        memmove(a->history, a->history + 1, sizeof *a->history * (size_t)--a->lines);
    a->history[a->lines++] = *h;
}

static void note(App *a, HistoryKind kind, unsigned from, unsigned to)
{
    const HistoryLine h = {a->lines ? a->history[a->lines - 1].number + 1 : 1, M_MHZ(from), M_MHZ(to),
                           kind == H_FROZE || kind == H_ALLOWED ? 0 : a->khz, kind};
    add_history(a, &h);
    save_history(a);
}

static void load_history(App *a)
{
    static char buf[HISTORY_KEPT * 64 + 200];
    const int n = a->hw->load(HISTORY_FILE, buf, sizeof buf - 1);
    buf[n > 0 ? n : 0] = 0;
    for (char *s = buf; s && *s; s = strchr(s, '\n'), s = s ? s + 1 : 0) {     /* what isn't a line is left out */
        HistoryLine h;
        char kind[12];
        if (sscanf(s, "%9u %4u %4u %7u %11s", &h.number, &h.from, &h.to, &h.khz, kind) != 5)
            continue;
        for (int k = 0; k < H_KINDS; k++)
            if (!strcmp(kind, KIND[k]))
                h.kind = (HistoryKind)k, add_history(a, &h);
    }
}

/* How fast programs may go: two steps below what the search passed, and never above M_FASTEST. */
static unsigned load_fastest(const App *a)
{
    char buf[80];
    unsigned t, p, f;
    int end = 0;
    const int n = a->hw->load(LIMIT_FILE, buf, sizeof buf - 1);
    buf[n > 0 ? n : 0] = 0;
    if (sscanf(buf, "Tempo limit 1\ntrying %3u\npassed %3u\nfailed %3u\nend%n", &t, &p, &f, &end) != 3 || !end ||
        p > M_HARD_CAP || (f && f <= p))
        return M_RATED;
    return clock_fastest(p);
}

static const char *name_in(const char *path)
{
    const char *const slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* The order of the list: those started last, the others by name, the hidden ones. */
static int in_order(const void *x, const void *y)
{
    const Program *const p = x, *const q = y;
    if (p->hidden != q->hidden)
        return p->hidden - q->hidden;
    if (p->used != q->used)
        return !p->used ? 1 : !q->used ? -1 : p->used - q->used;
    const int r = strcasecmp(name_in(p->path), name_in(q->path));
    return r ? r : strcmp(p->path, q->path);
}
static void arrange(App *a)
{
    qsort(a->programs, (size_t)a->total, sizeof *a->programs, in_order);
    unsigned char used = 0;
    for (int i = 0; i < a->total; i++)       /* no gaps, whichever of them is gone or hidden */
        if (a->programs[i].used)
            a->programs[i].used = ++used;
    if (!a->total || !a->programs[a->total - 1].hidden)
        a->show_hidden = 0;                  /* there are none any more */
    for (a->count = 0; a->count < a->total && (a->show_hidden || !a->programs[a->count].hidden); a->count++)
        ;
    if (a->at >= a->count)
        a->at = a->count ? a->count - 1 : 0;
}

/* "38 /games/terrane.tns": the speed of those not at 396; "used" and "hidden" before a path (1.1 passes
 * over those lines). A program that isn't there any more is forgotten. */
#define PROGRAMS_BYTES (PROGRAMS_MAX * (2 * PATH_MAX_ + 14) + USED_KEPT * (PATH_MAX_ + 8) + 60)
static int save_programs(App *a)
{
    static char buf[PROGRAMS_BYTES];
    Text t = {buf, sizeof buf, 0};
    if (!may_write(a))
        return 0;
    text_add(&t, "Tempo programs 1: speed / 12 MHz, program\n");
    for (int i = 0; i < a->total; i++) {
        const Program *const p = &a->programs[i];
        if (p->m != M_RATED)
            text_add(&t, "%u %s\n", p->m, p->path);
        if (p->used || p->hidden)            /* (in the list's order, so the one started last comes first) */
            text_add(&t, "%s %s\n", p->hidden ? "hidden" : "used", p->path);
    }
    a->unsaved = !a->hw->store(PROGRAMS_FILE, buf, (int)t.len);
    return !a->unsaved;
}

static void load_programs(App *a)
{
    static char buf[PROGRAMS_BYTES];
    unsigned used = 0;
    memset(a->programs, 0, sizeof a->programs);
    a->total = a->hw->list(a->programs, PROGRAMS_MAX);
    for (int i = 0; i < a->total; i++)
        a->programs[i].m = M_RATED;
    const int n = a->hw->load(PROGRAMS_FILE, buf, sizeof buf - 1);
    buf[n > 0 ? n : 0] = 0;
    for (char *s = buf, *next; *s; s = next) {
        unsigned m;
        int at = 0;
        next = s + strcspn(s, "\n");
        if (*next)
            *next++ = 0;
        const int is_used = !strncmp(s, "used /", 6), is_hidden = !strncmp(s, "hidden /", 8);
        if (is_used)
            at = 6;
        else if (is_hidden)
            at = 8;
        else if (sscanf(s, "%2u /%n", &m, &at) != 1 || !at || m < M_USB || m > a->fastest)
            continue;
        for (int i = 0; i < a->total; i++) {
            Program *const p = &a->programs[i];
            if (strcmp(p->path, s + at - 1))
                continue;
            if (is_hidden)
                p->hidden = 1, p->used = 0;
            else if (!is_used)
                p->m = m;
            else if (!p->used && !p->hidden && used < USED_KEPT)
                p->used = (unsigned char)++used;
        }
    }
    arrange(a);
}

/* The program chosen has just been started: first in the list from now on. */
static void now_used(App *a)
{
    Program *const p = &a->programs[a->at];
    const int was = p->used;
    if (was == 1 || p->hidden)
        return;
    for (int i = 0; i < a->total; i++) {
        Program *const q = &a->programs[i];
        if (q->used && (!was || q->used < was) && ++q->used > USED_KEPT)
            q->used = 0;
    }
    p->used = 1;
    arrange(a);
    a->at = 0;
    if (!a->unsaved && !save_programs(a))
        a->unsaved = 0;                      /* (only the order is lost: no reason to refuse anything later) */
}

/* ---- what happens ---- */
static void say(App *a, int bad, const char *text) { snprintf(a->message, sizeof a->message, "%s", text); a->bad_news = bad; }
int app_blocked(const App *a, unsigned m) { return a->blocked && m >= a->blocked; }

/* Can the speed be changed at all here? If not, why. */
static void judge(App *a)
{
    const ClockHw *hw = a->hw->clock;
    a->khz = clock_measure_khz(&hw->r);
    a->now = PLL_M(hw->r.rd(PMU_PLL));
    a->odd = clock_judge(&hw->r, a->khz);
    if (a->now >= M_USB && a->now <= M_RATED)
        a->odd &= ~(uint32_t)ODD_SPEED;
    if (!(a->odd & ODD_MODEL))               /* (another model has nothing at these addresses) */
        a->odd |= clock_place(hw);
    for (int i = 0; i < ODD_BITS && !a->locked; i++)
        if (a->odd & (1u << i)) {
            snprintf(a->message, sizeof a->message, "Tempo only shows the speed here: %s.", ODD_TEXT[i]);
            a->bad_news = a->locked = 1;
        }
}

void app_look(App *a)
{
    a->khz = clock_measure_khz(&a->hw->clock->r);
    a->now = PLL_M(a->hw->clock->r.rd(PMU_PLL));
}

void app_start(App *a, const AppHw *hw)
{
    memset(a, 0, sizeof *a);
    a->hw = hw;
    clock_init(&a->c, M_RATED);
    a->c.between = 1;
    a->fastest = load_fastest(a);
    a->c.max_m = (int)a->fastest;            /* (the slider stops at 396: only programs go faster, watched) */
    load_history(a);
    const int state = load_state(a);
    if (state < 0) {
        a->blocked = M_USB + 1;
        say(a, 1, "Tempo's notes were damaged, so nothing above 288 MHz is allowed for now.");
        save_state(a);
    } else if (a->trying) {
        const unsigned m = a->trying;
        if (!a->blocked || m < a->blocked)
            a->blocked = m;
        a->trying = 0;
        snprintf(a->message, sizeof a->message, "The calculator stopped while trying %u MHz. %s blocked now.",
                 M_MHZ(m), m == M_RATED ? "That speed is" : "That speed and above are");
        a->bad_news = 1;
        save_state(a);                       /* (if this fails the marker stays, which is as good) */
        note(a, H_FROZE, 0, m);
    }
    judge(a);
    a->chosen = a->now;
    if (a->chosen < M_USB) a->chosen = M_USB;
    if (a->chosen > M_RATED) a->chosen = M_RATED;
    if (!app_blocked(a, M_RATED))
        a->chosen = M_RATED;                 /* what most people want: one press */
}

/* The new speed's test, before the marker is taken away. 1: passed. */
static int test_speed(App *a, unsigned m)
{
    for (int i = 0; i < APP_TESTS; i++) {
        a->hw->fill(++a->seed);
        a->khz = clock_measure_khz(&a->hw->clock->r);
        if (a->hw->wrong(a->seed)) {
            a->hurt = 1;
            return 0;
        }
        if (!clock_near(a->khz, m))
            return 0;
    }
    return 1;
}

/* The marker for m, m itself, its test, and the marker away again (keep_marker: not that; and back
 * to 396 first, where files may be written). 1: it passed. What to say is in a->message. */
static int set_speed(App *a, unsigned m, int keep_marker)
{
    const ClockHw *hw = a->hw->clock;
    app_look(a);
    const unsigned from = a->now;
    if (a->locked)
        return 0;
    if (m == from) {
        snprintf(a->message, sizeof a->message, "It already runs at %u MHz.", M_MHZ(m));
        a->bad_news = 0;
        return 1;
    }
    if (app_blocked(a, m)) {
        snprintf(a->message, sizeof a->message, "%u MHz is blocked. Press Del to allow it again.", M_MHZ(m));
        a->bad_news = 1;
        return 0;
    }
    if (m > from) {
        a->trying = m;
        if (!save_state(a)) {
            a->trying = 0;
            save_state(a);
            say(a, 1, "Tempo can't save its notes in this folder, so nothing was changed.");
            return 0;
        }
    }
    snprintf(a->message, sizeof a->message, "Setting %u MHz and testing it...", M_MHZ(m));
    a->bad_news = 0, a->busy = 1;
    a->hw->show(a);
    a->busy = 0;

    a->hw->fill(++a->seed);
    const ClockResult r = clock_set(&a->c, hw, m);
    a->hurt |= a->hw->wrong(a->seed) != 0;
    int good = r == CLOCK_OK && !a->hurt && test_speed(a, m);
    const int memory = a->hurt;
    if (r == CLOCK_OK && !good)
        clock_restore(&a->c, hw);
    if (good && m > M_RATED && clock_hop(&a->c, hw, M_RATED) != CLOCK_OK) {
        clock_restore(&a->c, hw);
        good = 0;
    }
    const int refused = r == CLOCK_REFUSED_ODD || r == CLOCK_OS_CHANGED;     /* nothing was tried */
    if (!good && !refused && m > from && (!a->blocked || m < a->blocked))
        a->blocked = m;
    app_look(a);
    if (good && keep_marker)
        return 1;
    a->trying = 0;
    /* memory that changed: no file is written, so the marker stays and blocks at the next start */
    const int kept = m < from || save_state(a);
    if (!refused)
        note(a, memory ? H_MEMORY : good ? H_OK : H_FAILED, from, m);

    if (good && kept)
        snprintf(a->message, sizeof a->message, "Now at %u MHz. It stays when you leave Tempo.", M_MHZ(m));
    else if (good)
        snprintf(a->message, sizeof a->message, "Now at %u MHz, but Tempo couldn't save its notes. It will be blocked next time.", M_MHZ(m));
    else if (memory)
        snprintf(a->message, sizeof a->message, "%u MHz damaged memory. Press reset now and don't save anything.", M_MHZ(m));
    else if (r == CLOCK_OS_CHANGED)
        snprintf(a->message, sizeof a->message, "The calculator changed the speed itself just now. Try again.");
    else if (r == CLOCK_REFUSED_ODD)
        for (int i = ODD_BITS - 1; i >= 0; i--) {
            if (a->c.odd & (1u << i))
                snprintf(a->message, sizeof a->message, "Nothing was changed: %s. Try again.", ODD_TEXT[i]);
        }
    else
        snprintf(a->message, sizeof a->message, "%u MHz didn't work. It runs at %u MHz now.%s", M_MHZ(m), M_MHZ(a->now),
                 a->c.stuck ? " Turn the calculator off and on." : "");
    a->bad_news = !(good && kept);
    a->locked |= memory || a->c.stuck;
    if (a->now > M_RATED) {
        a->locked = a->bad_news = 1;
        snprintf(a->message, sizeof a->message, "It is stuck at %u MHz. Press reset now and don't save anything.", M_MHZ(a->now));
    }
    return good;
}

int app_fix(App *a)
{
    if (a->locked)
        return 0;                            /* (why is in the message already) */
    const unsigned from = a->now;
    a->chosen = M_RATED;
    if (app_blocked(a, M_RATED)) {
        say(a, 1, "396 MHz is blocked: it stopped the calculator. Open tempo to allow it.");
        return 0;
    }
    if (!set_speed(a, M_RATED, 0))
        return 0;
    if (from != M_RATED && !a->bad_news)
        snprintf(a->message, sizeof a->message, "Now at 396 MHz. It was at %u.", M_MHZ(from));
    return 1;
}

/* ---- comparing 288 and 396 MHz ---- */
#define JOB_TIME (FREE_HZ / 2)               /* for each job at each speed */

static int go_to(App *a, unsigned m)
{
    app_look(a);
    return a->now == m || (set_speed(a, m, 0) && !a->bad_news);
}

static int time_jobs(App *a, unsigned m, unsigned *rate)
{
    const ProbeHw *const r = &a->hw->clock->r;
    snprintf(a->message, sizeof a->message, "Working at %u MHz...", M_MHZ(m));
    a->bad_news = 0, a->busy = 1;
    a->hw->show(a);
    a->busy = 0;
    for (int j = 0; j < JOBS; j++) {
        const uint32_t t0 = ticks_now(r);
        uint32_t n = 0, took;
        do
            a->hw->job((Job)j), n++;
        while ((took = ticks_since(r, t0)) < JOB_TIME && n < 10000);
        rate[j] = (unsigned)((uint64_t)n * FREE_HZ * 1000 / (took ? took : 1));
    }
    app_look(a);
    if (a->now == m && clock_near(a->khz, m))
        return 1;
    say(a, 1, "The calculator changed the speed itself just now. Try again.");
    return 0;
}

/* First at the speed it has, if that is one of the two; the speed found is back at the end. */
static void compare(App *a)
{
    app_look(a);
    const unsigned was = a->now;
    if (app_blocked(a, M_RATED)) {
        say(a, 1, "396 MHz is blocked, so there is nothing to compare. Press Del to allow it again.");
        return;
    }
    if (!save_state(a)) {                    /* (or it could get down to 288 and not up again) */
        say(a, 1, "Tempo can't save its notes in this folder, so nothing was changed.");
        return;
    }
    Compared c;
    for (int i = 0; i < 2; i++) {
        const int full = (was == M_RATED) ^ i;
        const unsigned m = full ? M_RATED : M_USB;
        if (!go_to(a, m) || !time_jobs(a, m, full ? c.full : c.slow))
            return;
    }
    if (!go_to(a, was))
        return;
    a->compared = c;
    a->compare_open = 1;
    snprintf(a->message, sizeof a->message, was == M_RATED ? "It runs at 396 MHz." : "Back at %u MHz, as before.", M_MHZ(was));
    a->bad_news = 0;
}

const char *app_program_name(const Program *p)
{
    static char s[PATH_MAX_];
    snprintf(s, sizeof s, "%s", name_in(p->path));
    char *const dot = strstr(s, ".tns");
    if (dot)
        *dot = 0;
    return s;
}

/* The program in the list, at its speed; 396 MHz again when it ends. Above 396 the speed is tried
 * here first, and the marker stays until the program has ended: whatever stops the calculator
 * meanwhile blocks that speed. */
static void run_program(App *a)
{
    static const char *const WHY[] = {"", "it or the calculator set another speed itself", "the screen didn't follow",
                                      "a change of speed failed", "it calls the calculator in a way Tempo doesn't know"};
    const ClockHw *hw = a->hw->clock;
    if (a->at >= a->count || a->locked)
        return;
    const Program *const p = &a->programs[a->at];
    const unsigned m = p->m, base = m < M_RATED ? m : M_RATED;
    if (app_blocked(a, m)) {
        snprintf(a->message, sizeof a->message, a->single ? "%u MHz is blocked: it stopped the calculator. Open tempo to allow it." :
                 "%u MHz is blocked. Press Del to allow it again.", M_MHZ(m));
        a->bad_news = 1;
        return;
    }
    if (!a->hw->known()) {
        say(a, 1, "This Ndless isn't the one Tempo knows, so it doesn't start programs.");
        return;
    }
    if (a->unsaved && !save_programs(a)) {
        say(a, 1, "Tempo can't save its notes in this folder, so nothing was started.");
        return;
    }
    app_look(a);
    if (a->now != base && (!set_speed(a, base, 0) || a->bad_news))
        return;
    a->c.owned = 0;                          /* 396 is what to come back to, whatever was found before */
    if (m > M_RATED && !set_speed(a, m, 1))
        return;
    snprintf(a->message, sizeof a->message, "Starting %s...", app_program_name(p));
    a->bad_news = 0, a->busy = 1;
    a->hw->show(a);
    a->busy = 0;
    memset(&a->ran, 0, sizeof a->ran);
    a->hw->fill(++a->seed);                  /* a megabyte that nobody should touch meanwhile */
    const uint32_t began = hw->r.rd(RTC_SECONDS);
    const int ret = a->hw->run(p->path, &a->c, m, &a->ran);
    app_look(a);
    const uint32_t counted = a->ran.fast + a->ran.slow;
    a->sum = (Summary){m, hw->r.rd(RTC_SECONDS) - began, a->now, -1, a->ran.raised ? a->ran.raised - 1 : 0};
    if (m > M_RATED && counted && !a->ran.moved)
        a->sum.percent = (int)((uint64_t)a->ran.fast * 100 / counted);
    if (a->now > M_RATED)
        clock_restore(&a->c, hw);
    app_look(a);
    a->hurt |= a->hw->wrong(a->seed) != 0;
    if (a->hurt || a->now > M_RATED) {       /* no file is written, so the marker stays */
        a->locked = a->bad_news = 1;
        if (a->hurt)
            snprintf(a->message, sizeof a->message, "Memory changed while %s ran. Press reset now and don't save anything.", app_program_name(p));
        else
            snprintf(a->message, sizeof a->message, "It is stuck at %u MHz. Press reset now and don't save anything.", M_MHZ(a->now));
        return;
    }
    if (a->now < M_RATED && !app_blocked(a, M_RATED) && !set_speed(a, M_RATED, 0))    /* normal speed again */
        return;
    a->locked |= a->c.stuck;
    a->trying = 0;
    const int kept = m <= M_RATED || save_state(a);
    if (ret != 0xDEAD)
        note(a, H_RAN, m, a->now);
    a->bad_news = 1;
    a->summary_open = ret != 0xDEAD;
    if (ret == 0xDEAD)
        snprintf(a->message, sizeof a->message, "%s couldn't be started.", app_program_name(p));
    else if (a->ran.not_lowered)
        snprintf(a->message, sizeof a->message, "%s ended. Going down to 396 MHz failed %u times while it ran, so check its files.", app_program_name(p), a->ran.not_lowered);
    else if (a->ran.gave_up)
        snprintf(a->message, sizeof a->message, "%s ended. It didn't stay at %u MHz: %s.", app_program_name(p), M_MHZ(m), WHY[a->ran.gave_up]);
    else if (a->ran.moved)
        snprintf(a->message, sizeof a->message, "%s ended. It didn't stay at %u MHz: %s.", app_program_name(p), M_MHZ(m), WHY[GAVE_OS_MOVED]);
    else if (m > M_RATED && !a->ran.raised)
        snprintf(a->message, sizeof a->message, "%s ended. It ran at 396 MHz: its start wasn't seen.", app_program_name(p));
    else if (!kept)
        snprintf(a->message, sizeof a->message, "%s ended, but Tempo couldn't save its notes. %u MHz will be blocked next time.", app_program_name(p), M_MHZ(m));
    else {
        if (m <= M_RATED && a->sum.end_m != m)
            snprintf(a->message, sizeof a->message, "It was at %u MHz when it ended. It is at %u now.", M_MHZ(a->sum.end_m), M_MHZ(a->now));
        else
            snprintf(a->message, sizeof a->message, "The calculator is at %u MHz now.", M_MHZ(a->now));
        a->bad_news = 0;
    }
    if (ret != 0xDEAD && !a->single)
        now_used(a);
}

int app_shortcut(App *a, const char *path, unsigned m)
{
    Program *const p = &a->programs[0];
    a->single = 1;
    if (a->locked)
        return 0;                            /* (why is in the message already) */
    *p = (Program){"", m, 0, 0};
    snprintf(p->path, sizeof p->path, "%s", path);
    a->total = a->count = 1, a->at = 0;
    if (strlen(path) >= sizeof p->path || !a->hw->there(path)) {
        snprintf(a->message, sizeof a->message, "%s isn't where it was. Open tempo and make a new shortcut.", app_program_name(p));
        a->bad_news = 1;
        return 0;
    }
    if (m < M_USB || m > a->fastest) {
        snprintf(a->message, sizeof a->message, "This calculator isn't tested for %u MHz. Run tempo_limit first.", M_MHZ(m));
        a->bad_news = 1;
        return 0;
    }
    run_program(a);
    a->summary_open = 0;
    return !a->bad_news;
}

/* ---- the menu in the programs ---- */
int app_doings(const App *a, Doing *d)
{
    int n = 0;
    if (a->at < a->count) {
        d[n++] = DO_SHORTCUT;
        d[n++] = a->programs[a->at].hidden ? DO_UNHIDE : DO_HIDE;
    }
    if (a->total && a->programs[a->total - 1].hidden)
        d[n++] = a->show_hidden ? DO_LEAVE_OUT : DO_SHOW_HIDDEN;
    return n;
}

void app_shortcut_name(const Program *p, char *s, int size)
{
    snprintf(s, (size_t)size, "%s_%u", app_program_name(p), M_MHZ(p->m));
}

/* Beside the program, where it is easy to find. */
static void make_shortcut(App *a)
{
    const Program *const p = &a->programs[a->at];
    char name[PATH_MAX_ + 8], at[2 * PATH_MAX_ + 16];
    app_shortcut_name(p, name, sizeof name);
    a->bad_news = 1;
    if (app_blocked(a, p->m)) {
        snprintf(a->message, sizeof a->message, "%u MHz is blocked. Press Del to allow it again.", M_MHZ(p->m));
        return;
    }
    if (snprintf(at, sizeof at, "%.*s%s.tns", (int)(name_in(p->path) - p->path), p->path, name) >= PATH_MAX_) {
        say(a, 1, "The shortcut's name would be too long.");
        return;
    }
    const ShortcutMade made = may_write(a) ? a->hw->shortcut(at, p->path, p->m) : SHORT_FAILED;
    if (made == SHORT_TAKEN)
        snprintf(a->message, sizeof a->message, "There is another %.120s already, so nothing was made.", name);
    else if (made == SHORT_FAILED)
        snprintf(a->message, sizeof a->message, "The shortcut couldn't be saved.");
    else {
        snprintf(a->message, sizeof a->message, "Made %.110s, in the same folder. Open it to start at %u MHz.", name, M_MHZ(p->m));
        a->bad_news = 0;
    }
}

static void menu_key(App *a, AppKey key)
{
    Doing d[DOINGS];
    const int n = app_doings(a, d);
    if (key == K_UP && a->more_at > 0)
        a->more_at--;
    else if (key == K_DOWN && a->more_at + 1 < n)
        a->more_at++;
    else if (key == K_LEAVE || key == K_MENU)
        a->more_open = 0;
    else if (key == K_SET && a->more_at < n) {
        a->more_open = 0;
        Program *const p = &a->programs[a->at];
        switch (d[a->more_at]) {
        case DO_SHORTCUT:
            make_shortcut(a);
            break;
        case DO_HIDE:                        /* the cursor stays where it is, on the next one */
            p->hidden = 1;
            p->used = 0, a->unsaved = 1;
            snprintf(a->message, sizeof a->message, "%s is hidden. Nothing was deleted.", app_program_name(p));
            a->bad_news = 0;
            arrange(a);
            break;
        case DO_UNHIDE: {
            char path[PATH_MAX_];
            p->hidden = 0, a->unsaved = 1;
            memcpy(path, p->path, sizeof path);
            arrange(a);
            for (int i = 0; i < a->count; i++)
                if (!strcmp(a->programs[i].path, path))
                    a->at = i;
            break;
        }
        case DO_SHOW_HIDDEN:
        case DO_LEAVE_OUT:
            a->show_hidden ^= 1;
            arrange(a);
            if (a->show_hidden)              /* to the first of them */
                for (a->at = 0; !a->programs[a->at].hidden; a->at++)
                    ;
            break;
        }
    }
}

/* To the next program that begins with that letter, and round again. */
static void to_letter(App *a, char c)
{
    for (int i = 1; i <= a->count; i++) {
        const int k = (a->at + i) % a->count;
        if ((name_in(a->programs[k].path)[0] | 32) == c) {
            a->at = k;
            return;
        }
    }
}

static void programs_key(App *a, AppKey key)
{
    Program *const p = a->at < a->count ? &a->programs[a->at] : 0;
    if (a->more_open) {
        menu_key(a, key);
        return;
    }
    if (key == K_MENU) {
        a->more_open = a->total > 0;
        a->more_at = 0, a->message[0] = 0;
        return;
    }
    if (key >= K_A)
        to_letter(a, (char)('a' + key - K_A));
    if (key == K_LEAVE || key == K_PROGRAMS) {
        if (a->unsaved && !save_programs(a)) {
            say(a, 1, "Tempo couldn't save the programs' speeds.");
            a->unsaved = 0;              /* (said once; Esc again closes) */
            return;
        }
        a->programs_open = 0, a->message[0] = 0;
    } else if (key == K_UP && a->at > 0)
        a->at--;
    else if (key == K_DOWN && a->at + 1 < a->count)
        a->at++;
    else if (key == K_LEFT && p && p->m > M_USB)
        p->m--, a->unsaved = 1;
    else if (key == K_RIGHT && p && p->m < a->fastest)
        p->m++, a->unsaved = 1;
    else if (key == K_SET)
        run_program(a);
    if (key == K_UP || key == K_DOWN || key == K_LEFT || key == K_RIGHT || key >= K_A)
        a->message[0] = 0;
}

void app_end(App *a)
{
    if (a->unsaved)
        save_programs(a);
}

void app_key(App *a, AppKey key)
{
    if (key >= K_A && (!a->programs_open || a->history_open)) {          /* letters are names' only in the programs */
        const char c = (char)('a' + key - K_A);
        key = c == 'p' ? K_PROGRAMS : c == 'h' ? K_HISTORY : c == 'c' ? K_COMPARE : K_NONE;
    }
    if (a->summary_open || (a->compare_open && key != K_SET && key != K_COMPARE)) {
        if (key != K_NONE) {                 /* back to where it was opened */
            a->summary_open = a->compare_open = 0;
            if (!a->bad_news)
                a->message[0] = 0;
        }
        return;
    }
    if (key == K_LEAVE && !a->history_open && !a->programs_open)
        a->leave = 1;
    if (a->compare_open || (key == K_COMPARE && !a->locked && !a->history_open && !a->programs_open)) {
        if (key == K_NONE)
            return;
        a->compare_open = 0;
        compare(a);
    } else if (key == K_HISTORY)
        a->history_open ^= 1, a->history_at = 0;
    else if (a->history_open) {
        if (key == K_UP && a->history_at > 0)
            a->history_at--;
        else if (key == K_DOWN && a->history_at + HISTORY_ROWS < a->lines)
            a->history_at++;
        else if (key != K_NONE && key != K_UP && key != K_DOWN)
            a->history_open = 0;
    } else if (key == K_PROGRAMS && !a->locked && !a->programs_open) {
        if (!a->listed) {
            say(a, 0, "Looking for programs...");
            a->busy = 1, a->hw->show(a), a->busy = 0;
            load_programs(a);
            a->listed = 1;
        }
        a->programs_open = 1, a->message[0] = 0;
    } else if (a->programs_open && (key != K_ALLOW || a->more_open))
        programs_key(a, key);
    else if (key == K_LEFT || key == K_RIGHT) {
        if (key == K_LEFT && a->chosen > M_USB)
            a->chosen--;
        else if (key == K_RIGHT && a->chosen < M_RATED)
            a->chosen++;
        if (!a->locked)
            a->message[0] = 0;               /* it was about the speed before */
    } else if (key == K_SET)
        set_speed(a, a->chosen, 0);
    else if (key == K_ALLOW && a->blocked && !a->locked) {
        const unsigned was = a->blocked;
        a->blocked = 0;
        if (!save_state(a)) {
            a->blocked = was;
            say(a, 1, "Tempo couldn't save that, so the speed stays blocked.");
            return;
        }
        note(a, H_ALLOWED, 0, was);
        snprintf(a->message, sizeof a->message, "All speeds up to %u MHz are allowed again.", M_MHZ(a->fastest));
        a->bad_news = 0;
    }
}
