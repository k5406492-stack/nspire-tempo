"""Break limit.c on purpose, one way at a time; tests/test_limit must notice each. In WSL:
python3 tools/mutants_limit.py"""
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
# Left out, as another check stands behind each: save_state's own look at hurt, clock_init's exact cap,
# "good &&" before raising passed.
src = open("src/limit.c").read()
M = [("m > l->passed + 1", "m > l->passed + 2"), ("m > LIMIT_CAP ||", "m > LIMIT_CAP + 1 ||"), ("    if (l->failed && m >= l->failed)", "    if (l->failed && m > l->failed)"),
     ("        l->trying = m;\n", "        l->trying = m + 0 * m, l->trying = 0;\n"), ("        if (!save_state(l)) {\n            l->trying = 0;", "        if (save_state(l), 0) {\n            l->trying = 0;"),
     ("i < 50", "i < 1"), ("    l->hurt = counted;", "    l->hurt = 0;"),
     ("            l->hurt = l->trapped = 1;\n        }", "            l->hurt = 1;\n        }"), ("    } else\n        l->hurt = l->trapped = 1;", "    } else\n        l->hurt = 1;"),
     ("    const int home = back(l);", "    const int home = 1;"),
     ("    if (!hw->store(LIMIT_SCRIPT, USED, sizeof USED - 1))", "    if (0)"), ("l->failed = l->trying;", "l->failed = l->trying + 1;"),
     ("            l->failed = m, l->passed", "            l->passed"), ("    if (l->damaged)\n        return refuse", "    if (0)\n        return refuse"), ("still < OS_BLOCKS / 2", "0"),
     ("if (l->hw->learn(&l->log) ||", "if ((l->hw->learn(&l->log), 0) ||"), ("while (right && l->done", "while (l->done"),
     ("!l->hw->round(2, &l->wrong) ||", ""), ("|| !l->hw->os_same(&l->wrong)) {", ") {"),
     ("l->passed = M_RATED, l->failed = 0;", "l->passed = M_RATED;"),
     # by hand
     ("l->passed && !l->stopped)", "l->passed)"), ("m > LIMIT_ENOUGH ||", "0 ||"), ("    l->over = r == LIMIT_FAILED;", "    l->over = 0;"),
     ("l->hw->stop && l->hw->stop();", "0;"), ("l->over || l->damaged || m >", "l->over || m >"), ("l->failed && m >= l->failed) ? 0", "0) ? 0"),
     ("    if (l->over || l->damaged)\n", "    if (0)\n")]
ALL = "tests/test_limit.c sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c src/change.c src/probe.c src/trial.c src/stress.c src/limit_screen.c src/parts.c src/paint.c src/font.c".split()


def one(k):
    a, b = M[k]
    assert src.count(a) == 1, (src.count(a), a)
    c, e = f"build/ml{k}.c", f"build/ml{k}"
    open(c, "w").write(src.replace(a, b).replace('"limit.h"', '"../src/limit.h"'))
    subprocess.run(["gcc", "-std=gnu11", "-O1", "-w", *ALL, c, "-o", e], check=True)
    for g in "01234":
        try:
            if subprocess.run([e, g], capture_output=True, timeout=30).returncode:
                return True
        except subprocess.TimeoutExpired:
            return True
    return False


M.append(("Tempo limit 1\\ntrying %u", "Tempo limit 1\\ntrying %u"))    # not broken: must NOT be noticed, or the rest means nothing
with ThreadPoolExecutor(6) as p:
    r = list(p.map(one, range(len(M))))
assert not r.pop(), "the unbroken version fails its tests"
M.pop()
for ok, (a, _) in zip(r, M):
    if not ok:
        print("NOT NOTICED:", a.strip()[:90].replace("\n", " "))
print(f"{sum(r)} of {len(r)} broken versions noticed")
