#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/scripts/lib.sh"
SNAPSHOT_BIN="${NAXUI_SMOKE_SNAPSHOT_BIN:-$ROOT/build-linux/soft-snapshot-probe}"
TEXT_SNAPSHOT_BIN="${NAXUI_SMOKE_TEXT_SNAPSHOT_BIN:-$ROOT/build-linux/soft-text-snapshot-probe}"
GATE_BIN="${NAXUI_SMOKE_GATE_BIN:-$ROOT/build-linux/soft-window-gate-probe}"
WINDOW_BIN="${NAXUI_SMOKE_BIN:-$ROOT/build-linux/window-state-probe}"
DAMAGE_BIN="${NAXUI_SMOKE_DAMAGE_BIN:-$ROOT/build-linux/soft-damage-probe}"
ASSET_BIN="${NAXUI_SMOKE_ASSET_BIN:-$ROOT/build-linux/soft-asset-probe}"
SVG_BIN="${NAXUI_SMOKE_SVG_BIN:-$ROOT/build-linux/soft-svg-probe}"
OUTDIR="${NAXUI_SMOKE_OUTDIR:-$ROOT/build-linux/smoke/soft-runtime}"
TITLE_GATE="NaxUI Soft Window Gate Probe"
TITLE_WINDOW="NaxUI Window State Probe"
TITLE_DAMAGE="NaxUI Soft Damage Probe"
TITLE_ASSET="NaxUI Soft Asset Probe"
TITLE_SVG="NaxUI Soft SVG Probe"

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
gcc -std=c11 -O2 $(pkg-config --cflags libpng) \
    "$ROOT/tests/smoke/png_solid_write.c" $(pkg-config --libs libpng) \
    -o "$HELPERS/png_solid_write"
X11_CTL="$HELPERS/x11_ctl"
X11_CAPTURE="$HELPERS/x11_capture"
PNG_COMPARE="$HELPERS/png_rgb_compare"
PNG_WRITE="$HELPERS/png_solid_write"

FC_CONF_DIR="$(pkg-config --variable=confdir fontconfig 2>/dev/null || true)"
if [[ -z "$FC_CONF_DIR" || ! -f "$FC_CONF_DIR/fonts.conf" ]]; then
    FC_CONF_DIR="/etc/fonts"
fi
if [[ ! -f "$FC_CONF_DIR/fonts.conf" ]]; then
    echo "error: fontconfig fonts.conf was not found" >&2
    exit 2
fi
FONTCONFIG_GRAY="$(cd "$OUTDIR" && pwd)/fontconfig-gray.conf"
cat >"$FONTCONFIG_GRAY" <<EOF
<fontconfig>
  <include ignore_missing="yes">$FC_CONF_DIR/fonts.conf</include>
  <match target="font">
    <edit name="antialias" mode="assign"><bool>true</bool></edit>
    <edit name="rgba" mode="assign"><const>none</const></edit>
    <edit name="hinting" mode="assign"><bool>true</bool></edit>
    <edit name="hintstyle" mode="assign"><const>hintslight</const></edit>
  </match>
</fontconfig>
EOF

ensure_probe() {
    local bin="$1"
    local source="$2"
    if ! naxui_target_fresh "$bin" "$source" "$ROOT/native/lib/libnaxui_native.a"; then
        NAXUI_BUILD_SUPPORT_BINARIES=0 "$ROOT/scripts/build-native.sh" \
            "$source" "$bin"
    fi
}
ensure_probe "$SNAPSHOT_BIN" "$ROOT/tests/soft_snapshot_probe/soft_snapshot_probe.n"
ensure_probe "$TEXT_SNAPSHOT_BIN" \
    "$ROOT/tests/soft_text_snapshot_probe/soft_text_snapshot_probe.n"
ensure_probe "$GATE_BIN" "$ROOT/tests/soft_window_gate_probe/soft_window_gate_probe.n"
ensure_probe "$WINDOW_BIN" "$ROOT/examples/window_state_probe/window_state_probe.n"
ensure_probe "$DAMAGE_BIN" "$ROOT/tests/soft_damage_probe/soft_damage_probe.n"
ensure_probe "$ASSET_BIN" "$ROOT/tests/soft_asset_probe/soft_asset_probe.n"
ensure_probe "$SVG_BIN" "$ROOT/tests/soft_svg_probe/soft_svg_probe.n"

PROBE_PID=""
WM_PID=""
CURRENT_OUT=""
CURRENT_ERR=""
CURRENT_LABEL="soft-runtime"
WAIT_REPORT_LINE=""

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

coverage_png() {
    local label="$1"
    local png="$2"
    local dimensions="$3"
    local minimum_ink="$4"
    local minimum_partial="$5"
    CURRENT_LABEL="$label"
    CURRENT_OUT="$OUTDIR/coverage.log"
    CURRENT_ERR="$OUTDIR/coverage.err"
    local line=""
    if ! line="$("$PNG_COMPARE" --coverage "$png")" 2>"$CURRENT_ERR"; then
        fail "PNG coverage inspection failed"
    fi
    printf '%s\n' "$line" >"$CURRENT_OUT"
    expect_field "$line" dimensions "$dimensions" "$label"
    expect_number_at_least "$line" ink "$minimum_ink" "$label"
    expect_number_at_least "$line" partial "$minimum_partial" "$label"
    printf 'soft-runtime %s %s\n' "$label" "$line"
}

