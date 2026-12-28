/* The calculator's side of the guard: in front of Ndless's handler and away again. */
#include <string.h>
#include "hw_guard_nspire.h"
#include "hw_switch_nspire.h"

#ifndef VECTOR_SWI                       /* the tests put it elsewhere */
#define VECTOR_SWI 0x28u
#endif
#define OS_CALLS 377u                    /* syscall-list.h: 0-376, Ndless's 16, the emulator's 2 */
#define EXT_CALLS 16u
#define EMU_CALLS 2u
#define DEEP 8

typedef int (*Exec)(const char *path, int argsn, char **args);
extern void guard_swi(void), guard_back(void);
extern void *guard_next, *guard_descriptor;
uint32_t guard_c_before(uint32_t lr, uint32_t spsr, uint32_t arg0);
uint32_t guard_c_after(uint32_t cpsr);

static uint32_t guard_stubs[(OS_CALLS + EXT_CALLS + EMU_CALLS) * 2];
static struct { uint32_t lr, number; } calls[DEEP];
static int deep;

static uint32_t branch(const uint32_t *from, uint32_t to) { return 0xEA000000u | ((to - (uint32_t)from - 8) >> 2 & 0xFFFFFFu); }

static uint32_t stub_for(uint32_t number)
{
    const uint32_t n = number & 0xFFFFFu, kind = number & 0xF00000u;
    uint32_t at;
    if (!kind && n < OS_CALLS) at = n;
    else if (kind == CALL_EXT && n < EXT_CALLS) at = OS_CALLS + n;
    else if (kind == CALL_EMU && n < EMU_CALLS) at = OS_CALLS + EXT_CALLS + n;
    else return 0;
    return (uint32_t)&guard_stubs[at * 2 + 1];
}

uint32_t guard_c_before(uint32_t lr, uint32_t spsr, uint32_t arg0)
{
    const int thumb = spsr >> 5 & 1;
    const uint32_t number = thumb ? *(const uint16_t *)(lr - 2) & 0xFFu : *(const uint32_t *)(lr - 4) & 0xFFFFFFu;
    const uint32_t stub = stub_for(number);
    if (!guard_before(number, arg0))
        return 0;
    if (!stub || deep == DEEP) {         /* no way to be called afterwards: stay at 396 from now on */
        if (!guard.notes.gave_up)
            guard.notes.gave_up = GAVE_DEEP;
        guard_after(number, 0);
        return 0;
    }
    calls[deep].lr = lr | (uint32_t)thumb;
    calls[deep++].number = number;
    return stub;
}

uint32_t guard_c_after(uint32_t cpsr)
{
    deep--;
    guard_after(calls[deep].number, cpsr >> 7 & 1);
    return calls[deep].lr;
}

/* (in assembly: a compiler takes so low an address for a null pointer) */
static void *vector(void)
{
    void *v;
    __asm__ volatile("ldr %0, [%1]" : "=r"(v) : "r"(VECTOR_SWI) : "memory");
    return v;
}
static void set_vector(void *v)
{
    const uint32_t irq = HW_SWITCH.mask();
    __asm__ volatile("str %0, [%1]" : : "r"(v), "r"(VECTOR_SWI) : "memory");
    hw_caches();
    HW_SWITCH.unmask(irq);
}

const uint32_t *hw_guard_handler(void) { return vector(); }

int hw_guard_known(void)
{
    const uint32_t *const h = hw_guard_handler();
    return h && !((uint32_t)h & 3) && h[-2] == 0x4E455854u && guard_handler_hash(h) == HANDLER_HASH;
}

/* Ndless's nl_exec by its address: called with swi it would take up one of the two places its
 * handler has for calls inside calls, and a program needs both. */
static Exec exec_address(void)
{
    const uint32_t *const h = hw_guard_handler();
    for (int i = 0; i < HANDLER_WORDS; i++)
        if ((h[i] & 0xFFFFF000u) == 0x059F2000u) {       /* ldreq r2, =sc_ext_table: the first one */
            const uint32_t *const table = (const uint32_t *)*(const uint32_t *)((uint32_t)&h[i + 2] + (h[i] & 0xFFFu));
            return (Exec)table[CALL_EXEC & 0xFFFFFu];
        }
    return 0;
}

int hw_guard_run(const char *path, Clock *c, unsigned m, GuardNotes *notes)
{
    *notes = (GuardNotes){0};
    if (!hw_guard_known())
        return 0xDEAD;
    const Exec exec = exec_address();
    if (m <= M_RATED)
        return exec(path, 0, 0);
    void *const was = vector();
    for (uint32_t i = 0; i < OS_CALLS + EXT_CALLS + EMU_CALLS; i++) {
        const uint32_t number = i < OS_CALLS ? i : i < OS_CALLS + EXT_CALLS ? CALL_EXT | (i - OS_CALLS) : CALL_EMU | (i - OS_CALLS - EXT_CALLS);
        guard_stubs[i * 2] = 0xEF000000u | number;
        guard_stubs[i * 2 + 1] = branch(&guard_stubs[i * 2 + 1], (uint32_t)guard_back);
    }
    guard_next = was;
    guard_descriptor = ((void **)was)[-1];
    deep = 0;
    guard_begin(&HW_SWITCH, c, m);
    set_vector((void *)guard_swi);
    const int ret = exec(path, 0, 0);
    set_vector(was);
    guard_end();
    *notes = guard.notes;
    return ret;
}
