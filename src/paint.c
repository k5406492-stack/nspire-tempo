#include "paint.h"
#include <string.h>

static void dot(uint16_t *p, int x, int y, uint16_t c, unsigned a)      /* a: 0-15 */
{
    if (x < 0 || y < 0 || x >= PW || y >= PH || !a)
        return;
    uint16_t *const d = p + y * PW + x;
    const unsigned b = 15 - a, o = *d;
    *d = (uint16_t)((((c >> 11) * a + (o >> 11) * b) / 15) << 11 |
                    (((c >> 5 & 63) * a + (o >> 5 & 63) * b) / 15) << 5 | ((c & 31) * a + (o & 31) * b) / 15);
}

void paint_box(uint16_t *p, int x, int y, int w, int h, uint16_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < PH; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < PW; i++)
            p[j * PW + i] = c;
}

void paint_disc(uint16_t *p, int cx, int cy, int r, uint16_t c)
{
    for (int y = -r - 1; y <= r + 1; y++)
        for (int x = -r - 1; x <= r + 1; x++) {
            unsigned in = 0;
            for (int s = 0; s < 16; s++) {            /* 4 x 4 looks at each pixel, in eighths */
                const int u = x * 8 + s % 4 * 2 - 3, v = y * 8 + s / 4 * 2 - 3;
                in += u * u + v * v <= r * r * 64;
            }
            dot(p, cx + x, cy + y, c, in * 15 / 16);
        }
}

void paint_round(uint16_t *p, int x, int y, int w, int h, int r, uint16_t c)
{
    paint_box(p, x, y + r, w, h - 2 * r, c);
    paint_box(p, x + r, y, w - 2 * r, r, c);
    paint_box(p, x + r, y + h - r, w - 2 * r, r, c);
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            unsigned in = 0;
            for (int s = 0; s < 16; s++) {
                const int u = (r - i) * 8 - s % 4 * 2 - 1, v = (r - j) * 8 - s / 4 * 2 - 1;
                in += u * u + v * v <= r * r * 64;
            }
            in = in * 15 / 16;
            dot(p, x + i, y + j, c, in), dot(p, x + w - 1 - i, y + j, c, in);
            dot(p, x + i, y + h - 1 - j, c, in), dot(p, x + w - 1 - i, y + h - 1 - j, c, in);
        }
}

void paint_stroke(uint16_t *p, int x0, int y0, int x1, int y1, int half, uint16_t c)
{
    const int dx = x1 - x0, dy = y1 - y0, len = dx * dx + dy * dy;
    const int left = (x0 < x1 ? x0 : x1) - half, right = (x0 > x1 ? x0 : x1) + half;
    const int top = (y0 < y1 ? y0 : y1) - half, bottom = (y0 > y1 ? y0 : y1) + half;
    for (int y = top / 8 - 1; y <= bottom / 8 + 1; y++)
        for (int x = left / 8 - 1; x <= right / 8 + 1; x++) {
            unsigned in = 0;
            for (int s = 0; s < 16; s++) {
                const int u = x * 8 + s % 4 * 2 + 1 - x0, v = y * 8 + s / 4 * 2 + 1 - y0;
                int t = u * dx + v * dy;             /* how far along, of len */
                t = t < 0 ? 0 : t > len ? len : t;
                const int ex = len ? u - dx * t / len : u, ey = len ? v - dy * t / len : v;
                in += ex * ex + ey * ey <= half * half;
            }
            dot(p, x, y, c, in * 15 / 16);
        }
}

static unsigned root(unsigned v)
{
    unsigned r = 0;
    for (unsigned bit = 1u << 15; bit; bit >>= 1)
        if ((r | bit) * (r | bit) <= v)
            r |= bit;
    return r;
}
/* 0-4095, clockwise from the right: in the order of the real angle, which is all that's needed */
static int turn(int x, int y)
{
    const int u = x < 0 ? -x : x, v = y < 0 ? -y : y, a = u + v ? v * 1024 / (u + v) : 0;
    return (y >= 0 ? x >= 0 ? a : 2048 - a : x < 0 ? 2048 + a : 4096 - a) & 4095;
}

void paint_arc(uint16_t *p, int cx, int cy, int r, int half, const int from[2], const int to[2], uint16_t c)
{
    const int start = turn(from[0], from[1]), sweep = (turn(to[0], to[1]) - start) & 4095, out = r + half + 1, in = r - half - 1;
    for (int y = -out; y <= out; y++)
        for (int x = -out; x <= out; x++) {
            const int d2 = x * x + y * y;
            if (d2 > out * out || d2 < in * in || ((turn(x, y) - start) & 4095) > sweep)
                continue;
            int off = (int)root((unsigned)d2 * 256) - r * 16;       /* from the middle of the ring, in sixteenths */
            off = half * 16 + 8 - (off < 0 ? -off : off);
            if (off > 0)
                dot(p, cx + x, cy + y, c, (unsigned)(off > 16 ? 16 : off) * 15 / 16);
        }
    for (int i = 0; i < 2; i++) {
        const int *const e = i ? to : from;
        const int len = (int)root((unsigned)(e[0] * e[0] + e[1] * e[1]));
        const int x = cx * 8 + 4 + e[0] * r * 8 / len, y = cy * 8 + 4 + e[1] * r * 8 / len;
        paint_stroke(p, x, y, x, y, half * 8, c);
    }
}

static const Glyph *glyph(const Font *f, char ch)
{
    const unsigned c = (unsigned char)ch;
    for (int i = 0; i < f->count; i++)
        if (f->glyphs[i].code == c)
            return &f->glyphs[i];
    return &f->glyphs[0];
}

int text_width(const Font *f, const char *s)
{
    int w = 0;
    while (*s)
        w += glyph(f, *s++)->advance;
    return w;
}

int paint_text(uint16_t *p, const Font *f, int x, int y, const char *s, uint16_t c)
{
    for (; *s; s++) {
        const Glyph *const g = glyph(f, *s);
        const uint8_t *const d = f->data + g->at;
        for (int i = 0; i < g->cols * f->height; i++)
            dot(p, x - 1 + i % g->cols, y + i / g->cols, c, i % 2 ? d[i / 2] & 15u : d[i / 2] >> 4);
        x += g->advance;
    }
    return x;
}

int paint_lines(uint16_t *p, const Font *f, int x, int y, int w, const char *s, uint16_t c)
{
    char line[96];
    while (*s) {
        size_t n = 0, end = 0;
        for (;;) {                                    /* as many whole words as fit */
            size_t k = end + strspn(s + end, " ");
            k += strcspn(s + k, " ");
            if (!strncmp(s + k, " MHz", 4))           /* a number stays with its MHz */
                k += 4 + strcspn(s + k + 4, " ");
            if (k == end || k >= sizeof line)
                break;
            memcpy(line, s, k), line[k] = 0;
            if (text_width(f, line) > w)
                break;
            n = end = k;
        }
        if (!n)
            for (n = 1; s[n] && n + 1 < sizeof line; n++) {     /* a word longer than a line is cut */
                memcpy(line, s, n + 1), line[n + 1] = 0;
                if (text_width(f, line) > w)
                    break;
            }
        memcpy(line, s, n), line[n] = 0;
        if (p)
            paint_text(p, f, x, y, line, c);
        y += f->height + 1;
        s += n;
        s += strspn(s, " ");
    }
    return y;
}
