/* A program running faster than 396 MHz, and the OS never doing so. While a program started by
 * Tempo runs, each call it makes to the OS comes past here first (guard_arm.S). Calls known to only
 * work in memory go on at once. Before any other, files above all, the speed goes to 396 MHz, and
 * after it back up. Nobody has shown that the file memory can be written at a raised clock. */
#ifndef TEMPO_GUARD_H
#define TEMPO_GUARD_H
#include "clock.h"

enum { GUARD_OFF, GUARD_LOADING /* Ndless is still loading the program: stay at 396 */, GUARD_ON };
typedef enum { GAVE_NOTHING, GAVE_OS_MOVED /* the OS or the program set another speed */, GAVE_SCREEN, GAVE_SWITCH, GAVE_DEEP } GaveUp;

typedef struct {
    unsigned raised, lowered;        /* changes made */
    unsigned calls, slow_calls;      /* all calls; those made at 396 because of what they are */
    unsigned not_lowered;            /* such calls made at the raised speed, because going down failed */
    unsigned screen_moved;           /* changes for which the screen had to be shown from its own memory */
    unsigned longest;                /* the longest change, waiting for the screen included, 1/32768 s */
    uint32_t fast, slow;             /* 1/32768 s at the raised speed and at another, from the first raise on */
    int moved;                       /* a time counted as fast wasn't all of it: somebody else set another speed */
    GaveUp gave_up;                  /* why it stopped raising; the program goes on at 396 */
} GuardNotes;

typedef struct {
    const ClockHw *hw;
    Clock *c;
    unsigned m;
    int state, depth, held;
    uint32_t held_at, screen;
    int timed, fast;                 /* the time is being counted; as fast */
    uint32_t mark, mark_s;           /* counted up to here: the free timer, the calculator's clock */
    GuardNotes notes;
} Guard;

extern Guard guard;

/* c: has already been to m with clock_set, and is back at 396 now. */
void guard_begin(const ClockHw *hw, Clock *c, unsigned m);
/* A call is about to be made. number: the instruction's own, flags included; arg0: its first argument.
 * 1: guard_after must be called when it has been made. */
int guard_before(uint32_t number, uint32_t arg0);
/* irq_off: the program runs without interrupts, as Ndless starts it. (With them on the OS's own
 * tasks would run at the raised speed.) */
void guard_after(uint32_t number, int irq_off);
/* The program has ended: 396 again. 1: it is. */
int guard_end(void);

#define CALL_EXT 0x200000u
#define CALL_EMU 0x400000u
#define CALL_VAR 0x800000u
#define CALL_INTERRUPTS 14u          /* TCT_Local_Control_Interrupts */
#define CALL_EXEC (CALL_EXT | 10u)

/* Ndless's own handler, by its first 50 words with the two table addresses' offsets left out. */
#define HANDLER_WORDS 50
uint32_t guard_handler_hash(const uint32_t *handler);
#define HANDLER_HASH 0x84CA6465u
#endif
