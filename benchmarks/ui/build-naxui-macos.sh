#!/usr/bin/env bash
set -euo pipefail

ROOT="${NAXUI_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}"
OUTPUT="${1:?pass the output executable path}"
NATIVE_SOURCE="${2:-$ROOT/benchmarks/ui/naxui-frames.m}"
LINKED_OUTPUT="${NAXUI_BENCH_LINKED_OUTPUT:-}"
OBJ_DIR="$(mktemp -d "${TMPDIR:-/tmp}/naxui-ui-bench.XXXXXX")"
trap 'rm -rf "$OBJ_DIR"' EXIT

source "$ROOT/scripts/lib.sh"
naxui_init_macos_build

CLANG_ARCH_ARGS=()
if [[ "$(uname -m)" != "arm64" ]]; then
    CLANG_ARCH_ARGS=(-arch arm64)
fi

LINKER_ARGS=()
if [[ "${NAXUI_BENCH_SYSTEM_LD:-0}" == "1" ]]; then
    # The pinned Nax bundled Darwin linker emits a Mach-O layout that Apple
    # strip -x rejects (benchmarks/ui/issues/nax-weekly-2026-50-darwin-strip.md).
    # Size evidence opts into Apple's linker so strip -x can produce the
    # artifact the benchmark's 13.04 MiB baseline was measured on.
    APPLE_LD="$(xcrun --find ld)"
    LINKER_ARGS=(--ld "$APPLE_LD")
    echo "NaxUI benchmark link uses Apple ld: $APPLE_LD"
fi

mkdir -p "$(dirname "$OUTPUT")"

xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -fobjc-arc -fblocks -O2 -Wall -Wextra -Wno-unused-parameter \
    -I "$ROOT/benchmarks/ui" -c "$NATIVE_SOURCE" -o "$OBJ_DIR/macos.o"
xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -O2 -Wall -Wextra -c "$ROOT/native/glyph_atlas.c" \
    -o "$OBJ_DIR/glyph_atlas.o"
xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -O2 -Wall -Wextra -c "$ROOT/native/image.c" \
    -o "$OBJ_DIR/image.o"
xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -O2 -Wall -Wextra -c "$ROOT/native/platform.c" \
    -o "$OBJ_DIR/platform.o"
xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -O2 -Wall -Wextra -c "$ROOT/native/diagnostics.c" \
    -o "$OBJ_DIR/diagnostics.o"
xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -O2 -Wall -Wextra -c "$ROOT/native/clipboard.c" \
    -o "$OBJ_DIR/clipboard.o"
xcrun clang ${CLANG_ARCH_ARGS[@]+"${CLANG_ARCH_ARGS[@]}"} \
    -O2 -Wall -Wextra -c "$ROOT/native/clipboard_codec.c" \
    -o "$OBJ_DIR/clipboard_codec.o"

LINK_FLAGS="$OBJ_DIR/diagnostics.o $OBJ_DIR/clipboard.o $OBJ_DIR/clipboard_codec.o $OBJ_DIR/macos.o $OBJ_DIR/glyph_atlas.o $OBJ_DIR/image.o $OBJ_DIR/platform.o -framework Cocoa -framework Carbon -framework CoreText -framework ImageIO -framework IOSurface -framework Metal -framework QuartzCore -framework ServiceManagement -framework UserNotifications -lobjc"
if [[ "${NAXUI_COMPILER_LIVENESS_ACTIVE:-1}" == "1" ]]; then
    python3 "$ROOT/scripts/ci/check-native-closure-roots.py" \
        --nax-source "$ROOT/benchmarks/ui/ui.n" \
        --native-input "$OBJ_DIR/diagnostics.o" \
        --native-input "$OBJ_DIR/macos.o" \
        --native-input "$OBJ_DIR/glyph_atlas.o" \
        --native-input "$OBJ_DIR/image.o" \
        --native-input "$OBJ_DIR/platform.o" \
        --native-input "$OBJ_DIR/clipboard.o" \
        --native-input "$OBJ_DIR/clipboard_codec.o" \
        --nax-bin "$NAX_BIN" \
        --nax-root "$NAX_ROOT" \
        --project-root "$ROOT" \
        --target darwin_arm64 \
        --cache-dir "$ROOT/build-macos/closure-guard"
fi
NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build --target darwin_arm64 \
	"${LINKER_ARGS[@]+"${LINKER_ARGS[@]}"}" \
	-o "$OUTPUT" --ldflags "$LINK_FLAGS" "$ROOT/benchmarks/ui/ui.n"
if [[ -n "$LINKED_OUTPUT" ]]; then
    mkdir -p "$(dirname "$LINKED_OUTPUT")"
    cp "$OUTPUT" "$LINKED_OUTPUT"
fi
STRIPPED_OUTPUT="$OUTPUT.stripped"
STRIP_LOG="${NAXUI_BENCH_STRIP_LOG:-$OBJ_DIR/strip.err}"
STRIP_STATUS=unstripped-fallback
if cp "$OUTPUT" "$STRIPPED_OUTPUT"; then
    if strip -x "$STRIPPED_OUTPUT" >/dev/null 2>"$STRIP_LOG"; then
        mv "$STRIPPED_OUTPUT" "$OUTPUT"
        STRIP_STATUS=stripped
        rm -f "$STRIP_LOG"
    else
        rm -f "$STRIPPED_OUTPUT"
        if [[ -s "$STRIP_LOG" ]]; then
            printf 'Apple strip -x failed: %s\n' "$(cat "$STRIP_LOG")" >&2
        fi
        if [[ "${NAXUI_BENCH_REQUIRE_STRIP:-0}" == "1" ]]; then
            echo "error: Apple strip -x failed; refusing to substitute the linked benchmark executable." >&2
            exit 1
        fi
        printf 'Apple strip could not process the Nax Mach-O output. The benchmark will use the release binary as linked.\n' >&2
        rm -f "$STRIP_LOG"
    fi
else
    rm -f "$STRIPPED_OUTPUT"
    if [[ "${NAXUI_BENCH_REQUIRE_STRIP:-0}" == "1" ]]; then
        echo "error: could not copy the Nax Mach-O output for Apple strip." >&2
        exit 1
    fi
    printf 'Could not copy the Nax Mach-O output for Apple strip; the benchmark will use the release binary as linked.\n' >&2
fi
if [[ -n "${NAXUI_STRIP_STATUS_FILE:-}" ]]; then
    printf '%s\n' "$STRIP_STATUS" >"$NAXUI_STRIP_STATUS_FILE"
fi

file "$OUTPUT"
stat -f 'NaxUI benchmark binary size %z bytes' "$OUTPUT"
