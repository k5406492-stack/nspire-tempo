/* The CX II registers Tempo knows, and what their bits mean (sources: docs/HOW_IT_WORKS.md). */
#ifndef TEMPO_REGS_H
#define TEMPO_REGS_H

/* power controller */
#define PMU_CONTROL   0x90140020u   /* a command when written; D2 in bits 20-23 */
#define PMU_FLAGS     0x90140024u   /* written with its own value to clear */
#define PMU_PLL       0x90140030u   /* the clock register: M in bits 24-29, D1 in 16-20;
                                     * the OS's own sum is 24 MHz / D1 x M (0xA4001520) */
#define PMU_SOURCE    0x90140810u   /* bit 4: the CPU runs from the PLL */
#define PMU_CMD_SWITCH 0x10000100u  /* into PMU_CONTROL: do the switch */
#define PMU_FLAG_DONE  0x100u

/* memory controller */
#define MEMC_STATE    0x90120004u   /* bit 2: going to sleep, 3: waking, 10: asleep */
#define MEMC_T1C      0x9012001Cu   /* timings */
#define MEMC_T74      0x90120074u
/* T74 goes with the speed. 0x44 at 288 MHz and 0x55 at 396: measured.
 * 0x55 for overclocks and 0x11 at 32: PocketSNES. T1C read 0x502 at both, and the OS's idling code
 * always writes that; the media player's 0x528 is nowhere in the OS's on-chip code. */
#define T74_USB       0x44u
#define T74_FAST      0x55u
#define MEMC_SLEEP    0x004u
#define MEMC_WAKE     0x008u
#define MEMC_ASLEEP   0x400u

/* interrupt controller */
#define INT_RAW       0xDC000008u
#define INT_SELECT    0xDC00000Cu
#define INT_ENABLE    0xDC000010u   /* reads the enabled ones; writing enables */
#define INT_DISABLE   0xDC000014u
#define INT_POWER     (1u << 15)
#define INT_TIMER2    (1u << 19)

/* ARM SP804 timers. TICK is the OS's 10 ms tick (32768 Hz, periodic, load 20). FREE counts
 * down at 32768 Hz all the time, 16 bits (measured). */
#define TIMER_TICK    0x900D0000u
#define TIMER_FREE    0x900D0020u
#define TICK_LOAD     20u           /* as the OS sets it: 20 x 16 counts, 10 ms */
#define TICK_CONTROL  0xE6u
#define TICK_COUNTS   320u
#define T_LOAD 0x00u
#define T_VALUE 0x04u
#define T_CONTROL 0x08u
#define T_CLEAR 0x0Cu
#define T_RAW 0x10u
#define FREE_HZ 32768u

#define RTC_SECONDS   0x90090000u
#define MODEL_ID      0x900A0000u
#define MODEL_CX2     0x202u
#define LCD_BASE      0xC0000010u

#define PLL_M(v)      (((v) >> 24) & 0x3Fu)
#define PLL_D1(v)     (((v) >> 16) & 0x1Fu)
#define PLL_WITH_M(v, m) (((v) & ~0x3F000000u) | ((uint32_t)(m) << 24))
#define PLL_REST      0x00020303u   /* everything but M, from 240 MHz up (D1 = 2) */
#define CONTROL_D2(v) (((v) >> 20) & 0xFu)

#define M_USB   24                  /* 288 MHz: the OS, plugged into a PC */
#define M_RATED 33                  /* 396 MHz */
#define M_HARD_CAP 42               /* 504 MHz: never above, whatever is asked */
#define M_MHZ(m) ((unsigned)(m) * 12u)

/* on-chip memory: the OS's clock code (OS 6.4) */
#define SRAM_START 0xA4000000u
#define SRAM_BYTES 0x4000u          /* up to the MMU's table at 0xA4004000 */
#define SWITCH_AT 0xA4008000u       /* Tempo's code borrows this for each change */
#define ONCHIP_SECTION 0xA4000C1Au  /* the MMU's entry for it: read, write, run, written through */
#define OSCODE_START 0xA4001000u
#define OSCODE_BYTES 0xA00u
#ifndef OSCODE_HASH                  /* (tests/guard_qemu.c has the simulator's) */
#define OSCODE_HASH 0x2672BAB7u     /* CX II CAS, OS 6.4.0.74 (holds an address that other
                                     * models' OS has elsewhere: 0xA4001618) */
#endif
#endif
