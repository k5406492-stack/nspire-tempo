#!/bin/bash
# The tests, every group at once, with the address and undefined-behaviour checkers.
# wsl -d Ubuntu -- bash -l tools/test.sh
cd "$(dirname "$0")/.." && make -s -j8 build/test_clock build/test_app build/test_limit build/test_guard build/test_lib build/test_both || exit 1
names=(); pids=(); bad=0
for t in test_clock test_app test_limit test_guard test_lib test_both; do
  n=$(./build/$t groups)
  [[ $n =~ ^[1-9][0-9]*$ ]] || { echo "$t FAILED: it doesn't say how many groups it has"; bad=1; continue; }
  for i in $(seq 0 $(( n - 1 ))); do
    ( TIMEFORMAT='  (%R s)'; time timeout 40 ./build/$t $i || echo "GROUP $t $i FAILED OR HUNG" ) > build/$t.group$i.txt 2>&1 & pids+=($!); names+=($t.group$i)
  done
done
for k in "${!pids[@]}"; do wait ${pids[$k]}; cat build/${names[$k]}.txt; grep -q 'FAILED' build/${names[$k]}.txt && bad=1; done
[ $bad = 0 ] && echo "ALL PASSED" || echo "SOMETHING FAILED"
exit $bad
