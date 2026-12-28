"""Make the library other programs link: build/lib/tempo.c, tempo.h and tempo_switch.S, from the very
sources the app uses (each piece word for word) and lib/front.c.
  py -3.13 tools\\make_library.py [--install FOLDER]      into a program's own folder
  py -3.13 tools\\make_library.py --check FOLDER          is what is there what would be made?"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
HEAD = "/* Made by Tempo's tools/make_library.py from the sources its app is built and tested with:\n * change those, not this file. */\n"


def read(p):
    return p.read_text(encoding="utf-8").replace("\r\n", "\n")


def cut(s, start, end):
    """without the one piece from start up to end"""
    assert s.count(start) == 1, (s.count(start), start)
    i = s.index(start)
    j = s.index(end, i) if end else len(s)
    return s[:i] + s[j:]


def bare(s):
    return re.sub(r'(?m)^#include .*\n', "", s)


def make():
    regs, clock = read(SRC / "regs.h"), bare(read(SRC / "clock.h"))
    decode, change = bare(read(SRC / "decode.c")), bare(read(SRC / "change.c"))
    reads, sw = bare(read(SRC / "hw_read_nspire.c")), bare(read(SRC / "hw_switch_nspire.c"))
    # not needed here: the memory walk, and the megabyte a test fills
    reads = cut(cut(reads, "static uint32_t *walked;", "const ProbeHw HW_READ"), "const ProbeHw HW_READ", None)
    sw = cut(cut(cut(sw, "static uint32_t rd(uint32_t addr)", "static void wr("), "const ClockHw HW_SWITCH", None), "void hw_caches(void)", "static void copy(")
    sw += "static const ClockHw HERE = {{rd, loop, 0}, wr, mask, unmask, table, switch_to, OSCODE_HASH};\n#define HW (&HERE)\n"
    names = sorted(set(re.findall(r"(?m)^(?:extern )?(?:const )?[A-Za-z_0-9]+ \*?(?:const )?(\w+)(?:\(|\[|;)", clock)) - {"typedef", "enum"})
    names = [n for n in names if re.search(rf"\b{n}\b", decode + change)]
    renames = "".join(f"#define {n} tempo_{n}\n" for n in names)
    body = [HEAD, '#include <stdint.h>\n#include <stdio.h>\n#include "tempo.h"\n\n/* names of its own, whatever the program it is linked into calls its things */\n', renames, "\n",
            regs, "\n", clock, "\n/* ---- reading ---- */\n", decode, "\n/* ---- changing ---- */\n", change,
            "\n/* ---- the calculator ---- */\n#ifdef TEMPO_HW                           /* the tests' simulator instead */\nextern const ClockHw TEMPO_HW;\n#define HW (&TEMPO_HW)\n#else\n",
            reads, sw, "#endif\n\n", read(ROOT / "lib" / "front.c")]
    asm = read(SRC / "switch_arm.S")
    return {"tempo.c": "".join(body), "tempo.h": read(ROOT / "lib" / "tempo.h"),
            "tempo_switch.S": "@ Made by Tempo's tools/make_library.py from its src/switch_arm.S: change that, not this file.\n" + asm}


def main():
    made = make()
    if "--check" in sys.argv:
        at = Path(sys.argv[sys.argv.index("--check") + 1])
        bad = [n for n, s in made.items() if not (at / n).exists() or read(at / n) != s]
        print(f"library in {at}: {'DIFFERS: ' + ', '.join(bad) if bad else 'the one made here'}")
        return bool(bad)
    folders = [ROOT / "build" / "lib"]
    if "--install" in sys.argv:
        folders.append(Path(sys.argv[sys.argv.index("--install") + 1]))
    for at in folders:
        at.mkdir(parents=True, exist_ok=True)
        for n, s in made.items():
            (at / n).write_text(s, encoding="utf-8", newline="\n")
        print("made", ", ".join(made), "in", at)
    return 0


if __name__ == "__main__":
    sys.exit(main())
