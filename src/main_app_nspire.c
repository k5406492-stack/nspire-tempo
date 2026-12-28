/* Tempo on the calculator: tempo.tns. The screen, the keys and the files; app.c does the rest.
 *
 * Built with TEMPO_SCRIPT it is tempo_selftest.tns: the same program with its keys read from
 * tempo_script.txt.tns, notes of its own (test_...), and a log, so that it can be tried without
 * anyone at the calculator.
 *
 * Built with TEMPO_FIX it is tempo_396.tns: normal speed at once, a look at how that went, and away.
 * It shares Tempo's notes, so a speed that stopped the calculator is blocked for both. */
#include <os.h>
#ifndef TEMPO_FIX
#include <dirent.h>
#endif
#include <libndls.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "app.h"
#include "hw_guard_nspire.h"
#include "hw_read_nspire.h"
#include "hw_switch_nspire.h"
#include "paint.h"
#include "probe.h"

#define IDLE_LEAVE 180u                  /* seconds without a key: leave, for the battery */

static uint16_t picture[PW * PH];
static char folder[256], check[4096 * 4];
static App app;
#ifndef TEMPO_FIX
static const char *self;
#endif

/* by the whole path: the OS's own boxes change the current folder */
static const char *path(const char *name)
{
    static char p[340];
#ifdef TEMPO_SCRIPT
    if (!strncmp(name, "tempo_", 6) && strcmp(name, "tempo_script.txt.tns")) {
        snprintf(p, sizeof p, "%stest_%s", folder, name + 6);
        return p;
    }
#endif
    snprintf(p, sizeof p, "%s%s", folder, name);
    return p;
}

static int load(const char *name, char *buf, int size)
{
    FILE *f = fopen(path(name), "rb");
    if (!f)
        return -1;
    const int n = (int)fread(buf, 1, (size_t)size, f);
    fclose(f);
    return n;
}

static int store(const char *name, const char *buf, int len)
{
    FILE *f = fopen(path(name), "wb");
    if (!f)
        return 0;
    int ok = (int)fwrite(buf, 1, (size_t)len, f) == len;
    ok &= !fclose(f);
    return ok && len <= (int)sizeof check && load(name, check, sizeof check) == len && !memcmp(buf, check, (size_t)len);
}

#ifdef TEMPO_SCRIPT
static uint32_t slowest;                /* drawing, 1/32768 s */
#endif
static void show(const App *a)
{
#ifdef TEMPO_SCRIPT
    const uint32_t t0 = ticks_now(&HW_READ);
#endif
#ifdef TEMPO_FIX
    app_draw_fix(a, picture);
#else
    app_draw(a, picture);
#endif
#ifdef TEMPO_SCRIPT
    const uint32_t took = ticks_since(&HW_READ, t0);
    if (took > slowest)
        slowest = took;
#endif
    lcd_blit(picture, SCR_320x240_565);
}

#ifndef TEMPO_FIX
/* ---- the programs in the calculator ---- */
#define FOLDERS_DEEP 6

/* Does it begin as Ndless's programs do? Reads its first four bytes. */
static int is_program(const char *at)
{
    char mark[4] = {0};
    FILE *f = fopen(at, "rb");
    if (!f)
        return 0;
    const size_t n = fread(mark, 1, sizeof mark, f);
    fclose(f);
    return n == 4 && (!memcmp(mark, "PRG", 4) || !memcmp(mark, "Zehn", 4) || !memcmp(mark, "bFLT", 4));
}

