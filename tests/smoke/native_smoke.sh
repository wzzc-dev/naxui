#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BIN="${NAXUI_SMOKE_BIN:-$ROOT/native_counter}"
TITLE="${NAXUI_SMOKE_TITLE:-NaxUI Native Counter}"
INITIAL_GEOMETRY="${NAXUI_SMOKE_INITIAL_GEOMETRY:-480x620}"
RESIZED_GEOMETRY="${NAXUI_SMOKE_RESIZED_GEOMETRY:-560x360}"
TMPDIR_SMOKE="$(mktemp -d "${TMPDIR:-/tmp}/naxui-native-smoke.XXXXXX")"

cleanup() {
    rm -rf "${TMPDIR_SMOKE}"
}
trap cleanup EXIT

if [[ ! -x "${BIN}" ]]; then
    echo "error: native binary not found at ${BIN}" >&2
    echo "       run scripts/build-native.sh first" >&2
    exit 2
fi
if ! command -v xvfb-run >/dev/null 2>&1; then
    echo "error: xvfb-run is required for the native smoke test" >&2
    exit 2
fi

check_memory_trace() {
    local default_log="$TMPDIR_SMOKE/memory-trace-default.log"
    local trace_log="$TMPDIR_SMOKE/memory-trace-on.log"

    NAXUI_NATIVE=cairo "$BIN" --snapshot "$TMPDIR_SMOKE/memory-default.png" \
        >"$default_log" 2>&1
    if grep -q '^\[memory\]' "$default_log"; then
        echo "error: memory trace emitted without NAXUI_MEMORY_TRACE=1" >&2
        exit 1
    fi

    NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 "$BIN" \
        --snapshot "$TMPDIR_SMOKE/memory-trace.png" >"$trace_log" 2>&1
    for stage in main-start after-view-build after-first-layout after-first-paint; do
        if ! grep -q "^\[memory\] stage=$stage " "$trace_log"; then
            echo "error: missing memory trace stage: $stage" >&2
            exit 1
        fi
    done
}

check_memory_trace

gcc -O2 -Wall -Wextra -o "${TMPDIR_SMOKE}/x11_ctl" \
    "${ROOT}/tests/smoke/x11_ctl.c" -lX11

NAXUI_SMOKE_BIN="${BIN}" \
NAXUI_SMOKE_TITLE="${TITLE}" \
NAXUI_SMOKE_INITIAL_GEOMETRY="${INITIAL_GEOMETRY}" \
NAXUI_SMOKE_RESIZED_GEOMETRY="${RESIZED_GEOMETRY}" \
NAXUI_SMOKE_CTL="${TMPDIR_SMOKE}/x11_ctl" \
NAXUI_SMOKE_TMP="${TMPDIR_SMOKE}" \
    xvfb-run -a -s "-screen 0 900x700x24" \
    bash "${ROOT}/tests/smoke/native_smoke_inner.sh"