compare_png_different() {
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
    local status=0
    if line="$("$PNG_COMPARE" "$left" "$right")" 2>"$CURRENT_ERR"; then
        status=0
    else
        status=$?
    fi
    printf '%s\n' "$line" >"$CURRENT_OUT"
    if [[ "$status" -ne 1 ]]; then
        fail "expected RGB pixel differences, comparator exit=$status"
    fi
    expect_field "$line" dimensions "$dimensions" "$label"
    expect_field "$line" rect "$rect" "$label"
    expect_field "$line" compared "$compared" "$label"
    local mismatched=""
    if ! mismatched="$(field_value "$line" mismatched)"; then
        fail "$label: field mismatched is missing in: $line"
    fi
    if [[ ! "$mismatched" =~ ^[0-9]+$ ]]; then
        fail "$label: mismatched='$mismatched' is not a non-negative integer"
    fi
    if (( mismatched <= 0 )); then
        fail "$label: images unexpectedly match RGB pixels: $line"
    fi
    printf 'soft-runtime %s %s\n' "$label" "$line"
}

compare_png_outside() {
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
    if ! line="$("$PNG_COMPARE" --outside "$left" "$right" "$rect")" \
            2>"$CURRENT_ERR"; then
        fail "RGB pixel comparison outside damage failed"
    fi
    printf '%s\n' "$line" >"$CURRENT_OUT"
    expect_field "$line" dimensions "$dimensions" "$label"
    expect_field "$line" excluded "$rect" "$label"
    expect_field "$line" compared "$compared" "$label"
    expect_field "$line" mismatched 0 "$label"
    printf 'soft-runtime %s %s\n' "$label" "$line"
}

expect_number_at_least() {
    local line="$1"
    local key="$2"
    local minimum="$3"
    local label="$4"
    local actual=""
    if ! actual="$(field_value "$line" "$key")"; then
        fail "$label: field $key is missing in: $line"
    fi
    if [[ ! "$actual" =~ ^-?[0-9]+$ ]]; then
        fail "$label: $key='$actual' is not an integer in: $line"
    fi
    if (( actual < minimum )); then
        fail "$label: $key='$actual', expected at least '$minimum' in: $line"
    fi
}

expect_number_between() {
    local line="$1"
    local key="$2"
    local minimum="$3"
    local maximum="$4"
    local label="$5"
    local actual=""
    if ! actual="$(field_value "$line" "$key")"; then
        fail "$label: field $key is missing in: $line"
    fi
    if [[ ! "$actual" =~ ^-?[0-9]+$ ]]; then
        fail "$label: $key='$actual' is not an integer in: $line"
    fi
    if (( actual < minimum || actual > maximum )); then
        fail "$label: $key='$actual', expected between '$minimum' and '$maximum' in: $line"
    fi
}

