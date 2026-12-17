#!/bin/sh
# test_scheduler.sh - checks the RTOS-style scheduler's three promises:
#   1. no heap allocation inside the loop (counted by the replaced operator new)
#   2. a task over its budget is reported (budget overrun)
#   3. a frame that ends after the next release is reported (overrun)
# and that a task within budget is not flagged (no false alarms).
# Usage: tests/test_scheduler.sh [exe]   (default build/cse)
set -eu
EXE=${1:-build/cse}
OUT=${TMPDIR:-/tmp}/cse_sched_$$.txt
fail() { echo "FAIL: $1"; cat "$OUT"; rm -f "$OUT"; exit 1; }

# 1 + 2: 1.5 ms of work against a 1 ms budget, as fast as possible.
"$EXE" --speed 0 --stop 10 --overrun-log "" --watch stMeas.valid --no-priority --burn 1500 > "$OUT" 2>&1
grep -q "heap allocations in loop: 0$" "$OUT" || fail "heap allocations in the loop"
grep "task burn" "$OUT" | grep -q " 0 budget overruns" && fail "budget overrun not detected"

# no false alarm: 100 us against 1 ms
"$EXE" --speed 0 --stop 10 --overrun-log "" --watch stMeas.valid --no-priority --burn 100 > "$OUT" 2>&1
grep "task burn" "$OUT" | grep -q " 0 budget overruns" || fail "budget overrun reported for a task within budget"

# 3: 60 ms of work in a 50 ms frame, in real time (2 s of model time)
"$EXE" --speed 1 --stop 2 --overrun-log "" --watch stMeas.valid --burn 60000 --no-priority > "$OUT" 2>&1
grep -q "^  0 overruns" "$OUT" && fail "frame overrun not detected"

echo "PASS: 0 heap allocations in loop; budget and frame overruns detected; no false alarm."
rm -f "$OUT"
