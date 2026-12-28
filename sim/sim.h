/* A CX II's clock hardware on the PC, as docs/HOW_IT_WORKS.md describes it: strict, so that
 * code which would hang or corrupt a calculator fails here. What no source says is marked
 * GUESS in sim.c. It says nothing about which speeds a real calculator can stand. */
#ifndef TEMPO_SIM_H
#define TEMPO_SIM_H
#include <setjmp.h>
#include "../src/clock.h"

enum { FAULT_NONE, FAULT_STEP_NEVER, FAULT_NO_SLEEP, FAULT_NO_WAKE, FAULT_INT_STUCK,
       FAULT_STEP_LOST /* one command is never carried out, the next is */,
       FAULT_STEP_THRICE /* one command isn't carried out three times running: the change is given up */,
       FAULT_EARLY /* the way-out timer fires 20 us after each command */,
       FAULT_BUSY /* a command that never ends */,
       FAULT_SCREEN /* the screen never takes a new picture address up */,
       FAULT_IGNORED /* steps "finish" but the CPU's speed doesn't change */ };

typedef struct {
    /* set before a run */
    int fault, fault_step;       /* the step (from 0) FAULT_STEP_NEVER / INT_STUCK hits */
    uint64_t usb_at;             /* when a PC is plugged in (ns); 0: never */
    uint64_t out_at;             /* when it is pulled out: the OS goes to 396 (ns); 0: never */
    uint32_t look;               /* ns a register read takes; 0: 50 */
    /* state */
    uint64_t ns;
    unsigned real_m;             /* what the CPU really runs at, in 12 MHz */
    uint32_t pll, control, flags, source, model;
    uint32_t memc, t74, t1c, enabled;
    uint32_t tick_load, tick_control, tick_raw;
    uint64_t tick_next, step_done, asleep_since, last_step, usb_done;
    int masked, step_armed, timings_due;
    /* what happened */
    uint64_t first_write, last_write;
    unsigned writes, steps, halts, highest_m;
    int other_code;              /* set before a run: the OS's clock code isn't ours */
    uint32_t lcd, section;       /* the screen's address; the MMU's entry for on-chip memory */
    uint32_t lcd_shown, lcd_raw; /* what it reads now: it takes the address up at each picture's start */
    uint64_t lcd_next;
    int timer_start;             /* counts the tick timer takes to start (4 on our calculator) */
    int timer_dead;              /* the tick timer never raises its interrupt */
    uint32_t trace;              /* a hash of every register access from the first write on */
    unsigned accesses, lost;
    const char *broke;           /* the first thing a real calculator wouldn't forgive */
    jmp_buf *out;
} Sim;

extern Sim sim;
extern const ClockHw SIM_HW;      /* the change in C (switch_ref.c) */
extern const ClockHw SIM_ARM_HW;  /* the change by switch_arm.S's own bytes (arm.c) */
uint32_t sim_rd(uint32_t a);
void sim_wr(uint32_t a, uint32_t v);
void sim_drain(void);
void sim_wait_int(void);         /* halt until an enabled interrupt is raised */
void sim_broke(const char *what);
uint32_t switch_ref(unsigned target, SwitchNotes *n);
uint32_t switch_arm(unsigned target, SwitchNotes *n);
#define SIM_CODE_HASH 0x4F89343Fu   /* of the made-up code sim_rd shows */
void sim_reset(unsigned m);
/* Everything the OS relies on is as it was: awake, ticking, interrupts. 0 if not. */
int sim_settled(void);
#define SIM_TABLE 0xA4004000u
#endif
