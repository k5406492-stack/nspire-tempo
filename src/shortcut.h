/* Shortcuts: a small program of its own for one program at one speed. It holds no more than where
 * Tempo is, which program and how fast; Tempo does all the rest, so that its notes, its tests and
 * its blocked speeds count there too. */
#ifndef TEMPO_SHORTCUT_H
#define TEMPO_SHORTCUT_H
#include <stdint.h>
#define SHORTCUT_PATH 160
#define SHORTCUT_WORD "shortcut"         /* Tempo's first argument from one; then the program and the multiplier */
#define SHORTCUT_END "\nTempo shortcut\n"        /* a shortcut's last bytes: how to tell it from other programs */
#define SHORTCUT_MARK "Tempo starts this:"
typedef struct { char mark[20], tempo[SHORTCUT_PATH], program[SHORTCUT_PATH], m[4]; } Shortcut;

/* file: the shortcut program as it was built, len bytes; its Shortcut is filled in. 1: done.
 * 0: a path is too long, or there isn't exactly one place for it (then nothing was changed). */
int shortcut_fill(uint8_t *file, int len, const char *tempo, const char *program, unsigned m);
#endif
