/* The probe on the calculator. It reads registers and on-chip memory, writes two files next
 * to itself, and shows one of the OS's own message boxes. It changes no speed and writes no
 * register: no lcd_init, show_msgbox, msleep or idle (Ndless's versions write to the screen controller,
 * timer and interrupt controller).
 *   tempo_probe_xNN.txt.tns   the report, NN the clock's multiplier (24 on USB, 33 not)
 *   tempo_sram_xNN.bin.tns    the 16 KB of on-chip memory with the OS's clock code */
#include <os.h>
#include <libndls.h>
#include <stdio.h>
#include "hw_read_nspire.h"
#include "probe.h"

static uint32_t sram[SRAM_BYTES / 4];
static char report[8192];

/* The OS's own message box. (Not Ndless's show_msgbox, which holds code that writes the
 * screen controller, though only for a screen that isn't in colour.) */
static void tell(const char *text)
{
    static char title16[2 * 16], text16[2 * 256];
    static const char *dlg[] = {"DLG", 0};
    ascii2utf16(title16, "Tempo probe", sizeof title16);
    ascii2utf16(text16, text, sizeof text16);
    const int was = TCT_Local_Control_Interrupts(0);     /* the OS reads the keys by interrupt */
    show_dialog_box2_(0, title16, text16, dlg);
    TCT_Local_Control_Interrupts(was);
}

static int save(const char *name, const void *data, size_t bytes)
{
    FILE *f = fopen(name, "wb");
    if (!f)
        return 0;
    const int ok = fwrite(data, 1, bytes, f) == bytes;
    return !fclose(f) && ok;
}

int main(int argc, char **argv)
{
    ProbeResult r;
    Text t = {report, sizeof report, 0};
    char name[40], msg[256];
    (void)argc;
    enable_relative_paths(argv);
    text_add(&t, "Tempo probe 1: reads only\nNdless r%u, hardware subtype %u\n",
             nl_ndless_rev(), nl_hwsubtype());
    if (hw_read_init()) {
        tell("Not enough memory. Nothing was read.");
        return 0;
    }
    probe_run(&HW_READ, &r, sram, &t);
    hw_read_done();
    text_add(&t, "end: done\n");
    snprintf(name, sizeof name, "tempo_probe_x%02u.txt.tns", r.m);
    int ok = save(name, report, t.len);
    if (r.odd != ODD_MODEL) {
        snprintf(name, sizeof name, "tempo_sram_x%02u.bin.tns", r.m);
        ok &= save(name, sram, sizeof sram);
    }
    snprintf(msg, sizeof msg, "Speed measured: %u MHz\nBy the registers: %u MHz\n%s\n%s",
             (unsigned)((r.khz + 500) / 1000), (unsigned)((r.khz_reg + 500) / 1000),
             r.odd ? "Something is unfamiliar: see the report." : "Everything as expected.",
             ok ? "Report saved next to this program." : "The report could NOT be saved.");
    tell(msg);
    return 0;
}
