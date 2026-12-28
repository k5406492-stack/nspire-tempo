/* What the limit test looks like when somebody goes through it by hand. Only reads the Limit. */
#include <stdio.h>
#include "limit.h"
#include "parts.h"

#define FIRST (M_RATED + 1)
#define BOX_W 38
#define BOX_STEP 43

/* a box for each speed: passed, failed or not tried; the next one brighter */
static void ladder(const Limit *l, uint16_t *p, int y)
{
    const unsigned next = limit_next(l);
    char s[12];
    for (unsigned m = FIRST; m <= LIMIT_ENOUGH; m++) {
        const int x = SIDE + (int)(m - FIRST) * BOX_STEP;
        const int failed = l->failed && m >= l->failed, passed = m <= l->passed;
        paint_round(p, x, y, BOX_W, 26, 6, failed ? WINE : passed ? AMBER : m == next ? EDGE : CARD);
        snprintf(s, sizeof s, "%u", M_MHZ(m));
        centred(p, passed || m == next ? &FONT_BOLD : &FONT_TEXT, x + BOX_W / 2, y + 5, s, failed ? TEXT : passed ? BACK : m == next ? TEXT : FAINT);
    }
}

void limit_draw(const Limit *l, uint16_t *p)
{
    char s[240], k[80];
    const unsigned next = limit_next(l), games = clock_fastest(l->passed);
    page(p, "Limit test");
    ladder(l, p, 36);
    if (l->hurt)
        snprintf(s, sizeof s, "The search ends here. Everything runs at 396 MHz again, but some memory may be damaged.");
    else if (l->over)
        snprintf(s, sizeof s, "Nothing more can be tried now. Leave with Esc.");
    else if (l->damaged)
        snprintf(s, sizeof s, "What was found before can't be read.");
    else if (next)
        snprintf(s, sizeof s, "Next: %u MHz for a minute. %s", M_MHZ(next),
                 "Save your work first: the calculator may freeze. Then press its reset button, start Ndless and open this again.");
    else if (games > M_RATED)
        snprintf(s, sizeof s, "The search is done. Tempo can run programs at up to %u MHz. A test of 30 minutes at that speed makes it surer.", M_MHZ(games));
    else
        snprintf(s, sizeof s, "The search is done. This calculator should stay at 396 MHz.");
    paint_lines(p, &FONT_TEXT, SIDE, 74, PW - 2 * SIDE, s, TEXT);
    if (l->hurt) {                           /* there is no way on from here */
        snprintf(s, sizeof s, "%u MHz made a mistake. Press the reset button now and save nothing.", M_MHZ(l->m));
        message(p, s, MARK_BAD);
        return;
    }
    snprintf(k, sizeof k, "%s%s%sEsc\nLeave", next ? "Enter\nStart\n" : "", !l->over && !l->damaged && games > M_RATED ? "L\n30 minutes\n" : "",
             l->damaged || (!l->over && !next) ? "N\nNew search\n" : "");
    keys(p, k);
    message(p, l->message, l->bad_news ? MARK_BAD : MARK_GOOD);
}
