#!/bin/bash
# The library's machine code, and the program it is linked into. wsl -d Ubuntu -- bash -l tools/check_library.sh ELF [SOURCES]
cd "$(dirname "$0")/.."
bad=0; say() { echo "$1"; [ "$2" = ok ] || bad=1; }
make -s build/lib/tempo.c build/switch_arm.bin || exit 1
D=build/libq; mkdir -p $D
CC="arm-linux-gnueabi-gcc -Wall -Wextra -Werror -std=gnu11 -O2 -marm -mcpu=arm926ej-s"
# as the calculator's, but its timing loop comes from the simulator, and the OS's code is the simulator's
sed 's/^static __attribute__((noinline, aligned(32))) void loop(uint32_t n)$/void __wrap_tempo_loop(uint32_t); static void loop(uint32_t n) { __wrap_tempo_loop(n); }\nstatic __attribute__((unused)) void real_loop(uint32_t n)/' build/lib/tempo.c \
  | sed 's/^static const ClockHw HERE = {{rd, loop, 0}, wr, mask, unmask,/uint32_t sim_mask(void); void sim_unmask(uint32_t);\nstatic uint32_t q_mask(void) { mask(); return sim_mask(); }\nstatic void q_unmask(uint32_t was) { sim_unmask(was); unmask(0x10); }\nstatic const ClockHw HERE = {{rd, loop, 0}, wr, q_mask, q_unmask,/' > $D/tempo.c
grep -q __wrap_tempo_loop $D/tempo.c && grep -q q_unmask, $D/tempo.c || { echo "FAILED: the loop or the mask wasn't found"; exit 1; }
$CC -static -Ilib -DOSCODE_HASH=0x4F89343Fu tests/lib_qemu.c $D/tempo.c build/lib/tempo_switch.S sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c -o $D/lib_qemu || exit 1
timeout 60 qemu-arm $D/lib_qemu > $D/out.txt 2>&1 && ! grep -q FAILED $D/out.txt && say "1. $(tail -1 $D/out.txt)" ok || say "1. FAILED: $(head -8 $D/out.txt)" no
[ -n "$2" ] && { python3 tools/make_library.py --check "$2" && say "2. the sources there are the tested ones" ok || say "2. FAILED" no; }
if [ -n "$1" ]; then
  arm-none-eabi-nm "$1" > $D/nm.txt; arm-none-eabi-objcopy -O binary --only-section=.text "$1" $D/text
  a=$(awk '$3=="tempo_switch"{print $1}' $D/nm.txt); b=$(awk '$3=="tempo_switch_end"{print $1}' $D/nm.txt); t=$(arm-none-eabi-objdump -h "$1" | awk '$2==".text"{print $4}')
  dd if=$D/text of=$D/code bs=4 skip=$(( (0x$a - 0x$t) / 4 )) count=$(( (0x$b - 0x$a) / 4 )) 2>/dev/null
  [ -s $D/code ] && cmp -s $D/code build/switch_arm.bin && say "3. $(basename "$1") holds exactly the $(stat -c%s $D/code) switching bytes that were tested" ok || say "3. FAILED: the switching code isn't the tested one" no
  for f in tempo_start tempo_keep tempo_stop; do grep -q " T $f$" $D/nm.txt && say "4. $f is in it" ok || say "4. FAILED: $f isn't in it" no; done
fi
[ $bad = 0 ] && echo "LIBRARY: CONFIRMED" || echo "LIBRARY: NOT PROVEN"; exit $bad
