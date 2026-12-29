"""List the functions of a disassembled program that hold a hardware address, as a literal
or an instruction's constant, and fail on any not known to only read."""
import re
import sys

BLOCKS = [(0x8FFF0000, 0x90200000), (0xA4000000, 0xA4040000), (0xA8000000, 0xA8040000)] + [
    (b, b + 0x1000) for b in (0xA9000000, 0xAC000000, 0xB0000000, 0xB4000000, 0xB8000000, 0xBC000000,
                              0xC0000000, 0xC4000000, 0xC8010000, 0xCC000000, 0xDC000000)]
READS = "the probe's own, reads through rd"
ALLOWED = dict.fromkeys(["probe_run", "clock_judge", "clock_measure_khz", "memory_measure_us", "ticks_now",
                         "ticks_since", "fresh_count", "check_timer"], READS)
# in every Ndless program (libsyscalls/stdlib.cpp)
ALLOWED["initialise_monitor_handles"] = "the C library's start: reads the screen address"
ALLOWED["abort"] = "only if the program crashes: puts the screen address back"

# the crash message's helpers: allowed only while nothing but each other names them (abort
# reaches them through addresses, which name nobody)
CRASH = {"_show_msgbox", "lcd_incolor", "lcd_ingray", "lcd_isincolor"}
ALLOWED.update(dict.fromkeys(CRASH, "only from abort, if the program crashes"))

if "--trial" in sys.argv:
    ALLOWED.update({"clock_place": "reads: OS code, MMU table, screen address", "trial_run": "reads the model and clock register",
                    "clock_timer_works": "the tick timer, put back", "switch_to": "borrows on-chip memory, gives it back",
                    "tempo_switch": "the change itself, tested byte for byte", "main": "reads the clock register"})
    ALLOWED.update(dict.fromkeys(["change", "stages", "say_result", "go", "odd_now", "clock_set", "clock_restore", "clock_keep",
                                  "clock_rehearse", "clock_hop", "now_m"], "reads the clock and timing registers"))
if "--limit" in sys.argv:
    ALLOWED.update(dict.fromkeys(["limit_run", "limit_open", "limit_new", "limit_step", "by_hand", "open_notes", "run", "at_rated", "back", "work", "test", "now_m"], "reads the clock register"))
    ALLOWED["seconds"] = "reads the calculator's clock"
    # Terrane's functions and the code generator use such numbers in sums. tools/check_stress.sh runs
    # them where no hardware page exists: one access would end it.
    for name in open("build/terrane.names"):
        ALLOWED.setdefault(name.strip().split(".")[0], "Terrane's: a number, not an address (check_stress.sh)")
    ALLOWED["stress_init"] = "part of an instruction it makes (check_stress.sh)"
if "--app" in sys.argv:
    ALLOWED.update(dict.fromkeys(["app_key", "app_look", "app_start", "judge", "set_speed", "menu_key", "make_shortcut"], "reads the clock register"))
    ALLOWED.update(dict.fromkeys(["isKeyPressed", "any_key_pressed"], "Ndless: reads the keyboard"))
    ALLOWED.update(dict.fromkeys(["lcd_init", "lcd_blit", "_ZL26lcd_blit_320x240_320x240_4Pv", "_ZL26lcd_blit_320x240_320x240_8Pv",
                                  "_ZL28lcd_blit_320x240_320x240_565Pv"], "Ndless: the screen, as every game does"))
if "--app" in sys.argv and "--limit" not in sys.argv:
    ALLOWED.update(dict.fromkeys(["guard_before", "lower", "raise", "note", "save_programs", "save_state", "run_program"], "reads the clock register"))
    ALLOWED["count_time"] = "reads the calculator's clock"
    ALLOWED["guard_begin"] = "reads the screen's address"
    ALLOWED["move_to"] = "the screen to its own memory for a change, and back (tests/test_guard.c)"
SEEN = "clock_place" if "--trial" in sys.argv else "initialise_monitor_handles" if "--shortcut" in sys.argv else "probe_run"
fn, found, bad = "?", {}, 0
for line in open(sys.argv[1]):
    m = re.match(r"[0-9a-f]+ <(.+)>:", line)
    if m:
        fn = m.group(1)
        continue
    m = re.search(r"\bb\w*\s+[0-9a-f]+ <(\w+)>", line)
    if m and m.group(1) in CRASH and fn not in CRASH | {"abort"}:
        print(f"   {fn} calls {m.group(1)}: NOT ALLOWED")
        bad = 1
    values = [int(v, 16) for v in re.findall(r"\.word\s+0x([0-9a-f]+)", line)]
    values += [int(v) & 0xFFFFFFFF for v in re.findall(r"\b(?:mov|orr|add|mvn|sub)\S*\s.*#(-?\d+)", line)]
    for n in values:
        if n % 4 == 0 and any(a <= n < b for a, b in BLOCKS):
            found.setdefault(fn, set()).add(n)
for f, v in sorted(found.items()):
    why = ALLOWED.get(f.split(".")[0])
    bad |= not why
    print(f"   {f}: {' '.join(f'{x:08X}' for x in sorted(v))}  ({why or 'NOT KNOWN TO BE SAFE'})")
if SEEN not in found:
    print("   the scan didn't even see its own functions: it isn't working")
    bad = 1
sys.exit(bad)
