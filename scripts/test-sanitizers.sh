#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CC="${CC:-gcc}"
BUILD_DIR="${NAXUI_SANITIZER_BUILD_DIR:-$ROOT/build-fuzz}"
ITERATIONS="${1:-${NAXUI_FUZZ_ITERS:-20000}}"

mkdir -p "$BUILD_DIR"

CFLAGS=(
    -std=c11
    -O1
    -g
    -fno-omit-frame-pointer
    -fsanitize=address,undefined
    -fno-sanitize-recover=all
    -pthread
    -Wall
    -Wextra
)
LINK_FLAGS=(-fsanitize=address,undefined -lm -pthread)

echo "== build image decode fuzz harness =="
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/tests/fuzz/image_decode_fuzz.c" \
    -o "$BUILD_DIR/image_decode_fuzz.o"
"$CC" "${CFLAGS[@]}" -w -I"$ROOT/native" \
    -c "$ROOT/native/image.c" \
    -o "$BUILD_DIR/image.o"
"$CC" -fsanitize=address,undefined -g \
    "$BUILD_DIR/image_decode_fuzz.o" "$BUILD_DIR/image.o" \
    "${LINK_FLAGS[@]}" -o "$BUILD_DIR/image_decode_fuzz"

echo "== build image cache lifecycle smoke =="
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/tests/fuzz/image_cache_test.c" \
    -o "$BUILD_DIR/image_cache_test.o"
"$CC" -fsanitize=address,undefined -g \
    "$BUILD_DIR/image_cache_test.o" "$BUILD_DIR/image.o" \
    "${LINK_FLAGS[@]}" -o "$BUILD_DIR/image_cache_test"

echo "== build image async lifecycle smoke =="
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/tests/fuzz/image_async_test.c" \
    -o "$BUILD_DIR/image_async_test.o"
"$CC" -fsanitize=address,undefined -g \
    "$BUILD_DIR/image_async_test.o" "$BUILD_DIR/image.o" \
    "${LINK_FLAGS[@]}" -o "$BUILD_DIR/image_async_test"

echo "== build concurrent image worker-init smoke =="
"$CC" "${CFLAGS[@]}" -Werror -DNAXUI_IMAGE_TEST_HOOKS -I"$ROOT/native" \
    -c "$ROOT/tests/fuzz/image_async_init_test.c" \
    -o "$BUILD_DIR/image_async_init_test.o"
"$CC" "${CFLAGS[@]}" -w -DNAXUI_IMAGE_TEST_HOOKS -I"$ROOT/native" \
    -c "$ROOT/native/image.c" \
    -o "$BUILD_DIR/image_init_hooks.o"
"$CC" -fsanitize=address,undefined -g \
    "$BUILD_DIR/image_async_init_test.o" "$BUILD_DIR/image_init_hooks.o" \
    "${LINK_FLAGS[@]}" -o "$BUILD_DIR/image_async_init_test"

echo "== build platform image-hook latch smoke =="
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/tests/fuzz/platform_hook_test.c" \
    -o "$BUILD_DIR/platform_hook_test.o"
"$CC" "${CFLAGS[@]}" -w -ffunction-sections -fdata-sections \
    -I"$ROOT/native" -c "$ROOT/native/platform.c" \
    -o "$BUILD_DIR/platform_hook.o"
"$CC" -fsanitize=address,undefined -g \
    "$BUILD_DIR/platform_hook_test.o" "$BUILD_DIR/platform_hook.o" \
    "${LINK_FLAGS[@]}" -Wl,--gc-sections -o "$BUILD_DIR/platform_hook_test"

echo "== build diagnostics smoke =="
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    "$ROOT/tests/fuzz/diagnostics_smoke.c" "$ROOT/native/diagnostics.c" \
    -fsanitize=address,undefined -g \
    -o "$BUILD_DIR/diagnostics_smoke"
"$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -I"$ROOT/native" \
    "$ROOT/tests/fuzz/diagnostics_smoke.c" "$ROOT/native/diagnostics.c" \
    -o "$BUILD_DIR/diagnostics_crash"

echo "== build transform arithmetic smoke =="
"$CC" "${CFLAGS[@]}" -Werror \
    "$ROOT/tests/smoke/win_transform_smoke.c" \
    -fsanitize=address,undefined -g \
    -o "$BUILD_DIR/win_transform_smoke"

echo "== build clipboard codec/transaction smoke =="
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/tests/fuzz/clipboard_codec_test.c" \
    -o "$BUILD_DIR/clipboard_codec_test.o"
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/native/clipboard.c" \
    -o "$BUILD_DIR/clipboard.o"
"$CC" "${CFLAGS[@]}" -Werror -I"$ROOT/native" \
    -c "$ROOT/native/clipboard_codec.c" \
    -o "$BUILD_DIR/clipboard_codec.o"
"$CC" "${CFLAGS[@]}" -w -DNAXUI_TEST_NO_DSO_HANDLE -I"$ROOT/native" \
    -c "$ROOT/native/portable.c" \
    -o "$BUILD_DIR/clipboard_portable.o"
"$CC" -fsanitize=address,undefined -g \
    "$BUILD_DIR/clipboard_codec_test.o" "$BUILD_DIR/clipboard.o" \
    "$BUILD_DIR/clipboard_codec.o" "$BUILD_DIR/clipboard_portable.o" \
    "${LINK_FLAGS[@]}" -o "$BUILD_DIR/clipboard_codec_test"

export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:abort_on_error=1:strict_string_checks=1}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1}"

echo "== run image decode fuzz (${ITERATIONS} iterations) =="
"$BUILD_DIR/image_decode_fuzz" "$ITERATIONS"
echo "== run image cache lifecycle smoke =="
"$BUILD_DIR/image_cache_test"
echo "== run image async lifecycle smoke =="
"$BUILD_DIR/image_async_test"
echo "== run concurrent image worker-init smoke =="
"$BUILD_DIR/image_async_init_test"
echo "== run platform image-hook latch smoke =="
"$BUILD_DIR/platform_hook_test"
echo "== run diagnostics smoke =="
"$BUILD_DIR/diagnostics_smoke"
echo "== run crash-report smoke =="
CRASH_LOG="$BUILD_DIR/naxui-crash.log"
: > "$CRASH_LOG"
set +e
NAXUI_CRASH_LOG="$CRASH_LOG" NAXUI_BACKTRACE=0 \
    "$BUILD_DIR/diagnostics_crash" --crash >/dev/null 2>&1
CRASH_STATUS=$?
set -e
if [[ "$CRASH_STATUS" -eq 0 ]]; then
    echo "error: crash smoke exited successfully" >&2
    exit 1
fi
if ! grep -q '\[naxui\]\[fatal\] signal' "$CRASH_LOG"; then
    echo "error: crash report was not written to $CRASH_LOG" >&2
    exit 1
fi
if ! grep -q 'crash report complete' "$CRASH_LOG"; then
    echo "error: crash report was incomplete: $CRASH_LOG" >&2
    exit 1
fi
echo "crash-report-smoke: signal status=$CRASH_STATUS"
echo "== run transform arithmetic smoke =="
"$BUILD_DIR/win_transform_smoke"
echo "== run clipboard codec/transaction smoke =="
"$BUILD_DIR/clipboard_codec_test"

echo "sanitizer checks passed"
