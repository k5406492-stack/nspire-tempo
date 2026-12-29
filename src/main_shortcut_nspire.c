/* A shortcut, as Tempo writes it beside a program (shortcut.h). It starts Tempo with that program
 * and its speed, and that is all: it never changes a speed itself. */
#include <os.h>
#include <libndls.h>
#include "hw_guard_nspire.h"
#include "shortcut.h"

/* (volatile: filled in after this was built, so the compiler mustn't think it knows what is in it) */
static volatile Shortcut here = {SHORTCUT_MARK, "", "", ""};

static void tell(const char *text)       /* the OS's own box (see main_trial_nspire.c) */
{
    static char title16[2 * 16], text16[2 * 128];
    static const char *dlg[] = {"DLG", 0};
    ascii2utf16(title16, "Tempo", sizeof title16);
    ascii2utf16(text16, text, sizeof text16);
    const int was = TCT_Local_Control_Interrupts(0);
    show_dialog_box2_(0, title16, text16, dlg);
    TCT_Local_Control_Interrupts(was);
}

int main(void)
{
    static Shortcut s;
    for (unsigned i = 0; i < sizeof s; i++)
        ((char *)&s)[i] = ((volatile const char *)&here)[i];
    char *args[] = {(char *)SHORTCUT_WORD, s.program, s.m};
    if (!s.tempo[0] || !s.program[0])
        return 0;
    /* by its address, as in hw_guard_run: a call inside a call takes up a place that the program needs */
    if (!hw_guard_known())
        tell("This Ndless isn't the one Tempo knows, so it doesn't start programs.");
    else if (hw_guard_exec()(s.tempo, 3, args) == 0xDEAD)
        tell("Tempo isn't where it was when this shortcut was made. Open Tempo and make a new one.");
    return 0;
}
