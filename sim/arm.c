/* Runs src/switch_arm.S's own bytes on the PC: a small interpreter for the ARM instructions it
 * uses, with every register access going to the simulator. It objects to anything that would
 * hang a calculator while main memory sleeps: an access to main memory, an instruction from
 * outside the on-chip copy, or a sleep with main memory's data still in the cache. */
#include "sim.h"
#include "arm.h"
#include <string.h>

#define STACK_TOP 0x11800000u
#define STACK_WORDS 64u
#define RETURN_TO 0x10FF0000u
#define LIMIT 3000000u

uint32_t arm_code[ARM_CODE_MAX / 4];
uint32_t arm_bytes;
unsigned char arm_ran[ARM_CODE_MAX / 4];
static uint32_t chip[ARM_CODE_MAX / 4];      /* the on-chip copy: a fresh one for each change */
#define NOTES (sizeof(SwitchNotes))

static struct {
    uint32_t r[16], stack[STACK_WORDS], n, z, c, v;
    int dirty, undrained;
    unsigned since_wake;
} cpu;

#define SLEEPY (sim.memc & (MEMC_ASLEEP | MEMC_SLEEP | MEMC_WAKE))

static uint32_t *main_memory(uint32_t a)
{
    if (a >= STACK_TOP || a < STACK_TOP - STACK_WORDS * 4 || a % 4)
        sim_broke("main memory outside the stack used");
    if (SLEEPY)
        sim_broke("main memory used while it slept");
    if (cpu.since_wake < 8)
        sim_broke("main memory used at once after waking");
    return &cpu.stack[(a - (STACK_TOP - STACK_WORDS * 4)) / 4];
}
static uint32_t load(uint32_t a)
{
    if (a - SWITCH_AT < arm_bytes && a % 4 == 0)
        return chip[(a - SWITCH_AT) / 4];
    return a >= 0x90000000u ? sim_rd(a) : *main_memory(a);
}
static void store(uint32_t a, uint32_t v)
{
    if (a - (SWITCH_AT + arm_bytes - NOTES) < NOTES && a % 4 == 0) {
        chip[(a - SWITCH_AT) / 4] = v;           /* its own notes */
        return;
    }
    if (a - SRAM_START < 0x40000u)
        sim_broke("on-chip memory written");
    if (a < 0x90000000u) {
        *main_memory(a) = v;
        cpu.dirty = cpu.undrained = 1;
        return;
    }
    if (a == MEMC_STATE && v == MEMC_SLEEP && cpu.dirty)
        sim_broke("memory put to sleep with its data still in the cache");
    if (a == MEMC_STATE && v == MEMC_SLEEP && cpu.undrained)
        sim_broke("memory put to sleep with writes on their way");
    const int was = !!SLEEPY;
    sim_wr(a, v);
    if (was || SLEEPY)
        cpu.since_wake = 0;
}

static int holds(uint32_t cond)
{
    static const char *const never = "an instruction this checker doesn't know";
    const uint32_t n = cpu.n, z = cpu.z, c = cpu.c, v = cpu.v;
    int is;
    if (cond >= 14) {
        if (cond == 15) sim_broke(never);
        return 1;
    }
    switch (cond >> 1) {
    case 0: is = z; break;
    case 1: is = c; break;
    case 2: is = n; break;
    case 3: is = v; break;
    case 4: is = c && !z; break;
    case 5: is = n == v; break;
    default: is = n == v && !z; break;
    }
    return is ^ (cond & 1);
}

static void data(uint32_t i, uint32_t pc)
{
    const uint32_t op = i >> 21 & 15, s = i >> 20 & 1, rd = i >> 12 & 15, rn = i >> 16 & 15;
    const uint32_t a = rn == 15 ? pc + 8 : cpu.r[rn];
    uint32_t b, carry = cpu.c, res = 0;
    if (i & 1u << 25) {
        const uint32_t rot = (i >> 8 & 15) * 2;
        b = i & 0xFF;
        if (rot) b = b >> rot | b << (32 - rot), carry = b >> 31;
    } else {
        const uint32_t by = i >> 7 & 31, m = (i & 15) == 15 ? pc + 8 : cpu.r[i & 15];
        if (i & 0x10) sim_broke("a shift this checker doesn't know");
        switch (i >> 5 & 3) {
        case 0: b = m << by; if (by) carry = m >> (32 - by) & 1; break;
        case 1: b = by ? m >> by : 0; carry = by ? m >> (by - 1) & 1 : m >> 31; break;
        default: b = 0; sim_broke("a shift this checker doesn't know");
        }
    }
    uint32_t v = cpu.v;
    switch (op) {
    case 0: case 8:  res = a & b; break;
    case 2: case 10: res = a - b; carry = a >= b; v = ((a ^ b) & (a ^ res)) >> 31; break;
    case 4: case 11: res = a + b; carry = res < a; v = (~(a ^ b) & (a ^ res)) >> 31; break;
    case 12: res = a | b; break;
    case 13: res = b; break;
    case 14: res = a & ~b; break;
    case 15: res = ~b; break;
    default: sim_broke("arithmetic this checker doesn't know");
    }
    if (s) cpu.n = res >> 31, cpu.z = !res, cpu.c = carry, cpu.v = v;
    if (op < 8 || op > 11) {
        if (rd == 15) sim_broke("a jump this checker doesn't know");
        cpu.r[rd] = res;
    }
}

