#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${NAXUI_SMOKE_BIN:-$ROOT/build-linux/state-parity-probe}"
OUTDIR="${NAXUI_SMOKE_OUTDIR:-$ROOT/build-linux/smoke/state-parity}"
TOOLS="${NAXUI_SMOKE_TOOLS:-$ROOT/build-linux/smoke-tools}"
TITLE="${NAXUI_SMOKE_TITLE:-NaxUI State Parity Probe}"
CC="${CC:-gcc}"
APP_PID=""
WID=""

fail() {
    echo "FAIL: $*" >&2
    if [[ -f "$OUTDIR/app.out" ]]; then cat "$OUTDIR/app.out" >&2; fi
    if [[ -f "$OUTDIR/app.err" ]]; then cat "$OUTDIR/app.err" >&2; fi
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
    echo "error: state parity probe not found at $BIN" >&2
    echo "       build examples/state_parity_probe/state_parity_probe.n first" >&2
    exit 2
fi
for tool in xvfb-run xdotool; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: $tool is required for the state-parity smoke" >&2
        exit 2
    fi
done

mkdir -p "$OUTDIR" "$TOOLS"
: >"$OUTDIR/assertions.log"

if [[ -z "${DISPLAY:-}" ]]; then
    exec xvfb-run -a -s "-screen 0 800x600x24" "$0" "$@"
fi

CAPTURE="$TOOLS/x11_capture"
REGION="$TOOLS/png_region_probe"
if ! "$CC" -O2 -Wall -Wextra -o "$CAPTURE" \
        "$ROOT/tests/smoke/x11_capture.c" -lX11 -lpng; then
    echo "error: could not build x11_capture" >&2
    exit 2
fi
if ! "$CC" -O2 -Wall -Wextra -o "$REGION" \
        "$ROOT/tests/smoke/png_region_probe.c" -lpng; then
    echo "error: could not build png_region_probe" >&2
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

wait_for_ready() {
    local deadline=$((SECONDS + 30))
    while (( SECONDS < deadline )); do
        if grep -Fq '[state-parity-probe] ready' "$OUTDIR/app.out" 2>/dev/null; then
            return 0
        fi
        sleep 0.1
    done
    return 1
}

token() {
    sed -n "s/^\[state-parity-probe\] $1=//p" "$OUTDIR/app.out" | tail -1
}

capture() {
    "$CAPTURE" "0x$(printf '%x' "$WID")" "$OUTDIR/$1"
}

sample_rgb() {
    local coordinate="$1"
    "$CAPTURE" --sample "0x$(printf '%x' "$WID")" "$coordinate" |
        sed -n 's/.*rgb=#//p'
}

region() {
    local label="$1"
    local rect="$2"
    local hex="$3"
    local tolerance="$4"
    local min_pixels="$5"
    local max_pixels="${6:--}"
    local out
    out="$("$REGION" "$OUTDIR/current.png" "$rect" "$hex" "$tolerance" \
        "$min_pixels" "$max_pixels")" || fail "$label ($out)"
    printf '%s: %s\n' "$label" "$out" | tee -a "$OUTDIR/assertions.log"
    pass "$label"
}

region_translucent() {
    local label="$1"
    local rect="$2"
    local hex="$3"
    local tolerance="$4"
    local min_pixels="$5"
    local alpha="$6"
    local over="$7"
    local out
    out="$("$REGION" "$OUTDIR/current.png" "$rect" "$hex" "$tolerance" \
        "$min_pixels" - "$alpha" "$over")" || fail "$label ($out)"
    printf '%s: %s\n' "$label" "$out" | tee -a "$OUTDIR/assertions.log"
    pass "$label"
}

"$BIN" >"$OUTDIR/app.out" 2>"$OUTDIR/app.err" &
APP_PID=$!
wait_for_window || fail "state parity probe window did not appear"
wait_for_ready || fail "state parity probe did not report ready"
xdotool windowfocus --sync "$WID" 2>/dev/null || true
sleep 0.5

ACCENT="$(token accent)"
TRACK="$(token track)"
TEXT_DISABLED="$(token text_disabled)"
LINE="$(token line)"
LINE_ALPHA="$(token line_alpha)"
ROOT_BG="$(token root_bg)"
BUTTON_BG="$(token button_bg)"
for pair in "accent:$ACCENT" "track:$TRACK" "text_disabled:$TEXT_DISABLED" \
            "line:$LINE" "line_alpha:$LINE_ALPHA" "root_bg:$ROOT_BG" \
            "button_bg:$BUTTON_BG"; do
    name="${pair%%:*}"
    value="${pair#*:}"
    [[ -n "$value" ]] || fail "missing probe token $name"
done

capture idle.png
cp "$OUTDIR/idle.png" "$OUTDIR/current.png"

# Disabled checked checkbox: the Astryx disabled surface replaces the accent
# fill, and the label uses the disabled text token.
region "disabled checkbox fill uses track token" 52,52,20,20 "$TRACK" 0 250
region "disabled checkbox label uses disabled text token" 76,48,160,28 \
    "$TEXT_DISABLED" 2 100

# Disabled input value and disabled icon stroke use the same label token.
region "disabled input value uses disabled text token" 56,134,220,30 \
    "$TEXT_DISABLED" 2 20
region "disabled icon stroke uses disabled text token" 324,128,32,32 \
    "$TEXT_DISABLED" 2 30

# Rating: filled stars use the disabled text token; the empty star keeps the
# translucent line token so it stays visibly dimmer than the filled stars.
region "disabled filled star 1 uses disabled text token" 48,88,26,28 \
    "$TEXT_DISABLED" 2 60
region "disabled filled star 2 uses disabled text token" 74,88,26,28 \
    "$TEXT_DISABLED" 2 60
region_translucent "disabled empty star keeps line token" 100,88,26,28 \
    "$LINE" 4 3 "$LINE_ALPHA" "$ROOT_BG"

# Focus ring: pointer interaction must not paint it, keyboard focus must.
region "focus ring absent before keyboard focus" 42,198,10,56 "$ACCENT" 1 0 0
xdotool key Tab
sleep 0.6
capture focused.png
cp "$OUTDIR/focused.png" "$OUTDIR/current.png"
region "focus ring painted after Tab" 42,198,10,56 "$ACCENT" 1 20

xdotool mousemove --window "$WID" 150 226
xdotool click 1
sleep 0.6
capture pointer-focus.png
cp "$OUTDIR/pointer-focus.png" "$OUTDIR/current.png"
region "pointer press clears focus ring" 42,198,10,56 "$ACCENT" 1 0 0
grep -Fq '[state-parity-probe] click=1' "$OUTDIR/app.out" ||
    fail "focus button click callback did not fire"
pass "focus button click callback fired once"

# Disabled controls ignore hover: the solid button fill must not change.
DISABLED_POINT="60,282"
BEFORE="$(sample_rgb "$DISABLED_POINT")"
xdotool mousemove --window "$WID" 150 296
sleep 0.5
AFTER="$(sample_rgb "$DISABLED_POINT")"
if [[ "$BEFORE" != "$AFTER" ]]; then
    fail "disabled button hovered: #$BEFORE -> #$AFTER"
fi
if [[ "$BEFORE" != "${BUTTON_BG#\#}" ]]; then
    fail "disabled button fill expected #$BUTTON_BG, got #$BEFORE"
fi
pass "disabled button ignores hover and keeps its fill"
capture disabled-hover.png

# Tab after a pointer press proves the ring is keyboard-owned, not one-shot.
xdotool key Tab
sleep 0.6
capture tab-after-pointer.png
cp "$OUTDIR/tab-after-pointer.png" "$OUTDIR/current.png"
region "Tab restores the ring after a pointer press" 42,198,10,56 "$ACCENT" 1 20

if grep -Eq "GL shader setup failed|glCreateShader failed|BadWindow|Segmentation fault" \
        "$OUTDIR/app.err"; then
    fail "state parity probe emitted a runtime error"
fi
pass "no GL/X11 runtime errors"

printf 'state-parity-linux-smoke PASS\n'
printf 'artifacts=%s\n' "$OUTDIR"
