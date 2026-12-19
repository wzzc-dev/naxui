#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/scripts/lib.sh"
naxui_init_linux_build

OUT_DIR="${NAXUI_SOFT_TEXT_OUT_DIR:-$ROOT/build-linux/soft-text-smoke}"
PROBE="$OUT_DIR/soft_text_probe"
mkdir -p "$OUT_DIR"

NAXUI_BUILD_SUPPORT_BINARIES=0 \
NAXUI_LINUX_NATIVE_DIR="$OUT_DIR/native" \
    "$ROOT/scripts/build-native.sh" \
    "$ROOT/examples/soft_text_probe/soft_text_probe.n" "$PROBE"

"$PROBE"
