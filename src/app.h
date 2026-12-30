/* The Tempo app without its screen and keys: what the keys do, the freeze marker, the history,
 * and the picture. The calculator's side is main_app_nspire.c; tests/test_app.c is another. */
#ifndef TEMPO_APP_H
#define TEMPO_APP_H
#include "clock.h"
#include "fastest.h"
#include "guard.h"

#define VERSION "1.2.1"
#define STATE_FILE "tempo_state.txt.tns"
#define HISTORY_FILE "tempo_history.txt.tns"
#define HISTORY_KEPT 40
#define HISTORY_ROWS 9               /* of those on the screen */
#define PROGRAMS_FILE "tempo_programs.txt.tns"
#define LIMIT_FILE "limit_state.txt.tns"     /* tempo_limit's: how far this calculator goes */
#define PROGRAMS_MAX 60
#define PATH_MAX_ 160
#define ROWS 7                       /* programs on the screen */
#define USED_KEPT 5                  /* of those started last, first in the list */
#define APP_TESTS 5                  /* looks at memory and speed after each change */

typedef enum { K_NONE, K_LEFT, K_RIGHT, K_SET, K_ALLOW, K_HISTORY, K_LEAVE, K_PROGRAMS, K_UP, K_DOWN, K_COMPARE, K_MENU,
               K_A = 100 /* and the other letters after it */ } AppKey;
typedef enum { H_OK, H_FAILED, H_MEMORY, H_FROZE, H_ALLOWED, H_RAN, H_KINDS } HistoryKind;
typedef struct { unsigned number, from, to, khz; HistoryKind kind; } HistoryLine;  /* from, to: MHz */

typedef struct {
    char path[PATH_MAX_];
    unsigned m;
    unsigned char used;              /* 1: started last, 2: the one before...; 0: longer ago, or never */
    unsigned char hidden;
} Program;

/* What can be done with a program, or with the list (the menu in the programs) */
typedef enum { DO_SHORTCUT, DO_HIDE, DO_UNHIDE, DO_SHOW_HIDDEN, DO_LEAVE_OUT } Doing;
#define DOINGS 3                     /* at most, at one time */

typedef enum { SHORT_FAILED, SHORT_MADE, SHORT_TAKEN /* something else has that name */ } ShortcutMade;

/* What the two speeds are compared with, and how often a second each was done, in thousandths */
typedef enum { JOB_DRAW, JOB_COPY, JOBS } Job;
#define COPY_BYTES 153600u           /* memory copied by one JOB_COPY, nine times the cache */
typedef struct { unsigned slow[JOBS], full[JOBS]; } Compared;        /* at 288 and at 396 MHz */

/* How the last program went. */
typedef struct {
    unsigned m, seconds;
    unsigned end_m;                  /* the speed found when it ended */
    int percent;                     /* of its time at m; -1: not known */
    unsigned downs;                  /* times down to 396 while it ran */
} Summary;

typedef struct App App;
typedef struct {
    const ClockHw *clock;
    void (*fill)(uint32_t seed);             /* as TrialHw's */
    uint32_t (*wrong)(uint32_t seed);
    int (*load)(const char *name, char *buf, int size);          /* its length; -1: no such file */
    int (*store)(const char *name, const char *buf, int len);    /* 1: written, and reads back the same */
    void (*show)(const App *a);              /* draw it now: a change is about to be made */
    int (*list)(Program *p, int max);        /* the programs in the calculator, only their paths; how many */
    int (*known)(void);                      /* can programs be watched here (hw_guard_known)? */
    int (*run)(const char *path, Clock *c, unsigned m, GuardNotes *notes);   /* as hw_guard_run */
    void (*job)(Job j);
    int (*there)(const char *path);          /* is it a program that can be started? */
    ShortcutMade (*shortcut)(const char *at, const char *path, unsigned m);      /* write one */
} AppHw;

struct App {
    const AppHw *hw;
    Clock c;
    unsigned now, chosen;            /* multipliers; chosen: on the slider */
    unsigned blocked;                /* this multiplier and above isn't set; 0: none is */
    unsigned trying;                 /* as in the state file */
    uint32_t khz, odd, seed;
    unsigned fastest;                /* for programs: from the limit's own notes; 396 without them */
    int busy, history_open, programs_open, compare_open, summary_open, leave;
    int locked;                      /* no more changes in this run */
    int hurt;                        /* memory changed: no more files either */
    int bad_news;                    /* the message is about something wrong */
    char message[200];
    HistoryLine history[HISTORY_KEPT];   /* oldest first */
    int lines, history_at;           /* history_at: how many of the newest are above the screen */
    Program programs[PROGRAMS_MAX];
    int total, count, at, listed, unsaved;       /* count: those in the list; the hidden ones are after them */
    int show_hidden;                 /* then they are in the list too */
    int more_open, more_at;          /* the menu */
    int single;                      /* started by a shortcut, for one program */
    GuardNotes ran;                  /* the last program's */
    Summary sum;
    Compared compared;
};

void app_start(App *a, const AppHw *hw);
void app_key(App *a, AppKey key);
void app_end(App *a);                /* Tempo closes, by a key or by itself: keep what was chosen */
void app_look(App *a);               /* measure again (the speed may have changed) */
/* All that tempo_396 does: normal speed, whatever it was. 1: it runs at 396 MHz now. */
int app_fix(App *a);
/* All that a shortcut does: this program at this speed. 1: it ran and all is well; else there is
 * something to read in a->message. */
int app_shortcut(App *a, const char *path, unsigned m);
int app_doings(const App *a, Doing *d);              /* what the menu offers; how many */
void app_shortcut_name(const Program *p, char *s, int size);         /* "terrane_456" */
int app_blocked(const App *a, unsigned m);
const char *app_program_name(const Program *p);      /* without its folder and .tns; one at a time */
void app_draw(const App *a, uint16_t *picture);      /* screens.c */
void app_draw_fix(const App *a, uint16_t *picture);  /* the only one of tempo_396 and of a shortcut */
void app_draw_sample(uint16_t *picture);             /* JOB_DRAW: always the same one */
#endif
