#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SNAPSHOT_BIN="${NAXUI_SMOKE_SNAPSHOT_BIN:-$ROOT/build-linux/soft-snapshot-probe}"
GATE_BIN="${NAXUI_SMOKE_GATE_BIN:-$ROOT/build-linux/soft-window-gate-probe}"
WINDOW_BIN="${NAXUI_SMOKE_BIN:-$ROOT/build-linux/window-state-probe}"
OUTDIR="${NAXUI_SMOKE_OUTDIR:-$ROOT/build-linux/smoke/soft-runtime}"
TITLE_GATE="NaxUI Soft Window Gate Probe"
TITLE_WINDOW="NaxUI Window State Probe"

for tool in xvfb-run xdotool xprop xwininfo openbox gcc pkg-config; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: $tool is required for the Linux soft-runtime smoke" >&2
        exit 2
    fi
done
if ! pkg-config --exists x11 libpng; then
    echo "error: X11 and libpng development metadata are required" >&2
    exit 2
fi

mkdir -p "$OUTDIR"

if [[ -z "${DISPLAY:-}" ]]; then
    exec xvfb-run -a -s "-screen 0 1024x768x24" "$0" "$@"
fi

HELPERS="$OUTDIR/helpers"
mkdir -p "$HELPERS"
gcc -std=c11 -O2 $(pkg-config --cflags x11) \
    "$ROOT/tests/smoke/x11_ctl.c" $(pkg-config --libs x11) \
    -o "$HELPERS/x11_ctl"
gcc -std=c11 -O2 $(pkg-config --cflags x11 libpng) \
    "$ROOT/tests/smoke/x11_capture.c" $(pkg-config --libs x11 libpng) \
    -o "$HELPERS/x11_capture"
gcc -std=c11 -O2 $(pkg-config --cflags libpng) \
    "$ROOT/tests/smoke/png_rgb_compare.c" $(pkg-config --libs libpng) \
    -o "$HELPERS/png_rgb_compare"
X11_CTL="$HELPERS/x11_ctl"
X11_CAPTURE="$HELPERS/x11_capture"
PNG_COMPARE="$HELPERS/png_rgb_compare"

ensure_probe() {
    local bin="$1"
    local source="$2"
    if [[ ! -x "$bin" ]]; then
        NAXUI_BUILD_SUPPORT_BINARIES=0 "$ROOT/scripts/build-native.sh" \
            "$source" "$bin"
    fi
}
ensure_probe "$SNAPSHOT_BIN" "$ROOT/tests/soft_snapshot_probe/soft_snapshot_probe.n"
ensure_probe "$GATE_BIN" "$ROOT/tests/soft_window_gate_probe/soft_window_gate_probe.n"
ensure_probe "$WINDOW_BIN" "$ROOT/examples/window_state_probe/window_state_probe.n"

PROBE_PID=""
WM_PID=""
CURRENT_OUT=""
CURRENT_ERR=""
CURRENT_LABEL="soft-runtime"

