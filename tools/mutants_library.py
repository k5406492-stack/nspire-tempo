"""Break the library on purpose, one way at a time; tests/test_lib must notice each. In WSL:
python3 tools/mutants_library.py"""
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
subprocess.run(["make", "-s", "build/lib/tempo.c", "build/switch_arm.bin"], check=True)
src = open("build/lib/tempo.c").read()
# Left out, as another check stands behind each: tempo_start's own look at the model (clock_judge looks too); its look at the speed (raise's looks too).
M = [("raises >= MOST", "raises > MOST"), ("    if (raises >= MOST) {\n        idle = 1;", "    if (raises >= MOST) {"),
     ("nothing odd */\n        idle = 1;", "nothing odd */"), ("    if ((c->odd = odd_now(c, HW))) {", "    if (0) {"),
     ("        if (now_m(HW) != M_USB)\n            return;  ", "        if (0)\n            return;  "), ("c->owned = 0, c->found_m = M_USB;", ""), ("move_to(M_RATED, &screen);", "move_to(M_RATED + 1, &screen);"), ("move_to(M_RATED, &screen);", "move_to(M_RATED - 1, &screen);"),
     ("if (r == CLOCK_OS_CHANGED)\n        return;                                  /* just", "if (0)\n        return;                                  /* just"),
     ("if (clock_near(c->khz, M_RATED)) {", "if (1) {"), ("        if (now_m(HW) == M_USB)\n            return;  ", "        if (0)\n            return;  "),
     ("        move_to(M_USB, &screen);                 /* the registers", "        /* the registers"), ("    idle = 1;\n    if (!screen)", "    if (!screen)"),
     ("    if (now_m(HW) == M_USB)\n        raise();", ""),
     ("if (idle || now_m(HW) != M_USB)", "if (now_m(HW) != M_USB)"), ("if (idle || now_m(HW) != M_USB)", "if (idle || now_m(HW) == M_RATED)"),
     ("own_clock.owned && now_m(HW) == own_clock.set_m", "own_clock.owned"), ("own_clock.owned && now_m(HW) == own_clock.set_m", "0"),
     ("        own_clock.stuck = 0;\n", ""), ("    own_clock.owned = 0, idle = 1;\n}", "}"), ("raises = 0, idle = 1;", "idle = 1;"),
     ("    if (away)\n        HW->wr(LCD_BASE, own_screen);\n", ""), ("        HW->wr(LCD_BASE, was);\n", ""), ("    HW->wr(SCREEN_CLEAR, SCREEN_TAKEN);\n    if (away)", "    if (away)"),
     ("    if (*screen)\n        done", "    done"), ("    HW->unmask(irq);\n    return done;", "    return done;"), ("const uint32_t irq = HW->mask(), was", "const uint32_t irq = 0, was"),
     ("if ((own_screen & 0xFFFC0000u) != SCREEN_OWN) {", "if (0) {"), ("        raises++;\n", ""), ("static int idle = 1; ", "static int idle; "),
     ("tempo.h", "tempo.h")]                 # not broken: must NOT be noticed, or the rest means nothing
SIM = "sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c src/change.c src/probe.c src/trial.c".split()


def one(k):
    a, b = M[k]
    assert a == b or src.count(a) == 1, (src.count(a), a)
    c, e = f"build/mlib{k}.c", f"build/mlib{k}"
    open(c, "w").write(src if a == b else src.replace(a, b))
    subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-Ilib", "-DTEMPO_HW=SIM_ARM_HW", "tests/test_lib.c", *SIM, c, "-o", e], check=True)
    try:
        return any(subprocess.run([e, g], capture_output=True, timeout=30).returncode for g in "0123")
    except subprocess.TimeoutExpired:
        return True
    finally:
        os.remove(c), os.remove(e)            # its own


with ThreadPoolExecutor(12) as p:
    r = list(p.map(one, range(len(M))))
assert not r.pop(), "the unbroken version fails its tests"
M.pop()
for ok, (a, b) in zip(r, M):
    if not ok:
        print("NOT NOTICED:", repr(a[:70]), "->", repr(b[:50]))
print(f"{sum(r)} of {len(r)} broken libraries noticed")
