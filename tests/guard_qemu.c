/* Ndless's own handler (built from its source) and Tempo's in front of it, their real machine code
 * under qemu-arm. The privileged instructions trap and are played here. Programs' calls are made as the
 * processor makes them: return address, saved flags, off to the vector. The "OS" behind it checks what
 * reaches it: number, arguments, the stack's too. Then what comes back: results, registers, flags. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include "../sim/sim.h"
#include "../src/hw_guard_nspire.h"
#include "../src/hw_switch_nspire.h"

static uint32_t spsr;                    /* the banked register: what the caller's flags and mode were */
static unsigned bad, traps;
#define FAIL(...) do { if (bad++ < 20) { printf("FAILED: "); printf(__VA_ARGS__); puts(""); } } while (0)

static void on_memory(int s, siginfo_t *si, void *ctx)
{
    uint32_t *r = (uint32_t *)&((ucontext_t *)ctx)->uc_mcontext.arm_r0, i = *(uint32_t *)r[15];
    static uint32_t opened;
    (void)s;
    /* guard_stubs is code in data memory: Linux minds, a calculator doesn't */
    if ((uint32_t)si->si_addr == r[15] && opened != r[15] >> 12) {
        opened = r[15] >> 12;
        if (!mprotect((void *)(r[15] & ~0xFFFu), 4096, PROT_READ | PROT_WRITE | PROT_EXEC)) return;
    }
    const uint32_t base = r[i >> 16 & 15], off = i & 0xFFF, a = i & 1u << 23 ? base + off : base - off;
    if ((i & 0x0F600000u) != 0x05000000u || a < 0x90000000u) {
        printf("FAILED: a trap at %08X (%08X), address %08X\n", (unsigned)r[15], (unsigned)i, (unsigned)a);
        fflush(stdout), _Exit(3);
    }
    traps++;
    if (i & 1u << 20) r[i >> 12 & 15] = sim_rd(a);
    else sim_wr(a, r[i >> 12 & 15]);
    r[15] += 4;
}
static void on_illegal(int s, siginfo_t *si, void *ctx)
{
    ucontext_t *u = ctx;
    uint32_t *r = (uint32_t *)&u->uc_mcontext.arm_r0, i = *(uint32_t *)r[15];
    (void)s, (void)si;
    r[15] += 4;
    if ((i & 0x0FFFFFFFu) == 0x0E17FF7Au || (i & 0x0FFFFFFFu) == 0x0E17FF7Eu) u->uc_mcontext.arm_cpsr |= 1u << 30;
    else if ((i & 0x0FFF0FFFu) == 0x0E070F9Au) sim_drain();
    else if ((i & 0x0FFF0FFFu) == 0x0E070F90u) sim_wait_int();
    else if ((i & 0x0FFF0FFFu) == 0x0E070F15u) ;
    else if ((i & 0x0FFF0FFFu) == 0x014F0000u) r[i >> 12 & 15] = spsr;                   /* mrs rd, spsr */
    else if ((i & 0x0FF0FFF0u) == 0x0160F000u) spsr = r[i & 15];                         /* msr spsr, rm */
    else if (i == 0xE25FF004u) u->uc_mcontext.arm_cpsr = ((uint32_t)u->uc_mcontext.arm_cpsr & 0x0FFFFFFFu) | (spsr & 0xF0000000u);   /* subs pc, pc, #4 */
    else if ((i & 0x0FFF0FFFu) == 0x0E120F10u) r[i >> 12 & 15] = SIM_TABLE;
    else {
        printf("FAILED: instruction %08X at %08X\n", (unsigned)i, (unsigned)r[15] - 4);
        fflush(stdout), _Exit(3);
    }
}

static void on_alarm(int s, siginfo_t *si, void *ctx)
{
    const uint32_t *r = (uint32_t *)&((ucontext_t *)ctx)->uc_mcontext.arm_r0;
    (void)s, (void)si;
    printf("FAILED: still going after 20 s, at %08X (lr %08X, r0 %08X), %u traps, x%u\n", (unsigned)r[15], (unsigned)r[14], (unsigned)r[0], traps, sim.real_m);
    _Exit(4);
}

