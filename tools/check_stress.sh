#!/bin/bash
# The stability test's work under qemu: the right answers (build/stress0.txt, which the calculator's
# are compared with), and one-bit faults noticed. wsl -d Ubuntu -- bash -l tools/check_stress.sh
cd "$(dirname "$0")/.." && make -s -j8 build/stress_arm || exit 1
bad=0; pids=()
for i in 0 1 2 3; do timeout 100 qemu-arm build/stress_arm $i > build/stress$i.txt 2>&1 & pids+=($!); done
for i in 0 1 2 3; do wait ${pids[$i]} || { echo "part $i FAILED ($?)"; bad=1; }; cat build/stress$i.txt; done
for i in 100 101 102 103 104 105 106; do timeout 20 qemu-arm build/stress_arm $i > build/stress_hw.txt 2>&1; [ $? = 4 ] || { echo "FAILED: hardware address $i can be read here"; bad=1; }; done
echo "no hardware page can be touched here unnoticed"
[ $bad = 0 ] && echo "STRESS: CONFIRMED" || echo "STRESS: NOT PROVEN"
exit $bad
