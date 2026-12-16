#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PLATFORM="${1:-}"
BASELINE="$ROOT/scripts/ci/binary-size-baseline.json"
TARGET_BYTES=12058624

if [[ "$PLATFORM" != "linux" && "$PLATFORM" != "macos" ]]; then
    echo "usage: $0 <linux|macos>" >&2
    exit 2
fi
if [[ ! -f "$BASELINE" ]]; then
    echo "error: missing binary-size baseline at $BASELINE" >&2
    exit 2
fi

baseline_field() {
    python3 - "$BASELINE" "$1" "$2" <<'PY'
import json
import sys

path, group, key = sys.argv[1:4]
with open(path, encoding="utf-8") as handle:
    data = json.load(handle)
value = data[group][key]
if not isinstance(value, int):
    raise SystemExit(f"baseline {group}.{key} must be an integer")
print(int(value))
PY
}

format_mib() {
    python3 - "$1" <<'PY'
import sys

value = int(sys.argv[1])
print(f"{value / (1024 * 1024):.3f}")
PY
}

check_ratchet() {
    local label="$1"
    local measured="$2"
    local recorded="$3"
    local tolerance="$4"
    local limit=$(( recorded + tolerance ))

    echo "$label measured=$measured baseline=$recorded tolerance=$tolerance limit=$limit"
    if (( recorded <= 0 )); then
        echo "error: $label baseline is not recorded; refusing to pass an unmeasured gate" >&2
        return 1
    fi
    if (( measured > limit )); then
        echo "error: $label regressed by $(( measured - recorded )) bytes over baseline" >&2
        return 1
    fi
    echo "$label ratchet PASS (delta=$(( measured - recorded )) bytes)"
}

mkdir -p "$ROOT/test-results/binary-size"

if [[ "$PLATFORM" == "linux" ]]; then
    for tool in objcopy stat; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            echo "error: $tool is required for the Linux size gate" >&2
            exit 2
        fi
    done

    BIN_DIR="$ROOT/build-linux/binary-size"
    UNSTRIPPED="$BIN_DIR/event-probe"
    STRIPPED="$BIN_DIR/event-probe.stripped"
    mkdir -p "$BIN_DIR"
    NAXUI_FORCE_REBUILD=1 NAXUI_BUILD_SUPPORT_BINARIES=0 \
        "$ROOT/scripts/build-native.sh" examples/event_probe/event_probe.n "$UNSTRIPPED"
    cp "$UNSTRIPPED" "$STRIPPED"
    strip --strip-all "$STRIPPED"

    objcopy --dump-section .nstrtable="$BIN_DIR/nstrtable.bin" "$UNSTRIPPED"
    read -r UNSTRIPPED_BYTES STRIPPED_BYTES NSTRTABLE_BYTES INSTANCES DISTINCT DUPLICATES <<<"$(
        python3 - "$UNSTRIPPED" "$STRIPPED" "$BIN_DIR/nstrtable.bin" <<'PY'
import os
import sys

unstripped, stripped, nstrtable = sys.argv[1:4]
data = open(nstrtable, "rb").read()
parts = data.split(b"\0")
if parts:
    parts.pop()
distinct = len(set(parts))
print(
    os.path.getsize(unstripped),
    os.path.getsize(stripped),
    len(data),
    len(parts),
    distinct,
    len(parts) - distinct,
)
PY
    )"

    echo "linux event-probe: unstripped=$UNSTRIPPED_BYTES stripped=$STRIPPED_BYTES"
    echo "linux .nstrtable: bytes=$NSTRTABLE_BYTES instances=$INSTANCES distinct=$DISTINCT duplicates=$DUPLICATES"
    if (( DUPLICATES != 0 )); then
        echo "error: Linux .nstrtable still contains $DUPLICATES duplicate instances" >&2
        exit 1
    fi
    if (( NSTRTABLE_BYTES > 196608 )); then
        echo "error: Linux .nstrtable is $NSTRTABLE_BYTES B; dedup appears disabled" >&2
        exit 1
    fi

    UNSTRIPPED_BASELINE="$(baseline_field linux_event_probe unstripped_bytes)"
    STRIPPED_BASELINE="$(baseline_field linux_event_probe stripped_bytes)"
    NSTRTABLE_BASELINE="$(baseline_field linux_event_probe nstrtable_bytes)"
    TOLERANCE="$(baseline_field linux_event_probe tolerance_bytes)"
    python3 - "$ROOT/test-results/binary-size/linux.json" \
        "$UNSTRIPPED_BYTES" "$STRIPPED_BYTES" "$NSTRTABLE_BYTES" \
        "$INSTANCES" "$DISTINCT" "$DUPLICATES" <<'PY'
import json
import sys

output = sys.argv[1]
unstripped, stripped, nstrtable, instances, distinct, duplicates = map(int, sys.argv[2:8])
with open(output, "w", encoding="utf-8") as handle:
    json.dump({
        "artifact": "event-probe",
        "unstripped_bytes": unstripped,
        "stripped_bytes": stripped,
        "nstrtable_bytes": nstrtable,
        "string_instances": instances,
        "string_distinct": distinct,
        "string_duplicates": duplicates,
    }, handle, indent=2)
    handle.write("\n")
