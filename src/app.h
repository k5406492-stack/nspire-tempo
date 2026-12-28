/* The Tempo app without its screen and keys: what the keys do, the freeze marker, the history,
 * and the picture. The calculator's side is main_app_nspire.c; tests/test_app.c is another. */
#ifndef TEMPO_APP_H
#define TEMPO_APP_H
#include "clock.h"
#include "fastest.h"
#include "guard.h"

#define STATE_FILE "tempo_state.txt.tns"
#define HISTORY_FILE "tempo_history.txt.tns"
#define HISTORY_KEPT 40
#define PROGRAMS_FILE "tempo_programs.txt.tns"
#define LIMIT_FILE "limit_state.txt.tns"     /* tempo_limit's: how far this calculator goes */
#define PROGRAMS_MAX 60
#define PATH_MAX_ 160
#define ROWS 7                       /* programs on the screen */
#define APP_TESTS 5                  /* looks at memory and speed after each change */

typedef enum { K_NONE, K_LEFT, K_RIGHT, K_SET, K_ALLOW, K_HISTORY, K_LEAVE, K_PROGRAMS, K_UP, K_DOWN } AppKey;
typedef enum { H_OK, H_FAILED, H_MEMORY, H_FROZE, H_ALLOWED, H_RAN, H_KINDS } HistoryKind;
typedef struct { unsigned number, from, to, khz; HistoryKind kind; } HistoryLine;  /* from, to: MHz */

typedef struct { char path[PATH_MAX_]; unsigned m; } Program;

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
} AppHw;

struct App {
    const AppHw *hw;
    Clock c;
    unsigned now, chosen;            /* multipliers; chosen: on the slider */
    unsigned blocked;                /* this multiplier and above isn't set; 0: none is */
    unsigned trying;                 /* as in the state file */
    uint32_t khz, odd, seed;
    unsigned fastest;                /* for programs: from the limit's own notes; 396 without them */
    int busy, history_open, programs_open, leave;
    int locked;                      /* no more changes in this run */
    int hurt;                        /* memory changed: no more files either */
    int bad_news;                    /* the message is about something wrong */
    char message[200];
    HistoryLine history[HISTORY_KEPT];   /* oldest first */
    int lines;
    Program programs[PROGRAMS_MAX];
    int count, at, listed, unsaved;
    GuardNotes ran;                  /* the last program's */
};

void app_start(App *a, const AppHw *hw);
void app_key(App *a, AppKey key);
void app_look(App *a);               /* measure again (the speed may have changed) */
int app_blocked(const App *a, unsigned m);
const char *app_program_name(const Program *p);      /* without its folder and .tns; one at a time */
void app_draw(const App *a, uint16_t *picture);      /* screens.c */
#endif
