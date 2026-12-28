/* The stability test's work as ARM code under qemu: the right answers, for the calculator's to be
 * compared with; and that a single wrong bit anywhere is noticed. stress_arm N: part N. */
#define _GNU_SOURCE
#include <signal.h>
#include <ucontext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <malloc.h>
#include "../src/stress.h"

static void flush(void) {}
static void *base[3]; static size_t len[3]; static int blocks = -1;     /* (not the C library's own, before main) */
void *__real_malloc(size_t n);
void *__wrap_malloc(size_t n);
static int out;                               /* pieces taken and not given back */
void *__real_calloc(size_t a, size_t b); void *__wrap_calloc(size_t a, size_t b);
void *__wrap_calloc(size_t a, size_t b) { void *p = __real_calloc(a, b); out += p != 0; return p; }
void *__real_realloc(void *p, size_t n); void *__wrap_realloc(void *p, size_t n);
void *__wrap_realloc(void *p, size_t n) { out += !p; return __real_realloc(p, n); }
void *__wrap_malloc(size_t n)                /* memory that code may run from; the test's own three blocks are remembered */
{
    out++;
    if (blocks < 0 || blocks >= 3) return __real_malloc(n);
    len[blocks] = n;
    return base[blocks++] = mmap(0, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
}
void __real_free(void *p); void __wrap_free(void *p);
void __wrap_free(void *p) { out -= p != 0; for (int i = 0; i < 3; i++) if (p == base[i]) return; __real_free(p); }

static void crashed(int s, siginfo_t *si, void *ctx)
{
    const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
    printf("FAILED: signal %d at %p, pc %08lX, lr %08lX; blocks %p %p %p\n", s, si->si_addr, m->arm_pc, m->arm_lr, base[0], base[1], base[2]);
    fflush(stdout);
    _Exit(4);
}

int main(int argc, char **argv)
{
    struct sigaction sa = {.sa_sigaction = crashed, .sa_flags = SA_SIGINFO};
    sigaction(SIGSEGV, &sa, 0), sigaction(SIGILL, &sa, 0), sigaction(SIGBUS, &sa, 0);
    const int part = argc > 1 ? atoi(argv[1]) : 0;
    Wrong w = {0};
    unsigned bad = 0;
    if (part >= 100) {                           /* a read of a hardware page: must end in crashed(), so that */
        static const uint32_t AT[] = {0xC0000000u, 0xC0000024u, 0xB0000004u, 0x90000000u, 0x90140030u, 0xA4008000u, 0xDC000008u};
        return (int)*(volatile uint32_t *)(uintptr_t)AT[(part - 100) % 7] & 0;     /* part 0 finishing proves none happened */
    }
    blocks = 0;
    if (stress_init(flush)) return 2;
    blocks = 3;
    uint32_t *const code = base[1];
    static char stdout_buf[4096];
    setvbuf(stdout, stdout_buf, _IOFBF, sizeof stdout_buf);     /* (else its own piece is counted) */
    if (part == 0) {
        out = 3;
        for (int i = 0; i < 3; i++) {            /* given back whole, and as good the next time */
            if (scenes_init() || out < 5) return puts("FAILED: no world"), 2;
            scenes_done();
            if (out != 3) return printf("FAILED: %d pieces of memory kept by the world\n", out - 3), 1;
        }
        if (scenes_init()) return 2;
        if (stress_learn() || scenes_learn()) return puts("FAILED: the answers differ from one time to the next"), 1;
        printf("answers:");
        for (int i = 0; i < CODE_SEEDS; i++) printf(" %08X", (unsigned)stress_code_sum[i]);
        for (int i = 0; i < SCENES; i++) printf(" %08X", (unsigned)scenes_sum[i]);
        printf(" %08X\n", (unsigned)scenes_world);
        for (int i = 0; i < 5 && !bad; i++)
            bad = !(stress_patterns(i, &w) && stress_copies(i, &w) && stress_code(i, &w) && scenes_round(0, &w));
        scenes_done(), stress_done();
        if (out) printf("FAILED: %d pieces of memory kept\n", out), bad = 1;
        if (w.kind) printf("FAILED: %s part %u\n", WRONG_TEXT[w.kind], w.part);
        return (int)bad;
    }
    /* one bit wrong in an instruction that runs, in the constants, or in the code's table */
    if (stress_learn()) return 1;
    unsigned noticed = 0, tried = 0, by_run = 0;
    srand((unsigned)part);
    for (int k = 0; k < 150; k++) {
        const uint32_t at = 16 + (uint32_t)rand() % (CODE_WORDS - 64);
        const uint32_t ins = code[at];
        if ((ins & 0xFFF00000u) == 0xE2800000u || (ins & 0x0C000000u) != 0 ||
            ins >> 28 != 14 || (ins & 0x01F00000u) == 0x01500000u) continue;      /* skipped ones; loads could crash; a comparison may come out the same, a way not taken too */
        code[at] ^= 1u << 7;                 /* another shift (or, in a multiply, no multiply: left out) */
        if ((ins & 0x0F0000F0u) == 0x00000090u) { code[at] = ins; continue; }
        const uint32_t keep = stress_code_sum[0];
        tried++;
        noticed += !stress_code(0, &w);
        if (w.part == 99) printf("  not in the result: %08X\n", (unsigned)ins);
        by_run += w.kind == W_CODE && w.part != 99;
        code[at] = ins;
        if (stress_code_sum[0] != keep || !stress_code(0, &w)) { puts("FAILED: not right again"); return 1; }
        w = (Wrong){0};
    }
    printf("part %d: one bit of code changed %u times, noticed %u (%u by its result)\n", part, tried, noticed, by_run);
    if (noticed != tried || by_run != tried || tried < 10) puts("FAILED"), bad = 1;
    return (int)bad;
}