uint32_t switch_arm(unsigned target, SwitchNotes *notes)
{
    memcpy(chip, arm_code, arm_bytes);
    memset(&cpu, 0, sizeof cpu);
    for (uint32_t i = 0; i < 16; i++)
        cpu.r[i] = 0xBAD00000u + i;
    cpu.r[0] = target;
    cpu.r[13] = STACK_TOP;
    cpu.r[14] = RETURN_TO;
    cpu.dirty = cpu.undrained = 1;           /* whatever ran before us used memory */
    cpu.since_wake = 1000;
    uint32_t pc = SWITCH_AT;
    for (uint32_t n = 0; pc != RETURN_TO; n++) {
        if (n > LIMIT)
            sim_broke("the code never came back");
        if (pc - SWITCH_AT >= arm_bytes - NOTES || pc % 4)
            sim_broke("ran outside the on-chip copy");
        const uint32_t i = chip[(pc - SWITCH_AT) / 4];
        uint32_t next = pc + 4;
        arm_ran[(pc - SWITCH_AT) / 4] = 1;
        cpu.since_wake++;
        if (!holds(i >> 28)) {
            pc = next;
            continue;
        }
        if ((i & 0x0E000000u) == 0x0A000000u) {                          /* b */
            if (i & 1u << 24) sim_broke("a call");
            next = pc + 8 + (uint32_t)((int32_t)(i << 8) >> 6);
        } else if ((i & 0x0FFFFFFFu) == 0x0E17FF7Au) {
            cpu.dirty = 0, cpu.undrained = 1, cpu.z = 1;                 /* clean the data cache */
        } else if ((i & 0x0FFF0FFFu) == 0x0E070F9Au) {
            sim_drain(), cpu.undrained = 0;
        } else if ((i & 0x0FFF0FFFu) == 0x0E070F90u) {
            sim_wait_int();
        } else if ((i & 0x0F600000u) == 0x05000000u) {                   /* ldr, str: [rn, #n] */
            const uint32_t rn = i >> 16 & 15, rd = i >> 12 & 15, off = i & 0xFFF;
            const uint32_t base = rn == 15 ? pc + 8 : cpu.r[rn], a = i & 1u << 23 ? base + off : base - off;
            if (rd == 15) sim_broke("a jump this checker doesn't know");
            if (i & 1u << 20) cpu.r[rd] = load(a);
            else store(a, cpu.r[rd]);
        } else if ((i & 0x0FFF0000u) == 0x092D0000u) {                   /* push */
            for (int k = 15; k >= 0; k--)
                if (i >> k & 1) cpu.r[13] -= 4, store(cpu.r[13], cpu.r[k]);
        } else if ((i & 0x0FFF0000u) == 0x08BD0000u) {                   /* pop */
            for (int k = 0; k < 16; k++)
                if (i >> k & 1) {
                    const uint32_t v = load(cpu.r[13]);
                    cpu.r[13] += 4;
                    if (k == 15) next = v;
                    else cpu.r[k] = v;
                }
        } else if ((i & 0x0C000000u) == 0 && (i & 1u << 25 || (i & 0x90u) != 0x90u) &&
                   ((i >> 23 & 3) != 2 || i & 1u << 20)) {
            data(i, pc);
        } else
            sim_broke("an instruction this checker doesn't know");
        pc = next;
    }
    for (uint32_t i = 4; i < 12; i++)
        if (cpu.r[i] != 0xBAD00000u + i)
            sim_broke("a register the caller keeps was changed");
    if (cpu.r[13] != STACK_TOP)
        sim_broke("the stack isn't where it was");
    memcpy(notes, chip + (arm_bytes - NOTES) / 4, NOTES);
    return cpu.r[0];
}
