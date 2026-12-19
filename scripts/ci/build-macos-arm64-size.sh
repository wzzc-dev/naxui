#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NAX_ROOT="${NAX_ROOT:-$ROOT/.toolchain/nax-src}"
NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"
OUTPUT_DIR="${1:-$ROOT/build-macos/binary-size}"
OBJ_DIR="${NAXUI_MACOS_OBJ_DIR:-$ROOT/build-macos/obj-binary-size}"
EVIDENCE_DIR="${NAXUI_BINARY_SIZE_EVIDENCE_DIR:-$ROOT/test-results/binary-size}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "error: macOS is required to build the NaxUI arm64 Mach-O size artifacts" >&2
    exit 2
fi
if [[ ! -x "$NAX_BIN" ]]; then
    echo "error: nax was not found at $NAX_BIN" >&2
    echo "       run scripts/bootstrap-nax.sh (or set NAX_ROOT/NAX_BIN)" >&2
    exit 2
fi

mkdir -p "$OBJ_DIR" "$OUTPUT_DIR" "$EVIDENCE_DIR"
rm -f "$EVIDENCE_DIR"/*-strip.log

if [[ "$(uname -m)" == "x86_64" ]]; then
    export NAXUI_ALLOW_MACOS_X86_64_CROSS=1
fi
export NAX_ROOT NAX_BIN
export NAXUI_BENCH_REQUIRE_STRIP=1
export NAXUI_BENCH_SYSTEM_LD=1

NAX_VERSION="$("$NAX_BIN" --version 2>&1)"
cat > "$EVIDENCE_DIR/build-commands.txt" <<EOF
host=$(uname -s) $(uname -m)
compiler=$NAX_BIN
compiler_version=$NAX_VERSION
git_commit=$(git -C "$ROOT" rev-parse HEAD)

benchmark dedup:
NAXUI_BENCH_SYSTEM_LD=1 NAXUI_BENCH_LINKED_OUTPUT=$OUTPUT_DIR/ui-benchmark.linked NAXUI_BENCH_REQUIRE_STRIP=1 $ROOT/benchmarks/ui/build-naxui-macos.sh $OUTPUT_DIR/ui-benchmark

benchmark compatibility:
NAX_STRTABLE_DEDUP=0 NAXUI_BENCH_SYSTEM_LD=1 NAXUI_BENCH_LINKED_OUTPUT=$OUTPUT_DIR/ui-benchmark-nodedup.linked NAXUI_BENCH_REQUIRE_STRIP=1 $ROOT/benchmarks/ui/build-naxui-macos.sh $OUTPUT_DIR/ui-benchmark-nodedup

system linker:
APPLE_LD=$(xcrun --find ld) (used only to make the pinned toolchain's Mach-O output compatible with Apple strip -x)

native_counter dedup:
$NAX_BIN build --target darwin_arm64 -o $OUTPUT_DIR/native_counter --ldflags "<Cocoa shim objects and frameworks>" $ROOT/examples/native_counter/native_counter.n

native_counter compatibility:
NAX_STRTABLE_DEDUP=0 $NAX_BIN build --target darwin_arm64 -o $OUTPUT_DIR/native_counter-nodedup --ldflags "<Cocoa shim objects and frameworks>" $ROOT/examples/native_counter/native_counter.n
EOF

NAXUI_BENCH_LINKED_OUTPUT="$OUTPUT_DIR/ui-benchmark.linked" \
    NAXUI_BENCH_STRIP_LOG="$EVIDENCE_DIR/ui-benchmark-strip.log" \
    "$ROOT/benchmarks/ui/build-naxui-macos.sh" "$OUTPUT_DIR/ui-benchmark"

NAX_STRTABLE_DEDUP=0 \
    NAXUI_BENCH_LINKED_OUTPUT="$OUTPUT_DIR/ui-benchmark-nodedup.linked" \
    NAXUI_BENCH_STRIP_LOG="$EVIDENCE_DIR/ui-benchmark-nodedup-strip.log" \
    "$ROOT/benchmarks/ui/build-naxui-macos.sh" "$OUTPUT_DIR/ui-benchmark-nodedup"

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
xcrun clang -arch arm64 -O2 -Wall -Wextra \
    -c "$ROOT/native/clipboard.c" -o "$OBJ_DIR/clipboard.o"
xcrun clang -arch arm64 -O2 -Wall -Wextra \
    -c "$ROOT/native/clipboard_codec.c" -o "$OBJ_DIR/clipboard_codec.o"

LINK_FLAGS="$OBJ_DIR/macos.o $OBJ_DIR/glyph_atlas.o $OBJ_DIR/image.o $OBJ_DIR/platform.o $OBJ_DIR/diagnostics.o $OBJ_DIR/clipboard.o $OBJ_DIR/clipboard_codec.o -framework Cocoa -framework Carbon -framework CoreText -framework ImageIO -framework IOSurface -framework Metal -framework QuartzCore -framework ServiceManagement -framework UserNotifications -lobjc"

cd "$ROOT"
NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build --target darwin_arm64 \
    -o "$OUTPUT_DIR/native_counter" --ldflags "$LINK_FLAGS" \
    examples/native_counter/native_counter.n
NAX_STRTABLE_DEDUP=0 NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build --target darwin_arm64 \
    -o "$OUTPUT_DIR/native_counter-nodedup" --ldflags "$LINK_FLAGS" \
    examples/native_counter/native_counter.n

for binary in \
    "$OUTPUT_DIR/ui-benchmark.linked" \
    "$OUTPUT_DIR/ui-benchmark" \
    "$OUTPUT_DIR/ui-benchmark-nodedup.linked" \
    "$OUTPUT_DIR/ui-benchmark-nodedup" \
    "$OUTPUT_DIR/native_counter" \
    "$OUTPUT_DIR/native_counter-nodedup"; do
    file "$binary"
    file "$binary" | grep -F "Mach-O 64-bit executable arm64"
done

stat -f 'ui-benchmark.linked=%z' "$OUTPUT_DIR/ui-benchmark.linked"
stat -f 'ui-benchmark.stripped=%z' "$OUTPUT_DIR/ui-benchmark"
stat -f 'ui-benchmark-nodedup.linked=%z' "$OUTPUT_DIR/ui-benchmark-nodedup.linked"
stat -f 'ui-benchmark-nodedup.stripped=%z' "$OUTPUT_DIR/ui-benchmark-nodedup"
stat -f 'native_counter.linked=%z' "$OUTPUT_DIR/native_counter"
stat -f 'native_counter-nodedup.linked=%z' "$OUTPUT_DIR/native_counter-nodedup"
