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
    if [[ "$label" == "canonical" ]]; then
        NAXUI_COMPILER_LIVENESS=0 NAX_STRTABLE_DEDUP=1 \
            "$ROOT/benchmarks/ui/build-naxui-macos.sh" "$output"
    else
        NAXUI_COMPILER_LIVENESS=1 NAX_STRTABLE_DEDUP=1 \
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

python3 - "$OUTDIR/macos.json" "$ROOT" \
    "$LIVENESS_BYTES" "$CANONICAL_BYTES" \
    "$HISTORICAL_BYTES" "$TARGET_11_5_BYTES" "$TARGET_9_5_BYTES" <<'PY'
import json
import platform
import sys

output, root = sys.argv[1:3]
liveness, canonical, historical, target_11_5, target_9_5 = map(int, sys.argv[3:8])

def status(measured, target):
    return "met" if measured <= target else "not-met"

doc = {
    "artifact": "benchmarks/ui ui.n",
    "host": {
        "system": platform.system(),
        "machine": platform.machine(),
        "mac_ver": platform.mac_ver()[0],
    },
    "strip": "Apple strip -x",
    "liveness_stripped_bytes": liveness,
    "canonical_stripped_bytes": canonical,
    "delta_bytes": canonical - liveness,
    "historical_bytes": historical,
    "target_11_5_bytes": target_11_5,
    "target_9_5_bytes": target_9_5,
    "gap_11_5_bytes": max(0, liveness - target_11_5),
    "gap_9_5_bytes": max(0, liveness - target_9_5),
    "gate_11_5": status(liveness, target_11_5),
    "gate_9_5": status(liveness, target_9_5),
}
with open(output, "w", encoding="utf-8") as handle:
    json.dump(doc, handle, indent=2)
    handle.write("\n")

for label, value in (("liveness", liveness), ("canonical", canonical)):
    print(f"benchmarks/ui {label}: {value} B ({value / (1024 * 1024):.3f} MiB)")
print(f"11.5 MiB gate: {doc['gate_11_5']} gap={doc['gap_11_5_bytes']} B")
print(f"9.5 MiB gate: {doc['gate_9_5']} gap={doc['gap_9_5_bytes']} B")
PY
