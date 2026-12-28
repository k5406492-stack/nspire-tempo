/* What Tempo looks like. Only reads the App. */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "parts.h"


static uint16_t speed_colour(const App *a, unsigned m)
{
    return app_blocked(a, m) ? RED : m > M_RATED ? AMBER : BLUE;
}
static void ending(uint16_t *p, const Font *f, int x, int y, const char *s, uint16_t c)
{
    paint_text(p, f, x - text_width(f, s), y, s, c);
}
/* s, a buffer of at least 4, in w pixels: its end becomes "..." if it is too long */
static void shorten(char *s, const Font *f, int w)
{
    if (text_width(f, s) <= w)
        return;
    size_t n = strlen(s);
    n = n < 3 ? 0 : n - 3;
    do {
        while (n && s[n - 1] == ' ')
            n--;
        strcpy(s + n, "...");
    } while (text_width(f, s) > w && n--);
}
/* ---- the speed ---- */
#define DIAL_Y 97
#define DIAL_R 62
/* the ten speeds' directions from the middle of the dial, 288 to 396 MHz */
static const int WAY[M_RATED - M_USB + 1][2] = {{-887, 512}, {-1022, 60}, {-940, -406}, {-658, -784}, {-236, -996},
                                                {236, -996}, {658, -784}, {940, -406}, {1022, 60}, {887, 512}};

static void draw_dial(const App *a, uint16_t *p, int x)
{
    char s[20];
    const int last = M_RATED - M_USB;
    const int at = a->now < M_USB ? 0 : a->now > M_RATED ? last : (int)(a->now - M_USB);
    paint_arc(p, x, DIAL_Y, DIAL_R, 5, WAY[0], WAY[last], EDGE);
    if (a->blocked && a->blocked <= M_RATED)
        paint_arc(p, x, DIAL_Y, DIAL_R, 5, WAY[a->blocked - M_USB], WAY[last], WINE);
    paint_arc(p, x, DIAL_Y, DIAL_R, 5, WAY[0], WAY[at], a->now > M_RATED ? RED : BLUE);
    for (int i = 0; i <= last; i++) {        /* a tick inside for each speed */
        const int u = x * 8 + 4 + WAY[i][0] * (DIAL_R - 12) / 128, v = DIAL_Y * 8 + 4 + WAY[i][1] * (DIAL_R - 12) / 128;
        paint_stroke(p, u, v, u, v, 10, app_blocked(a, M_USB + (unsigned)i) ? RED : i <= at ? TEXT : FAINT);
    }
    if (!a->locked) {                        /* the speed that Enter sets */
        const int *const w = WAY[a->chosen - M_USB];
        const int u = x * 8 + 4 + w[0] * DIAL_R / 128, v = DIAL_Y * 8 + 4 + w[1] * DIAL_R / 128;
        paint_stroke(p, u, v, u, v, 76, BACK);
        paint_stroke(p, u, v, u, v, 56, app_blocked(a, a->chosen) ? RED : TEXT);
    }
    snprintf(s, sizeof s, "%u", (unsigned)(a->khz + 500) / 1000);
    centred(p, &FONT_BIG, x, DIAL_Y - 29, s, TEXT);
    centred(p, &FONT_SMALL, x, DIAL_Y + 15, "MHz now", SOFT);
    centred(p, &FONT_SMALL, x - 54, DIAL_Y + 38, "288", SOFT);
    centred(p, &FONT_SMALL, x + 54, DIAL_Y + 38, "396", SOFT);
}