/* ---- the "OS": every call lands in one of these, the number found through the tables ---- */
typedef struct { uint32_t number, a[7]; unsigned m; } Seen;
static Seen seen[16];
static int nseen;
static uint32_t (*inside)(void);
uint32_t arrived(const uint32_t *a, uint32_t number)
{
    Seen *const s = &seen[nseen++ & 15];
    s->number = number, s->m = sim.real_m;
    memcpy(s->a, a, 16), memcpy(s->a + 4, a + 4 + 2, 12);          /* past ip and lr below */
    if (inside) { uint32_t (*f)(void) = inside; inside = 0; f(); }
    return number * 3 + a[0];
}
extern uint32_t entries[];               /* for each number: ldr ip, =number; b land */
__asm__(".arm\n.global entries\nentries:\n.set n, 0\n.rept 720\n mov ip, #(n & 0xFF)\n orr ip, ip, #(n & 0xFF00)\n b land\n.set n, n + 1\n.endr\n"
        "land: push {r0-r3, ip, lr}\n mov r0, sp\n mov r1, ip\n bl arrived\n add sp, sp, #4\n pop {r1-r3, ip, lr}\n mvn r1, r0\n mvn ip, #0\n cmn ip, #1\n bx lr\n");
/* (it leaves r1 and r12 changed and the flags spoilt, as a real call may) */
uint32_t sc_ext_table[16], emu_sysc_table[2];
void *ut_next_descriptor[4];
extern void *sc_addrs_ptr;
extern const uint32_t ints_swi_handler[];
static uint32_t os_table[512];
static const char PATH[] = "/games/x.tns";
const char *const program_path = PATH;
/* nl_exec: Tempo's own use of it starts the program; a program's is a call like any other */
extern void exec_entry(void);
__asm__(".arm\nexec_entry:\n ldr ip, =program_path\n ldr ip, [ip]\n cmp r0, ip\n beq program\n mov ip, #0x260\n orr ip, ip, #2\n b land\n .ltorg\n");

/* ---- a program's call ---- */
typedef struct { uint32_t r[13], flags; } After;     /* r0-r12 and the flags afterwards */
static uint32_t *code;                   /* where the calling instructions are put */
extern uint32_t make_call(const uint32_t *in, After *out, uint32_t lr, void *to);
__asm__(".arm\nmake_call:\n push {r4-r11, lr}\n sub sp, sp, #20\n str r1, [sp, #16]\n"      /* three stack arguments below */
        " ldr r4, [r0, #16]\n str r4, [sp]\n ldr r4, [r0, #20]\n str r4, [sp, #4]\n ldr r4, [r0, #24]\n str r4, [sp, #8]\n"
        " mov lr, r2\n mov ip, r3\n ldm r0, {r0-r3}\n"
        " ldr r4, =0x44440004\n ldr r5, =0x55550005\n ldr r6, =0x66660006\n ldr r7, =0x77770007\n ldr r8, =0x88880008\n ldr r9, =0x99990009\n ldr r10, =0xAAAA000A\n ldr r11, =0xBBBB000B\n"
        " bx ip\n"
        ".global came_back\ncame_back:\n str ip, [sp, #12]\n ldr ip, [sp, #16]\n stm ip!, {r0-r11}\n mrs r0, cpsr\n str r0, [ip, #4]\n ldr r0, [sp, #12]\n str r0, [ip]\n"
        " add sp, sp, #20\n pop {r4-r11, pc}\n .ltorg\n");
extern void came_back(void);
#define VECTOR (*(uint32_t *)VECTOR_SWI)
static uint32_t vec;                     /* what it holds while the program runs */
static int guarded;
static unsigned held_harmless, done;
/* by the names in syscall-list.h: these touch files, boxes, tasks, or aren't plainly in memory */
static int must_be_slow(uint32_t n) { return n <= 4 || n == 10 || n == 12 || (n >= 15 && n <= 25) || n == 30 || n == 33 || n == 34 || (n >= 52 && n <= 54) || n == 60 || n == 65 ||
    n == 69 || n == 70 || n == 74 || (n >= 88 && n < 400) || n == 610 || n >= 700; }

