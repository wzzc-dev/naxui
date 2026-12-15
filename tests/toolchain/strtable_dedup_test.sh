#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NAX_ROOT="${NAX_ROOT:-$ROOT/.toolchain/nax-src}"
NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"
FUNCTION_COUNT="${NAX_STRTABLE_TEST_FUNCTIONS:-1500}"
LONG_SUFFIX="$(printf 'a%.0s' {1..140})"
FIELD_NAME="field_${LONG_SUFFIX}"
EXPECTED_TOTAL=$(( FUNCTION_COUNT * (FUNCTION_COUNT + 1) / 2 ))

if [[ ! -x "$NAX_BIN" ]]; then
    echo "error: nax was not found at $NAX_BIN" >&2
    echo "       run scripts/bootstrap-nax.sh or set NAX_ROOT/NAX_BIN" >&2
    exit 2
fi
for tool in objcopy python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: $tool is required for the string-table dedup test" >&2
        exit 2
    fi
done

mkdir -p "$ROOT/build-linux"
WORK_DIR="$(mktemp -d "$ROOT/build-linux/nax-strtable-dedup.XXXXXX")"
cleanup() {
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

python3 - "$WORK_DIR/probe.n" "$FUNCTION_COUNT" "$LONG_SUFFIX" <<'PY'
import sys

output = sys.argv[1]
count = int(sys.argv[2])
suffix = sys.argv[3]

lines = [
    "import reflect",
    "import fmt",
    "",
    "type probe_t = struct {",
    f"    int field_{suffix}",
    "}",
    "",
]
for index in range(1, count + 1):
    lines.append(f"fn fn_{index:04d}_{suffix}():int {{ return {index} }}")
lines.extend([
    "",
    "fn main():void! {",
    f"    var probe = probe_t{{ field_{suffix}: 1 }}",
    "    var reflected = reflect.typeof(probe) catch err {",
    "        println('reflect-failed')",
    "        return",
    "    }",
    "    println('field=', reflected.fields[0].name)",
    "    var total = 0",
])
for index in range(1, count + 1):
    lines.append(f"    total += fn_{index:04d}_{suffix}()")
lines.extend([
    "    println('total=', total)",
    "}",
])
with open(output, "w", encoding="utf-8") as handle:
    handle.write("\n".join(lines) + "\n")
PY

cd "$ROOT"
NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build "$WORK_DIR/probe.n" \
    -o "$WORK_DIR/probe-dedup" >"$WORK_DIR/build-dedup.log" 2>&1
NAX_ROOT="$NAX_ROOT" NAX_STRTABLE_DEDUP=0 "$NAX_BIN" build "$WORK_DIR/probe.n" \
    -o "$WORK_DIR/probe-compat" >"$WORK_DIR/build-compat.log" 2>&1

"$WORK_DIR/probe-dedup" >"$WORK_DIR/dedup.out" 2>"$WORK_DIR/dedup.err"
"$WORK_DIR/probe-compat" >"$WORK_DIR/compat.out" 2>"$WORK_DIR/compat.err"
if ! diff -u "$WORK_DIR/compat.out" "$WORK_DIR/dedup.out"; then
    echo "error: dedup changed program output" >&2
    exit 1
fi
if ! grep -qx "field= $FIELD_NAME" "$WORK_DIR/dedup.out"; then
    echo "error: reflected field name was not resolved from the string table" >&2
    cat "$WORK_DIR/dedup.out" >&2
    exit 1
fi
if ! grep -qx "total= $EXPECTED_TOTAL" "$WORK_DIR/dedup.out"; then
    echo "error: generated program total mismatch; expected $EXPECTED_TOTAL" >&2
    cat "$WORK_DIR/dedup.out" >&2
    exit 1
fi

objcopy --dump-section .nstrtable="$WORK_DIR/dedup.nstrtable" "$WORK_DIR/probe-dedup"
objcopy --dump-section .nstrtable="$WORK_DIR/compat.nstrtable" "$WORK_DIR/probe-compat"

python3 - "$WORK_DIR/dedup.nstrtable" "$WORK_DIR/compat.nstrtable" \
    "$FIELD_NAME" "$FUNCTION_COUNT" <<'PY'
import sys

dedup_path, compat_path, field_name, function_count = sys.argv[1:5]
function_count = int(function_count)


def parse(path):
    data = open(path, "rb").read()
    if not data or data[-1:] != b"\0":
        raise SystemExit(f"{path}: string table is not NUL-terminated")
    parts = data.split(b"\0")
    parts.pop()
    if any(part == b"" for part in parts):
        raise SystemExit(f"{path}: string table contains an empty string")
    return data, parts


dedup_data, dedup_parts = parse(dedup_path)
compat_data, compat_parts = parse(compat_path)
dedup_distinct = len(set(dedup_parts))
compat_distinct = len(set(compat_parts))
dedup_duplicates = len(dedup_parts) - dedup_distinct
compat_duplicates = len(compat_parts) - compat_distinct

if dedup_duplicates != 0:
    raise SystemExit(
        f"dedup table still has {dedup_duplicates} duplicate instances"
    )
if dedup_distinct != len(dedup_parts):
    raise SystemExit("dedup table distinct count does not match instances")
if compat_duplicates == 0:
    raise SystemExit("NAX_STRTABLE_DEDUP=0 unexpectedly produced no duplicates")
if len(dedup_data) >= len(compat_data):
    raise SystemExit("dedup table did not shrink relative to the compat table")

capacity = 1024
reallocs = 0
while capacity < len(dedup_data):
    capacity *= 2
    reallocs += 1
if reallocs < 8:
    raise SystemExit(
        f"test only forced {reallocs} string-table reallocs; need at least 8"
    )

field = field_name.encode()
field_dedup = sum(1 for part in dedup_parts if part == field)
field_compat = sum(1 for part in compat_parts if part == field)
if field_dedup != 1:
    raise SystemExit(f"dedup field name appears {field_dedup} times, expected 1")
if field_compat <= 1:
    raise SystemExit("compat table did not duplicate the reflected field name")

path_dedup = sum(1 for part in dedup_parts if part.endswith(b"probe.n"))
path_compat = sum(1 for part in compat_parts if part.endswith(b"probe.n"))
if path_dedup != 1:
    raise SystemExit(f"dedup relpath appears {path_dedup} times, expected 1")
if path_compat <= path_dedup:
    raise SystemExit("compat table did not duplicate the source relpath")

fn_one_dedup = sum(1 for part in dedup_parts if b"fn_0001_" in part)
fn_one_compat = sum(1 for part in compat_parts if b"fn_0001_" in part)
if fn_one_dedup != 1:
    raise SystemExit(f"dedup fn target appears {fn_one_dedup} times, expected 1")
if fn_one_compat <= fn_one_dedup:
    raise SystemExit("compat table did not duplicate the fn target")

print(
    "strtable-dedup-test: "
    f"reallocs={reallocs} "
    f"dedup_bytes={len(dedup_data)} "
    f"dedup_instances={len(dedup_parts)} "
    f"dedup_distinct={dedup_distinct} "
    f"compat_bytes={len(compat_data)} "
    f"compat_instances={len(compat_parts)} "
    f"compat_distinct={compat_distinct} "
    f"compat_duplicates={compat_duplicates}"
)
PY

echo "strtable-dedup-test PASS (functions=$FUNCTION_COUNT total=$EXPECTED_TOTAL)"
