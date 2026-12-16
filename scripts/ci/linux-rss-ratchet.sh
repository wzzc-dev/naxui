#!/usr/bin/env bash
set -euo pipefail

# Week 8 Linux/Cairo counter idle-RSS ratchet. The 29,696 KiB gate is printed
# for visibility but is deliberately not a passing threshold: the recorded
# Week 8 candidate baseline is the regression ratchet. The candidate includes
# fontconfig release at the 2 s idle point (skipped when GTK shares
# fontconfig); NAXUI_IDLE_FONTCONFIG_RELEASE=0 reproduces the prior behavior.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${1:-${NAXUI_RSS_BIN:-$ROOT/native_counter}}"
RUNS="${NAXUI_RSS_RUNS:-3}"
BASELINE_KIB="${NAXUI_RSS_BASELINE_KIB:-31158.0}"
TOLERANCE_PCT="${NAXUI_RSS_TOLERANCE_PCT:-5}"
GATE_KIB=29696
OUTDIR="${NAXUI_RSS_OUTDIR:-$ROOT/test-results/linux-rss}"

if [[ "${1:-}" == "--capture" ]]; then
    RUN_DIR="${2:?}"
    APP="${3:?}"
    mkdir -p "$RUN_DIR"
    cd "$RUN_DIR"
    export NAXUI_NATIVE=cairo
    export NAXUI_MEMORY_TRACE=1
    unset NAXUI_XIM_EAGER
    export NAXUI_IDLE_RUNTIME_RELEASE=1
    "$APP" >app.log 2>&1 &
    app_pid=$!
    cleanup() {
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
    }
    trap cleanup EXIT
    for _ in $(seq 1 300); do
        if grep -q '^\[memory\] stage=after-2s-idle ' app.log 2>/dev/null; then
            break
        fi
        if ! kill -0 "$app_pid" 2>/dev/null; then
            cat app.log >&2
            echo "error: counter exited before the 2 s idle trace" >&2
            exit 1
        fi
        sleep 0.1
    done
    if ! grep -q '^\[memory\] stage=after-2s-idle ' app.log; then
        cat app.log >&2
        echo "error: counter did not reach the 2 s idle trace" >&2
        exit 1
    fi
    sleep 1
    if ! kill -0 "$app_pid" 2>/dev/null; then
        echo "error: counter exited before idle capture" >&2
        exit 1
    fi
    cat "/proc/$app_pid/status" >status.txt
    cat "/proc/$app_pid/smaps_rollup" >rollup.txt
    cat "/proc/$app_pid/smaps" >smaps.txt
    cat "/proc/$app_pid/maps" >maps.txt
    readlink "/proc/$app_pid/exe" >exe.txt
    ls -l "/proc/$app_pid/fd" >fds.txt
    exit 0
fi

if ! command -v xvfb-run >/dev/null 2>&1; then
    echo "SKIP: xvfb-run is unavailable; Linux/Cairo RSS ratchet not run"
    exit 0
fi
if [[ ! -x "$BIN" ]]; then
    echo "error: counter binary not found or not executable: $BIN" >&2
    exit 2
