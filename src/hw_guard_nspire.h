#ifndef TEMPO_HW_GUARD_H
#define TEMPO_HW_GUARD_H
#include "guard.h"
/* Is Ndless's handler the one we know? */
int hw_guard_known(void);
const uint32_t *hw_guard_handler(void);
typedef int (*Exec)(const char *path, int argsn, char **args);
/* Ndless's own way to start a program: what the program returned, 0xDEAD: it couldn't. Only if known. */
Exec hw_guard_exec(void);
/* Start a program with Ndless and come back when it ends. m above 33: with the guard, at that speed.
 * *notes is filled in either way. What the program returned; 0xDEAD: it couldn't be started. */
int hw_guard_run(const char *path, Clock *c, unsigned m, GuardNotes *notes);
#endif
