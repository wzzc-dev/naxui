#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUTDIR="${NAXUI_UI_SIZE_OUTDIR:-$ROOT/test-results/ui-benchmark-size}"
HISTORICAL_BYTES=13673431
TARGET_11_5_BYTES=12058624
TARGET_9_5_BYTES=9961472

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

python3 - "$OUTDIR/macos.json" "$ROOT" \
    "$LIVENESS_BYTES" "$CANONICAL_BYTES" \
    "$LIVENESS_STRIP" "$CANONICAL_STRIP" \
    "$HISTORICAL_BYTES" "$TARGET_11_5_BYTES" "$TARGET_9_5_BYTES" <<'PY'
import json
import platform
import sys

output, root = sys.argv[1:3]
liveness, canonical = map(int, sys.argv[3:5])
liveness_strip, canonical_strip = sys.argv[5:7]
historical, target_11_5, target_9_5 = map(int, sys.argv[7:10])

def status(measured, stripped, target):
    if stripped != "stripped":
        return "not-measured"
    return "met" if measured <= target else "not-met"

liveness_stripped = liveness_strip == "stripped"
canonical_stripped = canonical_strip == "stripped"
doc = {
    "artifact": "benchmarks/ui ui.n",
    "host": {
        "system": platform.system(),
        "machine": platform.machine(),
        "mac_ver": platform.mac_ver()[0],
    },
    "strip": "Apple strip -x",
    "liveness_strip_status": liveness_strip,
    "canonical_strip_status": canonical_strip,
    "liveness_bytes": liveness,
    "canonical_bytes": canonical,
    "liveness_stripped_bytes": liveness if liveness_stripped else None,
    "canonical_stripped_bytes": canonical if canonical_stripped else None,
    "delta_stripped_bytes": canonical - liveness
        if liveness_stripped and canonical_stripped else None,
    "historical_bytes": historical,
    "target_11_5_bytes": target_11_5,
    "target_9_5_bytes": target_9_5,
    "gap_11_5_bytes": max(0, liveness - target_11_5) if liveness_stripped else None,
    "gap_9_5_bytes": max(0, liveness - target_9_5) if liveness_stripped else None,
    "gate_11_5": status(liveness, liveness_strip, target_11_5),
    "gate_9_5": status(liveness, liveness_strip, target_9_5),
}
with open(output, "w", encoding="utf-8") as handle:
    json.dump(doc, handle, indent=2)
    handle.write("\n")

for label, value, strip_status in (
    ("liveness", liveness, liveness_strip),
    ("canonical", canonical, canonical_strip),
):
    print(f"benchmarks/ui {label}: {value} B ({value / (1024 * 1024):.3f} MiB) strip={strip_status}")
print(f"11.5 MiB gate: {doc['gate_11_5']} gap={doc['gap_11_5_bytes']} B")
print(f"9.5 MiB gate: {doc['gate_9_5']} gap={doc['gap_9_5_bytes']} B")
PY
