/* Runs the probe's own code (decode.c, probe.c, hw_read_nspire.c) as ARM code under
 * qemu-arm, with a CX II's register and on-chip memory pages at their real addresses and
 * mapped READ-ONLY: a single write to any of them ends the program with a segmentation
 * fault. A thread keeps the timers going through a second mapping of the same pages.
 *   readonly_arm          the probe: must finish
 *   readonly_arm write    the same, then one write: must be killed (the check checks) */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../src/hw_read_nspire.h"
#include "../src/probe.h"

static const uint32_t PAGES[] = {0x90140000, 0x90120000, 0xDC000000, 0x900D0000, 0x900C0000,
                                 0x90090000, 0x900A0000, 0xC0000000, 0xA4000000, 0xA4001000,
                                 0xA4002000, 0xA4003000};
#define N (sizeof PAGES / sizeof *PAGES)
static uint32_t *rw[N];

static volatile uint32_t *reg(uint32_t a)
{
    for (unsigned i = 0; i < N; i++)
        if ((a & ~0xFFFu) == PAGES[i])
            return rw[i] + (a & 0xFFF) / 4;
    return 0;
}
static void *run_timers(void *x)
{
    for (;;) {
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        const uint64_t c = (uint64_t)t.tv_sec * 32768 + (uint64_t)t.tv_nsec * 32768 / 1000000000u;
        *reg(TIMER_FREE + T_VALUE) = 0xFFFF0000u | (0xFFFF - (c & 0xFFFF));
        *reg(RTC_SECONDS) = (uint32_t)t.tv_sec;
    }
    return x;
}

int main(int argc, char **argv)
{
    const int fd = memfd_create("regs", 0);
    if (fd < 0 || ftruncate(fd, N * 4096))
        return 2;
    for (unsigned i = 0; i < N; i++) {
        rw[i] = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, i * 4096);
        void *ro = mmap((void *)PAGES[i], 4096, PROT_READ, MAP_SHARED | MAP_FIXED_NOREPLACE, fd, i * 4096);
        if (rw[i] == MAP_FAILED || ro != (void *)PAGES[i])
            return printf("can't map %08X\n", (unsigned)PAGES[i]), 2;
    }
    *reg(MODEL_ID) = MODEL_CX2, *reg(PMU_PLL) = 0x18020303, *reg(PMU_CONTROL) = 0x10000000;
    *reg(PMU_SOURCE) = 0x111, *reg(TIMER_FREE + T_CONTROL) = 0x80;
    pthread_t th;
    pthread_create(&th, 0, run_timers, 0);
    static uint32_t sram[SRAM_BYTES / 4];
    static char buf[8192];
    ProbeResult r;
    Text t = {buf, sizeof buf, 0};
    if (hw_read_init())
        return 2;
    probe_run(&HW_READ, &r, sram, &t);
    if (r.m != 24 || !strstr(buf, "verdict"))
        return printf("the probe didn't finish:\n%s\n", buf), 3;
    if (argc > 1 && !strcmp(argv[1], "write"))
        *(volatile uint32_t *)PMU_PLL = 0x18020303;
    puts("finished");
    return 0;
}
