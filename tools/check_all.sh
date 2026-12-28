#!/bin/bash
# Every check there is on the PC, about a minute.
# wsl -d Ubuntu -- bash -l tools/check_all.sh
cd "$(dirname "$0")/.."
make -s -j8 all build/test_clock build/test_app build/test_limit build/test_guard build/test_lib build/test_both build/stress_arm build/switch_arm.bin 2>&1 | grep -iE "error|warning: |\*\*\*"
bash tools/test.sh > build/t.txt 2>&1 & bash tools/check_stress.sh > build/st.txt 2>&1 & bash tools/check_guard.sh > build/cg.txt 2>&1 & bash tools/check_switch.sh > build/sw.txt 2>&1 & bash tools/check_library.sh > build/cl.txt 2>&1 & wait
python3 tools/mutants_limit.py > build/ml.txt 2>&1 & python3 tools/mutants_guard.py > build/mg.txt 2>&1 & python3 tools/mutants_library.py > build/mlib.txt 2>&1 & wait
bash tools/check_readonly.sh > build/ro.txt 2>&1
grep -E "FAILED|PASSED|error" build/t.txt | head; tail -1 build/st.txt; tail -1 build/cg.txt; tail -2 build/ml.txt; tail -2 build/mg.txt; tail -2 build/mlib.txt; tail -1 build/cl.txt; grep -E "NOT|FAILED|CONFIRMED" build/sw.txt; tail -1 build/ro.txt
sha256sum build/tempo.tns build/tempo_396.tns build/tempo_selftest.tns | cut -c1-90