PY
    check_ratchet "linux event-probe stripped" "$STRIPPED_BYTES" "$STRIPPED_BASELINE" "$TOLERANCE"
    check_ratchet "linux .nstrtable" "$NSTRTABLE_BYTES" "$NSTRTABLE_BASELINE" "$TOLERANCE"
    check_ratchet "linux event-probe unstripped" "$UNSTRIPPED_BYTES" "$UNSTRIPPED_BASELINE" "$TOLERANCE"
    echo "linux size gate PASS"
    exit 0
fi

DEDUP_BIN="$ROOT/build-macos/binary-size/native_counter"
COMPAT_BIN="$ROOT/build-macos/binary-size/native_counter-nodedup"
EVENT_BIN="$ROOT/build-macos/binary-size/event_probe"
EVENT_COMPAT_BIN="$ROOT/build-macos/binary-size/event_probe-nodedup"
if [[ ! -x "$DEDUP_BIN" || ! -x "$COMPAT_BIN" ]]; then
    echo "error: macOS size artifacts are missing" >&2
    echo "       expected $DEDUP_BIN and $COMPAT_BIN" >&2
    exit 2
fi

DEDUP_BYTES="$(stat -f%z "$DEDUP_BIN")"
COMPAT_BYTES="$(stat -f%z "$COMPAT_BIN")"
echo "macOS native_counter: dedup=$DEDUP_BYTES compat=$COMPAT_BYTES delta=$(( COMPAT_BYTES - DEDUP_BYTES )) bytes"
echo "macOS dedup size: $(format_mib "$DEDUP_BYTES") MiB; target 11.5 MiB = $TARGET_BYTES bytes"
if (( DEDUP_BYTES >= COMPAT_BYTES )); then
    echo "error: dedup did not reduce the macOS native_counter size" >&2
    exit 1
fi

if (( DEDUP_BYTES > TARGET_BYTES )); then
    echo "macOS 11.5 MiB target NOT MET: gap=$(( DEDUP_BYTES - TARGET_BYTES )) bytes"
else
    echo "macOS 11.5 MiB target MET"
fi

EVENT_JSON=""
if [[ -x "$EVENT_BIN" && -x "$EVENT_COMPAT_BIN" ]]; then
    EVENT_DEDUP_BYTES="$(stat -f%z "$EVENT_BIN")"
    EVENT_COMPAT_BYTES="$(stat -f%z "$EVENT_COMPAT_BIN")"
    echo "macOS event_probe: dedup=$EVENT_DEDUP_BYTES compat=$EVENT_COMPAT_BYTES delta=$(( EVENT_COMPAT_BYTES - EVENT_DEDUP_BYTES )) bytes"
    if (( EVENT_DEDUP_BYTES >= EVENT_COMPAT_BYTES )); then
        echo "error: dedup did not reduce the macOS event_probe size" >&2
        exit 1
    fi
    EVENT_JSON="$EVENT_DEDUP_BYTES $EVENT_COMPAT_BYTES"
fi

python3 - "$ROOT/test-results/binary-size/macos.json" \
    "$DEDUP_BYTES" "$COMPAT_BYTES" "$TARGET_BYTES" "$EVENT_JSON" <<'PY'
import json
import sys

output, dedup, compat, target = sys.argv[1], *map(int, sys.argv[2:5])
event = sys.argv[5]
doc = {
    "artifact": "native_counter",
    "dedup_bytes": dedup,
    "compat_bytes": compat,
    "delta_bytes": compat - dedup,
    "target_bytes": target,
    "target_met": dedup <= target,
    "gap_bytes": max(0, dedup - target),
}
if event:
    event_dedup, event_compat = map(int, event.split())
    doc["event_probe"] = {
        "dedup_bytes": event_dedup,
        "compat_bytes": event_compat,
        "delta_bytes": event_compat - event_dedup,
    }
with open(output, "w", encoding="utf-8") as handle:
    json.dump(doc, handle, indent=2)
    handle.write("\n")
PY

MACOS_BASELINE="$(baseline_field macos_native_counter bytes)"
MACOS_TOLERANCE="$(baseline_field macos_native_counter tolerance_bytes)"
TARGET_MET="$(baseline_field macos_native_counter target_met)"
check_ratchet "macOS native_counter" "$DEDUP_BYTES" "$MACOS_BASELINE" "$MACOS_TOLERANCE"
if (( TARGET_MET == 1 )); then
    if (( DEDUP_BYTES > TARGET_BYTES )); then
        echo "error: recorded target-met baseline no longer meets 11.5 MiB" >&2
        exit 1
    fi
    echo "macOS absolute 11.5 MiB gate PASS"
else
    echo "macOS absolute 11.5 MiB gate not enforced: baseline was recorded above target"
fi

echo "macOS size gate PASS"
