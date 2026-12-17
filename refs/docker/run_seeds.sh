#!/bin/sh
# run_seeds - runs cse once per noise seed, several at a time, and summarises.
#
#   run_seeds [--seeds A-B] [-j JOBS] [--stop T] [--out DIR] [--no-verify]
#     --seeds A-B   seeds to run (default 1-8); seed 0 = the model's own seeds
#     -j JOBS       runs in parallel (default: number of CPUs)
#     --stop T      model time per run, s (default 6000, about one orbit)
#     --out DIR     results (default /out: mount it, docker run -v ...:/out)
#     --no-verify   skip rerunning the first seed to prove it reproduces
#
# Per seed: seed_<n>.txt (the run's output) and seed_<n>.hashes.csv.
# summary.csv: seed, final state hash, final pointing error and estimation
# error (deg), wall time. Each run is one process, free-running (--speed 0):
# runs share nothing, so parallel runs cannot change each other's results.
# That is what --verify checks.
set -eu

FIRST=1; LAST=8; JOBS=$(nproc 2>/dev/null || echo 2); STOP=6000; OUT=/out; VERIFY=1

# Internal: one run (called by xargs below).
if [ "${1:-}" = "--one" ]; then
    seed=$2; stop=$3; out=$4
    start=$(date +%s.%N)
    cse --speed 0 --stop "$stop" --seed "$seed" --no-priority --overrun-log "" \
        --hash-every 20 --hash-log "$out/seed_$seed.hashes.csv" \
        --watch plantState.q_true,ref.q_ref,nav.q_est > "$out/seed_$seed.txt" 2>&1
    end=$(date +%s.%N)
    echo "wall_s $(echo "$end $start" | awk '{printf "%.3f", $1 - $2}')" >> "$out/seed_$seed.txt"
    echo "seed $seed done"
    exit 0
fi

while [ $# -gt 0 ]; do
    case "$1" in
        --seeds)     FIRST=${2%-*}; LAST=${2#*-}; shift 2 ;;
        -j)          JOBS=$2; shift 2 ;;
        --stop)      STOP=$2; shift 2 ;;
        --out)       OUT=$2; shift 2 ;;
        --no-verify) VERIFY=0; shift ;;
        *) echo "run_seeds: unknown option $1" >&2; exit 2 ;;
    esac
done
mkdir -p "$OUT"

echo "run_seeds: seeds $FIRST-$LAST, $JOBS in parallel, $STOP s of model time each, results in $OUT"
t0=$(date +%s.%N)
seq "$FIRST" "$LAST" | xargs -P "$JOBS" -I{} "$0" --one {} "$STOP" "$OUT"
t1=$(date +%s.%N)

# Angle between two quaternions "[w, x, y, z]" in degrees: 2 acos(|q1 . q2|).
summary="$OUT/summary.csv"
echo "seed,final_hash,pointing_err_deg,estimation_err_deg,wall_s" > "$summary"
for s in $(seq "$FIRST" "$LAST"); do
    awk -v seed="$s" '
        function q(line, a,   s) { s = line; sub(/.*\[/, "", s); sub(/\].*/, "", s); split(s, a, /, */) }
        function ang(a, b,   d) { d = a[1]*b[1] + a[2]*b[2] + a[3]*b[3] + a[4]*b[4]; if (d < 0) d = -d;
                                  if (d > 1) d = 1; return 2 * atan2(sqrt(1 - d*d), d) * 180 / 3.141592653589793 }
        /^state hash:/            { hash = $3 }
        /plantState.q_true/       { q($0, qt) }
        /ref.q_ref/               { q($0, qr) }
        /nav.q_est/               { q($0, qe) }
        /^wall_s/                 { wall = $2 }
        END { printf "%s,%s,%.6f,%.6f,%s\n", seed, hash, ang(qt, qr), ang(qt, qe), wall }
    ' "$OUT/seed_$s.txt" >> "$summary"
done
column -s, -t < "$summary" 2>/dev/null || cat "$summary"
n=$(tail -n +2 "$summary" | wc -l)
u=$(tail -n +2 "$summary" | cut -d, -f2 | sort -u | wc -l)
echo "$n runs, $u distinct final hashes, campaign wall $(echo "$t1 $t0" | awk '{printf "%.2f", $1 - $2}') s"

if [ "$VERIFY" = 1 ]; then
    # Rerun the first seed alone and compare every checkpoint hash: proves a
    # result from the parallel campaign reproduces from (image, seed) alone.
    mkdir -p "$OUT/verify"
    "$0" --one "$FIRST" "$STOP" "$OUT/verify" > /dev/null
    if cmp -s "$OUT/seed_$FIRST.hashes.csv" "$OUT/verify/seed_$FIRST.hashes.csv"; then
        echo "verify: seed $FIRST rerun alone matches the campaign run at every checkpoint"
    else
        echo "verify: FAIL, seed $FIRST rerun differs from the campaign run" >&2
        exit 1
    fi
fi
