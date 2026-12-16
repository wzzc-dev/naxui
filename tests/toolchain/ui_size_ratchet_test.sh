#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
RATCHET="$ROOT/scripts/ci/ui-size-ratchet.py"
CONFIG="$ROOT/scripts/ci/ui-size-ratchet.json"

if ! command -v python3 >/dev/null 2>&1; then
    echo "error: python3 is required for the UI size ratchet test" >&2
    exit 2
fi

read -r BASELINE TOLERANCE STRETCH_11_5 STRETCH_9_5 <<<"$(
    python3 - "$CONFIG" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as handle:
    config = json.load(handle)
print(
    config["ratchet_baseline_bytes"],
    config["ratchet_tolerance_bytes"],
    config["stretch_11_5_bytes"],
    config["stretch_9_5_bytes"],
)
PY
)"

if [[ "$BASELINE" != "14833720" || "$TOLERANCE" != "262144" \
    || "$STRETCH_11_5" != "12058624" || "$STRETCH_9_5" != "9961472" ]]; then
    echo "error: unexpected UI ratchet config values" >&2
    echo "       baseline=$BASELINE tolerance=$TOLERANCE" >&2
    echo "       stretch_11_5=$STRETCH_11_5 stretch_9_5=$STRETCH_9_5" >&2
    exit 1
fi

LIMIT=$(( BASELINE + TOLERANCE ))
WORK="$(mktemp -d "${TMPDIR:-/tmp}/naxui-ui-ratchet.XXXXXX")"
cleanup() {
    rm -rf "$WORK"
}
trap cleanup EXIT

verify_json() {
    local path="$1"
    local bytes="$2"
    local strip="$3"
    local expected_pass="$4"
    python3 - "$path" "$bytes" "$strip" "$expected_pass" \
        "$BASELINE" "$TOLERANCE" "$STRETCH_11_5" "$STRETCH_9_5" <<'PY'
import json
import sys

path, bytes_text, strip, pass_text = sys.argv[1:5]
baseline, tolerance, stretch_11_5, stretch_9_5 = map(int, sys.argv[5:9])
measured = int(bytes_text)
expected_pass = pass_text == "true"

with open(path, encoding="utf-8") as handle:
    doc = json.load(handle)

def require(key, expected):
    actual = doc.get(key)
    if actual != expected:
        raise SystemExit(f"{key}: expected {expected!r}, got {actual!r}")

limit = baseline + tolerance
stripped = strip == "stripped"
require("ratchet_baseline_bytes", baseline)
require("ratchet_tolerance_bytes", tolerance)
require("ratchet_limit_bytes", limit)
require("ratchet_delta_bytes", measured - baseline)
require("ratchet_pass", stripped and measured <= limit)
require("stretch_11_5", "met" if measured <= stretch_11_5 else "not-met")
require("stretch_9_5", "met" if measured <= stretch_9_5 else "not-met")
require("liveness_stripped_bytes", measured if stripped else None)
require("liveness_bytes", measured)
require("liveness_strip_status", strip)
if doc.get("gate_11_5", {}).get("enforced") is not False:
    raise SystemExit("gate_11_5.enforced must be false")
if doc.get("gate_9_5", {}).get("enforced") is not False:
    raise SystemExit("gate_9_5.enforced must be false")
if doc.get("gate_11_5", {}).get("status") != doc["stretch_11_5"]:
    raise SystemExit("gate_11_5.status does not match stretch_11_5")
if doc.get("gate_9_5", {}).get("status") != doc["stretch_9_5"]:
    raise SystemExit("gate_9_5.status does not match stretch_9_5")
if doc.get("ratchet_pass") != expected_pass:
    raise SystemExit(
        f"ratchet_pass: expected {expected_pass}, got {doc.get('ratchet_pass')}"
    )
PY
}

run_case() {
    local name="$1"
    local bytes="$2"
    local strip="$3"
    local expected_status="$4"
    local expected_pass="$5"
    local output="$WORK/$name.json"
    local status

    set +e
    python3 "$RATCHET" \
        --config "$CONFIG" \
        --output "$output" \
        --liveness-bytes "$bytes" \
        --liveness-strip "$strip" \
        >"$WORK/$name.stdout" 2>"$WORK/$name.stderr"
    status=$?
    set -e

    cat "$WORK/$name.stdout"
    cat "$WORK/$name.stderr" >&2
    if [[ "$status" -ne "$expected_status" ]]; then
        echo "error: $name exited $status; expected $expected_status" >&2
        exit 1
    fi
    if [[ ! -f "$output" ]]; then
        echo "error: $name did not write $output" >&2
        exit 1
    fi
    verify_json "$output" "$bytes" "$strip" "$expected_pass"
}

echo "== pass at the owner-approved ratchet baseline =="
run_case baseline "$BASELINE" stripped 0 true
if ! grep -Fq \
    "benchmarks/ui ratchet: 14,833,720 B baseline=14,833,720 tolerance=262,144 limit=15,095,864 delta=0 B PASS" \
    "$WORK/baseline.stdout"; then
    echo "error: baseline ratchet line is missing or malformed" >&2
    exit 1
fi
if ! grep -Fq "stretch 11.5 MiB: not-met gap=2,775,096 B" \
    "$WORK/baseline.stdout"; then
    echo "error: 11.5 MiB stretch line is missing or malformed" >&2
    exit 1
fi
if ! grep -Fq "stretch 9.5 MiB: not-met gap=4,872,248 B" \
    "$WORK/baseline.stdout"; then
    echo "error: 9.5 MiB stretch line is missing or malformed" >&2
    exit 1
fi

echo "== pass exactly at baseline + tolerance =="
run_case limit "$LIMIT" stripped 0 true

echo "== fail one byte above baseline + tolerance =="
run_case limit_plus_one "$(( LIMIT + 1 ))" stripped 1 false
if ! grep -Fq "regressed by" "$WORK/limit_plus_one.stderr"; then
    echo "error: over-limit failure did not explain the regression" >&2
    exit 1
fi

echo "== fail when Apple strip falls back and the artifact is unstripped =="
run_case unstripped "$BASELINE" unstripped-fallback 1 false
if ! grep -Fq "not stripped" "$WORK/unstripped.stderr" \
    || ! grep -Fq "refusing to pass an unmeasured gate" \
        "$WORK/unstripped.stderr"; then
    echo "error: unstripped failure did not fail closed" >&2
    exit 1
fi

echo "== stretch statuses do not affect the exit code =="
run_case stretch_met "$STRETCH_9_5" stripped 0 true
if ! grep -Fq "stretch 9.5 MiB: met gap=0 B" "$WORK/stretch_met.stdout"; then
    echo "error: met stretch status was not reported" >&2
    exit 1
fi

echo "ui size ratchet test PASS"
