#!/usr/bin/env bash
# .github/bench/run_bench.sh
set -euo pipefail

ITER="${ITER:-10000000}"
SEEDS="${SEEDS:-1}"
OUT="${OUT:-bench-results}"

BENCH_DIR="$(cd "$(dirname "$0")" && pwd)"
SOLVE_DIR="${SOLVE_DIR:-src/modules/solve}"
SOLVER="$SOLVE_DIR/solve"
INSTANCES_DIR="$BENCH_DIR/instances"

# resolve HSEval binary
HSEVAL_BIN="${HSEVAL_BIN:-}"
if [ -z "$HSEVAL_BIN" ]; then
  if command -v hseval >/dev/null 2>&1; then
    HSEVAL_BIN="$(command -v hseval)"
  elif [ -x "$BENCH_DIR/vendor/hseval" ]; then
    HSEVAL_BIN="$BENCH_DIR/vendor/hseval"
  fi
fi

hseval_available=0
if [ -n "$HSEVAL_BIN" ] && [ -x "$HSEVAL_BIN" ] && [ -f "$BENCH_DIR/settings2xhstt.py" ]; then
  hseval_available=1
  echo "hseval: $HSEVAL_BIN (via settings2xhstt.py)"
else
  echo "hseval: NOT available (missing binary or settings2xhstt.py)"
fi

# 1) какие инстансы запускаем
if [ "$#" -gt 0 ]; then
  INSTANCES=("$@")
