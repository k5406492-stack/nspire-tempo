/* The library's real machine code (build/lib/tempo.c and tempo_switch.S, compiled for the ARM926)
 * under qemu-arm: each register access and privileged instruction traps and is played by the
 * simulator, which stops at anything a real calculator wouldn't forgive. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include "../sim/sim.h"
#include "../lib/tempo.h"

static unsigned traps, bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static void on_memory(int s, siginfo_t *si, void *ctx)
{
    uint32_t *r = (uint32_t *)&((ucontext_t *)ctx)->uc_mcontext.arm_r0, i = *(uint32_t *)r[15];
    const uint32_t base = r[i >> 16 & 15], off = i & 0xFFF, a = i & 1u << 23 ? base + off : base - off;
    (void)s, (void)si;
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
    else if ((i & 0x0FFF0FFFu) == 0x0E120F10u) r[i >> 12 & 15] = SIM_TABLE;
    else {
        printf("FAILED: instruction %08X at %08X\n", (unsigned)i, (unsigned)r[15] - 4);
        fflush(stdout), _Exit(3);
    }
}
/* the library times a real loop, which takes no simulated time: so the loop is the simulator's */
void __wrap_tempo_loop(uint32_t n) { SIM_HW.r.loop(n); }
/* and qemu's programs can't switch interrupts off: the simulator is told beside the real instruction */
uint32_t sim_mask(void) { return SIM_HW.mask(); }
void sim_unmask(uint32_t was) { SIM_HW.unmask(was); }

int main(void)
{
    struct sigaction m = {.sa_sigaction = on_memory, .sa_flags = SA_SIGINFO}, l = {.sa_sigaction = on_illegal, .sa_flags = SA_SIGINFO};
    sigaction(SIGSEGV, &m, 0), sigaction(SIGBUS, &m, 0), sigaction(SIGILL, &l, 0);
    uint32_t *const chip = mmap((void *)SWITCH_AT, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (chip != (void *)SWITCH_AT) return puts("FAILED: can't map on-chip memory"), 2;
    for (uint32_t i = 0; i < 1024; i++) chip[i] = i * 2654435761u;
    for (int go = 0; go < 6; go++) {
        sim_reset(24); sim.look = 5000;
        CHECK(tempo_start() == 1 && !sim.broke && sim.real_m == 33 && sim_settled(), "start: %s, x%u, %s", sim.broke, sim.real_m, tempo_info());
        for (int k = 0; k < 3; k++) {
            CHECK(!tempo_keep(), "nothing happened");
            sim.real_m = 24, sim.pll = PLL_WITH_M(sim.pll, 24), sim.t74 = T74_USB, sim.lcd = 0x13166F40u;
            CHECK(tempo_keep() == 1 && !sim.broke && sim.real_m == 33 && sim_settled() && sim.lcd == 0x13166F40u, "keep: %s, x%u, %s", sim.broke, sim.real_m, tempo_info());
        }
        sim.lcd = 0xA8000000u;
        tempo_stop();
        CHECK(!sim.broke && sim.real_m == 24 && sim_settled(), "stop: %s, x%u", sim.broke, sim.real_m);
    }
    sim_reset(38); sim.look = 5000; CHECK(!tempo_start() && !tempo_keep() && (tempo_stop(), !sim.writes), "Tempo's own 456 MHz was touched");
    sim_reset(33); sim.look = 5000; CHECK(!tempo_start() && !tempo_keep() && (tempo_stop(), !sim.writes), "396 was touched");
    for (uint32_t i = 0; i < 1024; i++) if (chip[i] != i * 2654435761u) { puts("FAILED: on-chip memory not given back"); bad++; break; }
    printf("%u register traps; last: %s\n", traps, tempo_info());
    puts(bad ? "FAILED" : "the library's machine code: raised, held and gave back, on-chip memory as it was");
    return bad != 0;
}
