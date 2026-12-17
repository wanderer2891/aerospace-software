#!/bin/sh
# hash_trace.sh - where did two runs diverge? Compares two --hash-detail files.
#
#   sh tools/hash_trace.sh A.detail.csv B.detail.csv [generated code folder]
#
# Make the files with the same --hash-every for both runs, e.g. step by step
# over the first seconds:
#   build/cse --speed 0 --stop 2 --hash-every 1 --seed 1 --hash-detail a.csv
#   build/cse --speed 0 --stop 2 --hash-every 1 --seed 2 --hash-detail b.csv
#   sh tools/hash_trace.sh a.csv b.csv
#
# Prints, for every variable that differs at some checkpoint, the first step
# and model time where it differs, in that order: the top of the list is
# where the difference entered the model (a parameter, a noise block...) and
# the rest is how it spread. For each one it gives the owning block (Simulink
# path) and where that block is in the generated C (<model>.c:line, found
# through the '<Sn>' system map in <model>.h).
#
# Default generated code folder: mathworks-dev/<...>/<model>_grt_rtw found
# from this script's location; pass it explicitly if it lives elsewhere.
set -eu
[ $# -ge 2 ] || { sed -n '2,20p' "$0"; exit 2; }
A=$1; B=$2
HERE=$(cd "$(dirname "$0")" && pwd)
MODEL=$(sed -n '1s/.*model \([A-Za-z0-9_]*\).*/\1/p' "$A")
GEN=${3:-$HERE/../../../../mathworks-dev/cubeSat/${MODEL}_grt_rtw}
H=$GEN/$MODEL.h; C=$GEN/$MODEL.c
[ -f "$H" ] && [ -f "$C" ] || { H=/dev/null; C=/dev/null; echo "(no generated code at $GEN: code locations omitted)"; }

awk -F, -v model="$MODEL" -v cfile="$(basename "$C")" '
    # 1: system map in <model>.h:  * '"'"'<S3>'"'"'   : '"'"'cubesat_adcs/Plant'"'"'
    FILENAME == ARGV[1] {
        if (match($0, /'"'"'<S[0-9]+>'"'"' *: *'"'"'[^'"'"']*'"'"'/)) {
            s = substr($0, RSTART, RLENGTH)
            split(s, q, "'"'"'"); sys[q[4]] = q[2]
        }
        next
    }
    # 2: first line of <model>.c that mentions each '"'"'<Sn>/Block'"'"' tag
    FILENAME == ARGV[2] {
        line = $0
        while (match(line, /'"'"'<(S[0-9]+|Root)>\/[^'"'"']*'"'"'/)) {
            tag = substr(line, RSTART + 1, RLENGTH - 2)
            if (!(tag in where)) where[tag] = FNR
            st = tag; sub(/\/.*/, "", st)
            if (!(st in sysline)) sysline[st] = FNR
            line = substr(line, RSTART + RLENGTH)
        }
        next
    }
    /^#/ || $1 == "step" { next }
    # 3: run A
    FILENAME == ARGV[3] { ha[$1 "|" $3] = $6; next }
    # 4: run B, in file order (checkpoint by checkpoint)
    {
        key = $1 "|" $3
        if (!(key in ha)) { missing++; next }
        if (!($3 in seen)) { seen[$3] = 1; nvar++ }
        if (ha[key] != $6 && !($3 in first)) {
            first[$3] = $1; order[++n] = $3
            tfirst[$3] = $2; kind[$3] = $4; block[$3] = $5
        }
        if (ha[key] != $6 && firstStep == "") { firstStep = $1; firstT = $2 }
        laststep = $1
    }
    function codeloc(path,   parent, name, i, tag, st) {
        if (path == "" || index(path, "/") == 0) return ""
        i = length(path); while (substr(path, i, 1) != "/") i--
        parent = substr(path, 1, i - 1); name = substr(path, i + 1)
        tag = (parent == model) ? "<Root>/" name : ((parent in sys) ? sys[parent] "/" name : "")
        if (tag != "" && (tag in where)) return cfile ":" where[tag] "  (" tag ")"
        # Block folded into the code of its subsystem (e.g. a bus creator): point at
        # the first line of the subsystem instead.
        st = tag; sub(/\/.*/, "", st)
        if (st != "" && (st in sysline)) return cfile ":" sysline[st] "  (" st " = " parent ", block " name " inlined)"
        return ""
    }
    END {
        if (missing) printf "note: %d rows of B have no matching step in A (use the same --hash-every)\n", missing
        if (n == 0) { printf "identical: %d variables match at every checkpoint up to step %s\n", nvar, laststep; exit 0 }
        printf "first divergence at step %s (t = %s s); %d of %d variables differ somewhere\n\n", firstStep, firstT + 0, n, nvar
        printf "step -1 = the state after initialization, before the first step.\n\n"
        printf "%-6s %-9s %-12s %-44s %s\n", "step", "t_s", "kind", "variable", "block -> generated code"
        for (i = 1; i <= n; i++) {
            v = order[i]
            printf "%-6s %-9.3f %-12s %-44s %s\n", first[v], tfirst[v], kind[v], v, block[v]
            loc = codeloc(block[v])
            if (loc != "") printf "%-73s -> %s\n", "", loc
        }
        printf "\n@B / @DW / @X = whole structs (block outputs, discrete states and RNG, continuous states).\n"
        printf "A change seen only there is in a signal that is not a test point.\n"
    }
' "$H" "$C" "$A" "$B"