else
  shopt -s nullglob
  INSTANCES=("$INSTANCES_DIR"/*.xml)
  shopt -u nullglob
fi
if [ "${#INSTANCES[@]}" -eq 0 ]; then
  echo "no instances found (looked in $INSTANCES_DIR)" >&2
  exit 1
fi

mkdir -p "$OUT"
CSV="$OUT/results.csv"
CSV_OK="$OUT/results-supported.csv"
SUMMARY="$OUT/summary.txt"

CSV_HEADER="instance,seed,time_s,unplaced,total,clashes,unassigned_duration,hseval,status,events,skipped_events"
echo "$CSV_HEADER" > "$CSV"
echo "$CSV_HEADER" > "$CSV_OK"

fail=0
n_ok=0
n_unsupported=0
n_degenerate=0
n_solver_failed=0
n_unparsed=0
n_hseval_error=0
hseval_zero=0
hseval_known=0
unsupported_ids=()
degenerate_ids=()
failed_ids=()

for xml in "${INSTANCES[@]}"; do
  [ -f "$xml" ] || { echo "missing instance: $xml" >&2; exit 1; }
  inst="$(basename "$xml" .xml)"
  inst_out="$OUT/$inst"
  mkdir -p "$inst_out"
  convert_log="$inst_out/convert.log"

  # 2) конвертация
  if ! python3 "$BENCH_DIR/xhstt2settings.py" "$xml" --out "$OUT" \
        > "$convert_log" 2>&1; then
    echo "[$inst] convert FAILED; see $convert_log" >&2
    for seed in $SEEDS; do
      echo "$inst,$seed,,,,,,,solver_failed,0,0" >> "$CSV"
    done
    n_solver_failed=$((n_solver_failed + 1))
    failed_ids+=("$inst")
    fail=1
    continue
  fi

  # 3) невыразим / вырожден
  if grep -q 'STATUS=UNSUPPORTED' "$convert_log" 2>/dev/null; then
    echo "[$inst] UNSUPPORTED: model limitation" >&2
    for seed in $SEEDS; do
      echo "$inst,$seed,,,,,,,unsupported,0,0" >> "$CSV"
    done
    n_unsupported=$((n_unsupported + 1))
    unsupported_ids+=("$inst")
    continue
  fi
  if grep -q 'STATUS=DEGENERATE' "$convert_log" 2>/dev/null; then
    echo "[$inst] DEGENERATE: converter produced empty settings.json" >&2
    for seed in $SEEDS; do
      echo "$inst,$seed,,,,,,,degenerate,0,0" >> "$CSV"
    done
    n_degenerate=$((n_degenerate + 1))
    degenerate_ids+=("$inst")
    fail=1
    continue
  fi

  # 4) сводка по событиям
  events=$(grep -oE 'events=[0-9]+' "$convert_log" | tail -1 | cut -d= -f2 || echo "0")
  skipped_events=$(grep -oE 'skipped_events=[0-9]+' "$convert_log" | tail -1 | cut -d= -f2 || echo "0")
  events="${events:-0}"
  skipped_events="${skipped_events:-0}"

  # 4b) locate settings.json: OUTDIR hint -> filename -> find
  settings_json=""
  if [ -f "$convert_log" ] && grep -q '^OUTDIR=' "$convert_log"; then
    outdir="$(grep -E '^OUTDIR=' "$convert_log" | tail -1 | cut -d= -f2- | tr -d '\r')"
    if [ -n "$outdir" ] && [ -f "$outdir/settings.json" ]; then
      settings_json="$outdir/settings.json"
    fi
  fi
  if [ -z "$settings_json" ] && [ -f "$OUT/$inst/settings.json" ]; then
    settings_json="$OUT/$inst/settings.json"
  fi
  if [ -z "$settings_json" ]; then
    settings_json="$(find "$OUT" -maxdepth 2 -name settings.json 2>/dev/null | head -1)"
  fi

  if [ -z "$settings_json" ] || [ ! -f "$settings_json" ]; then
    echo "[$inst] settings.json missing after convert" >&2
    if [ -f "$convert_log" ]; then
      echo "[$inst]   convert.log: exists ($(wc -l < "$convert_log") lines)" >&2
      head -10 "$convert_log" >&2
    else
      echo "[$inst]   convert.log: MISSING at $convert_log" >&2
    fi
    echo "[$inst]   find $OUT -maxdepth 2 -name settings.json:" >&2
    find "$OUT" -maxdepth 2 -name settings.json >&2 || true
    for seed in $SEEDS; do
      echo "$inst,$seed,,,,,,,solver_failed,$events,$skipped_events" >> "$CSV"
    done
    n_solver_failed=$((n_solver_failed + 1))
    failed_ids+=("$inst")
    fail=1
    continue
  fi
  outdir="$(dirname "$settings_json")"
  echo "[$inst] settings.json: $settings_json"

  # 5) прогон по seed
  for seed in $SEEDS; do
    log="$inst_out/solver.seed${seed}.log"
    start_ns=$(date +%s%N)
    if ! "$SOLVER" --settings "$settings_json" \
                    --iters "$ITER" --seed "$seed" \
                    > "$log" 2>&1; then
      echo "[$inst seed=$seed] solver FAILED; see $log" >&2
      echo "$inst,$seed,,,,,,,solver_failed,$events,$skipped_events" >> "$CSV"
      n_solver_failed=$((n_solver_failed + 1))
      failed_ids+=("$inst")
      fail=1
      continue
    fi
    end_ns=$(date +%s%N)
    time_s=$(awk -v s="$start_ns" -v e="$end_ns" 'BEGIN{printf "%.2f", (e-s)/1e9}')

    # 6) метрики
    unplaced=$(grep -oE 'unplaced=[0-9]+' "$log" | tail -1 | cut -d= -f2 || true)
    total=$(grep -oE 'total=[0-9.]+' "$log" | tail -1 | cut -d= -f2 || true)
    clashes=$(grep -oE 'clashes=[0-9]+' "$log" | tail -1 | cut -d= -f2 || true)
    unassigned=$(grep -oE 'unassigned=[0-9]+' "$log" | tail -1 | cut -d= -f2 || true)

    unplaced="${unplaced:-0}"
    clashes="${clashes:-0}"
    unassigned="${unassigned:-0}"
    total="${total:-}"

    # 7) hseval
    hseval=""
    status="ok"
    if [ "$hseval_available" = "1" ]; then
      out_xml="$inst_out/out.seed${seed}.xml"
      s2x_log="$inst_out/settings2xhstt.seed${seed}.log"
      if python3 "$BENCH_DIR/settings2xhstt.py" "$settings_json" \
            > "$out_xml" 2> "$s2x_log"; then
        hv_raw=""
        if hv_raw="$("$HSEVAL_BIN" "$xml" "$out_xml" 2>&1)"; then
          hseval="$(printf '%s\n' "$hv_raw" | grep -oE '\b[0-9]+\b' | tail -1 || true)"
          if [ -z "$hseval" ]; then
            echo "[$inst seed=$seed] hseval output unparsable; raw tail:" >&2
            printf '%s\n' "$hv_raw" | tail -5 >&2
            hseval="HSEVAL_UNPARSED"
            status="hseval_error"
            n_hseval_error=$((n_hseval_error + 1))
            failed_ids+=("$inst")
            fail=1
          fi
        else
          echo "[$inst seed=$seed] hseval exited non-zero; see $inst_out/hseval.seed${seed}.log" >&2
          printf '%s\n' "$hv_raw" > "$inst_out/hseval.seed${seed}.log"
          hseval="HSEVAL_ERROR"
          status="hseval_error"
          n_hseval_error=$((n_hseval_error + 1))
          failed_ids+=("$inst")
          fail=1
        fi
      else
        echo "[$inst seed=$seed] settings2xhstt.py failed; see $s2x_log" >&2
        hseval="HSEVAL_ERROR"
        status="hseval_error"
        n_hseval_error=$((n_hseval_error + 1))
        failed_ids+=("$inst")
        fail=1
      fi
    fi

    # 8) unparsed метрики
    if [ "$clashes" = "?" ] || [ "$unassigned" = "?" ]; then
      status="unparsed"
      n_unparsed=$((n_unparsed + 1))
      failed_ids+=("$inst")
      fail=1
    fi

    row="$inst,$seed,$time_s,$unplaced,${total:-},$clashes,$unassigned,$hseval,$status,$events,$skipped_events"
    echo "$row" >> "$CSV"
    if [ "$status" = "ok" ]; then
      echo "$row" >> "$CSV_OK"
      n_ok=$((n_ok + 1))
      if [ -n "$hseval" ]; then
        hseval_known=$((hseval_known + 1))
        if [ "$hseval" = "0" ]; then
          hseval_zero=$((hseval_zero + 1))
        fi
      fi
    fi
    echo "[$inst seed=$seed] ${time_s}s unplaced=$unplaced clashes=$clashes unassigned=$unassigned hseval=${hseval:-<none>} status=$status"
  done
done

# 9) сводка
{
  echo "=== XHSTT bench summary ==="
  echo "supported (ok):   $n_ok"
  echo "unsupported:      $n_unsupported"
  echo "degenerate:       $n_degenerate"
  echo "solver_failed:    $n_solver_failed"
  echo "unparsed:         $n_unparsed"
  echo "hseval_error:     $n_hseval_error"
  if [ "$hseval_available" = "1" ] && [ "$hseval_known" -gt 0 ]; then
    echo "hseval = 0:       $hseval_zero / $hseval_known (supported instances)"
  elif [ "$hseval_available" = "0" ]; then
    echo "hseval:           not installed (column left empty)"
  fi
  echo
  if [ "${#unsupported_ids[@]}" -gt 0 ]; then
    echo "unsupported instances (model limitation, skipped):"
    printf '  - %s\n' "${unsupported_ids[@]}"
  fi
  if [ "${#degenerate_ids[@]}" -gt 0 ]; then
    echo "degenerate instances (data bug, investigate):"
    printf '  - %s\n' "${degenerate_ids[@]}"
  fi
  if [ "${#failed_ids[@]}" -gt 0 ]; then
    echo "failed instances:"
    printf '  - %s\n' "${failed_ids[@]}"
  fi
} | tee "$SUMMARY"

# 10) exit code
if [ "$fail" -ne 0 ]; then
  echo "run_bench.sh: some supported instances failed (see $SUMMARY)" >&2
  exit 1
fi
exit 0