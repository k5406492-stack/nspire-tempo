/* ---- what a program sees (tempo.h) ---- */
#define MOST 20u                         /* raises in one run: an OS that insists gets its way */
#define SCREEN_RAW     0xC0000020u       /* PL111: bit 2 is set when a new picture address is taken up */
#define SCREEN_CLEAR   0xC0000028u
#define SCREEN_TAKEN   4u
#define SCREEN_OWN     0xA8000000u       /* the screen's own memory, 256 KB; it stays awake */
#define SCREEN_WAIT    1966u             /* 60 ms: three pictures */

static Clock own_clock;
static uint32_t own_screen;              /* the picture address of the screen's own memory */
static unsigned raises;
static int idle = 1;                     /* 1: does nothing (not started, or given up) */
static char info[200] = "speed: not looked at";

const char *tempo_info(void) { return info; }
unsigned tempo_raises(void) { return raises; }

/* Main memory sleeps during a change, and a program may keep its pictures there. So for that long
 * the screen shows its own memory, and is waited for until it does (even if the register says so
 * already: it reads the picture it is at to its end). Interrupts off throughout. */
static ClockResult move_to(unsigned m, int *screen)
{
    const ProbeHw *const r = &HW->r;
    const uint32_t irq = HW->mask(), was = r->rd(LCD_BASE), t0 = ticks_now(r);
    const int away = (was & 0xFFFC0000u) != SCREEN_OWN;
    ClockResult done = CLOCK_REFUSED_ODD;
    *screen = 0;
    HW->wr(SCREEN_CLEAR, SCREEN_TAKEN);
    if (away)
        HW->wr(LCD_BASE, own_screen);
    for (uint32_t i = 0; i < SPINS && ticks_since(r, t0) < SCREEN_WAIT && !*screen; i++)
        *screen = (r->rd(SCREEN_RAW) & SCREEN_TAKEN) != 0;
    if (*screen)
        done = clock_hop(&own_clock, HW, m);
    if (away) {
        HW->wr(SCREEN_CLEAR, SCREEN_TAKEN);      /* so that the program sees its own taken up */
        HW->wr(LCD_BASE, was);
    }
    HW->unmask(irq);
    return done;
}

static void odd_info(uint32_t odd)
{
    int n = snprintf(info, sizeof info, "speed: left at %u MHz:", M_MHZ(now_m(HW)));
    for (int i = 0; i < ODD_BITS; i++)
        if (odd >> i & 1 && n < (int)sizeof info)
            n += snprintf(info + n, sizeof info - (size_t)n, " %s;", ODD_TEXT[i]);
}

/* 288 to 396, looked at before and measured after. */
static void raise(void)
{
    Clock *const c = &own_clock;
    int screen;
    if (raises >= MOST) {
        idle = 1;
        snprintf(info, sizeof info, "speed: the OS slowed it again after %u raises: left at 288 MHz", raises);
        return;
    }
    if ((c->odd = odd_now(c, HW))) {
        if (now_m(HW) != M_USB)
            return;                              /* the OS changed it during the look: nothing odd */
        idle = 1;
        odd_info(c->odd);
        return;
    }
    c->owned = 0, c->found_m = M_USB;            /* what to go back to */
    ClockResult r = move_to(M_RATED, &screen);
    if (r == CLOCK_OS_CHANGED)
        return;                                  /* just then: the next look sees where it is */
    if (r == CLOCK_OK) {
        raises++;
        c->khz = clock_measure_khz(&HW->r);
        if (clock_near(c->khz, M_RATED)) {
            snprintf(info, sizeof info, "speed: 288 MHz (the OS's, over USB) raised to 396, measured %u.%02u",
                     (unsigned)(c->khz / 1000), (unsigned)(c->khz / 10 % 100));
            return;
        }
        if (now_m(HW) == M_USB)
            return;                              /* the OS again, during the measuring */
        move_to(M_USB, &screen);                 /* the registers back to what the processor does */
    }
    idle = 1;
    if (!screen)
        snprintf(info, sizeof info, "speed: left at %u MHz: the screen didn't take its own memory up", M_MHZ(now_m(HW)));
    else if (r == CLOCK_REFUSED_ODD)
        odd_info(c->odd);
    else
        snprintf(info, sizeof info, "speed: the change to 396 MHz failed (%d, %03X), now %u", (int)r, (unsigned)c->sw, M_MHZ(now_m(HW)));
}

int tempo_start(void)
{
    clock_init(&own_clock, M_RATED);
    raises = 0, idle = 1;
    if (HW->r.rd(MODEL_ID) != MODEL_CX2) {
        snprintf(info, sizeof info, "speed: not a CX II, left alone");
        return 0;
    }
    own_screen = HW->r.rd(LCD_BASE);
    if ((own_screen & 0xFFFC0000u) != SCREEN_OWN) {
        snprintf(info, sizeof info, "speed: left alone: the screen shows other memory (%08X)", (unsigned)own_screen);
        return 0;
    }
    idle = 0;
    snprintf(info, sizeof info, "speed: %u MHz found, left alone", M_MHZ(now_m(HW)));
    if (now_m(HW) == M_USB)
        raise();
    return raises != 0;
}

int tempo_keep(void)
{
    if (idle || now_m(HW) != M_USB)
        return 0;
    raise();
    return 1;
}

void tempo_stop(void)
{
    int screen;
    /* also after a change that failed half way: going back is worth one more go */
    if (own_clock.owned && now_m(HW) == own_clock.set_m) {
        own_clock.stuck = 0;
        move_to(M_USB, &screen);
    }
    own_clock.owned = 0, idle = 1;
}
