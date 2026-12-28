#ifndef TEMPO_HW_SWITCH_H
#define TEMPO_HW_SWITCH_H
#include "clock.h"
/* The calculator's side of ClockHw. Needs hw_read_init() first (for memory_measure_us). */
extern const ClockHw HW_SWITCH;
/* A megabyte of main memory to fill and check around changes. Nonzero: not enough memory. */
int hw_pattern_init(void);
void hw_pattern_done(void);
void hw_pattern_fill(uint32_t seed);
uint32_t hw_pattern_wrong(uint32_t seed);
/* the data cache written out and both caches emptied */
void hw_caches(void);
#endif
