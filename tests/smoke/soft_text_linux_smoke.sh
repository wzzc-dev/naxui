#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/scripts/lib.sh"
naxui_init_linux_build

OUT_DIR="${NAXUI_SOFT_TEXT_OUT_DIR:-$ROOT/build-linux/soft-text-smoke}"
PROBE="$OUT_DIR/soft_text_probe"
DIRECT_PROBE="$OUT_DIR/direct_text_bitmap_probe"
mkdir -p "$OUT_DIR"

LIBCAIRO="$(naxui_resolve_library libcairo.so.2 NAXUI_LIBCAIRO)"
gcc -std=c11 -O2 -fPIC -Wall -Wextra -Werror \
    -I "$ROOT/native" \
    "$ROOT/tests/smoke/direct_text_bitmap_probe.c" "$ROOT/native/text.c" \
    "$ROOT/native/glyph_atlas.c" \
    "$LIBCAIRO" -ldl -lm -o "$DIRECT_PROBE"
"$DIRECT_PROBE" >"$OUT_DIR/direct_text_bitmap.out" \
    2>"$OUT_DIR/direct_text_bitmap.err" || {
    cat "$OUT_DIR/direct_text_bitmap.out"
    cat "$OUT_DIR/direct_text_bitmap.err" >&2
    exit 1
}
# The glyph atlas is opt-in (NAXUI_TEXT_GLYPH_ATLAS=1); the same probe must
# stay pixel-identical when it serves the bitmaps.
NAXUI_TEXT_GLYPH_ATLAS=1 "$DIRECT_PROBE" >"$OUT_DIR/direct_text_bitmap_atlas.out" \
    2>"$OUT_DIR/direct_text_bitmap_atlas.err" || {
    cat "$OUT_DIR/direct_text_bitmap_atlas.out"
    cat "$OUT_DIR/direct_text_bitmap_atlas.err" >&2
    exit 1
}
cat "$OUT_DIR/direct_text_bitmap.out"
cat "$OUT_DIR/direct_text_bitmap.err" >&2
cat "$OUT_DIR/direct_text_bitmap_atlas.out"
cat "$OUT_DIR/direct_text_bitmap_atlas.err" >&2

NAXUI_BUILD_SUPPORT_BINARIES=0 \
NAXUI_LINUX_NATIVE_DIR="$OUT_DIR/native" \
    "$ROOT/scripts/build-native.sh" \
    "$ROOT/examples/soft_text_probe/soft_text_probe.n" "$PROBE"

PROBE_OUT="$OUT_DIR/probe.out"
PROBE_ERR="$OUT_DIR/probe.err"
STATUS=0
if "$PROBE" >"$PROBE_OUT" 2>"$PROBE_ERR"; then
    STATUS=0
else
    STATUS=$?
fi
cat "$PROBE_OUT"
if [[ "$STATUS" -ne 0 ]]; then
    cat "$PROBE_ERR" >&2
    exit "$STATUS"
fi
