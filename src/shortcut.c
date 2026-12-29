#include "shortcut.h"
#include <stdio.h>
#include <string.h>

int shortcut_fill(uint8_t *file, int len, const char *tempo, const char *program, unsigned m)
{
    uint8_t *at = 0;
    for (int i = 0; i + (int)sizeof(Shortcut) <= len; i++)
        if (!memcmp(file + i, SHORTCUT_MARK, sizeof SHORTCUT_MARK)) {
            if (at)
                return 0;
            at = file + i;
        }
    if (!at || strlen(tempo) >= SHORTCUT_PATH || strlen(program) >= SHORTCUT_PATH || m > 99)
        return 0;
    static Shortcut s;                       /* (static: the bytes after each text are 0) */
    memset(&s, 0, sizeof s);
    strcpy(s.mark, SHORTCUT_MARK);
    strcpy(s.tempo, tempo);
    strcpy(s.program, program);
    snprintf(s.m, sizeof s.m, "%u", m);
    memcpy(at, &s, sizeof s);
    return 1;
}
