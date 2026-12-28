#!/bin/bash
# The guard's machine code in front of Ndless's own handler. wsl -d Ubuntu -- bash -l tools/check_guard.sh
cd "$(dirname "$0")/.."
D=${1:-build/guardq}; G=${GUARD:-src}      # (tools/mutants_guard.py puts broken copies elsewhere)
mkdir -p $D
N=$(cd "$(dirname "$(which nspire-gcc)")/../.." && pwd)/ndless/src/resources
nspire-gcc -Os -marm -std=gnu11 -c $N/ints.c -I$N -o $D/ints.o || exit 1
arm-linux-gnueabi-gcc -Wall -Wextra -Werror -Wno-int-to-pointer-cast -std=gnu11 -O2 -marm -mcpu=arm926ej-s -static -Isrc -DVECTOR_SWI=0x20000028u -DOSCODE_HASH=0x4F89343Fu \
  -Wl,--wrap=guard_c_after tests/guard_qemu.c sim/sim.c sim/switch_ref.c sim/arm.c src/decode.c src/change.c $G/guard.c src/hw_read_nspire.c \
  src/hw_switch_nspire.c $G/hw_guard_nspire.c src/switch_arm.S $G/guard_arm.S $D/ints.o -o $D/guard_qemu 2>&1 | grep -v variable-size
[ ${PIPESTATUS[0]} = 0 ] || exit 1
timeout 50 qemu-arm $D/guard_qemu && echo "GUARD: CONFIRMED" || { echo "GUARD: NOT PROVEN"; exit 1; }