/* Ndless's own folder is never looked into, and its resources never opened wherever they are. */
static int list_in(const char *in, int deep, Program *p, int n, int max)
{
    DIR *d = opendir(in);
    if (!d)
        return n;
    for (struct dirent *e; n < max && (e = readdir(d));) {
        const char *const name = e->d_name;
        char at[PATH_MAX_];
        struct stat s;
        if (name[0] == '.' || !strncmp(name, "ndless", 6) || !strcmp(name, "phoenix"))
            continue;
        if (snprintf(at, sizeof at, "%s%s%s", in, in[strlen(in) - 1] == '/' ? "" : "/", name) >= (int)sizeof at || stat(at, &s))
            continue;
        const char *const dot = strrchr(name, '.');
        if (S_ISDIR(s.st_mode)) {
            if (deep < FOLDERS_DEEP)
                n = list_in(at, deep + 1, p, n, max);
        } else if (dot && !strcmp(dot, ".tns") && strcmp(at, self) && strncmp(name, "tempo", 5) && is_program(at))
            memcpy(p[n++].path, at, sizeof at);
    }
    closedir(d);
    return n;
}
static int by_name(const void *a, const void *b)
{
    const char *const x = ((const Program *)a)->path, *const y = ((const Program *)b)->path;
    const int r = strcasecmp(strrchr(x, '/'), strrchr(y, '/'));
    return r ? r : strcmp(x, y);
}
static int list(Program *p, int max)
{
    const int n = list_in(get_documents_dir(), 0, p, 0, max);
    qsort(p, (size_t)n, sizeof *p, by_name);
    return n;
}

static int run(const char *what, Clock *c, unsigned m, GuardNotes *notes)
{
    lcd_init(SCR_TYPE_INVALID);
    const int ret = hw_guard_run(what, c, m, notes);
    lcd_init(SCR_320x240_565);
    return ret;
}

static void job(Job j)
{
    static uint8_t copied[COPY_BYTES];
    _Static_assert(sizeof copied == sizeof picture, "the whole picture");
    if (j == JOB_DRAW)
        app_draw_sample(picture);
    else {
        memcpy(copied, picture, sizeof copied);
        __asm__ volatile("" : : "r"(copied) : "memory");     /* nobody reads it: without this it isn't copied at all */
    }
}
#endif

static void tell(const char *text)       /* the OS's own box (see main_trial_nspire.c) */
{
    static char title16[2 * 16], text16[2 * 128];
    static const char *dlg[] = {"DLG", 0};
    ascii2utf16(title16, "Tempo", sizeof title16);
    ascii2utf16(text16, text, sizeof text16);
    const int was = TCT_Local_Control_Interrupts(0);
    show_dialog_box2_(0, title16, text16, dlg);
    TCT_Local_Control_Interrupts(was);
}

static void wait_ms(uint32_t ms)         /* not Ndless's msleep, which writes the tick timer */
{
    const uint32_t t0 = ticks_now(&HW_READ);
    while (ticks_since(&HW_READ, t0) < ms * 33)
        ;
}

#ifdef TEMPO_SCRIPT
static char script[400], log_text[15000];
static Text out = {log_text, sizeof log_text, 0};
static int at, die, spoil;

static void test_fill(uint32_t seed)
{
    if (die && ++die == 3) {             /* gone in the middle of the test, as far as files can tell */
        text_add(&out, "stopped here on purpose\nend: killed\n");
        store("tempo_log.txt.tns", log_text, (int)out.len);
        hw_pattern_done();
        lcd_init(SCR_TYPE_INVALID);
        exit(0);
    }
    hw_pattern_fill(seed);
}
static uint32_t test_wrong(uint32_t seed) { return hw_pattern_wrong(seed) + (uint32_t)(spoil && ++spoil == 3); }

static unsigned memory_left(void)        /* KB, in pieces of 64 */
{
    static void *piece[1024];
    unsigned n = 0;
    while (n < 1024 && (piece[n] = malloc(65536)) != 0)
        n++;
    for (unsigned i = n; i-- > 0;)
        free(piece[i]);
    return n * 64;
}