fi
if [[ "$BIN" != /* ]]; then
    BIN="$ROOT/$BIN"
fi
if [[ ! "$RUNS" =~ ^[1-9][0-9]*$ ]]; then
    echo "error: NAXUI_RSS_RUNS must be a positive integer" >&2
    exit 2
fi

rm -rf "$OUTDIR"
mkdir -p "$OUTDIR"
printf 'run\trss_kib\tvmhwm_kib\trss_anon_kib\trss_file_kib\theap_kib\tarena_kib\tmalloc_bytes\n' \
    >"$OUTDIR/samples.tsv"

: >"$OUTDIR/capture.log"
for run in $(seq 1 "$RUNS"); do
    run_dir="$OUTDIR/run-$run"
    echo "== Linux/Cairo idle RSS sample $run/$RUNS =="
    if ! timeout 60s xvfb-run -a -s "-screen 0 1280x1024x24" \
        "$0" --capture "$run_dir" "$BIN" >>"$OUTDIR/capture.log" 2>&1; then
        echo "error: sample $run failed to reach or capture idle" >&2
        tail -40 "$OUTDIR/capture.log" >&2
        exit 1
    fi

    rss="$(awk '/^Rss:/ {print $2; exit}' "$run_dir/rollup.txt")"
    vmhwm="$(awk '/^VmHWM:/ {print $2; exit}' "$run_dir/status.txt")"
    rss_anon="$(awk '/^RssAnon:/ {print $2; exit}' "$run_dir/status.txt")"
    rss_file="$(awk '/^RssFile:/ {print $2; exit}' "$run_dir/status.txt")"
    heap="$(awk '
        /^[0-9a-f]+-[0-9a-f]+/ {is_heap = ($0 ~ /\[heap\]$/)}
        is_heap && /^Rss:/ {print $2; exit}
    ' "$run_dir/smaps.txt")"
    arena="$(awk '
        /^c000000000-c004000000 / {is_arena = 1; next}
        /^[0-9a-f]+-[0-9a-f]+/ {is_arena = 0}
        is_arena && /^Rss:/ {print $2; exit}
    ' "$run_dir/smaps.txt")"
    malloc_bytes="$(sed -n 's/^\[memory\] stage=after-2s-idle .*malloc_bytes=\([0-9][0-9]*\).*/\1/p' \
        "$run_dir/app.log" | tail -1)"
    if [[ -z "$rss" || -z "$vmhwm" || -z "$malloc_bytes" ]]; then
        echo "error: sample $run is missing Rss, VmHWM, or malloc_bytes" >&2
        exit 1
    fi
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' \
        "$run" "$rss" "$vmhwm" "$rss_anon" "$rss_file" "$heap" "$arena" \
        "$malloc_bytes" >>"$OUTDIR/samples.tsv"
    printf 'run=%s Rss=%s KiB VmHWM=%s KiB RssAnon=%s KiB RssFile=%s KiB heap=%s KiB arena=%s KiB malloc=%s B\n' \
        "$run" "$rss" "$vmhwm" "$rss_anon" "$rss_file" "$heap" "$arena" \
        "$malloc_bytes"
done

mean_rss="$(awk -F'\t' 'NR > 1 {sum += $2; count += 1} END {printf "%.1f", sum / count}' \
    "$OUTDIR/samples.tsv")"
worst_rss="$(awk -F'\t' 'NR > 1 && $2 > max {max = $2} END {print max}' \
    "$OUTDIR/samples.tsv")"
median_rss="$(awk -F'\t' 'NR > 1 {print $2}' "$OUTDIR/samples.tsv" \
    | sort -n | awk '{a[NR] = $1} END {if (NR % 2) print a[(NR + 1) / 2]; else printf "%.1f", (a[NR / 2] + a[NR / 2 + 1]) / 2}')"
limit_kib="$(awk -v baseline="$BASELINE_KIB" -v tolerance="$TOLERANCE_PCT" \
    'BEGIN {printf "%.1f", baseline * (1 + tolerance / 100)}')"
gap_kib="$(awk -v mean="$mean_rss" -v gate="$GATE_KIB" \
    'BEGIN {printf "%.1f", mean - gate}')"
worst_gap_kib="$(awk -v worst="$worst_rss" -v gate="$GATE_KIB" \
    'BEGIN {printf "%.1f", worst - gate}')"

{
    echo "Linux/Cairo counter idle RSS ratchet"
    echo
    echo "| Metric | Value |"
    echo "| --- | ---: |"
    echo "| Samples | $RUNS |"
    echo "| Mean Rss | $mean_rss KiB |"
    echo "| Median Rss | $median_rss KiB |"
    echo "| Worst Rss | $worst_rss KiB |"
    echo "| Week 8 baseline | $BASELINE_KIB KiB |"
    echo "| Regression limit (+${TOLERANCE_PCT}%) | $limit_kib KiB |"
    echo "| Gap to 29,696 KiB gate (mean) | $gap_kib KiB |"
    echo "| Gap to 29,696 KiB gate (worst) | $worst_gap_kib KiB |"
    echo
    echo "The 29,696 KiB gate is reported for visibility and is not a passing"
    echo "threshold. This job fails only on a mean regression above the recorded"
    echo "Week 8 candidate baseline by more than ${TOLERANCE_PCT}%."
    echo
    cat "$OUTDIR/samples.tsv"
} | tee "$OUTDIR/summary.txt"

if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    cat "$OUTDIR/summary.txt" >>"$GITHUB_STEP_SUMMARY"
fi

if awk -v mean="$mean_rss" -v limit="$limit_kib" \
    'BEGIN {exit !(mean > limit)}'; then
    echo "error: mean idle Rss $mean_rss KiB exceeds $limit_kib KiB" >&2
    exit 1
fi
echo "PASS: mean idle Rss $mean_rss KiB is within the $limit_kib KiB ratchet"
