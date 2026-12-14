#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${NAXUI_SCOPE_SMOKE_BIN:-$ROOT/build-macos/layout_scope_probe_smoke}"
OUTDIR="${NAXUI_SCOPE_SMOKE_OUTDIR:-$ROOT/build-macos/smoke/layout_scope}"
EVIDENCE="${NAXUI_EVIDENCE_DIR:-$ROOT/docs/evidence/macos-tracked-relayout}"
TITLE="${NAXUI_SCOPE_SMOKE_TITLE:-NaxUI Layout Scope Probe}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "error: macOS layout-scope smoke must run on macOS" >&2
    exit 2
fi
if [[ "$(launchctl managername 2>/dev/null || true)" != "Aqua" ]]; then
    echo "error: layout-scope smoke requires a logged-in Aqua session" >&2
    exit 2
fi
if ! pgrep -x WindowServer >/dev/null 2>&1; then
    echo "error: WindowServer is not running" >&2
    exit 2
fi
for tool in xcrun screencapture sips python3 launchctl pgrep; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: $tool is required for the macOS layout-scope smoke" >&2
        exit 2
    fi
done

mkdir -p "$OUTDIR" "$EVIDENCE"
CONTROL="$OUTDIR/controls.txt"
LOG="$OUTDIR/app.log"
ERRLOG="$OUTDIR/app.err"
WCTL="$OUTDIR/macos_window_ctl"
: >"$CONTROL"
: >"$LOG"
: >"$ERRLOG"
APP_PID=""

cleanup() {
    if [[ -n "$APP_PID" ]] && kill -0 "$APP_PID" 2>/dev/null; then
        kill "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

fail() {
    echo "FAIL $*" >&2
    echo "---- app.log ----" >&2
    cat "$LOG" >&2 || true
    echo "---- app.err ----" >&2
    cat "$ERRLOG" >&2 || true
    echo "---- controls.txt ----" >&2
    cat "$CONTROL" >&2 || true
    exit 1
}

field() {
    local name="$1"
    local line="$2"
    sed -n "s/.*${name}=\\([0-9][0-9]*\\).*/\\1/p" <<<"$line"
}

wait_log() {
    local pattern="$1"
    local timeout="${2:-20}"
    local limit=$((timeout * 10))
    for ((i = 0; i < limit; i += 1)); do
        if grep -Fq "$pattern" "$LOG"; then
            return 0
        fi
        if [[ -n "$APP_PID" ]] && ! kill -0 "$APP_PID" 2>/dev/null; then
            fail "app exited while waiting for: $pattern"
        fi
        sleep 0.1
    done
    fail "timed out waiting for: $pattern"
}

control() {
    printf '%s\n' "$*" >>"$CONTROL"
}

if [[ ! -x "$BIN" ]]; then
    NAXUI_BUILD_SHARED_BINARIES=0 NAXUI_COPY_RUN_BINARIES=0 \
        NAXUI_MACOS_SMOKE_OUTPUT="$BIN" \
        "$ROOT/scripts/build-native-macos.sh" \
        "$ROOT/examples/layout_scope_probe/layout_scope_probe.n" \
        "$ROOT/build-macos/layout_scope_probe"
fi

echo "== compile Cocoa window probe =="
xcrun clang -fobjc-arc -fblocks -O2 -Wall -Wextra \
    "$ROOT/tests/smoke/macos_window_ctl.m" \
    -framework Cocoa -framework CoreGraphics -o "$WCTL"

echo "== launch real Cocoa layout-scope window =="
(
    cd "$OUTDIR"
    exec env NAXUI_MACOS_CONTROL_FILE="$CONTROL" "$BIN" >"$LOG" 2>"$ERRLOG"
) &
APP_PID=$!

wait_log "macOS window id=" 30
COCOA_ID="$(sed -n 's/.*cocoa-window=\([0-9][0-9]*\).*/\1/p' "$LOG" |
    tail -n 1)"
if [[ -z "$COCOA_ID" ]]; then
    fail "backend did not report a Cocoa window id"
fi
wait_log "RENDER backend=metal first-frame=1" 30
if ! "$WCTL" activate "$APP_PID" >/dev/null; then
    fail "could not activate the layout-scope application"
fi
echo "PASS launch cocoa-window=$COCOA_ID render=metal"

control "click 100 35"
wait_log "[layout-scope-probe] mutation=click" 20
echo "PASS click mutated the scoped signal"

control "resize 560 680"
wait_log "SMOKE action=resize" 20
echo "PASS resize requested through the native control plane"

control "click 100 35"
sleep 1
control "dump $OUTDIR/final.png"
wait_log "SMOKE action=dump" 20
if [[ ! -s "$OUTDIR/final.png" ]]; then
    fail "final framebuffer dump is missing"
fi
sips -g pixelWidth -g pixelHeight "$OUTDIR/final.png" >"$OUTDIR/final.sips.txt"
echo "PASS final framebuffer dump"

control "close"
wait "$APP_PID"
APP_PID=""

line="$(grep -F '[layout-scope-probe] full_walks=' "$LOG" | tail -n 1 || true)"
if [[ -z "$line" ]]; then
    fail "layout-scope probe did not print final stats"
fi

full_walks="$(field full_walks "$line")"
incremental_walks="$(field incremental_walks "$line")"
full_nodes="$(field full_nodes "$line")"
incremental_nodes="$(field incremental_nodes "$line")"
fallbacks="$(field fallbacks "$line")"
dirty_paths="$(field dirty_paths "$line")"

if [[ -z "$full_walks" || "$full_walks" -lt 1 ]]; then
    fail "expected at least one full fingerprint walk: $line"
fi
if [[ -z "$incremental_walks" || "$incremental_walks" -lt 1 ]]; then
    fail "scoped signal did not take the incremental path: $line"
fi
if [[ -z "$incremental_nodes" || -z "$full_nodes" ||
      "$incremental_nodes" -ge "$full_nodes" ]]; then
    fail "incremental rehash did not stay smaller than the full tree: $line"
fi
if [[ -z "$fallbacks" || "$fallbacks" -ne 0 ]]; then
    fail "scoped layout unexpectedly fell back: $line"
fi
if [[ -z "$dirty_paths" || "$dirty_paths" -lt 1 ]]; then
    fail "expected at least one dirty path: $line"
fi

mkdir -p "$EVIDENCE"
cp "$LOG" "$EVIDENCE/app.log"
cp "$ERRLOG" "$EVIDENCE/app.err"
cp "$CONTROL" "$EVIDENCE/controls.txt"
cp "$OUTDIR/final.png" "$EVIDENCE/final.png"
cp "$OUTDIR/final.sips.txt" "$EVIDENCE/final.sips.txt"
printf '%s\n' "$line" >"$EVIDENCE/layout-scope.txt"
printf 'PASS %s\n' "$line"
echo "layout-scope-macos-smoke PASS evidence=$EVIDENCE"
