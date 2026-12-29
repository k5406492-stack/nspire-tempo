#!/bin/bash
# Proof that the probe writes no hardware register, and that a shortcut can't change the speed. wsl -d Ubuntu -- bash -l tools/check_readonly.sh
cd "$(dirname "$0")/.." && make -s 2>&1 | grep -iE "error|warning"
bad=0; say() { echo "$1"; [ "$2" = ok ] || bad=1; }
A=build/readonly_arm
arm-linux-gnueabi-gcc -Wall -Werror -std=gnu11 -O2 -marm -mcpu=arm926ej-s -static -pthread \
  tests/readonly_arm.c src/decode.c src/probe.c src/hw_read_nspire.c -o $A || exit 1
timeout 40 qemu-arm $A > build/ro1.txt 2>&1 & p1=$!
timeout 40 qemu-arm $A write > build/ro2.txt 2>&1 & p2=$!
wait $p1; r1=$?; wait $p2; r2=$?
[ $r1 = 0 ] && say "1. run with read-only hardware pages: finished" ok || say "1. FAILED ($r1): $(cat build/ro1.txt)" no
[ $r2 = 139 ] && say "2. the same plus one write: killed, so 1 means something" ok || say "2. FAILED: a write went unnoticed ($r2)" no
# the finished program, libraries included: which functions hold a hardware address?
arm-none-eabi-objdump -d build/tempo_probe.elf > build/probe.dis
arm-none-eabi-nm build/tempo_probe.elf > build/probe.nm
grep -qE " [TtWw] (clock_set|clock_restore|clock_keep|switch_steps|msleep|idle|set_cpu_speed|lcd_blit)$" build/probe.nm \
  && say "3. FAILED: speed-changing or hardware-writing code is linked in" no || say "3. no speed-changing code, msleep, idle or lcd_blit in the program" ok
echo "4. functions holding a hardware address (0x8FFF0000-0xDFFFFFFF):"
python3 tools/hw_functions.py build/probe.dis || bad=1
# a shortcut only starts Tempo: nothing that changes the speed is in it
arm-none-eabi-objdump -d build/shortcut.elf > build/shortcut.dis
arm-none-eabi-nm build/shortcut.elf > build/shortcut.nm
grep -qE " [TtWwDdBb] (clock_|guard_begin|guard_before|guard_c_|guard_swi|tempo_switch|HW_SWITCH|msleep|idle|lcd_)" build/shortcut.nm \
  && say "5. FAILED: a shortcut holds more than it should" no || say "5. a shortcut has no code that changes the speed or the screen; hardware addresses in it:" ok
python3 tools/hw_functions.py build/shortcut.dis --shortcut || bad=1
[ $bad = 0 ] && echo "READ-ONLY: CONFIRMED" || echo "READ-ONLY: NOT PROVEN"
exit $bad
