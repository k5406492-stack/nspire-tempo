/* Full speed on a TI-Nspire CX II plugged into a PC. The OS slows the processor from 396 to
 * 288 MHz over USB (not every time) and leaves it there; this sets it to 396 MHz, the calculator's
 * own normal speed, while a program runs, and goes back afterwards. It never goes above 396.
 *
 * It acts only on a CX II with an OS whose clock code it knows (6.4.0.74) and only when the
 * processor is at exactly 288 MHz. Any other speed, a faster one set by Tempo's app included, is
 * left alone. Anything unfamiliar: nothing is changed, and tempo_info says what it was. */
#ifndef TEMPO_H
#define TEMPO_H

/* First thing, while the screen still shows its own memory (before a program gives it another
 * address): 288 to 396 MHz, 0.4 s. 1: it was raised. */
int tempo_start(void);
/* Once a second or so: has the OS slowed it since? Then up again (0.4 s, and for one refresh the
 * screen shows its own memory, not the program's). Otherwise one register is read. 1: something
 * was done or given up, see tempo_info. */
int tempo_keep(void);
/* Before every way out: back to 288 if that was the OS's last word. */
void tempo_stop(void);
/* What was found and done, one line for a log. */
const char *tempo_info(void);
unsigned tempo_raises(void);

#endif
