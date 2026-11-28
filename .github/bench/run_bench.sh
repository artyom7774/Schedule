#!/usr/bin/env bash
# XHSTT bench: convert -> solve -> convert back -> (optionally) HSEval.
#
#   ./run_bench.sh                      # all instances/*.xml
#   ./run_bench.sh instances/BrazilInstance2.xml
#   ITER=5e7 SEEDS="1 2 3" ./run_bench.sh
#
# SOLVER_DIR may point to a directory (sources / "solve" binary) or directly to the solver binary.
# Variables: SOLVER, SOLVER_DIR, SRC, ITER, T_END, SEEDS, WEIGHTS, OUT, HSEVAL, EXTRA_CONVERT, EXTRA_SOLVER
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$HERE/../.." && pwd)"
SOLVER_DIR="${SOLVER_DIR:-$REPO_ROOT/src/modules/solve}"
# SOLVER_DIR may be either a directory with sources/binary or the solver binary itself
if [ -z "${SOLVER:-}" ]; then
    if [ -f "$SOLVER_DIR" ]; then
        SOLVER="$SOLVER_DIR"
    else
        SOLVER="$SOLVER_DIR/solve"
    fi
fi
ITER="${ITER:-20000000}"
ITER="$(python3 -c "print(int(float('$ITER')))")"
T_END="${T_END:-0.5}"
SEEDS="${SEEDS:-1}"
WEIGHTS="${WEIGHTS:-$HERE/weights_xhstt.json}"
OUT="${OUT:-$HERE/results}"
HSEVAL="${HSEVAL:-hseval}"
EXTRA_CONVERT="${EXTRA_CONVERT:-}"
EXTRA_SOLVER="${EXTRA_SOLVER:-}"

if [ -f "$SOLVER" ] && [ ! -x "$SOLVER" ]; then
    chmod +x "$SOLVER" 2>/dev/null || { echo "solver $SOLVER is not executable"; exit 1; }
fi

echo "[solver] $SOLVER"

if [ ! -x "$SOLVER" ]; then
    SRC="${SRC:-$(ls "$SOLVER_DIR"/*.cpp 2>/dev/null | head -n1)}"
    [ -n "$SRC" ] || { echo "solver binary not found and no .cpp in $SOLVER_DIR (set SOLVER or SRC)"; exit 1; }
    echo "[build] $SRC -> $SOLVER"
    (cd "$(dirname "$SRC")" && g++ -O3 -march=native -std=c++17 -o "$SOLVER" "$SRC") || exit 1
fi

if [ "$#" -gt 0 ]; then FILES=("$@"); else FILES=("$HERE"/instances/*.xml); fi
[ -e "${FILES[0]}" ] || { echo "no instances: put XHSTT .xml files into $HERE/instances"; exit 1; }

COOLING="$(python3 -c "import math;print(repr(math.exp(math.log($T_END/100.0)/$ITER)))")"
mkdir -p "$OUT"
CSV="$OUT/results.csv"
echo "instance,seed,solver_sec,unplaced,moves,total,clashes,unavail_violations,unassigned_duration,hseval" > "$CSV"

jget() { python3 -c "import json,sys;print(json.load(open(sys.argv[1])).get(sys.argv[2],''))" "$1" "$2" 2>/dev/null; }

for archive in "${FILES[@]}"; do
    base="$(basename "$archive" .xml)"
    work="$OUT/$base"
    mkdir -p "$work"
    python3 "$HERE/xhstt2settings.py" "$archive" --out "$work" $EXTRA_CONVERT 2>&1 | tee "$work/convert.log"
    [ "${PIPESTATUS[0]}" -eq 0 ] || { echo "convert failed: $archive"; continue; }

    for sdir in "$work"/*/; do
        sdir="${sdir%/}"
        [ -f "$sdir/settings.json" ] || continue
        iid="$(basename "$sdir")"

        for seed in $SEEDS; do
            run="$sdir/seed$seed"
            mkdir -p "$run"

            t0=$(date +%s.%N)
            "$SOLVER" --input "$sdir/settings.json" --output "$run/output.json" --metrics "$run/metrics.json" \
                --weights "$WEIGHTS" --iterations "$ITER" --cooling "$COOLING" --seed "$seed" $EXTRA_SOLVER \
                > "$run/solver.log" 2>&1
            t1=$(date +%s.%N)
            sec=$(python3 -c "print(round($t1-$t0,2))")

            if [ ! -s "$run/output.json" ]; then
                echo "[$iid seed=$seed] solver produced no output, see $run/solver.log"
                echo "$iid,$seed,$sec,,,,,,,solver_failed" >> "$CSV"
                continue
            fi

            python3 "$HERE/settings2xhstt.py" "$archive" --mapping "$sdir/mapping.json" \
                --solution "$run/output.json" --out "$run/solution.xml" > "$run/back.log" 2>&1
            read -r _ clashes unav unass < <(grep '^REPORT' "$run/back.log" | tail -n1)

            hs="n/a"
            if command -v "$HSEVAL" >/dev/null 2>&1; then
                "$HSEVAL" "$run/solution.xml" > "$run/hseval.txt" 2>&1
                hs="$(tr '\n' ' ' < "$run/hseval.txt" | tr ',' ';' | cut -c1-200)"
            fi

            unplaced="$(jget "$run/metrics.json" unplaced)"
            moves="$(jget "$run/metrics.json" moves)"
            total="$(jget "$run/metrics.json" total)"
            echo "$iid,$seed,$sec,$unplaced,$moves,$total,${clashes:-},${unav:-},${unass:-},$hs" >> "$CSV"
            echo "[$iid seed=$seed] ${sec}s unplaced=$unplaced total=$total clashes=${clashes:-?} unassigned=${unass:-?} hseval=$hs"
        done
    done
done

echo; echo "results: $CSV"