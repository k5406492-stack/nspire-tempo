/* Tempo's clock core. The hardware is reached through ProbeHw (reads only) and ClockHw
 * (reads and writes), so the same code runs on the calculator and on the PC simulator.
 * Code given a ProbeHw has no way to write a register. */
#ifndef TEMPO_CLOCK_H
#define TEMPO_CLOCK_H
#include <stdint.h>
#include "regs.h"

typedef struct {
    uint32_t (*rd)(uint32_t addr);
    void (*loop)(uint32_t n);        /* n turns of a cached loop, 4 cycles each */
    void (*walk)(void);              /* read WALK_BYTES of normal memory, past the cache */
} ProbeHw;

/* What the on-chip code noted (the last 12 words of switch_arm.S). */
typedef struct {
    uint32_t lost;           /* commands never carried out and given again */
    uint32_t early;          /* times the timer that ends a late step came too early */
    uint32_t longest;        /* the longest step, in 1/32768 s */
    uint32_t early_at, early_step, early_value, early_control;   /* at the last early one: how
                              * long after the command, steps already made, the timer's registers */
    uint32_t waited, raw, flags, control;    /* at the last late step */
    uint32_t tries;
} SwitchNotes;

typedef struct {
    ProbeHw r;
    void (*wr)(uint32_t addr, uint32_t value);
    uint32_t (*mask)(void);          /* IRQ and FIQ off; returns how they were */
    void (*unmask)(uint32_t was);
    uint32_t (*table)(void);         /* the address of the MMU's table */
    /* The change itself, interrupts off: memory asleep, one step of M at a time to the
     * target, memory awake. Returns SW_ bits. (switch_arm.S from on-chip memory) */
    uint32_t (*switch_to)(unsigned target, SwitchNotes *notes);
    uint32_t code_hash;              /* the OS clock code this was studied with */
} ClockHw;

#define WALK_BYTES (2u * 1024 * 1024)

/* ---- reading (decode.c) ---- */
/* The CPU's clock by the registers, in Hz; 0 if they make no sense. */
uint32_t clock_decode(uint32_t pll, uint32_t control, uint32_t source);
/* 32 kHz counts since start (up to 2 s). */
uint32_t ticks_since(const ProbeHw *hw, uint32_t start);
uint32_t ticks_now(const ProbeHw *hw);
/* The CPU's real clock in kHz, by timing a loop; the fastest of several goes, so that an
 * interrupt in one doesn't count. 0 if the timer isn't counting. */
uint32_t clock_measure_khz(const ProbeHw *hw);
/* Microseconds to walk WALK_BYTES of memory, the fastest of several. */
uint32_t memory_measure_us(const ProbeHw *hw);
int clock_near(uint32_t khz, unsigned m);         /* within 2% of 12 MHz x m */
uint32_t fnv1a(const uint32_t *words, uint32_t bytes);

/* What is unfamiliar about this calculator right now; 0: nothing. */
enum {
    ODD_MODEL = 1,       /* not a CX II */
    ODD_SOURCE = 2,      /* the CPU isn't running from the PLL */
    ODD_PATTERN = 4,     /* the clock register's other bits aren't the usual ones */
    ODD_DIVIDER = 8,     /* a second divider is on */
    ODD_COMMAND = 16,    /* the power controller has a command going */
    ODD_SPEED = 32,      /* neither 288 nor 396: something else set it */
    ODD_MEMORY = 64,     /* the memory controller is asleep or busy */
    ODD_MEASURE = 128,   /* the measured speed isn't the registers' */
    ODD_CODE = 256,      /* the OS's clock code isn't one we have studied */
    ODD_PLACE = 512,     /* the MMU, on-chip memory or screen isn't where a change needs it */
    ODD_TIMER = 1024,    /* the timer that ends a late step doesn't work as thought */
    ODD_BITS = 11
};
extern const char *const ODD_TEXT[ODD_BITS];
uint32_t clock_judge(const ProbeHw *hw, uint32_t measured_khz);  /* all but CODE, PLACE, TIMER */

/* ---- changing (change.c): not part of the probe ---- */
enum {
    SW_STEPS = 0xFF,         /* steps finished */
    SW_NO_SLEEP = 0x100,     /* memory wouldn't sleep: nothing was switched */
    SW_STEP_LATE = 0x200,    /* a step didn't finish in time, tried 3 times */
    SW_NO_WAKE = 0x400,      /* memory was slow to wake (never: the calculator hangs, reset it) */
    SW_INT_STUCK = 0x800,    /* the power interrupt wouldn't clear before a step */
    SW_BAD = 0xF00
};
typedef enum {
    CLOCK_OK, CLOCK_REFUSED_ODD, CLOCK_REFUSED_CAP, CLOCK_SWITCH_FAILED,
    CLOCK_NOT_REACHED,       /* the registers say so but the CPU's speed didn't follow */
    CLOCK_OS_CHANGED,        /* the OS changed it meanwhile (USB) */
    CLOCK_STUCK              /* an earlier step never finished: leave it alone */
} ClockResult;
typedef struct {
    int max_m;               /* highest M allowed */
    int between;             /* set after clock_init: a speed between 288 and 396 may be found (Tempo's
                              * app leaves them; the OS saves and restores any) */
    int owned, stuck, timer_ok;
    unsigned found_m, set_m;
    uint32_t odd, sw, khz;   /* of the last call */
    SwitchNotes notes;       /* of all calls together */
} Clock;

/* May a change be made from here? ODD_CODE, ODD_PLACE or 0. Reads only. */
uint32_t clock_place(const ClockHw *hw);
/* Is the tick timer the OS's 10 ms one, and does its next tick raise interrupt 19? (Watched, at
 * most 20 ms; the timer isn't set.) */
int clock_timer_works(const ClockHw *hw);
extern uint32_t clock_timer_saw;         /* at the last such look: bits 0-15 the wait in 1/32768 s; 16: not
                                          * set as the OS sets it, 17: no tick, 18: no interrupt with it */
/* Memory to sleep and awake again at the speed it has: a rehearsal, no step. */
ClockResult clock_rehearse(Clock *c, const ClockHw *hw);
void clock_init(Clock *c, int max_m);
ClockResult clock_set(Clock *c, const ClockHw *hw, unsigned m);
/* The same without measuring before and after: 1-2 ms. Only between speeds that clock_set has
 * already reached and measured with this Clock. khz is left alone. */
ClockResult clock_hop(Clock *c, const ClockHw *hw, unsigned m);
/* Back to the speed found, unless the OS has changed it since. */
ClockResult clock_restore(Clock *c, const ClockHw *hw);
/* Has the OS changed it? If so set it again. One register read when nothing happened. */
ClockResult clock_keep(Clock *c, const ClockHw *hw);
#endif
