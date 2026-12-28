/* The trial: the first clock changes on a real calculator, rated speeds only, a small
 * step at a time. The report is saved before each stage, at the speed the calculator had, so
 * that after a freeze its last line says where. */
#ifndef TEMPO_TRIAL_H
#define TEMPO_TRIAL_H
#include "clock.h"
#include "probe.h"

typedef struct {
    void (*fill)(uint32_t seed);         /* a pattern through a stretch of main memory */
    uint32_t (*wrong)(uint32_t seed);    /* words of it that aren't as filled */
    void (*save)(const Text *report);
} TrialHw;

#define TRIAL_TRIPS 50                   /* there and back: 100 changes */
#define TRIAL_QUICK 1000                 /* there and back without measuring: 2000 changes */
#define TRIAL_HOLD 20                    /* looks at the held speed, about 0.3 s each */

/* 0: every stage passed. Else the stage that didn't; the speed is put back if it can be. */
int trial_run(const ClockHw *hw, const TrialHw *t, Text *out);
#endif