expect_area_or_skip() {
    local line="$1"
    local minimum="$2"
    local maximum="$3"
    local expected_rects="$4"
    local label="$5"
    local area rects skipped
    if ! area="$(field_value "$line" last_area)" ||
       ! rects="$(field_value "$line" last_rects)" ||
       ! skipped="$(field_value "$line" skipped_frames)"; then
        fail "$label: frame bounds fields are missing in: $line"
    fi
    if [[ ! "$area" =~ ^-?[0-9]+$ ||
          ! "$rects" =~ ^-?[0-9]+$ ||
          ! "$skipped" =~ ^-?[0-9]+$ ]]; then
        fail "$label: frame bounds fields are not integers in: $line"
    fi
    if [[ "$rects" == "$expected_rects" ]] &&
       (( area >= minimum && area <= maximum )); then
        return 0
    fi
    if [[ "$rects" == "0" ]] && [[ "$area" == "0" ]] &&
       (( skipped >= 1 )); then
        return 0
    fi
    fail "$label: last_area='$area', last_rects='$rects', skipped_frames='$skipped'; expected rects '$expected_rects' and area '$minimum..$maximum' (or a skipped frame after a valid paint): $line"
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

wait_damage_report() {
    local stage="$1"
    local out="$2"
    local deadline=$((SECONDS + 25))
    local needle="[soft-damage-probe] stage=$stage "
    while (( SECONDS < deadline )); do
        local line=""
        line="$(grep -F "$needle" "$out" | tail -1 || true)"
        if [[ -n "$line" ]]; then
            WAIT_REPORT_LINE="$line"
            return 0
        fi
        if ! kill -0 "$PROBE_PID" 2>/dev/null; then
            fail "probe exited before soft-damage-probe report: $stage"
        fi
        sleep 0.1
    done
    fail "missing soft-damage-probe report: $stage"
}

expect_damage_base() {
    local line="$1"
    local backend="$2"
    local capability="$3"
    local reason="$4"
    local label="$5"
    expect_field "$line" render soft-cpu "$label"
    expect_field "$line" reason "$reason" "$label"
    expect_field "$line" active 1 "$label"
    expect_field "$line" ready 1 "$label"
    expect_field "$line" verified 1 "$label"
    expect_field "$line" backend "$backend" "$label"
    expect_field "$line" present soft-cpu "$label"
    expect_field "$line" capability "$capability" "$label"
    expect_field "$line" upload_failures 0 "$label"
}

wait_asset_report() {
    local stage="$1"
    local out="$2"
    local deadline=$((SECONDS + 25))
    local needle="[soft-asset-probe] mode=window stage=$stage "
    while (( SECONDS < deadline )); do
        local line=""
        line="$(grep -F "$needle" "$out" | tail -1 || true)"
        if [[ -n "$line" ]]; then
            WAIT_REPORT_LINE="$line"
            return 0
        fi
        if ! kill -0 "$PROBE_PID" 2>/dev/null; then
            fail "probe exited before soft-asset-probe report: $stage"
        fi
        sleep 0.1
    done
    fail "missing soft-asset-probe report: $stage"
}

wait_svg_report() {
    local stage="$1"
    local out="$2"
    local deadline=$((SECONDS + 25))
    local needle="[soft-svg-probe] mode=window stage=$stage "
    while (( SECONDS < deadline )); do
        local line=""
        line="$(grep -F "$needle" "$out" | tail -1 || true)"
        if [[ -n "$line" ]]; then
            WAIT_REPORT_LINE="$line"
            return 0
        fi
        if ! kill -0 "$PROBE_PID" 2>/dev/null; then
            fail "probe exited before soft-svg-probe report: $stage"
        fi
        sleep 0.1
    done
    fail "missing soft-svg-probe report: $stage"
}

mkdir -p "$OUTDIR/snapshot" "$OUTDIR/snapshot-text" "$OUTDIR/fail-closed" \
    "$OUTDIR/gate-gtk" "$OUTDIR/gate-cairo" \
    "$OUTDIR/window-gtk" "$OUTDIR/window-cairo" \
    "$OUTDIR/damage-gtk" "$OUTDIR/damage-cairo" \
    "$OUTDIR/asset-gtk" "$OUTDIR/asset-cairo" \
    "$OUTDIR/svg-gtk" "$OUTDIR/svg-cairo"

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
expect_field "$soft_after" partial_transfer_frames 0 snapshot-soft-after
expect_field "$soft_after" partial_present_frames 0 snapshot-soft-after

compare_png "snapshot-reference-parity" \
    "$OUTDIR/snapshot/reference.png" "$OUTDIR/snapshot/soft.png" \
    200x144 0,0,200,144 28800
compare_png "snapshot-auto-parity" \
    "$OUTDIR/snapshot/auto.png" "$OUTDIR/snapshot/soft.png" \
    200x144 0,0,200,144 28800

run_success "text-snapshot-auto" \
    "$OUTDIR/snapshot-text/auto.out" "$OUTDIR/snapshot-text/auto.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE FONTCONFIG_FILE="$FONTCONFIG_GRAY" \
    NAXUI_RENDER_BACKEND=auto \
    "$TEXT_SNAPSHOT_BIN" --snapshot "$OUTDIR/snapshot-text/auto.png"
run_success "text-snapshot-reference" \
    "$OUTDIR/snapshot-text/reference.out" "$OUTDIR/snapshot-text/reference.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE FONTCONFIG_FILE="$FONTCONFIG_GRAY" \
    NAXUI_RENDER_BACKEND=reference \
    "$TEXT_SNAPSHOT_BIN" --snapshot "$OUTDIR/snapshot-text/reference.png"
run_success "text-snapshot-soft" \
    "$OUTDIR/snapshot-text/soft.out" "$OUTDIR/snapshot-text/soft.err" \
    env -u NAXUI_NATIVE -u GDK_SCALE FONTCONFIG_FILE="$FONTCONFIG_GRAY" \
    NAXUI_RENDER_BACKEND=soft \
    "$TEXT_SNAPSHOT_BIN" --snapshot "$OUTDIR/snapshot-text/soft.png"

text_auto_before="$(grep -F 'stage=before ' "$OUTDIR/snapshot-text/auto.out" | tail -1 || true)"
text_auto_after="$(grep -F 'stage=after ' "$OUTDIR/snapshot-text/auto.out" | tail -1 || true)"
text_reference_before="$(grep -F 'stage=before ' "$OUTDIR/snapshot-text/reference.out" | tail -1 || true)"
text_reference_after="$(grep -F 'stage=after ' "$OUTDIR/snapshot-text/reference.out" | tail -1 || true)"
text_soft_before="$(grep -F 'stage=before ' "$OUTDIR/snapshot-text/soft.out" | tail -1 || true)"
text_soft_after="$(grep -F 'stage=after ' "$OUTDIR/snapshot-text/soft.out" | tail -1 || true)"
for line in "$text_auto_before" "$text_auto_after" \
            "$text_reference_before" "$text_reference_after" \
            "$text_soft_before" "$text_soft_after"; do
    if [[ -z "$line" ]]; then
        CURRENT_LABEL="text-snapshot-report"
        CURRENT_OUT="$OUTDIR/snapshot-text/soft.out"
        fail "text snapshot probe omitted a stage report"
    fi
done

expect_field "$text_auto_before" render reference text-auto-before
expect_field "$text_auto_before" reason auto-default text-auto-before
expect_field "$text_auto_before" active 0 text-auto-before
expect_field "$text_auto_after" render reference text-auto-after
expect_field "$text_auto_after" reason auto-default text-auto-after
expect_field "$text_auto_after" active 0 text-auto-after
expect_field "$text_reference_before" render reference text-reference-before
expect_field "$text_reference_before" reason reference-explicit text-reference-before
expect_field "$text_reference_before" active 0 text-reference-before
expect_field "$text_reference_after" render reference text-reference-after
expect_field "$text_reference_after" reason reference-explicit text-reference-after
expect_field "$text_reference_after" active 0 text-reference-after
expect_field "$text_soft_before" render fail-closed text-soft-before
expect_field "$text_soft_before" reason soft-cpu-unavailable text-soft-before
expect_field "$text_soft_before" active 0 text-soft-before
expect_field "$text_soft_after" render soft-cpu text-soft-after
expect_field "$text_soft_after" reason soft-cpu-png text-soft-after
expect_field "$text_soft_after" active 1 text-soft-after
expect_field "$text_soft_after" frames 1 text-soft-after
expect_field "$text_soft_after" full_frames 1 text-soft-after
expect_field "$text_soft_after" damaged_frames 0 text-soft-after
expect_field "$text_soft_after" skipped_frames 0 text-soft-after
expect_field "$text_soft_after" last_area 64800 text-soft-after
expect_field "$text_soft_after" last_rects 0 text-soft-after
expect_field "$text_soft_after" upload_failures 0 text-soft-after
expect_field "$text_soft_after" partial_transfer_frames 0 text-soft-after
expect_field "$text_soft_after" partial_present_frames 0 text-soft-after

compare_png "text-snapshot-reference-parity" \
    "$OUTDIR/snapshot-text/reference.png" \
    "$OUTDIR/snapshot-text/soft.png" \
    360x180 0,0,360,180 64800
compare_png "text-snapshot-auto-parity" \
    "$OUTDIR/snapshot-text/auto.png" \
    "$OUTDIR/snapshot-text/soft.png" \
    360x180 0,0,360,180 64800
coverage_png "text-snapshot-auto-coverage" \
    "$OUTDIR/snapshot-text/auto.png" 360x180 1000 1000
coverage_png "text-snapshot-reference-coverage" \
    "$OUTDIR/snapshot-text/reference.png" 360x180 1000 1000
coverage_png "text-snapshot-soft-coverage" \
    "$OUTDIR/snapshot-text/soft.png" 360x180 1000 1000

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

run_damage_probe() {
    local label="$1"
    local dir="$2"
    local backend="$3"
    local capability="$4"
    local partial_reason="$5"
    local full_reason="$6"
    shift 6
    local probe_out="$dir/probe.out"
    local probe_err="$dir/probe.err"
    local marker_dir="$dir/markers"
    mkdir -p "$marker_dir"
    local marker=""
    for marker in marker-1 marker-2 marker-3 marker-4 marker-5; do
        if [[ -e "$marker_dir/$marker" ]]; then
            unlink "$marker_dir/$marker"
        fi
    done

    CURRENT_LABEL="$label"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"
    env -u NAXUI_NATIVE -u GDK_SCALE \
        NAXUI_SOFT_DAMAGE_MARKERS="$marker_dir" "$@" \
        >"$probe_out" 2>"$probe_err" &
    PROBE_PID=$!
    local window=""
    window="$(wait_for_window "$TITLE_DAMAGE")" || \
        fail "damage window did not appear"
    local hex_window=""
    hex_window="$(printf '0x%x\n' "$window")"

    local first_present=0
    local second_present=0
    local third_present=0
    local fourth_present=0
    if [[ "$capability" == "2" ]]; then
        first_present=1
        second_present=2
        third_present=3
        fourth_present=4
    fi

    wait_damage_report after-initial "$probe_out"
    local line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$full_reason" \
        "$label-initial"
    expect_number_at_least "$line" frames 1 "$label-initial"
    expect_number_at_least "$line" full_frames 1 "$label-initial"
    expect_field "$line" damaged_frames 0 "$label-initial"
    expect_number_at_least "$line" skipped_frames 0 "$label-initial"
    expect_area_or_skip "$line" 72800 72800 0 "$label-initial"
    expect_field "$line" partial_transfer_frames 0 "$label-initial"
    expect_field "$line" partial_present_frames 0 "$label-initial"
    capture_window "$label-initial" "$hex_window" \
        "$dir/initial.png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    : >"$marker_dir/marker-1"
    wait_damage_report damage-update "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$partial_reason" \
        "$label-update"
    expect_number_at_least "$line" frames 2 "$label-update"
    expect_field "$line" damaged_frames 1 "$label-update"
    expect_number_at_least "$line" skipped_frames 0 "$label-update"
    expect_area_or_skip "$line" 1 36399 1 "$label-update"
    expect_field "$line" partial_transfer_frames 1 "$label-update"
    expect_field "$line" partial_present_frames "$first_present" \
        "$label-update"
    capture_window "$label-update" "$hex_window" \
        "$dir/update.png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    : >"$marker_dir/marker-2"
    wait_damage_report damage-binding "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$partial_reason" \
        "$label-binding"
    expect_number_at_least "$line" frames 3 "$label-binding"
    expect_field "$line" damaged_frames 2 "$label-binding"
    expect_number_at_least "$line" skipped_frames 0 "$label-binding"
    expect_area_or_skip "$line" 1 36399 1 "$label-binding"
    expect_field "$line" partial_transfer_frames 2 "$label-binding"
    expect_field "$line" partial_present_frames "$second_present" \
        "$label-binding"
    capture_window "$label-binding" "$hex_window" \
        "$dir/binding.png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    : >"$marker_dir/marker-3"
    wait_damage_report damage-text "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$partial_reason" \
        "$label-text"
    expect_number_at_least "$line" frames 4 "$label-text"
    expect_field "$line" damaged_frames 3 "$label-text"
    expect_number_at_least "$line" skipped_frames 0 "$label-text"
    expect_area_or_skip "$line" 1 36399 1 "$label-text"
    expect_field "$line" partial_transfer_frames 3 "$label-text"
    expect_field "$line" partial_present_frames "$third_present" \
        "$label-text"
    capture_window "$label-text" "$hex_window" \
        "$dir/text.png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    : >"$marker_dir/marker-4"
    wait_damage_report damage-fg "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$partial_reason" \
        "$label-fg"
    expect_number_at_least "$line" frames 5 "$label-fg"
    expect_field "$line" damaged_frames 4 "$label-fg"
    expect_number_at_least "$line" skipped_frames 0 "$label-fg"
    expect_area_or_skip "$line" 1 36399 1 "$label-fg"
    expect_field "$line" partial_transfer_frames 4 "$label-fg"
    expect_field "$line" partial_present_frames "$fourth_present" \
        "$label-fg"
    capture_window "$label-fg" "$hex_window" \
        "$dir/fg.png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" cycle "$hex_window" || fail "unmap/map cycle failed"
    sleep 0.6
    : >"$marker_dir/marker-5"
    wait_damage_report full-expose "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$full_reason" \
        "$label-expose"
    expect_number_at_least "$line" frames 6 "$label-expose"
    expect_number_at_least "$line" full_frames 2 "$label-expose"
    expect_field "$line" damaged_frames 4 "$label-expose"
    expect_number_at_least "$line" skipped_frames 0 "$label-expose"
    expect_area_or_skip "$line" 72800 72800 0 "$label-expose"
    expect_field "$line" partial_transfer_frames 4 "$label-expose"
    expect_field "$line" partial_present_frames "$fourth_present" \
        "$label-expose"
    capture_window "$label-expose" "$hex_window" \
        "$dir/expose.png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    compare_png_different "$label-initial-update-diff" \
        "$dir/initial.png" "$dir/update.png" \
        260x280 0,0,260,280 72800
    compare_png_different "$label-update-binding-diff" \
        "$dir/update.png" "$dir/binding.png" \
        260x280 0,0,260,280 72800
    compare_png_different "$label-binding-text-diff" \
        "$dir/binding.png" "$dir/text.png" \
        260x280 0,0,260,280 72800
    compare_png_different "$label-text-fg-diff" \
        "$dir/text.png" "$dir/fg.png" \
        260x280 0,0,260,280 72800
    compare_png_different "$label-initial-binding-diff" \
        "$dir/initial.png" "$dir/binding.png" \
        260x280 0,0,260,280 72800
    compare_png "$label-fg-expose-parity" \
        "$dir/fg.png" "$dir/expose.png" \
        260x280 0,0,260,280 72800
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" close "$hex_window" || fail "could not request damage close"
    wait_for_exit "$PROBE_PID" 10 "$label-close"
    if [[ "$WAIT_STATUS" -ne 0 ]]; then
        fail "damage probe exited $WAIT_STATUS after close"
    fi
    if grep -E "GL shader setup failed|glCreateShader failed|BadWindow|could not apply" \
            "$probe_err" >/dev/null; then
        fail "runtime emitted a GL/X11 error"
    fi
}

run_damage_probe damage-gtk "$OUTDIR/damage-gtk" \
    linux-gtk3-opengl+soft 2 \
    soft-cpu-gl-subimage-damage-present soft-cpu-gl-upload-full-frame \
    NAXUI_RENDER_BACKEND=soft NAXUI_GL_DEBUG=1 "$DAMAGE_BIN"
run_damage_probe damage-cairo "$OUTDIR/damage-cairo" \
    linux-x11-cairo+soft 2 \
    soft-cpu-cairo-copy-damage soft-cpu-cairo-copy-full-frame \
    NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo \
    NAXUI_GL_DEBUG=1 "$DAMAGE_BIN"

run_asset_probe() {
    local label="$1"
    local dir="$2"
    local backend="$3"
    local capability="$4"
    local partial_reason="$5"
    local full_reason="$6"
    shift 6
    local probe_out="$dir/probe.out"
    local probe_err="$dir/probe.err"
    local marker_dir="$dir/markers"
    local live_asset="$dir/live.png"
    local replacement_asset="$dir/replacement.png"
    local initial_png="$dir/initial.png"
    local after_png="$dir/after.png"
    local fresh_png="$dir/fresh.png"
    local fresh_out="$dir/fresh.out"
    local fresh_err="$dir/fresh.err"
    mkdir -p "$marker_dir"
    if [[ -e "$marker_dir/marker-1" ]]; then
        unlink "$marker_dir/marker-1"
    fi

    CURRENT_LABEL="$label"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"
    "$PNG_WRITE" "$live_asset" 48 48 224 60 92 || \
        fail "could not write initial image asset"

    env -u NAXUI_NATIVE -u GDK_SCALE \
        NAXUI_SOFT_ASSET_PATH="$live_asset" \
        NAXUI_SOFT_ASSET_MARKERS="$marker_dir" "$@" \
        >"$probe_out" 2>"$probe_err" &
    PROBE_PID=$!
    local window=""
    window="$(wait_for_window "$TITLE_ASSET")" || \
        fail "asset window did not appear"
    local hex_window=""
    hex_window="$(printf '0x%x\n' "$window")"

    wait_asset_report after-initial "$probe_out"
    local line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$full_reason" \
        "$label-initial"
    expect_number_at_least "$line" frames 1 "$label-initial"
    expect_number_at_least "$line" full_frames 1 "$label-initial"
    expect_field "$line" damaged_frames 0 "$label-initial"
    expect_number_at_least "$line" skipped_frames 0 "$label-initial"
    expect_area_or_skip "$line" 72800 72800 0 "$label-initial"
    expect_field "$line" partial_transfer_frames 0 "$label-initial"
    expect_field "$line" partial_present_frames 0 "$label-initial"
    local initial_full_frames=""
    if ! initial_full_frames="$(field_value "$line" full_frames)"; then
        fail "$label-initial: field full_frames is missing in: $line"
    fi
    capture_window "$label-initial" "$hex_window" \
        "$initial_png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$PNG_WRITE" "$replacement_asset" 48 48 40 132 232 || \
        fail "could not write replacement image asset"
    mv -f "$replacement_asset" "$live_asset" || \
        fail "could not atomically replace image asset"
    : >"$marker_dir/marker-1"
    wait_asset_report asset-refresh "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$partial_reason" \
        "$label-refresh"
    expect_number_at_least "$line" frames 2 "$label-refresh"
    expect_field "$line" full_frames "$initial_full_frames" "$label-refresh"
    expect_field "$line" damaged_frames 1 "$label-refresh"
    expect_number_at_least "$line" skipped_frames 0 "$label-refresh"
    expect_area_or_skip "$line" 2704 2704 1 "$label-refresh"
    expect_field "$line" partial_transfer_frames 1 "$label-refresh"
    local expected_present=0
    if [[ "$capability" == "2" ]]; then
        expected_present=1
    fi
    expect_field "$line" partial_present_frames "$expected_present" \
        "$label-refresh"
    capture_window "$label-refresh" "$hex_window" \
        "$after_png" 260 280
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    local -a snapshot_env=()
    if [[ "$backend" == "linux-x11-cairo+soft" ]]; then
        snapshot_env=(-u GDK_SCALE NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo)
    else
        snapshot_env=(-u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=soft)
    fi
    run_success "$label-snapshot-fresh" "$fresh_out" "$fresh_err" \
        env "${snapshot_env[@]}" \
        NAXUI_SOFT_ASSET_PATH="$live_asset" \
        NAXUI_SOFT_ASSET_MARKERS="$marker_dir" \
        "$ASSET_BIN" --snapshot "$fresh_png"
    local fresh_line=""
    fresh_line="$(grep -F 'mode=snapshot stage=snapshot-after ' \
        "$fresh_out" | tail -1 || true)"
    if [[ -z "$fresh_line" ]]; then
        CURRENT_LABEL="$label-snapshot-fresh"
        CURRENT_OUT="$fresh_out"
        CURRENT_ERR="$fresh_err"
        fail "asset snapshot probe omitted snapshot-after report"
    fi
    expect_field "$fresh_line" render soft-cpu "$label-snapshot"
    expect_field "$fresh_line" reason soft-cpu-png "$label-snapshot"
    expect_field "$fresh_line" active 1 "$label-snapshot"
    expect_field "$fresh_line" frames 1 "$label-snapshot"
    expect_field "$fresh_line" full_frames 1 "$label-snapshot"
    expect_field "$fresh_line" damaged_frames 0 "$label-snapshot"
    expect_field "$fresh_line" skipped_frames 0 "$label-snapshot"
    expect_field "$fresh_line" last_area 72800 "$label-snapshot"
    expect_field "$fresh_line" last_rects 0 "$label-snapshot"
    expect_field "$fresh_line" upload_failures 0 "$label-snapshot"
    expect_field "$fresh_line" partial_transfer_frames 0 "$label-snapshot"
    expect_field "$fresh_line" partial_present_frames 0 "$label-snapshot"

    compare_png_different "$label-initial-after-diff" \
        "$initial_png" "$after_png" \
        260x280 0,0,260,280 72800
    compare_png_outside "$label-initial-after-outside-parity" \
        "$initial_png" "$after_png" \
        260x280 14,14,52,52 70096
    compare_png "$label-after-fresh-parity" \
        "$after_png" "$fresh_png" \
        260x280 0,0,260,280 72800
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" close "$hex_window" || fail "could not request asset close"
    CURRENT_LABEL="$label-close"
    wait_for_exit "$PROBE_PID" 10 "$label-close"
    if [[ "$WAIT_STATUS" -ne 0 ]]; then
        fail "asset probe exited $WAIT_STATUS after close"
    fi
    if grep -E "GL shader setup failed|glCreateShader failed|BadWindow|could not apply" \
            "$probe_err" >/dev/null; then
        fail "asset runtime emitted a GL/X11 error"
    fi
}

run_asset_probe asset-gtk "$OUTDIR/asset-gtk" \
    linux-gtk3-opengl+soft 2 \
    soft-cpu-gl-subimage-damage-present soft-cpu-gl-upload-full-frame \
    NAXUI_RENDER_BACKEND=soft NAXUI_GL_DEBUG=1 "$ASSET_BIN"
run_asset_probe asset-cairo "$OUTDIR/asset-cairo" \
    linux-x11-cairo+soft 2 \
    soft-cpu-cairo-copy-damage soft-cpu-cairo-copy-full-frame \
    NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo \
    NAXUI_GL_DEBUG=1 "$ASSET_BIN"

run_svg_probe() {
    local label="$1"
    local dir="$2"
    local backend="$3"
    local capability="$4"
    local partial_reason="$5"
    local full_reason="$6"
    shift 6
    local probe_out="$dir/probe.out"
    local probe_err="$dir/probe.err"
    local marker_dir="$dir/markers"
    local live_svg="$dir/live.svg"
    local replacement_svg="$dir/replacement.svg"
    local initial_png="$dir/initial.png"
    local after_png="$dir/after.png"
    local fresh_png="$dir/fresh.png"
    local fresh_out="$dir/fresh.out"
    local fresh_err="$dir/fresh.err"
    mkdir -p "$marker_dir"
    if [[ -e "$marker_dir/marker-1" ]]; then
        unlink "$marker_dir/marker-1"
    fi

    CURRENT_LABEL="$label"
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"
    printf '%s' '<svg viewBox="0 0 40 20"><rect x="2" y="2" width="20" height="10" fill="#e03a4e"/></svg>' \
        >"$live_svg" || fail "could not write initial SVG asset"

    env -u NAXUI_NATIVE -u GDK_SCALE \
        NAXUI_SOFT_SVG_PATH="$live_svg" \
        NAXUI_SOFT_SVG_MARKERS="$marker_dir" "$@" \
        >"$probe_out" 2>"$probe_err" &
    PROBE_PID=$!
    local window=""
    window="$(wait_for_window "$TITLE_SVG")" || \
        fail "svg window did not appear"
    local hex_window=""
    hex_window="$(printf '0x%x\n' "$window")"

    wait_svg_report after-initial "$probe_out"
    local line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$full_reason" \
        "$label-initial"
    expect_number_at_least "$line" frames 1 "$label-initial"
    expect_number_at_least "$line" full_frames 1 "$label-initial"
    expect_field "$line" damaged_frames 0 "$label-initial"
    expect_number_at_least "$line" skipped_frames 0 "$label-initial"
    expect_area_or_skip "$line" 153600 153600 0 "$label-initial"
    expect_field "$line" partial_transfer_frames 0 "$label-initial"
    expect_field "$line" partial_present_frames 0 "$label-initial"
    local initial_full_frames=""
    if ! initial_full_frames="$(field_value "$line" full_frames)"; then
        fail "$label-initial: field full_frames is missing in: $line"
    fi
    capture_window "$label-initial" "$hex_window" \
        "$initial_png" 320 480
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    printf '%s' '<svg viewBox="0 0 40 20"><rect x="2" y="2" width="30" height="18" fill="#1d6fd1"/></svg>' \
        >"$replacement_svg" || \
        fail "could not write replacement SVG asset"
    mv -f "$replacement_svg" "$live_svg" || \
        fail "could not atomically replace SVG asset"
    : >"$marker_dir/marker-1"
    wait_svg_report svg-refresh "$probe_out"
    line="$WAIT_REPORT_LINE"
    expect_damage_base "$line" "$backend" "$capability" "$partial_reason" \
        "$label-refresh"
    expect_number_at_least "$line" frames 2 "$label-refresh"
    expect_field "$line" full_frames "$initial_full_frames" "$label-refresh"
    expect_field "$line" damaged_frames 1 "$label-refresh"
    expect_number_at_least "$line" skipped_frames 0 "$label-refresh"
    expect_area_or_skip "$line" 30996 30996 1 "$label-refresh"
    expect_field "$line" partial_transfer_frames 1 "$label-refresh"
    local expected_present=0
    if [[ "$capability" == "2" ]]; then
        expected_present=1
    fi
    expect_field "$line" partial_present_frames "$expected_present" \
        "$label-refresh"
    capture_window "$label-refresh" "$hex_window" \
        "$after_png" 320 480
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    local -a snapshot_env=()
    if [[ "$backend" == "linux-x11-cairo+soft" ]]; then
        snapshot_env=(-u GDK_SCALE NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo)
    else
        snapshot_env=(-u NAXUI_NATIVE -u GDK_SCALE NAXUI_RENDER_BACKEND=soft)
    fi
    run_success "$label-snapshot-fresh" "$fresh_out" "$fresh_err" \
        env "${snapshot_env[@]}" \
        NAXUI_SOFT_SVG_PATH="$live_svg" \
        NAXUI_SOFT_SVG_MARKERS="$marker_dir" \
        "$SVG_BIN" --snapshot "$fresh_png"
    local fresh_line=""
    fresh_line="$(grep -F 'mode=snapshot stage=snapshot-after ' \
        "$fresh_out" | tail -1 || true)"
    if [[ -z "$fresh_line" ]]; then
        CURRENT_LABEL="$label-snapshot-fresh"
        CURRENT_OUT="$fresh_out"
        CURRENT_ERR="$fresh_err"
        fail "svg snapshot probe omitted snapshot-after report"
    fi
    expect_field "$fresh_line" render soft-cpu "$label-snapshot"
    expect_field "$fresh_line" reason soft-cpu-png "$label-snapshot"
    expect_field "$fresh_line" active 1 "$label-snapshot"
    expect_field "$fresh_line" frames 1 "$label-snapshot"
    expect_field "$fresh_line" full_frames 1 "$label-snapshot"
    expect_field "$fresh_line" damaged_frames 0 "$label-snapshot"
    expect_field "$fresh_line" skipped_frames 0 "$label-snapshot"
    expect_field "$fresh_line" last_area 153600 "$label-snapshot"
    expect_field "$fresh_line" last_rects 0 "$label-snapshot"
    expect_field "$fresh_line" upload_failures 0 "$label-snapshot"
    expect_field "$fresh_line" partial_transfer_frames 0 "$label-snapshot"
    expect_field "$fresh_line" partial_present_frames 0 "$label-snapshot"

    compare_png_different "$label-initial-after-diff" \
        "$initial_png" "$after_png" \
        320x480 0,0,320,480 153600
    compare_png_outside "$label-initial-after-outside-parity" \
        "$initial_png" "$after_png" \
        320x480 13,13,246,126 122604
    compare_png "$label-after-fresh-parity" \
        "$after_png" "$fresh_png" \
        320x480 0,0,320,480 153600
    CURRENT_OUT="$probe_out"
    CURRENT_ERR="$probe_err"

    "$X11_CTL" close "$hex_window" || fail "could not request svg close"
    CURRENT_LABEL="$label-close"
    wait_for_exit "$PROBE_PID" 10 "$label-close"
    if [[ "$WAIT_STATUS" -ne 0 ]]; then
        fail "svg probe exited $WAIT_STATUS after close"
    fi
    if grep -E "GL shader setup failed|glCreateShader failed|BadWindow|could not apply" \
            "$probe_err" >/dev/null; then
        fail "svg runtime emitted a GL/X11 error"
    fi
}

run_svg_probe svg-gtk "$OUTDIR/svg-gtk" \
    linux-gtk3-opengl+soft 2 \
    soft-cpu-gl-subimage-damage-present soft-cpu-gl-upload-full-frame \
    NAXUI_RENDER_BACKEND=soft NAXUI_GL_DEBUG=1 "$SVG_BIN"
run_svg_probe svg-cairo "$OUTDIR/svg-cairo" \
    linux-x11-cairo+soft 2 \
    soft-cpu-cairo-copy-damage soft-cpu-cairo-copy-full-frame \
    NAXUI_RENDER_BACKEND=soft NAXUI_NATIVE=cairo \
    NAXUI_GL_DEBUG=1 "$SVG_BIN"

echo "soft-window-linux-smoke PASS"
