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
try:
    value = data[group][key]
except KeyError:
    raise SystemExit(f"missing baseline field {group}.{key}") from None
if isinstance(value, bool):
    print(int(value))
elif not isinstance(value, int):
    raise SystemExit(f"baseline {group}.{key} must be an integer")
else:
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

json_field() {
    python3 - "$1" "$2" <<'PY'
import json
import sys

path, field_path = sys.argv[1:3]
with open(path, encoding="utf-8") as handle:
    value = json.load(handle)
for part in field_path.split("."):
    value = value[part]
if isinstance(value, bool):
    print(int(value))
else:
    print(value)
PY
}

print_section_sizes() {
    python3 - "$1" "$2" <<'PY'
import json
import sys

label, path = sys.argv[1:3]
with open(path, encoding="utf-8") as handle:
    sections = json.load(handle)["sections"]
wanted = (
    ("__TEXT,__text", ".text"),
    ("__DATA,__data", ".data"),
    ("__DATA,__ndata", ".ndata"),
    ("__DATA,__nstrtable", ".nstrtable"),
)
parts = []
for key, display in wanted:
    section = sections.get(key)
    parts.append(
        f"{display}={section['size']}" if section is not None else f"{display}=missing"
    )
print(f"{label}: " + " ".join(parts))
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

    echo "linux event-probe (not the macOS same-suite gate): unstripped=$UNSTRIPPED_BYTES stripped=$STRIPPED_BYTES"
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

MACOS_DIR="$ROOT/build-macos/binary-size"
BENCH_DEDUP_LINKED="$MACOS_DIR/ui-benchmark.linked"
BENCH_DEDUP_STRIPPED="$MACOS_DIR/ui-benchmark"
BENCH_COMPAT_LINKED="$MACOS_DIR/ui-benchmark-nodedup.linked"
BENCH_COMPAT_STRIPPED="$MACOS_DIR/ui-benchmark-nodedup"
NATIVE_DEDUP="$MACOS_DIR/native_counter"
NATIVE_COMPAT="$MACOS_DIR/native_counter-nodedup"

for binary in \
    "$BENCH_DEDUP_LINKED" "$BENCH_DEDUP_STRIPPED" \
    "$BENCH_COMPAT_LINKED" "$BENCH_COMPAT_STRIPPED" \
    "$NATIVE_DEDUP" "$NATIVE_COMPAT"; do
    if [[ ! -x "$binary" ]]; then
        echo "error: macOS size artifact is missing or not executable: $binary" >&2
        exit 2
    fi
done
if ! command -v xcrun >/dev/null 2>&1; then
    echo "error: xcrun is required for the macOS Mach-O size gate" >&2
    exit 2
fi

MACHO_RAW="$ROOT/test-results/binary-size/macho"
rm -rf "$MACHO_RAW"
mkdir -p "$MACHO_RAW"

record_macho() {
    local binary="$1"
    local label="$2"
    local nstrtable_output="${3:-}"
    local base

    base="$(basename "$binary")"
    file "$binary" | tee "$MACHO_RAW/$base.file.txt"
    file "$binary" | grep -F "Mach-O 64-bit executable arm64"
    xcrun otool -l "$binary" > "$MACHO_RAW/$base.otool-l.txt"
    if [[ -n "$nstrtable_output" ]]; then
        python3 "$ROOT/scripts/ci/macho_size_evidence.py" \
            --label "$label" --nstrtable-output "$nstrtable_output" \
            "$binary" "$MACHO_RAW/$base.otool-l.txt" \
            "$MACHO_RAW/$base.evidence.json"
    else
        python3 "$ROOT/scripts/ci/macho_size_evidence.py" \
            --label "$label" \
            "$binary" "$MACHO_RAW/$base.otool-l.txt" \
            "$MACHO_RAW/$base.evidence.json"
    fi
}

record_macho "$BENCH_DEDUP_LINKED" \
    "benchmarks/ui complete suite, dedup, linked" \
    "$MACHO_RAW/nstrtable-dedup-linked.bin"
record_macho "$BENCH_DEDUP_STRIPPED" \
    "benchmarks/ui complete suite, dedup, Apple strip -x"
record_macho "$BENCH_COMPAT_LINKED" \
    "benchmarks/ui complete suite, NAX_STRTABLE_DEDUP=0, linked" \
    "$MACHO_RAW/nstrtable-compat-linked.bin"
record_macho "$BENCH_COMPAT_STRIPPED" \
    "benchmarks/ui complete suite, NAX_STRTABLE_DEDUP=0, Apple strip -x"

BENCH_DEDUP_LINKED_JSON="$MACHO_RAW/$(basename "$BENCH_DEDUP_LINKED").evidence.json"
BENCH_DEDUP_STRIPPED_JSON="$MACHO_RAW/$(basename "$BENCH_DEDUP_STRIPPED").evidence.json"
BENCH_COMPAT_LINKED_JSON="$MACHO_RAW/$(basename "$BENCH_COMPAT_LINKED").evidence.json"
BENCH_COMPAT_STRIPPED_JSON="$MACHO_RAW/$(basename "$BENCH_COMPAT_STRIPPED").evidence.json"

DEDUP_LINKED_BYTES="$(json_field "$BENCH_DEDUP_LINKED_JSON" bytes)"
DEDUP_STRIPPED_BYTES="$(json_field "$BENCH_DEDUP_STRIPPED_JSON" bytes)"
COMPAT_LINKED_BYTES="$(json_field "$BENCH_COMPAT_LINKED_JSON" bytes)"
COMPAT_STRIPPED_BYTES="$(json_field "$BENCH_COMPAT_STRIPPED_JSON" bytes)"
DEDUP_NSTRTABLE_BYTES="$(json_field "$BENCH_DEDUP_LINKED_JSON" nstrtable.bytes)"
COMPAT_NSTRTABLE_BYTES="$(json_field "$BENCH_COMPAT_LINKED_JSON" nstrtable.bytes)"
DEDUP_INSTANCES="$(json_field "$BENCH_DEDUP_LINKED_JSON" nstrtable.instances)"
DEDUP_DISTINCT="$(json_field "$BENCH_DEDUP_LINKED_JSON" nstrtable.distinct)"
DEDUP_DUPLICATES="$(json_field "$BENCH_DEDUP_LINKED_JSON" nstrtable.duplicates)"
COMPAT_INSTANCES="$(json_field "$BENCH_COMPAT_LINKED_JSON" nstrtable.instances)"
COMPAT_DISTINCT="$(json_field "$BENCH_COMPAT_LINKED_JSON" nstrtable.distinct)"
COMPAT_DUPLICATES="$(json_field "$BENCH_COMPAT_LINKED_JSON" nstrtable.duplicates)"
COMPAT_DUPLICATE_BYTES="$(json_field "$BENCH_COMPAT_LINKED_JSON" nstrtable.duplicate_bytes)"
DEDUP_SHA="$(json_field "$BENCH_DEDUP_STRIPPED_JSON" sha256)"
DEDUP_LINKED_SHA="$(json_field "$BENCH_DEDUP_LINKED_JSON" sha256)"
COMPAT_SHA="$(json_field "$BENCH_COMPAT_STRIPPED_JSON" sha256)"
COMPAT_LINKED_SHA="$(json_field "$BENCH_COMPAT_LINKED_JSON" sha256)"

echo "macOS benchmark artifact: benchmarks/ui/ui.n complete 16-scenario suite"
echo "  build script: benchmarks/ui/build-naxui-macos.sh"
echo "  linked=$DEDUP_LINKED_BYTES B ($(format_mib "$DEDUP_LINKED_BYTES") MiB)"
echo "  Apple strip -x=$DEDUP_STRIPPED_BYTES B ($(format_mib "$DEDUP_STRIPPED_BYTES") MiB)"
echo "  sha256 linked=$DEDUP_LINKED_SHA"
echo "  sha256 stripped=$DEDUP_SHA"
echo "macOS benchmark compatibility (NAX_STRTABLE_DEDUP=0):"
echo "  linked=$COMPAT_LINKED_BYTES B ($(format_mib "$COMPAT_LINKED_BYTES") MiB)"
echo "  Apple strip -x=$COMPAT_STRIPPED_BYTES B ($(format_mib "$COMPAT_STRIPPED_BYTES") MiB)"
echo "  sha256 linked=$COMPAT_LINKED_SHA"
echo "  sha256 stripped=$COMPAT_SHA"
echo "  dedup delta linked=$(( COMPAT_LINKED_BYTES - DEDUP_LINKED_BYTES )) B"
echo "  dedup delta stripped=$(( COMPAT_STRIPPED_BYTES - DEDUP_STRIPPED_BYTES )) B"
echo "macOS .nstrtable: dedup=$DEDUP_NSTRTABLE_BYTES B compat=$COMPAT_NSTRTABLE_BYTES B"
echo "macOS strings: dedup instances=$DEDUP_INSTANCES distinct=$DEDUP_DISTINCT duplicates=$DEDUP_DUPLICATES"
echo "macOS strings: compat instances=$COMPAT_INSTANCES distinct=$COMPAT_DISTINCT duplicates=$COMPAT_DUPLICATES duplicate_bytes=$COMPAT_DUPLICATE_BYTES"
print_section_sizes "macOS benchmark dedup linked sections" "$BENCH_DEDUP_LINKED_JSON"
print_section_sizes "macOS benchmark dedup stripped sections" "$BENCH_DEDUP_STRIPPED_JSON"
print_section_sizes "macOS benchmark compat linked sections" "$BENCH_COMPAT_LINKED_JSON"

if (( DEDUP_STRIPPED_BYTES >= DEDUP_LINKED_BYTES )); then
    echo "error: Apple strip -x did not reduce the dedup benchmark executable" >&2
    exit 1
fi
if (( COMPAT_STRIPPED_BYTES >= COMPAT_LINKED_BYTES )); then
    echo "error: Apple strip -x did not reduce the compatibility benchmark executable" >&2
    exit 1
fi
if (( DEDUP_STRIPPED_BYTES >= COMPAT_STRIPPED_BYTES )); then
    echo "error: dedup did not reduce the stripped benchmark suite size" >&2
    exit 1
fi
if (( DEDUP_NSTRTABLE_BYTES >= COMPAT_NSTRTABLE_BYTES )); then
    echo "error: dedup did not reduce the benchmark .nstrtable" >&2
    exit 1
fi
if (( DEDUP_DUPLICATES != 0 )); then
    echo "error: benchmark .nstrtable still contains $DEDUP_DUPLICATES duplicate instances" >&2
    exit 1
fi

NATIVE_DEDUP_BYTES="$(stat -f%z "$NATIVE_DEDUP")"
NATIVE_COMPAT_BYTES="$(stat -f%z "$NATIVE_COMPAT")"
NATIVE_DEDUP_SHA="$(shasum -a 256 "$NATIVE_DEDUP" | awk '{print $1}')"
NATIVE_COMPAT_SHA="$(shasum -a 256 "$NATIVE_COMPAT" | awk '{print $1}')"
echo "macOS native_counter optional linked metric (never the owner's gate):"
echo "  dedup=$NATIVE_DEDUP_BYTES B compat=$NATIVE_COMPAT_BYTES B delta=$(( NATIVE_COMPAT_BYTES - NATIVE_DEDUP_BYTES )) B"
echo "  sha256 dedup=$NATIVE_DEDUP_SHA compat=$NATIVE_COMPAT_SHA"

python3 - "$ROOT/test-results/binary-size/macos.json" \
    "$BENCH_DEDUP_LINKED_JSON" "$BENCH_DEDUP_STRIPPED_JSON" \
    "$BENCH_COMPAT_LINKED_JSON" "$BENCH_COMPAT_STRIPPED_JSON" \
    "$NATIVE_DEDUP_BYTES" "$NATIVE_COMPAT_BYTES" \
    "$NATIVE_DEDUP_SHA" "$NATIVE_COMPAT_SHA" "$TARGET_BYTES" <<'PY'
import json
import sys

output = sys.argv[1]
dedup_linked_path, dedup_stripped_path, compat_linked_path, compat_stripped_path = sys.argv[2:6]
native_dedup, native_compat = map(int, sys.argv[6:8])
native_dedup_sha, native_compat_sha = sys.argv[8:10]
target = int(sys.argv[10])

with open(dedup_linked_path, encoding="utf-8") as handle:
    dedup_linked = json.load(handle)
with open(dedup_stripped_path, encoding="utf-8") as handle:
    dedup_stripped = json.load(handle)
with open(compat_linked_path, encoding="utf-8") as handle:
    compat_linked = json.load(handle)
with open(compat_stripped_path, encoding="utf-8") as handle:
    compat_stripped = json.load(handle)

doc = {
    "artifact": "benchmarks/ui/ui.n complete 16-scenario suite",
    "artifact_kind": "macos_ui_benchmark",
    "build_script": "benchmarks/ui/build-naxui-macos.sh",
    "strip": "Apple strip -x",
    "gate_metric": "stripped_bytes",
    "dedup": {
        "linked_bytes": dedup_linked["bytes"],
        "linked_sha256": dedup_linked["sha256"],
        "stripped_bytes": dedup_stripped["bytes"],
        "stripped_sha256": dedup_stripped["sha256"],
        "linked_sections": dedup_linked["sections"],
        "stripped_sections": dedup_stripped["sections"],
        "nstrtable": dedup_linked["nstrtable"],
    },
    "compat": {
        "linked_bytes": compat_linked["bytes"],
        "linked_sha256": compat_linked["sha256"],
        "stripped_bytes": compat_stripped["bytes"],
        "stripped_sha256": compat_stripped["sha256"],
        "linked_sections": compat_linked["sections"],
        "stripped_sections": compat_stripped["sections"],
        "nstrtable": compat_linked["nstrtable"],
    },
    "delta": {
        "linked_bytes": compat_linked["bytes"] - dedup_linked["bytes"],
        "stripped_bytes": compat_stripped["bytes"] - dedup_stripped["bytes"],
        "nstrtable_bytes": compat_linked["nstrtable"]["bytes"] - dedup_linked["nstrtable"]["bytes"],
    },
    "target_bytes": target,
    "target_met": dedup_stripped["bytes"] <= target,
    "gap_bytes": max(0, dedup_stripped["bytes"] - target),
    "native_counter_optional": {
        "gating": False,
        "artifact_state": "linked",
        "dedup_bytes": native_dedup,
        "compat_bytes": native_compat,
        "dedup_sha256": native_dedup_sha,
        "compat_sha256": native_compat_sha,
    },
}
with open(output, "w", encoding="utf-8") as handle:
    json.dump(doc, handle, indent=2)
    handle.write("\n")
PY

HISTORICAL_BYTES="$(baseline_field macos_ui_benchmark historical_bytes)"
RECORDED_TARGET_BYTES="$(baseline_field macos_ui_benchmark target_bytes)"
if (( HISTORICAL_BYTES != 13673431 )); then
    echo "error: historical macOS benchmark baseline must remain 13,673,431 B" >&2
    exit 1
fi
if (( RECORDED_TARGET_BYTES != TARGET_BYTES )); then
    echo "error: recorded target $RECORDED_TARGET_BYTES B does not match $TARGET_BYTES B" >&2
    exit 1
fi

HISTORICAL_DELTA=$(( DEDUP_STRIPPED_BYTES - HISTORICAL_BYTES ))
TARGET_GAP=$(( DEDUP_STRIPPED_BYTES - TARGET_BYTES ))
echo "macOS stripped benchmark vs historical 13.04 MiB: delta=$HISTORICAL_DELTA B"
if (( TARGET_GAP > 0 )); then
    echo "macOS 11.5 MiB target NOT MET: gap=$TARGET_GAP B ($(format_mib "$TARGET_GAP") MiB)"
else
    echo "macOS measured stripped artifact meets 11.5 MiB target by $(( -TARGET_GAP )) B"
fi

LINKED_BASELINE="$(baseline_field macos_ui_benchmark linked_bytes)"
STRIPPED_BASELINE="$(baseline_field macos_ui_benchmark stripped_bytes)"
NSTRTABLE_BASELINE="$(baseline_field macos_ui_benchmark nstrtable_bytes)"
MACOS_TOLERANCE="$(baseline_field macos_ui_benchmark tolerance_bytes)"
TARGET_MET="$(baseline_field macos_ui_benchmark target_met)"

check_ratchet "macOS benchmark linked" "$DEDUP_LINKED_BYTES" "$LINKED_BASELINE" "$MACOS_TOLERANCE"
check_ratchet "macOS benchmark stripped" "$DEDUP_STRIPPED_BYTES" "$STRIPPED_BASELINE" "$MACOS_TOLERANCE"
check_ratchet "macOS benchmark .nstrtable" "$DEDUP_NSTRTABLE_BYTES" "$NSTRTABLE_BASELINE" "$MACOS_TOLERANCE"

if (( TARGET_MET == 1 )); then
    if (( DEDUP_STRIPPED_BYTES > TARGET_BYTES )); then
        echo "error: recorded target-met baseline no longer meets 11.5 MiB" >&2
        exit 1
    fi
    echo "macOS absolute 11.5 MiB gate PASS"
else
    echo "macOS absolute 11.5 MiB gate not enforced by baseline; exact gap printed above"
fi

echo "macOS benchmark size gate PASS"
