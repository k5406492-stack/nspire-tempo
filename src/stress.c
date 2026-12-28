#include "stress.h"
#include <stdlib.h>
#include <string.h>

const char *const WRONG_TEXT[W_KINDS] = {"nothing", "memory pattern", "memory copy", "code run from memory", "Terrane picture",
                                         "Terrane world", "the OS's memory", "measured speed"};
#define WORDS (STRESS_BYTES / 4)
#define HALF (WORDS / 2)
#define TABLE 1024u
static uint32_t *mem, *code, *table, *scratch;
static void (*flush_)(void);
uint32_t stress_code_sum[CODE_SEEDS];
static uint32_t code_hash;

static int wrong(Wrong *w, WrongKind kind, unsigned part, uint32_t at, uint32_t got, uint32_t want)
{
    *w = (Wrong){kind, part, at, got, want};
    return 0;
}
static uint32_t hash(const uint32_t *p, uint32_t words)
{
    uint32_t h = 2166136261u;
    while (words--)
        h = (h ^ *p++) * 16777619u, h ^= h >> 15;
    return h;
}

/* ---- generated code ---- */
static uint32_t rng;
static uint32_t rnd(uint32_t n) { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return (rng >> 3) % n; }

/* ARMv5 that is defined whatever the numbers: r0-r7 values, r8 table (read), r9 scratch, r12
 * spare. No value is thrown away: each instruction changes its register by the others, so that one
 * wrong bit is still there at the end. (tests/stress_arm.c changes bits and looks.) */
static void generate(void)
{
    static const uint32_t OPS[] = {0x1, 0x2, 0x3, 0x4};              /* eor sub rsb add */
    uint32_t *p = code, *const end = code + CODE_WORDS - 32;    /* room for the longest piece and the ending */
#define DP(cond, op, s, rd, rn, rm, sh, n) ((uint32_t)(cond) << 28 | (op) << 21 | (uint32_t)(s) << 20 | (rn) << 16 | (rd) << 12 | (n) << 7 | (sh) << 5 | (rm))
    *p++ = 0xE92D43F0u;                                              /* push {r4-r9, lr} */
    *p++ = DP(14, 0xDu, 0, 8u, 0u, 1u, 0u, 0u);                      /* mov r8, r1 */
    *p++ = DP(14, 0xDu, 0, 9u, 0u, 2u, 0u, 0u);
    for (uint32_t r = 1; r < 8; r++)
        *p++ = DP(14, 0x4u, 0, r, r - 1, r - 1, 3u, r + 4);          /* add r, r-1, r-1 ror n */
    while (p < end) {
        const uint32_t rd = rnd(8), rn = (rd + 1 + rnd(7)) & 7, rm = (rd + 1 + rnd(7)) & 7, n = 1 + rnd(31), sh = rnd(4), at = rnd(TABLE) * 4;
        switch (rnd(8)) {
        case 0: case 1: case 2:
            *p++ = DP(14, OPS[rnd(4)], 0, rd, rd, rm, sh, n);
            *p++ = DP(14, 0x1u, 0, rn, rn, rd, 3u, n);
            break;
        case 3:                                                      /* mla: rd += rm x rn */
            *p++ = 0xE0200090u | rd << 16 | rd << 12 | rn << 8 | rm;
            break;
        case 4:
            *p++ = 0xE5980000u | 12u << 12 | at;                     /* ldr r12, [r8, #at] */
            *p++ = DP(14, 0x4u, 0, rd, rd, 12u, 3u, n);
            break;
        case 5:                                                      /* swap with the scratch memory */
            *p++ = 0xE5990000u | 12u << 12 | at;
            *p++ = 0xE5890000u | rd << 12 | at;                      /* str rd, [r9, #at] */
            *p++ = DP(14, 0x4u, 0, rd, rd, 12u, 0u, n & 7);
            break;
        case 6:                                                      /* cmp; one of two ways */
            *p++ = DP(14, 0xAu, 1, 0u, rn, rm, 0u, 0u);
            *p++ = DP(8, 0x4u, 0, rd, rd, rn, 3u, n);
            *p++ = DP(9, 0x1u, 0, rd, rd, rm, 3u, n);
            break;
        case 7: {                                                    /* jump over up to 12 instructions */
            const uint32_t over = 1 + rnd(12);
            *p++ = 0xEA000000u | (over - 1);
            for (uint32_t k = 0; k < over; k++)
                *p++ = 0xE2800001u | rnd(8) << 16 | rnd(8) << 12;    /* add rX, rY, #1: never run */
            break;
        }
        }
    }
    for (uint32_t r = 1; r < 8; r++)
        *p++ = DP(14, 0x4u, 0, 0u, r, 0u, 3u, r * 3);
    *p++ = 0xE8BD83F0u;                                              /* pop {r4-r9, pc} */
    while (p < code + CODE_WORDS)
        *p++ = 0xE12FFF1Eu;
}

static uint32_t run_code(uint32_t seed)
{
#ifdef __arm__
    memcpy(scratch, table, TABLE * 4);
    const uint32_t r = ((uint32_t (*)(uint32_t, const uint32_t *, uint32_t *))(uintptr_t)code)(seed * 2654435761u + 1, table, scratch);
    return r ^ hash(scratch, TABLE);
#else
    return seed;                             /* the PC's tests don't run it; qemu's do */
#endif
}

