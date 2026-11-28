#!/usr/bin/env bash
# .github/bench/run_bench.sh
#
# XHSTT-бенч:  xhstt2settings.py -> solve -> settings2xhstt.py -> (hseval)
#
# Параметры (env):
#   ITER            число итераций солвера          (по умолчанию 10000000)
#   SEEDS           seed'ы через пробел             (по умолчанию "1")
#   OUT             куда писать результаты          (по умолчанию bench-results)
#   SOLVER          путь к бинарнику solve          (по умолчанию <repo>/src/modules/solve)
#   WEIGHTS         json с весами для --weights     (по умолчанию bench/weights_xhstt.json)
#   SKIP_INSTANCES  basename'ы файлов, которые не берём при запуске без аргументов
#   SHARD           "k/N" (k от 1 до N): прогнать только k-й шард. Все инстансы всех архивов
#                   сортируются по (архив, Id) и раздаются по кругу: инстанс i идёт в шард (i mod N)+1.
#                   Без SHARD — прогон целиком.
#   HSEVAL_BIN      путь к hseval (иначе ищется в PATH и в bench/vendor)
#
# Аргументы: пути к .xml-архивам. Без аргументов берутся все bench/instances/*.xml.
#
# Раскладка результатов:
#   $OUT/results.csv, results-supported.csv, summary.txt
#   $OUT/<архив>/convert.log
#   $OUT/<архив>/<инстанс>/{settings.json,mapping.json}
#   $OUT/<архив>/<инстанс>/seed<N>/{solver.log,output.json,metrics.json,back.log,solution.xml}
set -euo pipefail

ITER="${ITER:-10000000}"
SEEDS="${SEEDS:-1}"
OUT="${OUT:-bench-results}"
SKIP_INSTANCES="${SKIP_INSTANCES:-}"
SHARD="${SHARD:-}"

shard_k=1
shard_n=1
if [ -n "$SHARD" ]; then
  if [[ ! "$SHARD" =~ ^([0-9]+)/([0-9]+)$ ]]; then
    echo "bad SHARD='$SHARD' (expected k/N, e.g. 3/16)" >&2
    exit 1
  fi
  shard_k="${BASH_REMATCH[1]}"
  shard_n="${BASH_REMATCH[2]}"
  if [ "$shard_n" -lt 1 ] || [ "$shard_k" -lt 1 ] || [ "$shard_k" -gt "$shard_n" ]; then
    echo "bad SHARD='$SHARD': need 1 <= k <= N" >&2
    exit 1
  fi
  echo "shard: $shard_k/$shard_n"
fi

BENCH_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$BENCH_DIR/../.." && pwd)"
SOLVER="${SOLVER:-$REPO_ROOT/src/modules/solve}"
WEIGHTS="${WEIGHTS:-$BENCH_DIR/weights_xhstt.json}"
INSTANCES_DIR="$BENCH_DIR/instances"

if [ ! -f "$SOLVER" ] || [ ! -x "$SOLVER" ]; then
  echo "solver not found or not executable: $SOLVER" >&2
  echo "  build it first: bash compile.sh  (g++ -std=c++17 -O3 src/modules/solve.cpp -o src/modules/solve)" >&2
  exit 1
fi

weights_args=()
if [ -f "$WEIGHTS" ]; then
  weights_args=(--weights "$WEIGHTS")
  echo "weights: $WEIGHTS"
fi

# --- HSEval (необязателен) ---
HSEVAL_BIN="${HSEVAL_BIN:-}"
if [ -z "$HSEVAL_BIN" ]; then
  if command -v hseval >/dev/null 2>&1; then
    HSEVAL_BIN="$(command -v hseval)"
  elif [ -x "$BENCH_DIR/vendor/hseval" ]; then
    HSEVAL_BIN="$BENCH_DIR/vendor/hseval"
  fi
fi
hseval_available=0
if [ -n "$HSEVAL_BIN" ] && [ -x "$HSEVAL_BIN" ]; then
  hseval_available=1
  echo "hseval: $HSEVAL_BIN"
else
  echo "hseval: NOT available (column left empty)"
fi

