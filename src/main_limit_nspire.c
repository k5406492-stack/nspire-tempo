/* tempo_limit.tns: the stability test on the calculator, above 396 MHz. See limit.h.
 * Built with LIMIT_KEYS it is the same program with its keys in limit_keys.txt.tns: e s l n x, p
 * keeps the picture. e and l try 396 instead of the real speed; E and L are the real ones. */
#include <os.h>
#include <libndls.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hw_read_nspire.h"
#include "hw_switch_nspire.h"
#include "limit.h"
#include "parts.h"

static uint16_t picture[PW * PH];
static char folder[256], check[8192], log_text[8000];
static Limit limit;

static const char *path(const char *name)
{
    static char p[340];
#ifdef LIMIT_KEYS                       /* notes of its own */
    if (strncmp(name, "limit_keys", 10)) {
        snprintf(p, sizeof p, "%stest_%s", folder, name);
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
    return ok && len < (int)sizeof check && load(name, check, sizeof check) == len && !memcmp(buf, check, (size_t)len);
}

static void banner(uint16_t *p)
{
    char s[80];
    if (limit.testing)
        snprintf(s, sizeof s, "%u MHz: %u of %u s. Hold Esc to stop.", M_MHZ(limit.m), limit.done, limit.seconds);
    else
        snprintf(s, sizeof s, "Limit test: at 396 MHz");
    paint_box(p, 0, 0, PW, 22, CARD);
    paint_text(p, &FONT_BOLD, 8, 3, s, TEXT);
}
/* over the finished picture, whose checksum is already taken; the next one is drawn from nothing */
static void show_scene(uint16_t *p) { banner(p); lcd_blit(p, SCR_320x240_565); }
static void show(const Limit *l) { (void)l; }
static void words(const char *text, uint16_t colour)
{
    paint_box(picture, 0, 0, PW, PH, BACK);
    paint_lines(picture, &FONT_BOLD, 14, 60, PW - 28, text, colour);
    lcd_blit(picture, SCR_320x240_565);
}

static unsigned room;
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

static unsigned longest_piece(void)      /* KB, to 64 */
{
    unsigned lo = 0, hi = 1024;
    while (lo + 1 < hi) {
        const unsigned mid = (lo + hi) / 2;
        void *const p = malloc(mid * 65536);
        free(p);
        if (p)
            lo = mid;
        else
            hi = mid;
    }
    return lo * 64;
}

static uint32_t seconds(void) { return HW_READ.rd(RTC_SECONDS); }
static int learn(Text *t)
{
    const int bad = stress_learn() + scenes_learn();
    text_add(t, "memory: %u KB free before\nanswers:", room);
    for (int i = 0; i < CODE_SEEDS; i++)
        text_add(t, " %08X", (unsigned)stress_code_sum[i]);
    for (int i = 0; i < SCENES; i++)
        text_add(t, " %08X", (unsigned)scenes_sum[i]);
    text_add(t, " %08X\n", (unsigned)scenes_world);
    return bad;
}
static int one_round(int i, Wrong *w)
{
    return stress_patterns(i, w) && stress_copies(i, w) && stress_code(i, w) && scenes_round(show_scene, w);
}
static const uint32_t *os(void) { return (const uint32_t *)OS_START; }
static void note(void) { os_note(os()); }
static unsigned settle(void) { return os_settle(os()); }
static int same(Wrong *w) { return os_same(os(), w); }

static void tell(const char *text)       /* the OS's own box (see main_trial_nspire.c) */
{
    static char title16[2 * 16], text16[2 * 320];
    static const char *dlg[] = {"DLG", 0};
    ascii2utf16(title16, "Tempo limit", sizeof title16);
    ascii2utf16(text16, text, sizeof text16);
    const int was = TCT_Local_Control_Interrupts(0);
    show_dialog_box2_(0, title16, text16, dlg);
    TCT_Local_Control_Interrupts(was);
}

/* ---- by hand ---- */
#ifdef LIMIT_KEYS
static char typed[64];
static int typed_at, real;
static char next_key(void)
{
    const char c = typed[typed_at];
    if (c)
        typed_at++;
    if (c == 'p') {
        static int shots;
        char name[30];
        snprintf(name, sizeof name, "limit_shot%d.bin.tns", ++shots);
        FILE *f = fopen(path(name), "wb");
        if (f) {
            fwrite(picture, 1, sizeof picture, f);
            fclose(f);
        }
    }
    real = c == 'E' || c == 'L';
    return !c ? 'x' : real ? c | 32 : c;
}
static int stop(void) { return typed[typed_at] == 's' && ++typed_at; }
static void read_keys(void) { load("limit_keys.txt.tns", typed, sizeof typed - 1); }
#define next_speed(l) (real || !limit_next(l) ? limit_next(l) : M_RATED)
#define long_speed(l) (real ? clock_fastest((l)->passed) : M_RATED)
#else
static void wait_ms(uint32_t ms)         /* not Ndless's msleep, which writes the tick timer */
{
    const uint32_t t0 = ticks_now(&HW_READ);
    while (ticks_since(&HW_READ, t0) < ms * 33)
        ;
}
static char next_key(void)
{
    while (any_key_pressed())            /* the last one, or the Enter that opened this */
        wait_ms(20);
    for (uint32_t idle = 0;; idle++) {
        if (isKeyPressed(KEY_NSPIRE_ENTER)) return 'e';
        if (isKeyPressed(KEY_NSPIRE_L)) return 'l';
        if (isKeyPressed(KEY_NSPIRE_N)) return 'n';
        if (isKeyPressed(KEY_NSPIRE_ESC) || idle > 180 * 50) return 'x';     /* three minutes without a key: the battery */
        wait_ms(20);
    }
}
static int stop(void) { return isKeyPressed(KEY_NSPIRE_ESC); }
static void read_keys(void) {}
#define next_speed(l) limit_next(l)
#define long_speed(l) clock_fastest((l)->passed)
#endif

static void by_hand(const LimitHw *hw)
{
    limit_open(&limit, hw, log_text, sizeof log_text);
    read_keys();
    for (;;) {
        limit_draw(&limit, picture);
        lcd_blit(picture, SCR_320x240_565);
        const char k = next_key();
        const unsigned next = next_speed(&limit), most = long_speed(&limit);
        const int may = !limit.over && !limit.damaged;
        if (k == 'x')
            break;
        if (k == 'n' && (limit.damaged || (may && !limit_next(&limit))))
            limit_new(&limit);
        const unsigned m = k == 'e' ? next : k == 'l' && may && clock_fastest(limit.passed) > M_RATED ? most : 0;
        if (!m)
            continue;
        words("Getting the right answers at 396 MHz...", TEXT);
        limit_step(&limit, m, k == 'l' ? LONG_SECONDS : STEP_SECONDS);
        if (limit.hurt) {                /* the OS isn't given a chance to save anything */
            limit_draw(&limit, picture);
            lcd_blit(picture, SCR_320x240_565);
            for (;;)
                ;
        }
    }
#ifndef LIMIT_KEYS
    while (any_key_pressed())            /* so that Esc doesn't reach the OS too */
        ;
#endif
}

/* A script from the PC that hasn't been used? */
static int has_script(void)
{
    char s[8] = "";
    return load(LIMIT_SCRIPT, s, sizeof s - 1) > 0 && strncmp(s, "used", 4);
}

int main(int argc, char **argv)
{
    static const LimitHw HW = {&HW_SWITCH, load, store, show, seconds, learn, one_round, note, settle, same, 0};
    static LimitHw hand;
    if (argc < 1 || !argv[0])
        return 0;
    const char *slash = strrchr(argv[0], '/');
    snprintf(folder, sizeof folder, "%.*s", slash ? (int)(slash - argv[0] + 1) : 0, argv[0]);
    if (!lcd_init(SCR_320x240_565))
        return 0;
    words("Limit test: getting ready...", TEXT);
    room = memory_left();
    const unsigned piece = longest_piece();
    /* the world first: it needs the longest piece */
    const int no_scenes = scenes_init(), no_stress = no_scenes || stress_init(hw_caches);
    if (no_stress) {
        stress_done();
        if (!no_scenes)
            scenes_done();
        snprintf(limit.message, sizeof limit.message, "Not enough memory: %u KB free, %u of it in one piece. Press the reset button, start Ndless and open this first.",
                 room, piece);
        lcd_init(SCR_TYPE_INVALID);
        tell(limit.message);
        return 0;
    }
    if (!has_script()) {
        hand = HW, hand.stop = stop;
        by_hand(&hand);
        scenes_done();
        stress_done();
        lcd_init(SCR_TYPE_INVALID);
        return 0;
    }
    const int result = limit_run(&limit, &HW, log_text, sizeof log_text);
    if (limit.trapped) {                 /* the OS isn't given a chance to save anything */
        words(limit.message, RED);
        for (;;)
            ;
    }
    scenes_done();
    stress_done();
    lcd_init(SCR_TYPE_INVALID);
    if (result != LIMIT_PASSED)
        tell(limit.message);
    return 0;
}
