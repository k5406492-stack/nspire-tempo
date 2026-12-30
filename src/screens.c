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
/* Where in a list this is: rows of its n lines are on the screen, the first of them is top. */
static void scroll_bar(uint16_t *p, int y, int high, int top, int rows, int n)
{
    const int bar = high * rows / n < 10 ? 10 : high * rows / n;
    paint_round(p, 313, y, 3, high, 1, CARD);
    paint_round(p, 313, y + (high - bar) * top / (n - rows), 3, bar, 1, SOFT);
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

static void first_page(uint16_t *p)
{
    page(p, "Tempo");
    ending(p, &FONT_SMALL, PW - SIDE, 11, VERSION, FAINT);
}
/* a line of small text where a message would be */
static void hint(uint16_t *p, const char *s)
{
    paint_box(p, SIDE, 170, PW - 2 * SIDE, 1, EDGE);
    paint_text(p, &FONT_SMALL, SIDE, 180, s, SOFT);
}
/* what no longer can be chosen, for the hint; 0: everything can */
static int blocked_hint(const App *a, uint16_t *p)
{
    char s[60];
    if (a->blocked)
        snprintf(s, sizeof s, a->blocked == M_RATED && a->fastest == M_RATED ? "%u MHz is blocked." : "%u MHz and above are blocked.", M_MHZ(a->blocked)), hint(p, s);
    return a->blocked != 0;
}

static void draw_speed(const App *a, uint16_t *p)
{
    first_page(p);
    if (a->locked)
        draw_dial(a, p, PW / 2);
    else {
        draw_dial(a, p, 90);
        draw_choice(a, p, 184, PW - 184 - SIDE + 4);
    }
    keys(p, a->locked ? "H\nHistory\nEsc\nLeave" :
         a->blocked && !app_blocked(a, a->chosen) ? "Del\nAllow\nP\nPrograms\nH\nHistory\nEsc\nLeave" : "P\nPrograms\nC\nCompare\nH\nHistory\nEsc\nLeave");
    if (!a->message[0] && !blocked_hint(a, p)) {
        char s[60];
        snprintf(s, sizeof s, "Programs can run at up to %u MHz.", M_MHZ(a->fastest));
        if (a->now == M_USB)
            hint(p, "A USB cable often slows it down to 288 MHz.");
        else if (a->fastest > M_RATED)
            hint(p, s);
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
    const int end = paint_text(p, here ? &FONT_BOLD : &FONT_TEXT, SIDE + 4, y, s, !g->hidden ? TEXT : here ? SOFT : FAINT);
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
        centred(p, &FONT_TEXT, PW / 2, 96, a->total ? "All programs are hidden." : "No Ndless programs were found.", SOFT);
    int top = a->at - ROWS / 2;
    if (top > a->count - ROWS) top = a->count - ROWS;
    if (top < 0) top = 0;
    for (int i = top, y = LIST_Y; i < a->count && i < top + ROWS; i++, y += ROW_H) {
        if (i > top && a->programs[i - 1].used && !a->programs[i].used)        /* those used last end here */
            paint_box(p, SIDE + 4, y + 2, 284, 1, EDGE), y += 5;
        draw_program(a, p, i, y);
    }
    if (a->count > ROWS)
        scroll_bar(p, LIST_Y, ROWS * ROW_H, top, ROWS, a->count);
    if (!a->message[0] && a->count && !blocked_hint(a, p))
        hint(p, a->count > ROWS ? "A letter goes to the next name that starts with it." :
                    a->fastest > M_RATED ? "Files are always read and saved at 396 MHz." :
                    "To go above 396 MHz, run tempo_limit first.");
    keys(p, a->locked || !a->total ? "Esc\nBack" : !a->count ? "Menu\nMore\nEsc\nBack" :
         app_blocked(a, a->programs[a->at].m) ? LEFT_ARROW " " RIGHT_ARROW "\nSpeed\nEnter\nRun\nDel\nAllow\nMenu\nMore" :
         LEFT_ARROW " " RIGHT_ARROW "\nSpeed\nEnter\nRun\nMenu\nMore\nEsc\nBack");
    message(p, a->message, a->busy ? MARK_BUSY : a->bad_news ? MARK_BAD : MARK_GOOD);
}

/* ---- what can be done with one ---- */
#define DOING_H 52
static void draw_more(const App *a, uint16_t *p)
{
    char s[PATH_MAX_ + 40], name[PATH_MAX_ + 8];
    Doing d[DOINGS];
    const int n = app_doings(a, d);
    const Program *const g = a->at < a->count ? &a->programs[a->at] : 0;
    snprintf(s, sizeof s, "%s", g ? app_program_name(g) : "Programs");
    shorten(s, &FONT_TITLE, PW - 2 * SIDE);
    page(p, s);
    for (int i = 0; i < n; i++) {
        const int y = 36 + i * (DOING_H + 6), here = i == a->more_at;
        const char *what = "", *why = s;
        switch (d[i]) {
        case DO_SHORTCUT:
            app_shortcut_name(g, name, sizeof name);
            shorten(name, &FONT_SMALL, 130);
            what = "Make a shortcut";
            snprintf(s, sizeof s, "%s starts it at %u MHz.", name, M_MHZ(g->m));
            break;
        case DO_HIDE: what = "Hide it", why = "It leaves this list. Nothing is deleted."; break;
        case DO_UNHIDE: what = "Show it again", why = "It goes back among the others."; break;
        case DO_SHOW_HIDDEN: what = "Show the hidden ones", why = "They come at the end of the list."; break;
        case DO_LEAVE_OUT: what = "Leave out the hidden ones", why = "They stay hidden until you want them."; break;
        }
        paint_round(p, SIDE, y, PW - 2 * SIDE, DOING_H, 8, here ? EDGE : CARD);
        paint_text(p, here ? &FONT_BOLD : &FONT_TEXT, SIDE + 14, y + 9, what, TEXT);
        paint_text(p, &FONT_SMALL, SIDE + 14, y + 29, why, SOFT);
    }
    keys(p, "Enter\nChoose\nEsc\nBack");
}

/* ---- how the last program went ---- */
static void fact(uint16_t *p, int y, const char *what, const char *s, uint16_t c)
{
    paint_text(p, &FONT_TEXT, SIDE, y, what, SOFT);
    paint_text(p, &FONT_BOLD, 128, y, s, c);
}
static void draw_summary(const App *a, uint16_t *p)
{
    const Summary *const u = &a->sum;
    const int fast = u->m > M_RATED;
    char s[PATH_MAX_];
    int y = 42;
    snprintf(s, sizeof s, "%s", app_program_name(&a->programs[a->at]));
    shorten(s, &FONT_TITLE, PW - 2 * SIDE);
    page(p, s);
    if (u->seconds < 60)
        snprintf(s, sizeof s, "%u s", u->seconds ? u->seconds : 1);
    else if (u->seconds < 3600)
        snprintf(s, sizeof s, "%u min %u s", u->seconds / 60, u->seconds % 60);
    else
        snprintf(s, sizeof s, "%u h %u min", u->seconds / 3600, u->seconds / 60 % 60);
    fact(p, y, "Ran for", s, TEXT);
    snprintf(s, sizeof s, "%u MHz", M_MHZ(u->m));
    fact(p, y += 24, "Speed", s, fast ? AMBER : BLUE);
    if (u->percent >= 0) {
        snprintf(s, sizeof s, "%d%% of the time", u->percent);
        fact(p, y += 24, "At that speed", s, TEXT);
        if (u->downs)
            snprintf(s, sizeof s, u->downs == 1 ? "once, for files" : "%u times, for files", u->downs);
        else
            snprintf(s, sizeof s, "never");
        fact(p, y += 24, "Down to 396", s, TEXT);
    } else if (!fast && u->end_m != u->m) {
        snprintf(s, sizeof s, "%u MHz", M_MHZ(u->end_m));
        fact(p, y += 24, "At the end", s, AMBER);
    }
    keys(p, "Esc\nBack");
    message(p, a->message, a->bad_news ? MARK_BAD : MARK_GOOD);
}

/* ---- 288 and 396 MHz beside each other ---- */
#define BAR_X 48
#define BAR_W 176
static void draw_pair(uint16_t *p, int y, const char *what, unsigned slow, unsigned full, const char *unit)     /* thousandths */
{
    const unsigned V[2] = {slow, full}, most = slow > full ? slow : full;
    char s[40];
    paint_text(p, &FONT_TEXT, SIDE, y, what, TEXT);
    if (slow) {                              /* rounded */
        const int more = (int)(((uint64_t)full * 200 / slow + 1) / 2) - 100;
        snprintf(s, sizeof s, more < 0 ? "%d%% slower" : "%d%% faster", more < 0 ? -more : more);
        ending(p, &FONT_BOLD, PW - SIDE, y, s, more > 0 ? BLUE : SOFT);
    }
    for (int i = 0; i < 2; i++) {
        const int at = y + 20 + i * 19, w = most ? (int)((uint64_t)V[i] * BAR_W / most) : 0;
        const unsigned tenths = V[i] / 100 + (V[i] % 100 >= 50);
        paint_text(p, &FONT_SMALL, SIDE, at, i ? "396" : "288", SOFT);
        paint_round(p, BAR_X, at, BAR_W, 14, 4, CARD);
        if (w >= 8)
            paint_round(p, BAR_X, at, w, 14, 4, i ? BLUE : FAINT);
        if (tenths < 1000)
            snprintf(s, sizeof s, "%u.%u%s", tenths / 10, tenths % 10, unit);
        else
            snprintf(s, sizeof s, "%u%s", (tenths + 5) / 10, unit);
        ending(p, &FONT_SMALL, PW - SIDE, at, s, i ? TEXT : SOFT);
    }
}
static void draw_compare(const App *a, uint16_t *p)
{
    const Compared *const c = &a->compared;
    page(p, "288 and 396 MHz");
    draw_pair(p, 34, "Drawing pictures", c->slow[JOB_DRAW], c->full[JOB_DRAW], " a second");
    draw_pair(p, 102, "Copying memory", (unsigned)((uint64_t)c->slow[JOB_COPY] * COPY_BYTES / 1000000),
              (unsigned)((uint64_t)c->full[JOB_COPY] * COPY_BYTES / 1000000), " MB/s");
    keys(p, "Enter\nAgain\nEsc\nBack");
    message(p, a->message, a->bad_news ? MARK_BAD : MARK_GOOD);
}

/* What the comparison draws over and over, and nobody sees: a bit of everything Tempo draws. */
void app_draw_sample(uint16_t *p)
{
    page(p, "Tempo");
    paint_arc(p, 90, DIAL_Y, DIAL_R, 5, WAY[0], WAY[M_RATED - M_USB], BLUE);
    centred(p, &FONT_BIG, 90, DIAL_Y - 29, "396", TEXT);
    paint_round(p, 184, 33, 128, 114, 10, CARD);
    button(p, 194, 111, 108, "Enter  Set", BLUE, BACK);
    keys(p, "P\nPrograms\nC\nCompare\nH\nHistory\nEsc\nLeave");
    message(p, "The same picture each time, so that only the speed makes a difference.", MARK_GOOD);
}

/* ---- tempo_396 ---- */
void app_draw_fix(const App *a, uint16_t *p)
{
    first_page(p);
    if (a->message[0] && !a->busy)
        keys(p, "Esc\nClose");
    draw_dial(a, p, PW / 2);
    message(p, a->message, a->busy ? MARK_BUSY : a->bad_news ? MARK_BAD : MARK_GOOD);
}

/* ---- the history ---- */
static void draw_history(const App *a, uint16_t *p)
{
    char s[80];
    page(p, "History");
    if (!a->lines)
        centred(p, &FONT_TEXT, PW / 2, 96, "Each change of speed is noted here.", SOFT);
    const int more = a->lines > HISTORY_ROWS, x = more ? PW - SIDE - 6 : PW - SIDE;
    for (int row = 0; row < HISTORY_ROWS && row + a->history_at < a->lines; row++) {
        const int i = a->lines - 1 - a->history_at - row, y = 34 + row * 18;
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
        ending(p, &FONT_SMALL, x - 32, y + 1, s, bad ? RED : SOFT);
        snprintf(s, sizeof s, "%u", h->number);
        if (text_width(&FONT_SMALL, s) <= 28)
            ending(p, &FONT_SMALL, x, y + 1, s, FAINT);
    }
    if (more)
        scroll_bar(p, 34, HISTORY_ROWS * 18 - 2, a->history_at, HISTORY_ROWS, a->lines);
    keys(p, more ? "Up Down\nMore\nEsc\nBack" : "Esc\nBack");
}

void app_draw(const App *a, uint16_t *p)
{
    if (a->summary_open)
        draw_summary(a, p);
    else if (a->compare_open)
        draw_compare(a, p);
    else if (a->history_open)
        draw_history(a, p);
    else if (a->programs_open && a->more_open)
        draw_more(a, p);
    else if (a->programs_open)
        draw_programs(a, p);
    else
        draw_speed(a, p);
}
