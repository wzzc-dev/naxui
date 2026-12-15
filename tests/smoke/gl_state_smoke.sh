#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/scripts/lib.sh"
naxui_require_linux_x86_64

CC="${CC:-gcc}"
LIBCAIRO="$(naxui_resolve_library libcairo.so.2 NAXUI_LIBCAIRO)"
TMP="$(mktemp -d "${TMPDIR:-/tmp}/naxui-gl-state.XXXXXX")"
BIN="$TMP/gl_state_smoke"
OUT="$TMP/stdout.log"
ERR="$TMP/stderr.log"

cleanup() {
    if [[ "${NAXUI_KEEP_GL_STATE_TMP:-0}" != "1" ]]; then
        rm -rf "$TMP"
    fi
}
trap cleanup EXIT

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

echo "== build GL per-window state smoke =="
"$CC" -O2 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    -Wno-unused-variable -DNAXUI_TEST_HOOKS -DNAXUI_TEST_NO_DSO_HANDLE \
    -I"$ROOT/native" -I"$ROOT/third_party" \
    -o "$BIN" "$ROOT/tests/smoke/gl_state_smoke.c" \
    "$ROOT/native/gl.c" "$ROOT/native/image.c" \
    "$LIBCAIRO" -ldl -lm

echo "== run GL per-window state smoke =="
set +e
"$BIN" >"$OUT" 2>"$ERR"
status=$?
set -e
cat "$OUT"
cat "$ERR" >&2
[[ "$status" -eq 0 ]] || fail "GL state smoke exited $status"

grep -Fq 'gl_state state=ok active=0' "$OUT" \
    || fail "missing final GL state readout"
grep -Eq 'gl_state two_windows_bytes=[1-9][0-9]* text_max=[1-9][0-9]* image_max=[1-9][0-9]*' "$OUT" \
    || fail "missing two-window byte readout"

echo "PASS: per-window GL state is allocated, isolated, released, and budgeted"
echo "artifacts=$TMP"
