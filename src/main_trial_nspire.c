/* The trial on the calculator: tempo_trial.tns. It asks first. Writes tempo_trial_xNN.txt.tns next to itself (NN: the multiplier it found). */
#include <os.h>
#include <libndls.h>
#include <stdio.h>
#include <string.h>
#include "hw_read_nspire.h"
#include "hw_switch_nspire.h"
#include "trial.h"

static char report[16384], name[300];

/* The OS's own message box, with one button or two; which was pressed (1 or 2). Not Ndless's
 * show_msgbox, which can write the screen controller. */
static int ask(const char *text, const char *button1, const char *button2)
{
    static char title16[2 * 16], text16[2 * 512], b1[2 * 16], b2[2 * 16];
    static const char *dlg[] = {"DLG", 0};
    int pressed = 1;
    ascii2utf16(title16, "Tempo trial", sizeof title16);
    ascii2utf16(text16, text, sizeof text16);
    const int was = TCT_Local_Control_Interrupts(0);     /* the OS reads the keys by interrupt */
    if (button2) {
        ascii2utf16(b1, button1, sizeof b1);
        ascii2utf16(b2, button2, sizeof b2);
        pressed = _show_msgbox_2b(0, title16, text16, b1, 1, b2, 2, dlg);
    } else
        show_dialog_box2_(0, title16, text16, dlg);
    TCT_Local_Control_Interrupts(was);
    return pressed;
}

static int saved;
static void save(const Text *t)
{
    FILE *f = fopen(name, "wb");
    saved = f && fwrite(t->buf, 1, t->len, f) == t->len;
    if (f)
        saved &= !fclose(f);
}

int main(int argc, char **argv)
{
    static const TrialHw T = {hw_pattern_fill, hw_pattern_wrong, save};
    static char msg[400];
    Text t = {report, sizeof report, 0};
    if (argc < 1 || !argv[0])
        return 0;
    if (ask("Trial 3. This changes the processor's speed, between 288 and 396 MHz only, about 2100 times, "
            "and puts it back. It takes about a minute and the screen stands still.\n"
            "If it freezes: reset button. Save your work first.", "Cancel", "Start") != 2)
        return 0;
    if (hw_read_init() || hw_pattern_init()) {
        ask("Not enough memory. Nothing was changed.", 0, 0);
        return 0;
    }
    /* the whole path: the OS's message box changes the current folder */
    const char *slash = strrchr(argv[0], '/');
    snprintf(name, sizeof name, "%.*stempo_trial_x%02u.txt.tns", slash ? (int)(slash - argv[0] + 1) : 0, argv[0],
             (unsigned)PLL_M(HW_SWITCH.r.rd(PMU_PLL)));
    text_add(&t, "Tempo trial 3: changes the clock, 288 to 396 MHz only\nNdless r%u, hardware subtype %u\n",
             nl_ndless_rev(), nl_hwsubtype());
    save(&t);
    if (!saved) {
        ask("The report can't be saved here. Nothing was changed.", 0, 0);
        return 0;
    }
    const int bad = trial_run(&HW_SWITCH, &T, &t);
    hw_pattern_done();
    hw_read_done();
    if (bad)
        snprintf(msg, sizeof msg, "NOT PASSED, at stage %d.\n%.260s", bad, report + (t.len > 260 ? t.len - 260 : 0));
    else
        snprintf(msg, sizeof msg, "Passed: 100 changes in a row, and back to %u MHz.\n%s",
                 M_MHZ(PLL_M(HW_SWITCH.r.rd(PMU_PLL))),
                 saved ? "Report saved next to this program." : "The report could NOT be saved.");
    ask(msg, 0, 0);
    return 0;
}
