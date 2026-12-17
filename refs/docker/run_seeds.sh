#!/bin/sh
# run_seeds - runs cse once per noise seed, several at a time, and summarises.
#
#   run_seeds [--seeds A-B] [-j JOBS] [--stop T] [--out DIR] [--no-verify]
#             [--speed X | --realtime] [--detail]
#     --seeds A-B   seeds to run (default 1-8); seed 0 = the model's own seeds
#     -j JOBS       runs in parallel (default: number of CPUs)
#     --stop T      model time per run, s (default 6000, about one orbit)
#     --out DIR     results (default /out: mount it, docker run -v ...:/out)
#     --no-verify   skip rerunning the first seed to prove it reproduces
#     --speed X     pace each run against the wall clock: 1 = real time,
#                   10 = ten times faster than real time; 0 (default) = as
#                   fast as the CPU allows (a Monte Carlo campaign)
#     --realtime    same as --speed 1. A run then takes --stop seconds of wall
#                   time: use a short --stop (e.g. 60). Each run tries to get
#                   SCHED_FIFO + mlockall: give the container the rights with
#                   docker run --cap-add SYS_NICE --cap-add IPC_LOCK (as root,
#                   i.e. without --user). Without them it runs at normal
#                   priority and the summary says rt_prio=no.
#     --detail      also write seed_<n>.detail.csv: one hash per model variable
#                   at each checkpoint (cse --hash-detail), for
#                   refs/sim/cse/tools/hash_trace.sh
#
# Per seed: seed_<n>.txt (the run's output), seed_<n>.hashes.csv (state hash
# every second of model time), and when paced seed_<n>.overruns.csv.
# summary.csv: seed, final state hash, final pointing error and estimation
# error (deg), wall time, overruns, max start latency and max lateness (us),
# and whether real-time priority was granted. Each run is one process: runs
# share nothing, so parallel runs cannot change each other's results. That is
# what the verify step checks; it reruns the first seed free-running, so in
# a paced campaign it also proves that pacing does not change the results.
set -eu

FIRST=1; LAST=8; JOBS=$(nproc 2>/dev/null || echo 2); STOP=6000; OUT=/out; VERIFY=1
SPEED=0; DETAIL=0

# Internal: one run (called by xargs below).
#   --one <seed> <stop> <out> <speed> <detail>
if [ "${1:-}" = "--one" ]; then
    seed=$2; stop=$3; out=$4; speed=$5; detail=$6
    if [ "$speed" = 0 ]; then
        timing="--no-priority --overrun-log /dev/null"   # free-running: nothing to time
    else
        timing="--overrun-log $out/seed_$seed.overruns.csv"
    fi
    extra=""
    [ "$detail" = 1 ] && extra="--hash-detail $out/seed_$seed.detail.csv"
    start=$(date +%s.%N)
    # shellcheck disable=SC2086
    cse --speed "$speed" --stop "$stop" --seed "$seed" $timing $extra \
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
        --speed)     SPEED=$2; shift 2 ;;
        --realtime)  SPEED=1; shift ;;
        --detail)    DETAIL=1; shift ;;
        *) echo "run_seeds: unknown option $1" >&2; exit 2 ;;
    esac
done
mkdir -p "$OUT"

if [ "$SPEED" = 0 ]; then
    mode="free-running (as fast as possible)"
else
    mode="paced at x$SPEED real time, about $(awk -v s="$STOP" -v x="$SPEED" 'BEGIN{printf "%.0f", s / x}') s of wall time per run"
fi
echo "run_seeds: seeds $FIRST-$LAST, $JOBS in parallel, $STOP s of model time each, $mode, results in $OUT"
t0=$(date +%s.%N)
seq "$FIRST" "$LAST" | xargs -P "$JOBS" -I{} "$0" --one {} "$STOP" "$OUT" "$SPEED" "$DETAIL"
t1=$(date +%s.%N)

# Angle between two quaternions "[w, x, y, z]" in degrees: 2 acos(|q1 . q2|).
summary="$OUT/summary.csv"
echo "seed,final_hash,pointing_err_deg,estimation_err_deg,wall_s,overruns,max_latency_us,max_lateness_us,rt_prio" > "$summary"
for s in $(seq "$FIRST" "$LAST"); do
    awk -v seed="$s" -v paced="$SPEED" '
        function q(line, a,   s) { s = line; sub(/.*\[/, "", s); sub(/\].*/, "", s); split(s, a, /, */) }
        function ang(a, b,   d) { d = a[1]*b[1] + a[2]*b[2] + a[3]*b[3] + a[4]*b[4]; if (d < 0) d = -d;
                                  if (d > 1) d = 1; return 2 * atan2(sqrt(1 - d*d), d) * 180 / 3.141592653589793 }
        BEGIN                     { rt = (paced == 0) ? "-" : "yes" }
        /^state hash:/            { hash = $3 }
        /plantState.q_true/       { q($0, qt) }
        /ref.q_ref/               { q($0, qr) }
        /nav.q_est/               { q($0, qe) }
        /max start latency/       { lat = $(NF - 1) }
        / overruns \(/            { ovr = $1; late = $(NF - 1) }
        /not permitted/           { rt = "no" }
        /^wall_s/                 { wall = $2 }
        END { printf "%s,%s,%.6f,%.6f,%s,%s,%s,%s,%s\n", seed, hash, ang(qt, qr), ang(qt, qe), wall,
                     ovr, lat, late, rt }
    ' "$OUT/seed_$s.txt" >> "$summary"
done
column -s, -t < "$summary" 2>/dev/null || cat "$summary"
n=$(tail -n +2 "$summary" | wc -l)
u=$(tail -n +2 "$summary" | cut -d, -f2 | sort -u | wc -l)
echo "$n runs, $u distinct final hashes, campaign wall $(echo "$t1 $t0" | awk '{printf "%.2f", $1 - $2}') s"

if [ "$VERIFY" = 1 ]; then
    # Rerun the first seed alone, free-running, and compare every checkpoint
    # hash: proves a result from the campaign reproduces from (image, seed)
    # alone, whatever the pacing and the other runs were doing.
    mkdir -p "$OUT/verify"
    "$0" --one "$FIRST" "$STOP" "$OUT/verify" 0 0 > /dev/null
    if cmp -s "$OUT/seed_$FIRST.hashes.csv" "$OUT/verify/seed_$FIRST.hashes.csv"; then
        echo "verify: seed $FIRST rerun alone (free-running) matches the campaign run at every checkpoint"
    else
        echo "verify: FAIL, seed $FIRST rerun differs from the campaign run" >&2
        exit 1
    fi
fi