static void draw_choice(const App *a, uint16_t *p, int x, int w)
{
    char s[40];
    const int mid = x + w / 2, blocked = app_blocked(a, a->chosen);
    const uint16_t c = speed_colour(a, a->chosen);
    paint_round(p, x, 33, w, 114, 10, CARD);
    centred(p, &FONT_SMALL, mid, 40, "Set to", SOFT);
    snprintf(s, sizeof s, "%u", M_MHZ(a->chosen));
    centred(p, &FONT_SPEED, mid, 53, s, c);
    chevron(p, x + 19, 70, -1, a->chosen > M_USB ? TEXT : EDGE);
    chevron(p, x + w - 19, 70, 1, a->chosen < M_RATED ? TEXT : EDGE);
    if (blocked)
        snprintf(s, sizeof s, "Blocked");
    else if (a->chosen == M_RATED)
        snprintf(s, sizeof s, "Normal speed");
    else
        snprintf(s, sizeof s, "%u%% slower", ((M_RATED - a->chosen) * 200 / M_RATED + 1) / 2);
    centred(p, &FONT_SMALL, mid, 88, s, blocked ? RED : SOFT);
    if (blocked)
        button(p, x + 10, 111, w - 20, "Del  Allow", WINE, TEXT);
    else if (a->chosen == a->now)
        button(p, x + 10, 111, w - 20, "In use", EDGE, SOFT);
    else
        button(p, x + 10, 111, w - 20, "Enter  Set", BLUE, BACK);
}

static void draw_speed(const App *a, uint16_t *p)
{
    page(p, "Tempo");
    if (a->locked)
        draw_dial(a, p, PW / 2);
    else {
        draw_dial(a, p, 90);
        draw_choice(a, p, 184, PW - 184 - SIDE + 4);
    }
    keys(p, a->locked ? "H\nHistory\nEsc\nLeave" :
         a->blocked && !app_blocked(a, a->chosen) ? "Del\nAllow\nP\nPrograms\nH\nHistory\nEsc\nLeave" : "P\nPrograms\nH\nHistory\nEsc\nLeave");
    if (!a->message[0] && a->fastest > M_RATED) {
        char s[60];
        snprintf(s, sizeof s, "Programs can run at up to %u MHz.", M_MHZ(a->fastest));
        paint_box(p, SIDE, 170, PW - 2 * SIDE, 1, EDGE);
        paint_text(p, &FONT_SMALL, SIDE, 180, s, SOFT);
    }
    message(p, a->message, a->busy ? MARK_BUSY : a->bad_news ? MARK_BAD : MARK_GOOD);
}

/* ---- the programs ---- */
#define ROW_H 17
#define LIST_Y 31

/* Another program has the same name: then the folder is shown too. */
static int twice(const App *a, int i)
{
    char one[PATH_MAX_];
    snprintf(one, sizeof one, "%s", app_program_name(&a->programs[i]));
    for (int k = 0; k < a->count; k++)
        if (k != i && !strcmp(one, app_program_name(&a->programs[k])))
            return 1;
    return 0;
}

static void draw_program(const App *a, uint16_t *p, int i, int y)
{
    const Program *const g = &a->programs[i];
    const int here = i == a->at, left = 212;
    char s[PATH_MAX_ + 8];
    if (here)
        paint_round(p, SIDE - 4, y, 300, ROW_H, 5, EDGE);
    snprintf(s, sizeof s, "%s", app_program_name(g));
    shorten(s, here ? &FONT_BOLD : &FONT_TEXT, left - SIDE - 4);
    const int end = paint_text(p, here ? &FONT_BOLD : &FONT_TEXT, SIDE + 4, y, s, TEXT);
    if (twice(a, i)) {
        char where[PATH_MAX_];
        snprintf(where, sizeof where, "%s", g->path);
        char *const cut = strrchr(where, '/');
        if (cut)
            *cut = 0;
        const char *const up = strrchr(where, '/');
        const char *const folder = up ? up + 1 : where;
        snprintf(s, sizeof s, folder[0] ? "in %.150s" : "not in a folder", folder);
        shorten(s, &FONT_SMALL, left - end - 8);
        if (end + 24 < left)
            paint_text(p, &FONT_SMALL, end + 8, y + 1, s, SOFT);
    }
    snprintf(s, sizeof s, "%u", M_MHZ(g->m));
    ending(p, g->m == M_RATED ? &FONT_TEXT : &FONT_BOLD, 257, y, s, g->m == M_RATED && !app_blocked(a, g->m) ? here ? TEXT : SOFT : speed_colour(a, g->m));
    paint_text(p, &FONT_SMALL, 261, y + 1, "MHz", SOFT);
    if (here) {
        chevron(p, 223, y + ROW_H / 2, -1, g->m > M_USB ? TEXT : FAINT);
        chevron(p, 298, y + ROW_H / 2, 1, g->m < a->fastest ? TEXT : FAINT);
    }
}

