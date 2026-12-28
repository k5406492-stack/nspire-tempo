#include "parts.h"
#include <stdio.h>
#include <string.h>

void page(uint16_t *p, const char *title)
{
    paint_box(p, 0, 0, PW, PH, BACK);
    paint_text(p, &FONT_TITLE, SIDE, 7, title, TEXT);
}

void centred(uint16_t *p, const Font *f, int x, int y, const char *s, uint16_t c)
{
    paint_text(p, f, x - text_width(f, s) / 2, y, s, c);
}
void chevron(uint16_t *p, int x, int y, int way, uint16_t c)
{
    paint_stroke(p, (x - way * 2) * 8, (y - 5) * 8, (x + way * 3) * 8, y * 8, 8, c);
    paint_stroke(p, (x + way * 3) * 8, y * 8, (x - way * 2) * 8, (y + 5) * 8, 8, c);
}

void mark(uint16_t *p, int x, int y, Mark m)
{
    static const uint16_t C[] = {BLUE, RED, AMBER};
    paint_disc(p, x, y, 7, C[m]);
    const int u = x * 8 + 4, v = y * 8 + 4;
    if (m == MARK_GOOD) {
        paint_stroke(p, u - 25, v + 1, u - 7, v + 19, 7, BACK);
        paint_stroke(p, u - 7, v + 19, u + 25, v - 17, 7, BACK);
    } else if (m == MARK_BAD) {
        paint_stroke(p, u, v - 28, u, v + 4, 8, BACK);
        paint_stroke(p, u, v + 25, u, v + 25, 9, BACK);
    } else
        for (int i = -1; i < 2; i++)
            paint_stroke(p, u + i * 26, v, u + i * 26, v, 9, BACK);
}

void button(uint16_t *p, int x, int y, int w, const char *s, uint16_t fill, uint16_t ink)
{
    paint_round(p, x, y, w, 26, 8, fill);
    centred(p, &FONT_BOLD, x + w / 2, y + 5, s, ink);
}

void keys(uint16_t *p, const char *s)
{
    char part[8][16];
    int n = 0, w = 0;
    while (*s && n < 8) {
        const size_t len = strcspn(s, "\n");
        snprintf(part[n], sizeof part[n], "%.*s", (int)len, s);
        w += text_width(&FONT_SMALL, part[n]) + (n % 2 ? 0 : 15);
        n++, s += len + (s[len] != 0);
    }
    const int pairs = n / 2, room = PW - 2 * SIDE - w;
    int gap = pairs > 1 ? room / (pairs - 1) : 0, x = SIDE;
    gap = gap > 22 ? 22 : gap;
    for (int i = 0; i < n; i += 2) {
        const int cap = text_width(&FONT_SMALL, part[i]) + 10;
        paint_round(p, x, FOOT, cap, 17, 4, EDGE);
        paint_text(p, &FONT_SMALL, x + 5, FOOT + 1, part[i], TEXT);
        x = paint_text(p, &FONT_SMALL, x + cap + 5, FOOT + 1, part[i + 1], SOFT) + gap;
    }
}

void message(uint16_t *p, const char *s, Mark m)
{
    if (!s[0])
        return;
    int w = PW - 2 * SIDE - 38;
    const Font *const f = paint_lines(0, &FONT_TEXT, 0, 0, w, s, 0) > 2 * (FONT_TEXT.height + 1) ? &FONT_SMALL : &FONT_TEXT;
    const int high = paint_lines(0, f, 0, 0, w, s, 0) - 1;
    while (w > 160 && paint_lines(0, f, 0, 0, w - 6, s, 0) == high + 1)
        w -= 6;                              /* lines about as long as each other */
    const int h = high + 14, y = FOOT - 7 - h;
    paint_box(p, 0, y - 6, PW, h + 6, BACK);
    paint_round(p, SIDE - 4, y, PW - 2 * SIDE + 8, h, 8, CARD);
    mark(p, SIDE + 12, y + 7 + (high < 20 ? high / 2 : 8), m);
    paint_lines(p, f, SIDE + 28, y + 7, w, s, TEXT);
}
