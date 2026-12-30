#include "held.h"

int keys_next(Keys *k, uint64_t pressed, uint64_t repeats, uint64_t pad)
{
    const int on_pad = (k->down & pad) != 0;
    const uint64_t fresh = pressed & ~k->down & ~(on_pad ? pad : 0);
    if (k->down == KEYS_HELD)
        k->last = 63;                        /* (no key has that number: those held already don't repeat either) */
    k->down &= pressed;
    if (fresh) {                             /* one at a time: a second one waits for the next look */
        k->last = __builtin_ctzll(fresh), k->count = 0;
        k->down |= (uint64_t)1 << k->last;
    }
    if (on_pad || (fresh && (uint64_t)1 << k->last & pad))
        k->down |= pressed & pad;
    if (fresh)
        return k->last;
    return k->down & repeats & (uint64_t)1 << k->last && ++k->count > 15 && k->count % 4 == 0 ? k->last : -1;    /* looks 20 ms apart */
}
