#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
HERE="$ROOT/docs/evidence/linux-typography-20261215"
OUT="${TMPDIR:-/tmp}/naxui-typography-probe"
LOG="$HERE/probe_text.log"

gcc -O2 -fPIC -Wall -Wextra \
    "$HERE/probe_text.c" "$ROOT/native/text.c" "$ROOT/native/glyph_atlas.c" \
    /lib/x86_64-linux-gnu/libcairo.so.2 -ldl -lm \
    -o "$OUT"

"$OUT" 2>&1 | tee "$LOG"
