#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${NAXUI_SMOKE_BIN:-$ROOT/build-linux/interactive-probe}"
OUTDIR="${NAXUI_SMOKE_OUTDIR:-$ROOT/build-linux/smoke/interactive-state}"
TITLE="${NAXUI_SMOKE_TITLE:-NaxUI Interactive Probe}"
CC="${CC:-gcc}"
APP_PID=""
WID=""

fail() {
    echo "FAIL: $*"
    exit 1
}

pass() {
    echo "PASS: $*"
}

cleanup() {
    if [[ -n "$APP_PID" ]] && kill -0 "$APP_PID" 2>/dev/null; then
        kill "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

if [[ ! -x "$BIN" ]]; then
    echo "error: interactive probe not found at $BIN" >&2
    echo "       build examples/interactive_probe/interactive_probe.n first" >&2
    exit 2
fi
if ! command -v xvfb-run >/dev/null 2>&1; then
    echo "error: xvfb-run is required for the interactive-state smoke" >&2
    exit 2
fi
if ! command -v xdotool >/dev/null 2>&1; then
    echo "error: xdotool is required for the interactive-state smoke" >&2
    exit 2
fi

mkdir -p "$OUTDIR"

if [[ -z "${DISPLAY:-}" ]]; then
    exec xvfb-run -a -s "-screen 0 800x600x24" "$0" "$@"
fi

CAPTURE="$OUTDIR/x11_capture"
if ! "$CC" -O2 -Wall -Wextra -o "$CAPTURE" \
        "$ROOT/tests/smoke/x11_capture.c" -lX11 -lpng; then
    echo "error: could not build x11_capture" >&2
    exit 2
fi

wait_for_window() {
    local deadline=$((SECONDS + 30))
    while (( SECONDS < deadline )); do
        WID="$(xdotool search --onlyvisible --name "$TITLE" 2>/dev/null | tail -1 || true)"
        if [[ -n "$WID" ]]; then
            return 0
        fi
        if ! kill -0 "$APP_PID" 2>/dev/null; then
            return 1
        fi
        sleep 0.1
    done
    return 1
}

sample_rgb() {
    local coordinate="$1"
    local hex
    hex="0x$(printf '%x' "$WID")"
    "$CAPTURE" --sample "$hex" "$coordinate" | sed -n 's/.*rgb=#//p'
}

wait_for_rgb() {
    local coordinate="$1"
    local label="$2"
    local deadline=$((SECONDS + 5))
    while (( SECONDS < deadline )); do
        if [[ -n "$(sample_rgb "$coordinate")" ]]; then
            return 0
        fi
        sleep 0.1
    done
    fail "no sample at $coordinate for $label"
}

wait_for_change() {
    local coordinate="$1"
    local baseline="$2"
    local label="$3"
    local deadline=$((SECONDS + 5))
    local current=""
    while (( SECONDS < deadline )); do
        current="$(sample_rgb "$coordinate")"
        if [[ -n "$current" ]] && [[ "$current" != "$baseline" ]]; then
            printf '%s\n' "$current"
            return 0
        fi
        sleep 0.1
    done
    fail "$label never changed from #$baseline at $coordinate"
}

channel() {
    printf '%d' "$((16#${1:$2:2}))"
}

assert_darker() {
    local before="$1"
    local after="$2"
    local label="$3"
    local channel_name
    local delta
    for channel_name in r g b; do
        case "$channel_name" in
            r) delta=$(( $(channel "$after" 0) - $(channel "$before" 0) )) ;;
            g) delta=$(( $(channel "$after" 2) - $(channel "$before" 2) )) ;;
            b) delta=$(( $(channel "$after" 4) - $(channel "$before" 4) )) ;;
        esac
        if (( delta < 4 )); then
            fail "$label: expected a visible $channel_name lift, got #$before -> #$after"
        fi
    done
    pass "$label visible: #$before -> #$after"
}

assert_equal() {
    local before="$1"
    local after="$2"
    local label="$3"
    if [[ "$before" != "$after" ]]; then
        fail "$label: expected #$before, got #$after"
    fi
    pass "$label stable at #$after"
}

"$BIN" >"$OUTDIR/app.out" 2>"$OUTDIR/app.err" &
APP_PID=$!
wait_for_window || {
    cat "$OUTDIR/app.out" >&2 || true
    cat "$OUTDIR/app.err" >&2 || true
    fail "interactive probe window did not appear"
}
xdotool windowfocus --sync "$WID" 2>/dev/null || true
sleep 0.5

# The two fixture buttons sit at y=82 and y=154 inside the 360x240 window
# (native's 24px viewport inset is included). These samples are inside the
# fills and outside the centered labels.
TONE_POINT="100,95"
DISABLED_POINT="100,170"

HEX="0x$(printf '%x' "$WID")"
"$CAPTURE" "$HEX" "$OUTDIR/idle.png" >/dev/null
wait_for_rgb "$TONE_POINT" "idle tone"
wait_for_rgb "$DISABLED_POINT" "idle disabled"
IDLE="$(sample_rgb "$TONE_POINT")"
DISABLED_IDLE="$(sample_rgb "$DISABLED_POINT")"

xdotool mousemove --window "$WID" 100 95
HOVER="$(wait_for_change "$TONE_POINT" "$IDLE" "hover")"
"$CAPTURE" "$HEX" "$OUTDIR/hover.png" >/dev/null
assert_darker "$IDLE" "$HOVER" "hover wash"

xdotool mousedown 1
PRESSED="$(wait_for_change "$TONE_POINT" "$HOVER" "pressed")"
"$CAPTURE" "$HEX" "$OUTDIR/pressed.png" >/dev/null
assert_darker "$HOVER" "$PRESSED" "pressed wash"

xdotool mouseup 1
RELEASED="$(wait_for_change "$TONE_POINT" "$PRESSED" "released")"
"$CAPTURE" "$HEX" "$OUTDIR/released.png" >/dev/null
assert_equal "$HOVER" "$RELEASED" "released hover"

xdotool mousemove --window "$WID" 10 10
REST="$(wait_for_change "$TONE_POINT" "$RELEASED" "rest")"
assert_equal "$IDLE" "$REST" "rest state"

xdotool mousemove --window "$WID" 100 170
sleep 0.5
DISABLED_HOVER="$(sample_rgb "$DISABLED_POINT")"
assert_equal "$DISABLED_IDLE" "$DISABLED_HOVER" "disabled ignores hover"
"$CAPTURE" "$HEX" "$OUTDIR/disabled-hover.png" >/dev/null

xdotool mousemove --window "$WID" 100 95
xdotool click 1
sleep 0.5
grep -Fq '[interactive-probe] click=1' "$OUTDIR/app.out" ||
    fail "tone button click callback did not fire"
pass "tone button click callback fired once"

xdotool key --window "$WID" Escape 2>/dev/null || true
sleep 0.3
if kill -0 "$APP_PID" 2>/dev/null; then
    kill "$APP_PID" 2>/dev/null || true
fi
wait "$APP_PID" 2>/dev/null || true
APP_PID=""

if grep -Eq "GL shader setup failed|glCreateShader failed|BadWindow|Segmentation fault" \
        "$OUTDIR/app.err"; then
    cat "$OUTDIR/app.err" >&2
    fail "interactive probe emitted a runtime error"
fi

printf 'interactive-state-linux-smoke PASS\n'
printf 'artifacts=%s\n' "$OUTDIR"