cleanup() {
    if [[ -n "$PROBE_PID" ]]; then
        kill "$PROBE_PID" 2>/dev/null || true
        wait "$PROBE_PID" 2>/dev/null || true
    fi
    if [[ -n "$WM_PID" ]]; then
        kill "$WM_PID" 2>/dev/null || true
        wait "$WM_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

fail() {
    echo "error: $CURRENT_LABEL: $*" >&2
    if [[ -n "$CURRENT_OUT" && -f "$CURRENT_OUT" ]]; then
        echo "--- stdout ---" >&2
        cat "$CURRENT_OUT" >&2 || true
    fi
    if [[ -n "$CURRENT_ERR" && -f "$CURRENT_ERR" ]]; then
        echo "--- stderr ---" >&2
        cat "$CURRENT_ERR" >&2 || true
    fi
    exit 1
}

field_value() {
    local line="$1"
    local key="$2"
    local token
    for token in $line; do
        if [[ "$token" == "$key="* ]]; then
            printf '%s' "${token#*=}"
            return 0
        fi
    done
    return 1
}

expect_field() {
    local line="$1"
    local key="$2"
    local expected="$3"
    local label="$4"
    local actual=""
    if ! actual="$(field_value "$line" "$key")"; then
        fail "$label: field $key is missing in: $line"
    fi
    if [[ "$actual" != "$expected" ]]; then
        fail "$label: $key='$actual', expected '$expected' in: $line"
    fi
}

run_success() {
    local label="$1"
    local out="$2"
    local err="$3"
    shift 3
    CURRENT_LABEL="$label"
    CURRENT_OUT="$out"
    CURRENT_ERR="$err"
    local status=0
    if "$@" >"$out" 2>"$err"; then
        status=0
    else
        status=$?
    fi
    if [[ "$status" -ne 0 ]]; then
        fail "command exited $status"
    fi
    printf 'soft-runtime %s exit=0\n' "$label"
}

run_fail_closed() {
    local label="$1"
    local reason="$2"
    local out="$3"
    local err="$4"
    shift 4
    CURRENT_LABEL="$label"
    CURRENT_OUT="$out"
    CURRENT_ERR="$err"
    local status=0
    if "$@" >"$out" 2>"$err"; then
        status=0
    else
        status=$?
    fi
    if [[ "$status" -eq 0 ]]; then
        fail "expected fail-closed exit, got 0"
    fi
    local line=""
    line="$(grep -F 'stage=after ' "$out" | tail -1 || true)"
    if [[ -z "$line" ]]; then
        fail "missing stage=after report"
    fi
    expect_field "$line" opened 0 "$label"
    expect_field "$line" render fail-closed "$label"
    expect_field "$line" render_reason "$reason" "$label"
    expect_field "$line" active 0 "$label"
    expect_field "$line" soft_active 0 "$label"
    expect_field "$line" soft_verified 0 "$label"
    printf 'soft-runtime %s exit=%d reason=%s\n' "$label" "$status" "$reason"
}

compare_png() {
    local label="$1"
    local left="$2"
    local right="$3"
    local dimensions="$4"
    local rect="$5"
    local compared="$6"
    CURRENT_LABEL="$label"
    CURRENT_OUT="$OUTDIR/compare.log"
    CURRENT_ERR="$OUTDIR/compare.err"
    local line=""
    if ! line="$("$PNG_COMPARE" "$left" "$right")" 2>"$CURRENT_ERR"; then
        fail "RGB pixel comparison failed"
    fi
    printf '%s\n' "$line" >"$CURRENT_OUT"
    expect_field "$line" dimensions "$dimensions" "$label"
    expect_field "$line" rect "$rect" "$label"
    expect_field "$line" compared "$compared" "$label"
    expect_field "$line" mismatched 0 "$label"
    printf 'soft-runtime %s %s\n' "$label" "$line"
}

wait_for_window() {
    local title="$1"
    local deadline=$((SECONDS + 30))
    local window=""
    while (( SECONDS < deadline )); do
        window="$(xdotool search --onlyvisible --name "$title" \
            2>/dev/null | tail -1 || true)"
        if [[ -n "$window" ]]; then
            printf '%s\n' "$window"
            return 0
        fi
        sleep 0.1
    done
    return 1
}

focus_window() {
    local window="$1"
    local deadline=$((SECONDS + 10))
    while (( SECONDS < deadline )); do
        if xdotool windowfocus --sync "$window" 2>/dev/null; then
            return 0
        fi
        sleep 0.1
    done
    return 1
}

wait_for_exit() {
    local pid="$1"
    local timeout="$2"
    local label="$3"
    local deadline=$((SECONDS + timeout))
    while (( SECONDS < deadline )); do
        if ! kill -0 "$pid" 2>/dev/null; then
            WAIT_STATUS=0
            wait "$pid" || WAIT_STATUS=$?
            PROBE_PID=""
            printf 'soft-runtime %s exit=%d\n' "$label" "$WAIT_STATUS"
            return 0
        fi
        sleep 0.1
    done
    fail "process did not exit within ${timeout}s"
}

probe_action_line() {
    local action="$1"
    local log="$2"
    grep -F "window-state-probe action=$action " "$log" | tail -1 || true
}

expect_soft_window() {
    local line="$1"
    local backend="$2"
    local reason="$3"
    local width="$4"
    local height="$5"
    local label="$6"
    expect_field "$line" result ok "$label"
    expect_field "$line" mode 0 "$label"
    expect_field "$line" backend "$backend" "$label"
    expect_field "$line" present soft-cpu "$label"
    expect_field "$line" verified 1 "$label"
    expect_field "$line" render soft-cpu "$label"
    expect_field "$line" render_reason "$reason" "$label"
    expect_field "$line" soft_active 1 "$label"
    expect_field "$line" soft_verified 1 "$label"
    expect_field "$line" width "$width" "$label"
    expect_field "$line" height "$height" "$label"
}

capture_window() {
    local label="$1"
    local hex_window="$2"
    local png="$3"
    local width="$4"
    local height="$5"
    CURRENT_LABEL="$label"
    CURRENT_OUT="$(dirname "$png")/$(basename "${png%.png}").capture.log"
    CURRENT_ERR="$(dirname "$png")/$(basename "${png%.png}").capture.err"
    local line=""
    if ! line="$("$X11_CAPTURE" "$hex_window" "$png")" \
            2>"$CURRENT_ERR"; then
        fail "X11 capture failed"
    fi
    printf '%s\n' "$line" >"$CURRENT_OUT"
    expect_field "$line" capture "${width}x${height}" "$label"
    local distinct=""
    local bytes=""
    distinct="$(field_value "$line" distinct || true)"
    bytes="$(field_value "$line" bytes || true)"
    if [[ -z "$distinct" || -z "$bytes" ]]; then
        fail "capture omitted distinct or bytes counters: $line"
    fi
    if (( distinct < 2 || bytes <= 0 )); then
        fail "capture is implausibly blank: $line"
    fi
    printf 'soft-runtime %s %s\n' "$label" "$line"
}

mkdir -p "$OUTDIR/snapshot" "$OUTDIR/fail-closed" \
    "$OUTDIR/gate-gtk" "$OUTDIR/gate-cairo" \
    "$OUTDIR/window-gtk" "$OUTDIR/window-cairo"

run_success "snapshot-auto" \
    "$OUTDIR/snapshot/auto.out" "$OUTDIR/snapshot/auto.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=auto \
    "$SNAPSHOT_BIN" --snapshot "$OUTDIR/snapshot/auto.png"
run_success "snapshot-reference" \
    "$OUTDIR/snapshot/reference.out" "$OUTDIR/snapshot/reference.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=reference \
    "$SNAPSHOT_BIN" --snapshot "$OUTDIR/snapshot/reference.png"
run_success "snapshot-soft" \
    "$OUTDIR/snapshot/soft.out" "$OUTDIR/snapshot/soft.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=soft \
    "$SNAPSHOT_BIN" --snapshot "$OUTDIR/snapshot/soft.png"

auto_before="$(grep -F 'stage=before ' "$OUTDIR/snapshot/auto.out" | tail -1 || true)"
auto_after="$(grep -F 'stage=after ' "$OUTDIR/snapshot/auto.out" | tail -1 || true)"
reference_before="$(grep -F 'stage=before ' "$OUTDIR/snapshot/reference.out" | tail -1 || true)"
reference_after="$(grep -F 'stage=after ' "$OUTDIR/snapshot/reference.out" | tail -1 || true)"
soft_before="$(grep -F 'stage=before ' "$OUTDIR/snapshot/soft.out" | tail -1 || true)"
soft_after="$(grep -F 'stage=after ' "$OUTDIR/snapshot/soft.out" | tail -1 || true)"
for line in "$auto_before" "$auto_after" "$reference_before" \
            "$reference_after" "$soft_before" "$soft_after"; do
    if [[ -z "$line" ]]; then
        CURRENT_LABEL="snapshot-report"
        CURRENT_OUT="$OUTDIR/snapshot/soft.out"
        fail "snapshot probe omitted a stage report"
    fi
done

expect_field "$auto_before" render reference snapshot-auto-before
expect_field "$auto_before" reason auto-default snapshot-auto-before
expect_field "$auto_before" active 0 snapshot-auto-before
expect_field "$auto_after" render reference snapshot-auto-after
expect_field "$auto_after" reason auto-default snapshot-auto-after
expect_field "$auto_after" active 0 snapshot-auto-after
expect_field "$reference_before" render reference snapshot-reference-before
expect_field "$reference_before" reason reference-explicit snapshot-reference-before
expect_field "$reference_before" active 0 snapshot-reference-before
expect_field "$reference_after" render reference snapshot-reference-after
expect_field "$reference_after" reason reference-explicit snapshot-reference-after
expect_field "$reference_after" active 0 snapshot-reference-after
expect_field "$soft_before" render fail-closed snapshot-soft-before
expect_field "$soft_before" reason soft-cpu-unavailable snapshot-soft-before
expect_field "$soft_before" active 0 snapshot-soft-before
expect_field "$soft_after" render soft-cpu snapshot-soft-after
expect_field "$soft_after" reason soft-cpu-png snapshot-soft-after
expect_field "$soft_after" active 1 snapshot-soft-after
expect_field "$soft_after" frames 1 snapshot-soft-after
expect_field "$soft_after" full_frames 1 snapshot-soft-after
expect_field "$soft_after" damaged_frames 0 snapshot-soft-after
expect_field "$soft_after" skipped_frames 0 snapshot-soft-after
expect_field "$soft_after" last_area 28800 snapshot-soft-after
expect_field "$soft_after" last_rects 0 snapshot-soft-after
expect_field "$soft_after" upload_failures 0 snapshot-soft-after
expect_field "$soft_after" partial_present_frames 0 snapshot-soft-after

compare_png "snapshot-reference-parity" \
    "$OUTDIR/snapshot/reference.png" "$OUTDIR/snapshot/soft.png" \
    200x144 0,0,200,144 28800
compare_png "snapshot-auto-parity" \
    "$OUTDIR/snapshot/auto.png" "$OUTDIR/snapshot/soft.png" \
    200x144 0,0,200,144 28800

run_fail_closed "fail-invalid-selector" invalid-render-backend \
    "$OUTDIR/fail-closed/invalid.out" "$OUTDIR/fail-closed/invalid.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=bogus "$GATE_BIN"
run_fail_closed "fail-x11-gl" x11-egl-unsupported \
    "$OUTDIR/fail-closed/x11-gl.out" "$OUTDIR/fail-closed/x11-gl.err" \
    env -u GDK_SCALE NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=gl "$GATE_BIN"
run_fail_closed "fail-x11-request" x11-egl-unsupported \
    "$OUTDIR/fail-closed/x11-request.out" "$OUTDIR/fail-closed/x11-request.err" \
    env -u GDK_SCALE NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=x11 "$GATE_BIN"
run_fail_closed "fail-gdk-scale-2x" gtk-scale-2x \
    "$OUTDIR/fail-closed/scale.out" "$OUTDIR/fail-closed/scale.err" \
    env -u NAXUI_NATIVE GDK_SCALE=2 NAXUI_RENDER_BACKEND=soft "$GATE_BIN"
run_fail_closed "fail-no-display" soft-cpu-unavailable \
    "$OUTDIR/fail-closed/no-display.out" "$OUTDIR/fail-closed/no-display.err" \
    env -u DISPLAY -u NAXUI_NATIVE -u GDK_SCALE \
    NAXUI_RENDER_BACKEND=soft "$GATE_BIN"

if ! xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q 'window id'; then
    openbox --sm-disable >"$OUTDIR/openbox.log" 2>&1 &
    WM_PID=$!
    sleep 0.8
fi

run_gate_lifecycle() {
    local label="$1"
    local dir="$2"
    shift 2
    CURRENT_LABEL="$label"
    CURRENT_OUT="$dir/probe.out"
    CURRENT_ERR="$dir/probe.err"
    env "$@" >"$CURRENT_OUT" 2>"$CURRENT_ERR" &
    PROBE_PID=$!
    local window=""
    window="$(wait_for_window "$TITLE_GATE")" || \
        fail "gate window did not appear"
    local hex_window=""
    hex_window="$(printf '0x%x\n' "$window")"
    focus_window "$window" || fail "could not focus gate window"
    sleep 0.8
    "$X11_CTL" close "$hex_window" || fail "could not request gate close"
    wait_for_exit "$PROBE_PID" 10 "$label"
    if [[ "$WAIT_STATUS" -ne 0 ]]; then
        fail "gate exited $WAIT_STATUS after close"
    fi
    local line=""
    line="$(grep -F 'stage=after ' "$CURRENT_OUT" | tail -1 || true)"
    [[ -n "$line" ]] || fail "gate omitted stage=after report"
    expect_field "$line" opened 1 "$label"
}

run_gate_lifecycle gate-gtk "$OUTDIR/gate-gtk" \
    -u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=soft \
    NAXUI_GL_DEBUG=1 "$GATE_BIN"
run_gate_lifecycle gate-cairo "$OUTDIR/gate-cairo" \
    -u GDK_SCALE NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo \
    NAXUI_GL_DEBUG=1 "$GATE_BIN"

run_soft_window() {
    local label="$1"
    local dir="$2"
    local backend="$3"
    local reason="$4"
    local resize_width="$5"
    local resize_height="$6"
    local resize_pixels="$7"
    shift 7
    local probe_out="$dir/probe.out"
    local probe_err="$dir/probe.err"
    CURRENT_LABEL="$label"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"
    env "$@" >"$probe_out" 2>"$probe_err" &
    PROBE_PID=$!
    local window=""
    window="$(wait_for_window "$TITLE_WINDOW")" || \
        fail "window did not appear"
    local hex_window=""
    hex_window="$(printf '0x%x\n' "$window")"
    focus_window "$window" || fail "could not focus window"
    sleep 1.0
    xdotool key Tab
    sleep 0.4
    xdotool key Left
    sleep 0.7
    local line=""
    line="$(probe_action_line report-left "$probe_out")"
    [[ -n "$line" ]] || fail "initial report-left output missing"
    expect_soft_window "$line" "$backend" "$reason" 420 360 "$label-initial"
    capture_window "$label-initial" "$hex_window" \
        "$dir/initial.png" 420 360
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" resize "$hex_window" "$resize_width" "$resize_height" || \
        fail "resize request failed"
    sleep 1.0
    xdotool key Left
    sleep 0.7
    line="$(probe_action_line report-left "$probe_out")"
    expect_soft_window "$line" "$backend" "$reason" \
        "$resize_width" "$resize_height" "$label-resize"
    capture_window "$label-resize" "$hex_window" \
        "$dir/resize.png" "$resize_width" "$resize_height"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" cycle "$hex_window" || fail "unmap/map cycle failed"
    sleep 0.8
    focus_window "$window" || fail "could not refocus after cycle"
    sleep 0.5
    xdotool key Left
    sleep 0.7
    line="$(probe_action_line report-left "$probe_out")"
    expect_soft_window "$line" "$backend" "$reason" \
        "$resize_width" "$resize_height" "$label-expose"
    capture_window "$label-expose" "$hex_window" \
        "$dir/expose.png" "$resize_width" "$resize_height"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"
    compare_png "$label-resize-expose-parity" \
        "$dir/resize.png" "$dir/expose.png" \
        "${resize_width}x${resize_height}" \
        "0,0,${resize_width},${resize_height}" "$resize_pixels"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" close "$hex_window" || fail "could not request window close"
    wait_for_exit "$PROBE_PID" 10 "$label-close"
    if [[ "$WAIT_STATUS" -ne 0 ]]; then
        fail "window exited $WAIT_STATUS after close"
    fi
    if grep -E "GL shader setup failed|glCreateShader failed|BadWindow|could not apply" \
            "$probe_err" >/dev/null; then
        fail "runtime emitted a GL/X11 error"
    fi
}

run_soft_window window-gtk "$OUTDIR/window-gtk" \
    linux-gtk3-opengl+soft soft-cpu-gl-upload-full-frame \
    520 320 166400 \
    -u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=soft \
    NAXUI_GL_DEBUG=1 "$WINDOW_BIN"
run_soft_window window-cairo "$OUTDIR/window-cairo" \
    linux-x11-cairo+soft soft-cpu-cairo-copy-full-frame \
    460 300 138000 \
    -u GDK_SCALE NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo \
    NAXUI_GL_DEBUG=1 "$WINDOW_BIN"

echo "soft-window-linux-smoke PASS"
