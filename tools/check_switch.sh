#!/bin/bash
# The trial's machine code, checked. wsl -d Ubuntu -- bash -l tools/check_switch.sh
cd "$(dirname "$0")/.." && make -s all build/switch_arm.bin 2>&1 | grep -iE "error|warning"
bad=0; say() { echo "$1"; [ "$2" = ok ] || bad=1; }
Q=build/switch_qemu
arm-linux-gnueabi-gcc -Wall -Wextra -Werror -std=gnu11 -O2 -marm -mcpu=arm926ej-s -static tests/switch_qemu.c \
  sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c src/hw_read_nspire.c src/hw_switch_nspire.c src/switch_arm.S -o $Q || exit 1
timeout 50 qemu-arm $Q > build/qemu.txt 2>&1 && ! grep -q FAILED build/qemu.txt \
  && say "1. $(tail -1 build/qemu.txt)" ok || say "1. FAILED: $(cat build/qemu.txt)" no
arm-none-eabi-nm build/terrane/*.o | awk '$2~/[Tt]/{print $3}' | sort -u > build/terrane.names
for P in tempo_trial tempo tempo_396 tempo_selftest tempo_limit tempo_limitkeys; do
echo "--- $P"
E=build/$P.elf N=build/$P
arm-none-eabi-nm $E > $N.nm; arm-none-eabi-objdump -d $E > $N.dis
# the bytes in the finished program are the bytes the tests ran
a=$(awk '$3=="tempo_switch"{print $1}' $N.nm); b=$(awk '$3=="tempo_switch_end"{print $1}' $N.nm)
arm-none-eabi-objcopy -O binary --only-section=.text $E $N.text 2>/dev/null
t=$(arm-none-eabi-objdump -h $E | awk '$2==".text"{print $4}')
dd if=$N.text of=$N.code bs=4 skip=$(( (0x$a - 0x$t) / 4 )) count=$(( (0x$b - 0x$a) / 4 )) 2>/dev/null
[ -s $N.code ] && cmp -s $N.code build/switch_arm.bin \
  && say "2. the program holds exactly the $(stat -c%s $N.code) bytes that were tested" ok || say "2. FAILED: the program's switching code isn't the tested one" no
no='switch_ref|switch_arm|msleep|idle|set_cpu_speed|sim_.*'; [ $P = tempo_trial ] && no="$no|lcd_blit"
grep -qE " [TtWw] ($no)$" $N.nm \
  && say "3. FAILED: one of $no is linked in" no || say "3. none of $no in it" ok
echo "4. functions holding a hardware address:"
python3 tools/hw_functions.py $N.dis --trial $([ $P = tempo_trial ] || echo --app) $([[ $P = tempo_limit* ]] && echo --limit) || bad=1
done
[ $bad = 0 ] && echo "SWITCH CODE: CONFIRMED" || echo "SWITCH CODE: NOT PROVEN"
exit $bad
