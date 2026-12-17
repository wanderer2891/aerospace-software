#!/bin/sh
# test_determinism.sh - runs the sim twice with the same seed and checks that
# the state hashes match at every checkpoint, then once with another seed and
# checks that they differ (so the test can actually fail).
#
# WHY: a sim used for verification must give the same answer for the same
# inputs, or a failing test cannot be reproduced and a passing one proves
# little. The "different seed" leg proves the hash really sees the state.
# RTOS/flight equivalent: a regression "golden run" on a HIL bench.
#
# Usage: tests/test_determinism.sh [exe] [stop_s]   (default build/cse, 600)
set -eu
EXE=${1:-build/cse}
STOP=${2:-600}
OUT=${TMPDIR:-/tmp}/cse_det_$$
mkdir -p "$OUT"
run() { "$EXE" --speed 0 --stop "$STOP" --overrun-log "" --no-priority --hash-every 20 \
          --seed "$1" --hash-log "$OUT/$2.csv" --watch stMeas.valid > "$OUT/$2.txt"; }
run 0 a
run 0 b
run 1 c
if ! cmp -s "$OUT/a.csv" "$OUT/b.csv"; then
    echo "FAIL: two runs with seed 0 differ. First difference:"
    diff "$OUT/a.csv" "$OUT/b.csv" | head -3
    exit 1
fi
if cmp -s "$OUT/a.csv" "$OUT/c.csv"; then
    echo "FAIL: seed 0 and seed 1 give the same hashes (hash blind to the state?)"
    exit 1
fi
N=$(grep -c '^[0-9]' "$OUT/a.csv")
echo "PASS: $N state hashes identical across two runs (seed 0); seed 1 differs."
tail -1 "$OUT/a.csv"
rm -rf "$OUT"
