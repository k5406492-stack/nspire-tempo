/* The stability test's work: things with one right answer, worked out again and again at a new
 * speed. Plain C but for the generated ARM code, so qemu gives the PC's answers to compare. */
#ifndef TEMPO_STRESS_H
#define TEMPO_STRESS_H
#include <stdint.h>

typedef enum { W_NONE, W_PATTERN, W_COPY, W_CODE, W_PICTURE, W_WORLD, W_OS, W_SPEED, W_KINDS } WrongKind;
typedef struct { WrongKind kind; unsigned part; uint32_t at, got, want; } Wrong;
extern const char *const WRONG_TEXT[W_KINDS];

#define STRESS_BYTES (2u * 1024 * 1024)      /* patterns and copies */
#define CODE_WORDS (192u * 1024)             /* 768 KB of code: 48 times the cache */
#define CODE_SEEDS 4
#define SCENES 9

/* flush: data cache written out, instruction cache emptied. 0: ready */
int stress_init(void (*flush)(void));
void stress_done(void);      /* also after a failed stress_init */
/* The right answers, worked out twice; 0: the two agree. At a rated speed. */
int stress_learn(void);
extern uint32_t stress_code_sum[CODE_SEEDS];
/* Each: 1 all right, 0 with *w filled in. i: the round, which picks patterns. */
int stress_patterns(int i, Wrong *w);
int stress_copies(int i, Wrong *w);
int stress_code(int i, Wrong *w);

/* scenes.c: Terrane's engine draws fixed views of a fixed world */
int scenes_init(void);
void scenes_done(void);      /* after either answer: what isn't given back stays taken until a reset */
int scenes_learn(void);
extern uint32_t scenes_sum[SCENES], scenes_world;
int scenes_round(void (*show)(uint16_t *picture), Wrong *w);

/* The OS's own memory: hashes of 64 KB blocks, those that change by themselves left out.
 * Only read. */
#define OS_START 0x10000000u
#define OS_BLOCK 0x10000u
#define OS_BLOCKS 176u                       /* 11 MB: up to the clock tables at 0x10B2247C */
void os_note(const uint32_t *start);         /* before a round of everything */
unsigned os_settle(const uint32_t *start);   /* after it: how many blocks stand still */
int os_same(const uint32_t *start, Wrong *w);
#endif
