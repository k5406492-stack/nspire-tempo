/* Finding this calculator's limit, one speed a run: what may be tried, the freeze marker, the
 * test, and the way back. The calculator's side is main_limit_nspire.c; tests/test_limit.c is
 * another. A person goes through it a step at a time (limit_open, limit_step); a script beside it,
 * which works once, does one step without anyone there (limit_run). */
#ifndef TEMPO_LIMIT_H
#define TEMPO_LIMIT_H
#include "clock.h"
#include "fastest.h"
#include "probe.h"
#include "stress.h"

#define LIMIT_SCRIPT "limit_script.txt.tns"      /* "run M SECONDS\nend\n" or "new\nend\n" */
#define LIMIT_STATE "limit_state.txt.tns"
#define LIMIT_LOG "limit_log.txt.tns"
#define LIMIT_CAP 41                             /* 492 MHz: this search never goes above */
#define LIMIT_SECONDS 3600
#define LIMIT_ENOUGH (M_FASTEST + 2)             /* by hand the search ends here: more is of no use to programs */
#define STEP_SECONDS 60
#define LONG_SECONDS 1800

typedef struct Limit Limit;
typedef struct {
    const ClockHw *clock;
    int (*load)(const char *name, char *buf, int size);          /* as AppHw's */
    int (*store)(const char *name, const char *buf, int len);
    void (*show)(const Limit *l);
    uint32_t (*seconds)(void);
    int (*learn)(Text *log);                 /* the right answers, at 396; 0: they agree */
    int (*round)(int i, Wrong *w);           /* all the work once; 1: all right */
    void (*os_note)(void);
    unsigned (*os_settle)(void);
    int (*os_same)(Wrong *w);
    int (*stop)(void);                       /* does somebody want to stop? Asked after every round; may be 0 */
} LimitHw;

struct Limit {
    const LimitHw *hw;
    Clock c;
    unsigned trying, passed, failed;         /* multipliers; failed 0: none yet */
    unsigned m, seconds, done;               /* this run's */
    int rounds, testing;
    int stopped;                             /* by hand: neither passed nor failed */
    int damaged;                             /* the notes: only a new search is possible */
    int over;                                /* by hand: a speed failed, no more until it is opened again */
    int bad_news;                            /* the message is about something wrong */
    int hurt;                                /* something was worked out wrong: no more files */
    int trapped;                             /* and the OS can't be trusted, or 396 not reached: don't go back to it */
    Wrong wrong;
    Text log;
    char message[300];
};

enum { LIMIT_NOTHING, LIMIT_REFUSED, LIMIT_PASSED, LIMIT_FAILED, LIMIT_STOPPED };
/* By hand: */
void limit_open(Limit *l, const LimitHw *hw, char *log, uint32_t size);
int limit_new(Limit *l);                         /* forget the results */
unsigned limit_next(const Limit *l);             /* the next speed to try; 0: the search is over */
int limit_step(Limit *l, unsigned m, unsigned seconds);
void limit_draw(const Limit *l, uint16_t *picture);      /* limit_screen.c */
/* By script: */
int limit_run(Limit *l, const LimitHw *hw, char *log, uint32_t size);
#endif
