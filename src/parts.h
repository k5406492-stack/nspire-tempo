/* The parts Tempo's screens are made of, and their colours. */
#ifndef TEMPO_PARTS_H
#define TEMPO_PARTS_H
#include "paint.h"
#define BACK RGB(16, 20, 32)
#define CARD RGB(32, 40, 56)
#define EDGE RGB(56, 68, 96)            /* key caps, the row that is chosen, the empty dial */
#define TEXT RGB(240, 244, 248)
#define SOFT RGB(160, 172, 192)
#define FAINT RGB(104, 116, 144)
#define BLUE RGB(88, 168, 255)          /* up to normal speed */
#define AMBER RGB(255, 180, 72)         /* faster than normal */
#define RED RGB(255, 112, 104)          /* blocked, or gone wrong */
#define WINE RGB(112, 44, 48)
#define SIDE 12                         /* room left and right */
#define FOOT 215

void page(uint16_t *p, const char *title);
void centred(uint16_t *p, const Font *f, int x, int y, const char *s, uint16_t c);
/* < or >, its middle at x, y */
void chevron(uint16_t *p, int x, int y, int way, uint16_t c);
/* A round mark, its middle at x, y */
typedef enum { MARK_GOOD, MARK_BAD, MARK_BUSY } Mark;
void mark(uint16_t *p, int x, int y, Mark m);
void button(uint16_t *p, int x, int y, int w, const char *s, uint16_t fill, uint16_t ink);
/* The keys at the bottom: "P\nPrograms\nEsc\nLeave", spread over the whole width */
void keys(uint16_t *p, const char *s);
/* The message, on a card that ends just above the keys and is as high as it needs */
void message(uint16_t *p, const char *s, Mark m);
#endif