static AppKey next_key(void)
{
    static const char LETTERS[] = "?lrsahxoudc";         /* in AppKey's order */
    const GuardNotes *const g = &app.ran;
    if (app.programs_open && app.at < app.count)
        text_add(&out, "  program %d of %d, x%u of at most x%u: %s\n", app.at + 1, app.count, app.programs[app.at].m, app.fastest, app.programs[app.at].path);
    if (app.summary_open)
        text_add(&out, "  summary: x%u for %u s, x%u at the end, %d%% of the time, %u times down; %u and %u counts, moved %d\n", app.sum.m, app.sum.seconds,
                 app.sum.end_m, app.sum.percent, app.sum.downs, (unsigned)g->fast, (unsigned)g->slow, g->moved);
    if (app.compare_open)
        text_add(&out, "  compared, thousandths a second: drawing %u and %u, copying %u and %u\n", app.compared.slow[JOB_DRAW], app.compared.full[JOB_DRAW],
                 app.compared.slow[JOB_COPY], app.compared.full[JOB_COPY]);
    if (g->calls) {
        text_add(&out, "  ran: raised %u, lowered %u, calls %u, slow ones %u, not lowered %u, screen moved %u, longest change %u, gave up %d\n",
                 g->raised, g->lowered, g->calls, g->slow_calls, g->not_lowered, g->screen_moved, g->longest, g->gave_up);
        text_add(&out, "  memory: %u KB free\n", memory_left());
        app.ran.calls = 0;
        if (!app.hurt)
            store("tempo_log.txt.tns", log_text, (int)out.len);
    }
    text_add(&out, "  now x%u, measured %u kHz, chosen x%u, blocked %u, trying %u, lines %d, locked %d, odd %03X, timer %05X: %s\n", app.now,
             (unsigned)app.khz, app.chosen, app.blocked, app.trying, app.lines, app.locked,
             (unsigned)app.c.odd, (unsigned)clock_timer_saw, app.message);
    for (;;) {
        const char c = script[at];
        if (!c)
            return K_LEAVE;
        at++;
        if (c == '[') {                  /* [name]: go to that program */
            const int n = (int)strcspn(script + at, "]");
            for (int i = 0; i < app.count; i++) {
                const char *const name = strrchr(app.programs[i].path, '/') + 1;
                if (!strncmp(name, script + at, (size_t)n) && !strcmp(name + n, ".tns"))
                    app.at = i;
            }
            at += n + (script[at + n] != 0);
            continue;
        }
        const char *k = strchr(LETTERS, c);
        if (c == '\n' || c == '\r')
            continue;
        text_add(&out, "key %c\n", c);
        if (k)
            return (AppKey)(k - LETTERS);
        if (c == 'k')
            die = 1;
        if (c == 'm')
            spoil = 1;
        if (c == 'w')
            wait_ms(1000);
        if (c == 'p') {
            FILE *f = fopen(path("tempo_shot.bin.tns"), "wb");
            if (f) {
                fwrite(picture, 1, sizeof picture, f);
                fclose(f);
            }
        }
    }
}
#define test_or(a, b) a
#else
#define test_or(a, b) b
#endif

#ifdef TEMPO_FIX
#define SHOWN 3u                         /* seconds; with something to read, READ, or until a key */
#define READ 60u
static void leave_soon(uint32_t seconds)
{
    int held = 1;                        /* the Enter that opened it */
    for (uint32_t t = 0; t < seconds * 50; t++) {
        const int k = any_key_pressed() != 0;
        if (k && !held)
            break;
        held &= k;
        wait_ms(20);
    }
}
#elif !defined TEMPO_SCRIPT
static AppKey next_key(void)
{
    static const struct { const t_key *key; AppKey is; int repeats; } KEYS[] = {
        {&KEY_NSPIRE_LEFT, K_LEFT, 1}, {&KEY_NSPIRE_4, K_LEFT, 1}, {&KEY_NSPIRE_RIGHT, K_RIGHT, 1}, {&KEY_NSPIRE_6, K_RIGHT, 1},
        {&KEY_NSPIRE_ENTER, K_SET, 0}, {&KEY_NSPIRE_CLICK, K_SET, 0}, {&KEY_NSPIRE_DEL, K_ALLOW, 0},
        {&KEY_NSPIRE_H, K_HISTORY, 0}, {&KEY_NSPIRE_C, K_COMPARE, 0}, {&KEY_NSPIRE_P, K_PROGRAMS, 0}, {&KEY_NSPIRE_UP, K_UP, 1}, {&KEY_NSPIRE_8, K_UP, 1},
        {&KEY_NSPIRE_DOWN, K_DOWN, 1}, {&KEY_NSPIRE_2, K_DOWN, 1}, {&KEY_NSPIRE_ESC, K_LEAVE, 0}};
    static int held = 1, count;          /* held at the start: the Enter that opened Tempo */
    AppKey k = K_NONE;
    int repeats = 0;
    for (unsigned i = 0; i < sizeof KEYS / sizeof *KEYS && !k; i++)
        if ((isKeyPressed)(KEYS[i].key))
            k = KEYS[i].is, repeats = KEYS[i].repeats;
    if (!k) {
        held = 0;
        return K_NONE;
    }
    if (!held) {
        held = 1, count = 0;
        return k;
    }
    return repeats && ++count > 15 && count % 4 == 0 ? k : K_NONE;    /* 20 ms each */
}
#endif