static void do_call(uint32_t number, int thumb, uint32_t flags)
{
    uint32_t in[7];
    static uint32_t n;
    After out;
    for (int i = 0; i < 7; i++) in[i] = 0x1000u * ++n + (uint32_t)i;
    const int was = nseen;
    uint32_t lr;
    if (thumb) {                         /* swi n; then a jump out of thumb, back here */
        uint16_t *const t = (uint16_t *)code + 33;
        t[0] = (uint16_t)(0xDF00u | number), t[1] = 0x4778 /* bx pc */, t[2] = 0x46C0;
        lr = (uint32_t)&t[1];
        uint32_t *const a = (uint32_t *)(lr + 4);
        a[0] = 0xE51FF004u, a[1] = (uint32_t)came_back;
    } else {
        code[0] = 0xEF000000u | number, code[1] = 0xE51FF004u, code[2] = (uint32_t)came_back;
        lr = (uint32_t)&code[1];
    }
    __builtin___clear_cache((char *)code, (char *)code + 256);
    spsr = 0x13u | 0x80u | flags | (thumb ? 0x20u : 0);
    make_call(in, &out, lr, (void *)vec);
    const Seen *const s = &seen[was & 15];
    const uint32_t kind = number & 0xF00000u, at = number & 0xFFFFFu;
    if (kind == CALL_VAR) {
        if (nseen != was || out.r[0] != os_table[at]) FAIL("variable %X: %08X", (unsigned)number, (unsigned)out.r[0]);
    } else {
        const uint32_t want = kind == CALL_EXT ? 600 + at : kind == CALL_EMU ? 700 + at : at;
        if (nseen <= was || s->number != want || memcmp(s->a, in, 28)) FAIL("call %X arrived as %u with %X, stack %X %X %X", (unsigned)number, (unsigned)s->number, (unsigned)s->a[0], (unsigned)s->a[4], (unsigned)s->a[5], (unsigned)s->a[6]);
        if (out.r[0] != want * 3 + in[0] || out.r[1] != ~out.r[0]) FAIL("call %X came back with %X, %X", (unsigned)number, (unsigned)out.r[0], (unsigned)out.r[1]);
        if (guarded && must_be_slow(want) && s->m != 33) FAIL("call %X was made at x%u", (unsigned)number, s->m);
        if (guarded && !must_be_slow(want) && want != 14 && want < 500 && s->m == 33) held_harmless++;
        if (out.r[2] != in[2] || out.r[3] != in[3]) FAIL("call %X: r2, r3", (unsigned)number);
    }
    for (uint32_t i = 4; i < 12; i++) if (out.r[i] != i * 0x11110000u + i) FAIL("call %X changed r%u", (unsigned)number, (unsigned)i);
    if ((out.flags & 0xF0000000u) != flags) FAIL("call %X: flags %08X, not %08X", (unsigned)number, (unsigned)out.flags, (unsigned)flags);
}

static uint32_t nested(void) { do_call(1, 0, 0x40000000u); do_call(CALL_VAR | 9, 0, 0); return 0; }

/* what Ndless does with a program: load it, interrupts off, run it */
int program(const char *path, int argsn, char **args)
{
    static const uint32_t KIND[] = {0, CALL_EXT, CALL_EMU, CALL_VAR}, MANY[] = {377, 16, 2, 377};
    if (path != PATH || argsn || args) FAIL("started with %s", path);
    vec = VECTOR;
    if (((uint32_t *)vec)[-2] != 0x4E455854u || ((void **)vec)[-1] != (void *)ut_next_descriptor) FAIL("the mark before the handler");
    for (int i = 0; i < 5; i++) do_call(1, 0, 0);
    if (sim.real_m != 33) FAIL("fast while loading");
    uint32_t in[7] = {0xFFFFFFFFu};
    After out;
    code[0] = 0xEF00000Eu, code[1] = 0xE51FF004u, code[2] = (uint32_t)came_back;
    __builtin___clear_cache((char *)code, (char *)code + 64);
    spsr = 0x93;
    make_call(in, &out, (uint32_t)&code[1], (void *)vec);
    if (guarded && sim.real_m != 38) FAIL("not raised when loaded: x%u", sim.real_m);
    if (guarded == 2) return 77;         /* ends while fast */
    for (int k = 0; k < 4; k++)
        for (uint32_t n = 0; n < MANY[k]; n++) {
            do_call(KIND[k] | n, 0, (n * 5 & 15) << 28);
            if (!k && n < 256) do_call(n, 1, (n * 3 & 15) << 28);
            do_call(3, 0, 0);            /* closing a file ends a row */
            if (guarded && sim.real_m != 38) FAIL("x%u after call %X", sim.real_m, (unsigned)(KIND[k] | n));
            done += 2;
        }
    for (int i = 0; i < 4; i++) { inside = nested; do_call((uint32_t[]){0, CALL_EXT | 15, CALL_EXEC, 5}[i], 0, 0x80000000u); }
    do_call(500, 0, 0xF0000000u);        /* no such call: made all the same, and slow from then on */
    do_call(5, 0, 0), do_call(3, 1, 0);
    if (guarded && (sim.real_m != 33 || guard.notes.gave_up != GAVE_DEEP)) FAIL("an unknown call: x%u, %d", sim.real_m, guard.notes.gave_up);
    return 77;
}

