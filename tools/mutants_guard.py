"""Break the guard on purpose, one way at a time; its tests must notice each. In WSL, with the Ndless
SDK on PATH: python3 tools/mutants_guard.py"""
import os
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
FILES = ["guard.c", "guard_arm.S", "hw_guard_nspire.c"]
SRC = {f: open("src/" + f).read() for f in FILES}
G, A, H = FILES
# Left out, as another check stands behind it: raise's own look at where the speed is (clock_hop looks too).
M = [(G, "1u << 5 | 1u << 6", "1u << 2 | 1u << 5 | 1u << 6"), (G, "return number != CALL_EXEC && ", "return "), (G, "return number < 96 && ", "return number >= 96 || "),
     (G, "    if ((*screen = screen_away(&was)))", "    if ((screen_away(&was), *screen = 1))"), (G, "    hw->wr(SCREEN_CLEAR, SCREEN_TAKEN);\n    if ((*was", "    if ((*was"),
     (G, "        hw->wr(LCD_BASE, guard.screen);\n", ""), (G, "    guard.hw->wr(LCD_BASE, was);\n", ""), (G, "    if (!lower())\n        g->notes.not_lowered++;", "    lower();"),
     (G, "    if (!lower())\n        g->notes.not_lowered++;", ""), (G, "        g->depth++;\n        return 1;", "        return 1;"), (G, "arg0 != 0xFFFFFFFFu", "0"),
     (G, "        g->state = GUARD_ON;\n", ""), (G, "arg0 & 0x80 && !g->held", "!g->held"), (G, "    else if (irq_off)\n        raise();", "    else\n        raise();"),
     (G, "    else if (irq_off)\n        raise();", ""), (G, "> HOLD)", "> HOLD * 40)"), (G, "    const int down = lower();", "    const int down = 1;"),
     (G, "    lower();\n}\n\nvoid guard_begin", "}\n\nvoid guard_begin"), (G, "|| --g->depth)", "|| (--g->depth, 0))"),
     (G, "guard.notes.moved |= now_m() != guard.m;", ""), (G, "FREE_HZ - part) >> 16 << 16", "FREE_HZ - part) >> 17 << 16"), (G, "g->fast ? &g->notes.fast : &g->notes.slow", "&g->notes.fast"), (G, "    const int down = lower();\n    count_time();", "    const int down = lower();"),
     (A, "        msr     cpsr_f, r1              @", "        @"), (A, "        str     r0, [sp, #20]\n", ""), (A, "        push    {r0-r3, r12, lr}\n        mrs     r0, cpsr", "        push    {r1-r3, r12, lr}\n        str     r0, [sp, #-4]!\n        mvn     r0, #0\n        str     r0, [sp]\n        mrs     r0, cpsr"),
     (A, "        bicne   r1, r1, #0x20 ", "        @"), (A, "        msr     spsr_cxsf, r1\n", ""), (A, "0x4E455854", "0x4E455855"),
     (H, "lr | (uint32_t)thumb", "lr"), (H, "*(const uint16_t *)(lr - 2) & 0xFFu", "*(const uint16_t *)(lr - 4) & 0xFFu"), (H, "at = OS_CALLS + n;", "at = n;"),
     (H, "guard_stubs[at * 2 + 1];", "guard_stubs[at * 2];"), (H, "    guard_descriptor = ((void **)was)[-1];\n", ""), (H, "    set_vector(was);\n", ""),
     (H, "guard_handler_hash(h) == HANDLER_HASH", "1"), (H, "    if (!stub || deep == DEEP) {", "    if (deep == DEEP) {"), (H, "    guard_end();\n", ""),
     (H, "CALL_EXEC & 0xFFFFFu", "11"), (H, "    deep--;\n", ""),
     (G, "Guard guard;", "Guard guard;")]        # not broken: must NOT be noticed, or the rest means nothing
PC = "tests/test_guard.c sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c src/change.c src/probe.c src/trial.c".split()


def one(k):
    f, a, b = M[k]
    assert SRC[f].count(a) == 1, (f, SRC[f].count(a), a)
    d = f"build/mg{k}"
    os.makedirs(d, exist_ok=True)
    for g in FILES:
        open(f"{d}/{g}", "w").write(SRC[g].replace(a, b) if g == f else SRC[g])
    try:
        if f == G:
            subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", "-Isrc", *PC, f"{d}/guard.c", "-o", f"{d}/t"], check=True)
            for i in range(9):
                try:
                    if subprocess.run([f"{d}/t", str(i)], capture_output=True, timeout=30).returncode:
                        return True
                except subprocess.TimeoutExpired:
                    return True
        r = subprocess.run(["bash", "tools/check_guard.sh", d], capture_output=True, text=True, env={**os.environ, "GUARD": d})
        assert "error:" not in r.stderr + r.stdout, r.stderr + r.stdout
        return "GUARD: CONFIRMED" not in r.stdout
    finally:
        shutil.rmtree(d)                      # its own copies


with ThreadPoolExecutor(12) as p:
    r = list(p.map(one, range(len(M))))
assert not r.pop(), "the unbroken version fails its tests"
M.pop()
for ok, (f, a, b) in zip(r, M):
    if not ok:
        print("NOT NOTICED:", f, repr(a.strip()[:60]), "->", repr(b.strip()[:60]))
print(f"{sum(r)} of {len(r)} broken guards noticed")
