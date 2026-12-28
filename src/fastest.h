/* One rule for the app and the limit test. (Not in clock.h: that is in the library too.) */
#ifndef TEMPO_FASTEST_H
#define TEMPO_FASTEST_H
#include "regs.h"
#define M_FASTEST 38                 /* 456 MHz: the most a program gets, however high the limit is */
/* How fast programs may go when the limit test has passed this: two steps below it. */
static inline unsigned clock_fastest(unsigned passed)
{
    return passed < M_RATED + 2 ? M_RATED : passed - 2 < M_FASTEST ? passed - 2 : M_FASTEST;
}
#endif
