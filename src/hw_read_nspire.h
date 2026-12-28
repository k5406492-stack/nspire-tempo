#ifndef TEMPO_HW_READ_H
#define TEMPO_HW_READ_H
#include "clock.h"
extern const ProbeHw HW_READ;
int hw_read_init(void);      /* 0 if there is memory for the walk */
void hw_read_done(void);
#endif