# --- какие архивы запускаем ---
is_skipped() {
  local b s
  b="$(basename "$1")"
  for s in $SKIP_INSTANCES; do
    [ "$s" = "$b" ] && return 0
  done
  return 1
}

INSTANCES=()
if [ "$#" -gt 0 ]; then
  INSTANCES=("$@")
else
  shopt -s nullglob
  for f in "$INSTANCES_DIR"/*.xml; do
    if is_skipped "$f"; then
      echo "skip (SKIP_INSTANCES): $(basename "$f")"
      continue
    fi
    INSTANCES+=("$f")
  done
  shopt -u nullglob
fi
if [ "${#INSTANCES[@]}" -eq 0 ]; then
  echo "no instances found (looked in $INSTANCES_DIR)" >&2
  exit 1
fi

mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
CSV="$OUT/results.csv"
CSV_OK="$OUT/results-supported.csv"
SUMMARY="$OUT/summary.txt"

CSV_HEADER="instance,seed,time_s,unplaced,moves,total,clashes,unavail_violations,unassigned_duration,hseval,status,events,skipped_events"
echo "$CSV_HEADER" > "$CSV"
echo "$CSV_HEADER" > "$CSV_OK"

# add_row inst seed time unplaced moves total clashes unav unassigned hseval status events skipped
add_row() {
  local IFS=,
  echo "$*" >> "$CSV"
}

shard_idx=0     # сквозной номер инстанса (по всем архивам) для раздачи по шардам
fail=0
n_ok=0
n_unsupported=0
n_degenerate=0
n_convert_failed=0
n_solver_failed=0
n_s2x_failed=0
n_unparsed=0
n_hseval_error=0
hseval_zero=0
hseval_known=0
unsupported_ids=()
degenerate_ids=()
failed_ids=()

# unplaced moves total из metrics.json
read_metrics() {
  python3 - "$1" <<'PY'
import json, sys
try:
    m = json.load(open(sys.argv[1], encoding="utf-8"))
    print(m["unplaced"], m["moves"], round(float(m["total"]), 2))
except Exception:
    print("? ? ?")
PY
}

for xml in "${INSTANCES[@]}"; do
  [ -f "$xml" ] || { echo "missing instance file: $xml" >&2; exit 1; }
  stem="$(basename "$xml" .xml)"
  arch_out="$OUT/$stem"
  mkdir -p "$arch_out"
  convert_log="$arch_out/convert.log"

  # 0) шардирование: оставляем только свои инстансы архива
  inst_args=()
  if [ -n "$SHARD" ]; then
    mapfile -t all_ids < <(grep -oE '<Instance[[:space:]]+Id="[^"]*"' "$xml" | sed 's/^.*Id="//; s/"$//' | LC_ALL=C sort)
    n_mine=0
    for id in "${all_ids[@]}"; do
      if [ $((shard_idx % shard_n)) -eq $((shard_k - 1)) ]; then
        inst_args+=(--instance "$id")
        n_mine=$((n_mine + 1))
      fi
      shard_idx=$((shard_idx + 1))
    done
    if [ "$n_mine" -eq 0 ]; then
      echo "[$stem] shard $shard_k/$shard_n: no instances for this shard"
      continue
    fi
    echo "[$stem] shard $shard_k/$shard_n: $n_mine of ${#all_ids[@]} instance(s)"
  fi

  # 1) конвертация: архив -> <arch_out>/<instance>/{settings.json,mapping.json}
  if ! python3 "$BENCH_DIR/xhstt2settings.py" "$xml" --out "$arch_out" ${inst_args[@]+"${inst_args[@]}"} > "$convert_log" 2>&1; then
    echo "[$stem] convert FAILED; tail of $convert_log:" >&2
    tail -n 20 "$convert_log" >&2
    for seed in $SEEDS; do
      add_row "$stem" "$seed" "" "" "" "" "" "" "" "" convert_failed 0 0
    done
    n_convert_failed=$((n_convert_failed + 1))
    failed_ids+=("$stem")
    fail=1
    continue
  fi

  shopt -s nullglob
  inst_dirs=("$arch_out"/*/)
  shopt -u nullglob
  if [ "${#inst_dirs[@]}" -eq 0 ]; then
    echo "[$stem] converter produced no instances" >&2
    add_row "$stem" "" "" "" "" "" "" "" "" "" convert_failed 0 0
    n_convert_failed=$((n_convert_failed + 1))
    failed_ids+=("$stem")
    fail=1
    continue
  fi

  for d in "${inst_dirs[@]}"; do
    d="${d%/}"
    iid="$(basename "$d")"
    settings="$d/settings.json"
    mapping="$d/mapping.json"

    # 2) сводка по событиям из лога конвертера
    summary_line="$(grep -F "[$iid] days=" "$convert_log" | tail -n 1 || true)"
    events="$(printf '%s\n' "$summary_line" | grep -oE ' events=[0-9]+' | tail -n 1 | cut -d= -f2 || true)"
    skipped_events="$(printf '%s\n' "$summary_line" | grep -oE 'skipped_events=[0-9]+' | tail -n 1 | cut -d= -f2 || true)"
    events="${events:-0}"
    skipped_events="${skipped_events:-0}"

    if [ ! -f "$settings" ] || [ ! -f "$mapping" ]; then
      echo "[$iid] settings.json/mapping.json missing after convert" >&2
      for seed in $SEEDS; do
        add_row "$iid" "$seed" "" "" "" "" "" "" "" "" convert_failed "$events" "$skipped_events"
      done
      n_convert_failed=$((n_convert_failed + 1))
      failed_ids+=("$iid")
      fail=1
      continue
    fi

    # 3) модель не умеет выразить инстанс / он вырожден
    if grep -qF "[$iid] STATUS=UNSUPPORTED" "$convert_log"; then
      echo "[$iid] UNSUPPORTED: model limitation (skipped)" >&2
      for seed in $SEEDS; do
        add_row "$iid" "$seed" "" "" "" "" "" "" "" "" unsupported "$events" "$skipped_events"
      done
      n_unsupported=$((n_unsupported + 1))
      unsupported_ids+=("$iid")
      continue
    fi
    if grep -qF "[$iid] STATUS=DEGENERATE" "$convert_log"; then
      echo "[$iid] DEGENERATE: converter produced empty settings" >&2
      for seed in $SEEDS; do
        add_row "$iid" "$seed" "" "" "" "" "" "" "" "" degenerate "$events" "$skipped_events"
      done
      n_degenerate=$((n_degenerate + 1))
      degenerate_ids+=("$iid")
      fail=1
      continue
    fi

    # 4) прогон по seed'ам
    for seed in $SEEDS; do
      sd="$d/seed$seed"
      mkdir -p "$sd"
      out_json="$sd/output.json"
      metrics_json="$sd/metrics.json"
      solver_log="$sd/solver.log"
      back_log="$sd/back.log"
      solution_xml="$sd/solution.xml"

      start_ns=$(date +%s%N)
      if ! "$SOLVER" --input "$settings" --output "$out_json" --metrics "$metrics_json" \
                     --iterations "$ITER" --seed "$seed" \
                     ${weights_args[@]+"${weights_args[@]}"} \
                     > "$solver_log" 2>&1; then
        echo "[$iid seed=$seed] solver FAILED; see $solver_log" >&2
        tail -n 5 "$solver_log" >&2 || true
        add_row "$iid" "$seed" "" "" "" "" "" "" "" "" solver_failed "$events" "$skipped_events"
        n_solver_failed=$((n_solver_failed + 1))
        failed_ids+=("$iid")
        fail=1
        continue
      fi
      end_ns=$(date +%s%N)
      time_s=$(awk -v s="$start_ns" -v e="$end_ns" 'BEGIN{printf "%.2f", (e-s)/1e9}')

      # солвер при пустом результате пишет "null"
      if [ ! -s "$out_json" ] || [ "$(tr -d '[:space:]' < "$out_json")" = "null" ]; then
        echo "[$iid seed=$seed] solver produced no solution (output.json empty/null)" >&2
        add_row "$iid" "$seed" "$time_s" "" "" "" "" "" "" "" solver_failed "$events" "$skipped_events"
        n_solver_failed=$((n_solver_failed + 1))
        failed_ids+=("$iid")
        fail=1
        continue
      fi

      # 5) метрики солвера
      read -r unplaced moves total <<< "$(read_metrics "$metrics_json")"

      # 6) обратно в XHSTT + собственная проверка (clashes / unavailable / unassigned)
      if ! python3 "$BENCH_DIR/settings2xhstt.py" "$xml" \
            --mapping "$mapping" --solution "$out_json" --out "$solution_xml" \
            > "$back_log" 2>&1; then
        echo "[$iid seed=$seed] settings2xhstt.py failed; see $back_log" >&2
        tail -n 5 "$back_log" >&2 || true
        add_row "$iid" "$seed" "$time_s" "$unplaced" "$moves" "$total" "" "" "" "" s2x_failed "$events" "$skipped_events"
        n_s2x_failed=$((n_s2x_failed + 1))
        failed_ids+=("$iid")
        fail=1
        continue
      fi

      status="ok"
      clashes="?"; unav="?"; unassigned="?"
      report="$(grep -E '^REPORT ' "$back_log" | tail -n 1 || true)"
      if [ -n "$report" ]; then
        read -r _ clashes unav unassigned <<< "$report"
      fi
      if [ "$clashes" = "?" ] || [ "$unassigned" = "?" ] || [ "$unplaced" = "?" ]; then
        status="unparsed"
        n_unparsed=$((n_unparsed + 1))
        failed_ids+=("$iid")
        fail=1
      fi

      # 7) HSEval (если есть): архив с решением содержит и сам инстанс
      hseval=""
      if [ "$hseval_available" = "1" ] && [ "$status" = "ok" ]; then
        hv_log="$sd/hseval.log"
        if hv_raw="$("$HSEVAL_BIN" "$solution_xml" 2>&1)"; then
          printf '%s\n' "$hv_raw" > "$hv_log"
          hseval="$(printf '%s\n' "$hv_raw" | grep -oE '\b[0-9]+\b' | tail -n 1 || true)"
          if [ -z "$hseval" ]; then
            echo "[$iid seed=$seed] hseval output unparsable; see $hv_log" >&2
            hseval="HSEVAL_UNPARSED"
            status="hseval_error"
            n_hseval_error=$((n_hseval_error + 1))
            failed_ids+=("$iid")
            fail=1
          fi
        else
          printf '%s\n' "$hv_raw" > "$hv_log"
          echo "[$iid seed=$seed] hseval exited non-zero; see $hv_log" >&2
          hseval="HSEVAL_ERROR"
          status="hseval_error"
          n_hseval_error=$((n_hseval_error + 1))
          failed_ids+=("$iid")
          fail=1
        fi
      fi

      add_row "$iid" "$seed" "$time_s" "$unplaced" "$moves" "$total" "$clashes" "$unav" "$unassigned" "$hseval" "$status" "$events" "$skipped_events"
      if [ "$status" = "ok" ]; then
        echo "$iid,$seed,$time_s,$unplaced,$moves,$total,$clashes,$unav,$unassigned,$hseval,$status,$events,$skipped_events" >> "$CSV_OK"
        n_ok=$((n_ok + 1))
        if [ -n "$hseval" ]; then
          hseval_known=$((hseval_known + 1))
          if [ "$hseval" = "0" ]; then
            hseval_zero=$((hseval_zero + 1))
          fi
        fi
      fi
      echo "[$iid seed=$seed] ${time_s}s unplaced=$unplaced total=$total clashes=$clashes unavail=$unav unassigned=$unassigned hseval=${hseval:-<none>} status=$status"
    done
  done
done

# --- сводка ---
{
  echo "=== XHSTT bench summary ==="
  echo "supported (ok):   $n_ok"
  echo "unsupported:      $n_unsupported"
  echo "degenerate:       $n_degenerate"
  echo "convert_failed:   $n_convert_failed"
  echo "solver_failed:    $n_solver_failed"
  echo "s2x_failed:       $n_s2x_failed"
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

if [ "$fail" -ne 0 ]; then
  echo "run_bench.sh: some supported instances failed (see $SUMMARY)" >&2
  exit 1
fi
exit 0