int stress_init(void (*flush)(void))
{
    flush_ = flush;
    mem = malloc(STRESS_BYTES), code = malloc(CODE_WORDS * 4), table = malloc(TABLE * 8);
    if (!mem || !code || !table)
        return 1;
    scratch = table + TABLE;
    rng = 20261226u;
    for (uint32_t i = 0; i < TABLE; i++)
        table[i] = rnd(0x1FFFFFFF) * 2654435761u;
    generate();
    flush_();
    return 0;
}
void stress_done(void) { free(mem), free(code), free(table); mem = code = table = 0; }

int stress_learn(void)
{
    int bad = 0;
    code_hash = hash(code, CODE_WORDS);
    for (int s = 0; s < CODE_SEEDS; s++)
        stress_code_sum[s] = run_code((uint32_t)s);
    for (int s = 0; s < CODE_SEEDS; s++)
        bad += run_code((uint32_t)s) != stress_code_sum[s];
    return bad + (hash(code, CODE_WORDS) != code_hash);
}

int stress_code(int i, Wrong *w)
{
    for (unsigned k = 0; k < CODE_SEEDS * 2; k++) {
        const unsigned s = (k + (unsigned)i) % CODE_SEEDS;
        /* traffic in between, so that the caches are full of something else, some of it unwritten */
        memcpy(mem + (k & 7) * 16384, mem + HALF + ((k + 3) & 7) * 16384, 65536);
        const uint32_t got = run_code(s);
        if (got != stress_code_sum[s])
            return wrong(w, W_CODE, s, 0, got, stress_code_sum[s]);
    }
    const uint32_t h = hash(code, CODE_WORDS);
    return h == code_hash || wrong(w, W_CODE, 99, 0, h, code_hash);
}

/* ---- memory ---- */
static uint32_t pattern(int kind, uint32_t i, uint32_t seed)
{
    switch (kind) {
    case 0: { const uint32_t v = (i + seed) * 0x9E3779B9u; return v ^ v >> 15; }
    case 1: return i & 1 ? 0xFFFFFFFFu : 0;                  /* every data line at once */
    case 2: return i & 1 ? 0x55555555u : 0xAAAAAAAAu;
    default: return i & 1 ? ~(1u << (i >> 1 & 31)) : 1u << (i >> 1 & 31);     /* one line against the rest */
    }
}

int stress_patterns(int i, Wrong *w)
{
    const int kind = i & 3;
    const uint32_t seed = (uint32_t)i * 7919u;
    for (uint32_t k = 0; k < WORDS; k++)
        mem[k] = pattern(kind, k, seed);
    for (uint32_t k = 0; k < WORDS; k++)
        if (mem[k] != pattern(kind, k, seed))
            return wrong(w, W_PATTERN, (unsigned)kind, k, mem[k], pattern(kind, k, seed));
    for (uint32_t k = WORDS; k-- > 0;)                       /* read, turn round, write, backwards */
        mem[k] = ~mem[k];
    for (uint32_t k = 0; k < WORDS; k++)
        if (mem[k] != ~pattern(kind, k, seed))
            return wrong(w, W_PATTERN, (unsigned)kind + 4, k, mem[k], ~pattern(kind, k, seed));
    return 1;
}

int stress_copies(int i, Wrong *w)
{
    const uint32_t seed = (uint32_t)i * 104729u;
    for (uint32_t k = 0; k < HALF; k++)
        mem[k] = pattern(0, k, seed);
    for (int n = 0; n < 4; n++) {                            /* there and back, 1 MB at a time */
        memcpy(mem + HALF, mem, HALF * 4);
        memcpy(mem, mem + HALF, HALF * 4);
    }
    for (uint32_t k = 0; k < WORDS; k++)
        if (mem[k] != pattern(0, k % HALF, seed))
            return wrong(w, W_COPY, k >= HALF, k, mem[k], pattern(0, k % HALF, seed));
    return 1;
}

/* ---- the OS's memory ---- */
static uint32_t os_hash[OS_BLOCKS];
static uint8_t os_moves[OS_BLOCKS];
static uint32_t block(const uint32_t *start, unsigned b) { return hash(start + b * (OS_BLOCK / 4), OS_BLOCK / 4); }
void os_note(const uint32_t *start)
{
    memset(os_moves, 0, sizeof os_moves);
    for (unsigned b = 0; b < OS_BLOCKS; b++)
        os_hash[b] = block(start, b);
}
unsigned os_settle(const uint32_t *start)
{
    unsigned still = 0;
    for (unsigned b = 0; b < OS_BLOCKS; b++)
        os_moves[b] = block(start, b) != os_hash[b], still += !os_moves[b];
    return still;
}
int os_same(const uint32_t *start, Wrong *w)
{
    for (unsigned b = 0; b < OS_BLOCKS; b++) {
        if (os_moves[b])
            continue;
        const uint32_t h = block(start, b);
        if (h != os_hash[b])
            return wrong(w, W_OS, b, OS_START + b * OS_BLOCK, h, os_hash[b]);
    }
    return 1;
}
