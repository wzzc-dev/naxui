#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NAX_ROOT="${NAX_ROOT:-$ROOT/.toolchain/nax-src}"
NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"
OUTPUT_DIR="${1:-$ROOT/build-macos/binary-size}"
OBJ_DIR="${NAXUI_MACOS_OBJ_DIR:-$ROOT/build-macos/obj-binary-size}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "error: macOS is required to build the NaxUI arm64 Mach-O size artifacts" >&2
    exit 2
fi
if [[ ! -x "$NAX_BIN" ]]; then
    echo "error: nax was not found at $NAX_BIN" >&2
    echo "       run scripts/bootstrap-nax.sh (or set NAX_ROOT/NAX_BIN)" >&2
    exit 2
fi

mkdir -p "$OBJ_DIR" "$OUTPUT_DIR"

xcrun clang -arch arm64 -fobjc-arc -fblocks -O2 -Wall -Wextra \
    -Wno-unused-parameter -c "$ROOT/native/macos.m" -o "$OBJ_DIR/macos.o"
xcrun clang -arch arm64 -O2 -Wall -Wextra \
    -c "$ROOT/native/glyph_atlas.c" -o "$OBJ_DIR/glyph_atlas.o"
xcrun clang -arch arm64 -O2 -Wall -Wextra \
    -c "$ROOT/native/image.c" -o "$OBJ_DIR/image.o"
xcrun clang -arch arm64 -O2 -Wall -Wextra \
    -c "$ROOT/native/platform.c" -o "$OBJ_DIR/platform.o"
xcrun clang -arch arm64 -O2 -Wall -Wextra \
    -c "$ROOT/native/diagnostics.c" -o "$OBJ_DIR/diagnostics.o"

LINK_FLAGS="$OBJ_DIR/macos.o $OBJ_DIR/glyph_atlas.o $OBJ_DIR/image.o $OBJ_DIR/platform.o $OBJ_DIR/diagnostics.o -framework Cocoa -framework Carbon -framework CoreText -framework ImageIO -framework IOSurface -framework Metal -framework QuartzCore -framework ServiceManagement -framework UserNotifications -lobjc"

cd "$ROOT"
NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build --target darwin_arm64 \
    -o "$OUTPUT_DIR/native_counter" --ldflags "$LINK_FLAGS" \
    examples/native_counter/native_counter.n
NAX_STRTABLE_DEDUP=0 NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build --target darwin_arm64 \
    -o "$OUTPUT_DIR/native_counter-nodedup" --ldflags "$LINK_FLAGS" \
    examples/native_counter/native_counter.n

for binary in "$OUTPUT_DIR/native_counter" "$OUTPUT_DIR/native_counter-nodedup"; do
    file "$binary"
    file "$binary" | grep -F "Mach-O 64-bit executable arm64"
done

stat -f 'dedup=%z' "$OUTPUT_DIR/native_counter"
stat -f 'compat=%z' "$OUTPUT_DIR/native_counter-nodedup"
