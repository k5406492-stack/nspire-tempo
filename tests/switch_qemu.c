/* The calculator's own hw_switch_nspire.c and switch_arm.S under qemu-arm: a real ARM
 * emulator, with no register page mapped, so each register access traps and is played by the
 * simulator; so do the instructions only a calculator's privileged code may use. Then the
 * PC interpreter (sim/arm.c) runs the same change here, and every register access, in order,
 * must have been the same. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include "../sim/sim.h"
#include "../sim/arm.h"
#include "../src/hw_switch_nspire.h"

static unsigned traps, cleans, drains, halts, flushes;
static uint32_t *regs_of(ucontext_t *u) { return (uint32_t *)&u->uc_mcontext.arm_r0; }

static void on_memory(int s, siginfo_t *si, void *ctx)
{
    ucontext_t *u = ctx;
    uint32_t *r = regs_of(u), i = *(uint32_t *)r[15];
    (void)s, (void)si;
    const uint32_t base = r[i >> 16 & 15], off = i & 0xFFF, a = i & 1u << 23 ? base + off : base - off;
    if ((i & 0x0F600000u) != 0x05000000u || a < 0x90000000u) {
        printf("FAILED: a trap at %08X (%08X), address %08X\n", (unsigned)r[15], (unsigned)i, (unsigned)a);
        fflush(stdout);
        _Exit(3);
    }
    traps++;
    if (i & 1u << 20) r[i >> 12 & 15] = sim_rd(a);
    else sim_wr(a, r[i >> 12 & 15]);
    r[15] += 4;
}
static void on_illegal(int s, siginfo_t *si, void *ctx)
{
    ucontext_t *u = ctx;
    uint32_t *r = regs_of(u), i = *(uint32_t *)r[15];
    (void)s, (void)si;
    if ((i & 0x0FFFFFFFu) == 0x0E17FF7Au) cleans++, u->uc_mcontext.arm_cpsr |= 1u << 30;
    else if ((i & 0x0FFFFFFFu) == 0x0E17FF7Eu) cleans++, u->uc_mcontext.arm_cpsr |= 1u << 30;
    else if ((i & 0x0FFF0FFFu) == 0x0E070F9Au) drains++, sim_drain();
    else if ((i & 0x0FFF0FFFu) == 0x0E070F90u) halts++, sim_wait_int();
    else if ((i & 0x0FFF0FFFu) == 0x0E070F15u) flushes++;
    else {
        printf("FAILED: instruction %08X at %08X\n", (unsigned)i, (unsigned)r[15]);
        fflush(stdout);
        _Exit(3);
    }
    r[15] += 4;
}

extern const uint32_t tempo_switch[], tempo_switch_end[];

int main(void)
{
    static const struct { unsigned from, to; int fault, step; } T[] = {
        {33, 33, 0, 0}, {33, 32, 0, 0}, {33, 31, 0, 0}, {31, 33, 0, 0}, {24, 24, 0, 0}, {24, 25, 0, 0}, {25, 24, 0, 0},
        {24, 33, 0, 0}, {33, 24, 0, 0}, {24, 33, FAULT_STEP_NEVER, 4}, {33, 24, FAULT_INT_STUCK, 3}, {33, 31, FAULT_NO_SLEEP, 0},
        {33, 31, FAULT_STEP_LOST, 1}, {24, 33, FAULT_EARLY, 0}, {24, 33, FAULT_BUSY, 2}};
    struct sigaction m = {.sa_sigaction = on_memory, .sa_flags = SA_SIGINFO}, l = {.sa_sigaction = on_illegal, .sa_flags = SA_SIGINFO};
    sigaction(SIGSEGV, &m, 0), sigaction(SIGBUS, &m, 0), sigaction(SIGILL, &l, 0);
    uint32_t *const chip = mmap((void *)SWITCH_AT, 4096, PROT_READ | PROT_WRITE | PROT_EXEC,
                                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (chip != (void *)SWITCH_AT)
        return puts("FAILED: can't map on-chip memory"), 2;
    for (uint32_t i = 0; i < 1024; i++)
        chip[i] = i * 2654435761u;
    arm_bytes = (uint32_t)(tempo_switch_end - tempo_switch) * 4;
    memcpy(arm_code, tempo_switch, arm_bytes);
    unsigned bad = 0;
    for (unsigned k = 0; k < sizeof T / sizeof *T; k++) {
        Sim end[2];
        uint32_t sw[2];
        SwitchNotes n[2] = {{0}, {0}};
        for (int way = 0; way < 2; way++) {
            sim_reset(T[k].from); sim.fault = T[k].fault; sim.fault_step = T[k].step;
            SIM_HW.mask();
            sw[way] = way ? switch_arm(T[k].to, &n[way]) : HW_SWITCH.switch_to(T[k].to, &n[way]);
            end[way] = sim;
        }
        const int same = sw[0] == sw[1] && !memcmp(&n[0], &n[1], sizeof n[0]) && end[0].trace == end[1].trace && end[0].accesses == end[1].accesses &&
                         !end[0].broke && !end[1].broke && end[0].real_m == end[1].real_m && end[0].memc == end[1].memc;
        printf("x%u to x%u, fault %d: result %03X, x%u, %u register accesses: %s\n", T[k].from, T[k].to, T[k].fault,
               (unsigned)sw[0], end[0].real_m, end[0].accesses, same ? "the same" : "FAILED: DIFFERENT");
        if (end[0].broke) printf("  FAILED: %s\n", end[0].broke);
        bad += !same;
    }
    for (uint32_t i = 0; i < 1024; i++)
        if (chip[i] != i * 2654435761u) { puts("FAILED: on-chip memory not given back"); bad++; break; }
    if (hw_pattern_init()) return 2;
    hw_pattern_fill(7);
    if (hw_pattern_wrong(7) || hw_pattern_wrong(8) < 262000) puts("FAILED: the pattern check"), bad++;
    printf("%u register traps, %u cache cleans, %u drains, %u halts, %u instruction cache flushes\n", traps, cleans, drains, halts, flushes);
    puts(bad ? "FAILED" : "qemu: every register access the same, on-chip memory given back");
    return bad != 0;
}
