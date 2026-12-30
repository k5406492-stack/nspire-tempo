/* Which key to act on, from what is held down now. One press counts once, held or not; a key counts
 * too while another isn't quite up yet, as in quick typing. */
#ifndef TEMPO_HELD_H
#define TEMPO_HELD_H
#include <stdint.h>
typedef struct { uint64_t down; int last, count; } Keys;
#define KEYS_HELD (~(uint64_t)0)         /* for down: whatever is held at the next look was pressed before, and doesn't count */

/* pressed: a bit for each key. repeats: those that go on when held. pad: those that one finger presses on
 * the touchpad; when it slides to another of them that is no new press. The key's number, or -1. */
int keys_next(Keys *k, uint64_t pressed, uint64_t repeats, uint64_t pad);
#endif