int main(int argc, char **argv)
{
    static const AppHw HW = {&HW_SWITCH, test_or(test_fill, hw_pattern_fill), test_or(test_wrong, hw_pattern_wrong),
                             load, store, show,
#ifdef TEMPO_FIX
                             0, 0, 0, 0};    /* (only programs and the comparison need these) */
#else
                             list, hw_guard_known, run, job};
#endif
    if (argc < 1 || !argv[0])
        return 0;
#ifndef TEMPO_FIX
    self = argv[0];
#endif
    const char *slash = strrchr(argv[0], '/');
    snprintf(folder, sizeof folder, "%.*s", slash ? (int)(slash - argv[0] + 1) : 0, argv[0]);
#ifdef TEMPO_SCRIPT
    const int n = load("tempo_script.txt.tns", script, sizeof script - 1);
    if (n <= 0)
        return 0;
    text_add(&out, "Tempo self-test: %s\n", script);
    const uint32_t *const h = hw_guard_handler();
    text_add(&out, "Ndless's handler at %08X, hash %08X: %s\n", (unsigned)h, (unsigned)guard_handler_hash(h), hw_guard_known() ? "known" : "NOT KNOWN");
#endif
#ifdef TEMPO_SCRIPT
    text_add(&out, "screen:");           /* its settings, read only: Terrane shows its pictures straight only with 1425094C 03780D3F 00EF3802 0000392D */
    for (uint32_t i = 0; i < 12; i++)
        text_add(&out, " %08X", (unsigned)HW_READ.rd(0xC0000000u + i * 4));
    text_add(&out, "\n");
#endif
    if (hw_pattern_init()) {
        tell("Not enough memory. Nothing was changed.");
        return 0;
    }
    if (!lcd_init(SCR_320x240_565)) {
        hw_pattern_done();
        return 0;
    }
    app_start(&app, &HW);
#ifdef TEMPO_SCRIPT
    text_add(&out, "memory: %u KB free\n", memory_left());
#endif
    show(&app);
#ifdef TEMPO_FIX
    const int good = app_fix(&app) && !app.bad_news;
    show(&app);
    leave_soon(good ? SHOWN : READ);
#else
    uint32_t looked = ticks_now(&HW_READ), idle = 0;
    while (!app.leave && idle < IDLE_LEAVE) {
        const AppKey k = next_key();
        if (k) {
            idle = 0;
            app_key(&app, k);
            show(&app);
        } else if (ticks_since(&HW_READ, looked) > 32768) {
            looked = ticks_now(&HW_READ), idle++;
            app_look(&app);
            show(&app);
        }
        wait_ms(20);
    }
#endif
#ifdef TEMPO_SCRIPT
    text_add(&out, "slowest drawing: %u us\n", (unsigned)(slowest * 15625 / 512));
    text_add(&out, "end: done\n");
    if (!app.hurt)
        store("tempo_log.txt.tns", log_text, (int)out.len);
#else
    while (any_key_pressed())            /* so that Esc doesn't reach the OS too */
        ;
#endif
    hw_pattern_done();
    lcd_init(SCR_TYPE_INVALID);          /* the screen back to the OS */
    return 0;
}