static void draw_programs(const App *a, uint16_t *p)
{
    char s[40];
    page(p, "Programs");
    if (a->count) {
        snprintf(s, sizeof s, "%d of %d", a->at + 1, a->count);
        ending(p, &FONT_SMALL, PW - SIDE, 11, s, SOFT);
    } else
        centred(p, &FONT_TEXT, PW / 2, 96, "No Ndless programs were found.", SOFT);
    int top = a->at - ROWS / 2;
    if (top > a->count - ROWS) top = a->count - ROWS;
    if (top < 0) top = 0;
    for (int i = top; i < a->count && i < top + ROWS; i++)
        draw_program(a, p, i, LIST_Y + (i - top) * ROW_H);
    if (a->count > ROWS) {                   /* where in the list this is */
        const int high = ROWS * ROW_H, bar = high * ROWS / a->count < 10 ? 10 : high * ROWS / a->count;
        paint_round(p, 313, LIST_Y, 3, high, 1, CARD);
        paint_round(p, 313, LIST_Y + (high - bar) * top / (a->count - ROWS), 3, bar, 1, SOFT);
    }
    if (!a->message[0] && a->count) {
        paint_box(p, SIDE, 170, PW - 2 * SIDE, 1, EDGE);
        paint_lines(p, &FONT_SMALL, SIDE, 180, PW - 2 * SIDE, a->fastest > M_RATED ? "Files are always read and saved at 396 MHz." :
                    "To go above 396 MHz, run tempo_limit first.", SOFT);
    }
    keys(p, a->locked || !a->count ? "Esc\nBack" : a->blocked ? LEFT_ARROW " " RIGHT_ARROW "\nSpeed\nEnter\nRun\nDel\nAllow\nEsc\nBack" :
         LEFT_ARROW " " RIGHT_ARROW "\nSpeed\nEnter\nRun\nEsc\nBack");
    message(p, a->message, a->busy ? MARK_BUSY : a->bad_news ? MARK_BAD : MARK_GOOD);
}

/* ---- the history ---- */
static void draw_history(const App *a, uint16_t *p)
{
    char s[80];
    page(p, "History");
    if (!a->lines)
        centred(p, &FONT_TEXT, PW / 2, 96, "Each change of speed is noted here.", SOFT);
    for (int i = a->lines - 1, y = 34; i >= 0 && y + 18 <= FOOT - 8; i--, y += 18) {
        const HistoryLine *h = &a->history[i];
        const int bad = h->kind == H_FAILED || h->kind == H_MEMORY || h->kind == H_FROZE;
        paint_disc(p, SIDE + 4, y + 8, 3, bad ? RED : h->kind == H_ALLOWED ? SOFT : h->from > M_MHZ(M_RATED) ? AMBER : BLUE);
        if (h->from)
            snprintf(s, sizeof s, "%u " RIGHT_ARROW " %u MHz", h->from, h->to);
        else
            snprintf(s, sizeof s, "%u MHz", h->to);
        paint_text(p, &FONT_TEXT, SIDE + 16, y, s, TEXT);
        if (h->kind == H_RAN)
            snprintf(s, sizeof s, "Program ended, %u.%u", (h->khz + 50) / 1000, (h->khz + 50) / 100 % 10);
        else if (h->kind == H_OK)
            snprintf(s, sizeof s, "Worked, %u.%u", (h->khz + 50) / 1000, (h->khz + 50) / 100 % 10);
        else
            snprintf(s, sizeof s, "%s", h->kind == H_FAILED ? "Didn't work, blocked" : h->kind == H_MEMORY ? "Damaged memory" :
                     h->kind == H_FROZE ? "Stopped, blocked" : "Allowed again");
        ending(p, &FONT_SMALL, 276, y + 1, s, bad ? RED : SOFT);
        snprintf(s, sizeof s, "%u", h->number);
        if (text_width(&FONT_SMALL, s) <= 28)
            ending(p, &FONT_SMALL, PW - SIDE, y + 1, s, FAINT);
    }
    keys(p, "Esc\nBack");
}

void app_draw(const App *a, uint16_t *p)
{
    if (a->history_open)
        draw_history(a, p);
    else if (a->programs_open)
        draw_programs(a, p);
    else
        draw_speed(a, p);
}
