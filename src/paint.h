/* Boxes, discs and text on an upright 320 x 240 picture, 16 bits a pixel. */
#ifndef TEMPO_PAINT_H
#define TEMPO_PAINT_H
#include <stdint.h>
#define PW 320
#define PH 240
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
typedef struct { uint16_t code, at, cols, advance; } Glyph;
typedef struct { const Glyph *glyphs; const uint8_t *data; int count, height; } Font;
extern const Font FONT_TEXT, FONT_BOLD, FONT_SMALL, FONT_TITLE;
extern const Font FONT_SPEED, FONT_BIG;                            /* only numbers */
#define LEFT_ARROW "\x7f"
#define RIGHT_ARROW "\x80"
#define DOT "\x81"
void paint_box(uint16_t *p, int x, int y, int w, int h, uint16_t c);
void paint_disc(uint16_t *p, int cx, int cy, int r, uint16_t c);   /* smooth edge */
void paint_round(uint16_t *p, int x, int y, int w, int h, int r, uint16_t c);      /* a box with round corners */
/* a stroke with round ends; places and half its width in eighths of a pixel */
void paint_stroke(uint16_t *p, int x0, int y0, int x1, int y1, int half, uint16_t c);
/* part of a ring 2 * half wide, clockwise between two directions from its centre, with round ends */
void paint_arc(uint16_t *p, int cx, int cy, int r, int half, const int from[2], const int to[2], uint16_t c);
int text_width(const Font *f, const char *s);
int paint_text(uint16_t *p, const Font *f, int x, int y, const char *s, uint16_t c);  /* the x after it */
/* in lines of at most w pixels, broken at spaces; the y below the last line. p 0: only that y */
int paint_lines(uint16_t *p, const Font *f, int x, int y, int w, const char *s, uint16_t c);
#endif