/* user mode shows no interrupt mask, and a program runs with interrupts off */
uint32_t __real_guard_c_after(uint32_t cpsr);
uint32_t __wrap_guard_c_after(uint32_t cpsr) { return __real_guard_c_after(cpsr | 0x80); }

static void *map(uint32_t at, int prot)
{
    void *const p = mmap((void *)at, 4096, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p != (void *)at) puts("FAILED: can't map"), exit(2);
    return p;
}

int main(void)
{
    struct sigaction m = {.sa_sigaction = on_memory, .sa_flags = SA_SIGINFO}, l = {.sa_sigaction = on_illegal, .sa_flags = SA_SIGINFO};
    sigaction(SIGSEGV, &m, 0), sigaction(SIGBUS, &m, 0), sigaction(SIGILL, &l, 0);
    struct sigaction w = {.sa_sigaction = on_alarm, .sa_flags = SA_SIGINFO};
    sigaction(SIGALRM, &w, 0), alarm(20);
    map(SWITCH_AT, PROT_READ | PROT_WRITE | PROT_EXEC);
    map(VECTOR_SWI & ~0xFFFu, PROT_READ | PROT_WRITE);
    /* the OS's clock code, read before every change: real memory here, so that it doesn't trap */
    uint32_t *const os = map(0xA4001000u, PROT_READ | PROT_WRITE);
    sim_reset(33);
    for (uint32_t i = 0; i < 1024; i++) os[i] = sim_rd(0xA4001000u + i * 4);
    setvbuf(stdout, 0, _IONBF, 0);
    code = map(0x30000000u, PROT_READ | PROT_WRITE | PROT_EXEC);
    for (uint32_t i = 0; i < 512; i++) os_table[i] = (uint32_t)&entries[i * 3];
    for (uint32_t i = 0; i < 16; i++) sc_ext_table[i] = i == 10 ? (uint32_t)exec_entry : (uint32_t)&entries[(600 + i) * 3];
    for (uint32_t i = 0; i < 2; i++) emu_sysc_table[i] = (uint32_t)&entries[(700 + i) * 3];
    /* the handler keeps its notes among its own code */
    if (mprotect((void *)((uint32_t)ints_swi_handler & ~0xFFFu), 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) FAIL("mprotect");
    VECTOR = (uint32_t)ints_swi_handler;
    sc_addrs_ptr = os_table, ((void **)VECTOR)[-1] = ut_next_descriptor;
    if (!hw_guard_known()) FAIL("Ndless's handler isn't recognised: %08X", (unsigned)guard_handler_hash(ints_swi_handler));
    for (guarded = 0; guarded < 3; guarded++) {
        Clock c;
        GuardNotes n;
        sim_reset(33);
        clock_init(&c, 42);
        if (clock_set(&c, &SIM_HW, 38) != CLOCK_OK || clock_hop(&c, &SIM_HW, 33) != CLOCK_OK) FAIL("the simulator's own change");
        SIM_HW.mask();
        sim.look = 5000;                 /* or waiting takes this test thousands of traps */
        const unsigned t = traps;
        const int ret = hw_guard_run(PATH, &c, guarded ? 38 : 33, &n);
        if (ret != 77) FAIL("returned %d", ret);
        if (VECTOR != (uint32_t)ints_swi_handler) FAIL("Ndless's handler isn't back");
        if (sim.broke) FAIL("%s", sim.broke);
        if (sim.real_m != 33 || (guarded ? !n.raised || n.not_lowered || held_harmless > 30 : n.raised || traps != t)) FAIL("ended at x%u, raised %u, not lowered %u, %u needlessly slow", sim.real_m, n.raised, n.not_lowered, held_harmless);
        printf("%s: %u calls and more, raised %u, lowered %u\n", guarded == 2 ? "a program that ends while fast" : guarded ? "with Tempo's guard" : "Ndless's handler alone", done, n.raised, n.lowered);
        done = 0;
    }
    /* another handler: nothing is started, nothing touched */
    uint32_t *const other = code + 512;
    memcpy(other, (const void *)(VECTOR - 8), 212);
    other[20] ^= 1;
    VECTOR = (uint32_t)(other + 2);
    Clock c; GuardNotes n; clock_init(&c, 42);
    if (hw_guard_known() || hw_guard_run(PATH, &c, 38, &n) != 0xDEAD || VECTOR != (uint32_t)(other + 2)) FAIL("an unknown handler was used");
    puts(bad ? "FAILED" : "the guard's machine code: every call arrived and came back whole");
    return bad != 0;
}
