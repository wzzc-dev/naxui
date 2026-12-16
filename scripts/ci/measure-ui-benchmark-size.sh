#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUTDIR="${NAXUI_UI_SIZE_OUTDIR:-$ROOT/test-results/ui-benchmark-size}"
RATCHET_CONFIG="$ROOT/scripts/ci/ui-size-ratchet.json"
RATCHET_PY="$ROOT/scripts/ci/ui-size-ratchet.py"

if [[ ! -f "$RATCHET_CONFIG" ]]; then
    echo "error: missing UI size ratchet config at $RATCHET_CONFIG" >&2
    exit 2
fi

if [[ "$(uname -s)" != "Darwin" || "$(uname -m)" != "arm64" ]]; then
    echo "error: benchmarks/ui size must be measured on macOS arm64" >&2
    exit 2
fi

mkdir -p "$OUTDIR"

build_variant() {
    local label="$1"
    local output="$OUTDIR/ui-$label"
    local status_file="$OUTDIR/$label.strip-status"
    if [[ "$label" == "canonical" ]]; then
        NAXUI_COMPILER_LIVENESS=0 NAX_STRTABLE_DEDUP=1 \
            NAXUI_STRIP_STATUS_FILE="$status_file" \
            "$ROOT/benchmarks/ui/build-naxui-macos.sh" "$output"
    else
        NAXUI_COMPILER_LIVENESS=1 NAX_STRTABLE_DEDUP=1 \
            NAXUI_STRIP_STATUS_FILE="$status_file" \
            "$ROOT/benchmarks/ui/build-naxui-macos.sh" "$output"
    fi
    local bytes
    bytes="$(stat -f%z "$output")"
    printf '%s\n' "$bytes" >"$OUTDIR/$label.bytes"
}

echo "== benchmarks/ui with production liveness switches =="
build_variant liveness
echo "== benchmarks/ui with canonical compiler behavior =="
build_variant canonical

LIVENESS_BYTES="$(cat "$OUTDIR/liveness.bytes")"
CANONICAL_BYTES="$(cat "$OUTDIR/canonical.bytes")"
LIVENESS_STRIP="$(cat "$OUTDIR/liveness.strip-status" 2>/dev/null || printf 'unknown')"
CANONICAL_STRIP="$(cat "$OUTDIR/canonical.strip-status" 2>/dev/null || printf 'unknown')"

python3 "$RATCHET_PY" \
    --config "$RATCHET_CONFIG" \
    --output "$OUTDIR/macos.json" \
    --liveness-bytes "$LIVENESS_BYTES" \
    --liveness-strip "$LIVENESS_STRIP" \
    --canonical-bytes "$CANONICAL_BYTES" \
    --canonical-strip "$CANONICAL_STRIP"
