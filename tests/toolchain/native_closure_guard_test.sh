#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NAX_ROOT="${NAX_ROOT:-$ROOT/.toolchain/nax-src}"
NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"
GUARD="$ROOT/scripts/ci/check-native-closure-roots.py"

if [[ ! -x "$NAX_BIN" ]]; then
    echo "error: nax was not found at $NAX_BIN" >&2
    echo "       run scripts/bootstrap-nax.sh or set NAX_ROOT/NAX_BIN" >&2
    exit 2
fi
for tool in cc ar nm python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: $tool is required for the native closure guard test" >&2
        exit 2
    fi
done

WORK="$(mktemp -d "${TMPDIR:-/tmp}/naxui-native-guard.XXXXXX")"
cleanup() {
    rm -rf "$WORK"
}
trap cleanup EXIT

cat >"$WORK/probe.n" <<'EOF'
#linkid native_guard_probe
fn native_guard_probe():int {
    return 7
}

fn main() {
    println(native_guard_probe())
}
EOF

cat >"$WORK/positive.c" <<'EOF'
extern int native_guard_probe(void);
void *native_guard_reference = (void *) &native_guard_probe;
EOF

cat >"$WORK/negative.c" <<'EOF'
extern unsigned long strlen(const char *);
void *native_guard_reference = (void *) &strlen;
EOF

cc -c "$WORK/positive.c" -o "$WORK/positive.o"
cc -c "$WORK/negative.c" -o "$WORK/negative.o"
ar rcs "$WORK/positive.a" "$WORK/positive.o"
ar rcs "$WORK/negative.a" "$WORK/negative.o"

guard() {
    python3 "$GUARD" \
        --nax-source "$WORK/probe.n" \
        --nax-bin "$NAX_BIN" \
        --nax-root "$NAX_ROOT" \
        --project-root "$WORK" \
        --cache-dir "$WORK/cache" \
        "$@"
}

echo "== negative: no native reference to a Nax-defined symbol =="
guard --native-input "$WORK/negative.a"

echo "== positive: native reference to a pruned Nax symbol must abort =="
set +e
guard --native-input "$WORK/positive.a" >"$WORK/positive.log" 2>&1
status=$?
set -e
cat "$WORK/positive.log"
if [[ "$status" -ne 1 ]]; then
    echo "error: guard exited $status for the positive case; expected 1" >&2
    exit 1
fi
if ! grep -q 'native_guard_probe' "$WORK/positive.log"; then
    echo "error: guard did not name the offending symbol" >&2
    exit 1
fi

echo "native closure-root guard test PASS (negative=0 positive=1)"
