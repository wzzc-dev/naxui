#!/usr/bin/env bash
set -euo pipefail

EXPERIMENTS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BENCH="$(dirname "$EXPERIMENTS")"
ROOT="$(cd "$BENCH/../.." && pwd)"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/naxui-ui-experiment.XXXXXX")"
APP_PID=""
HISTORICAL_TREE=""
BASELINE_COMMIT="0514f3d73027e7bf6d0aec0676f0a59d39e3abb2"
HISTORICAL_RUNNER="3ffc892769d63d7be3aa0b0c8eddc4a771e894c5"
if [[ -x /opt/homebrew/bin/brew ]]; then
    eval "$(/opt/homebrew/bin/brew shellenv)"
fi
if [[ -x /usr/local/go/bin/go ]]; then
    PATH="/usr/local/go/bin:$PATH"
fi
export PATH
cleanup() {
    if [[ -n "$APP_PID" ]]; then
        kill "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
    fi
    if [[ -n "$HISTORICAL_TREE" ]]; then
        git -C "$ROOT" worktree remove --force "$HISTORICAL_TREE" 2>/dev/null || true
    fi
    rm -rf "$WORK"
}
trap cleanup EXIT

prepare_historical_tree() {
    HISTORICAL_TREE="$WORK/source"
    git -C "$ROOT" worktree add --detach "$HISTORICAL_TREE" "$BASELINE_COMMIT" >&2
    historical_bench="$HISTORICAL_TREE/benchmarks/ui"
    # Restore the runner and compiler bootstrap for the archived four-scene apps.
    git -C "$ROOT" archive "$HISTORICAL_RUNNER" -- \
        benchmarks/ui/{run.sh,run-recorded.sh,extend-runner.py,validate-results.py} \
        benchmarks/ui/{bootstrap-nax-macos.sh,build-naxui-macos.sh,ui.n,naxui-frames.m} |
        tar -x -C "$HISTORICAL_TREE"
    cp -R "$EXPERIMENTS" "$historical_bench/"
}

case "${1:-}" in
    baseline|idle)
        if [[ "$1" == baseline ]]; then
            output="${2:?pass an output directory}"
        fi
        prepare_historical_tree
        cp "$EXPERIMENTS/baseline/ui.n.txt" "$historical_bench/ui.n"
        cp "$EXPERIMENTS/baseline/naxui-frames.m.txt" "$historical_bench/naxui-frames.m"
        expected="c188a81eebdb9652c323c0dc0e668d585faa9518c3472749a28af267283f97a6"
        actual="$(cat "$historical_bench/ui.n" "$historical_bench/naxui-frames.m" | shasum -a 256 | awk '{print $1}')"
        [[ "$actual" == "$expected" ]]
        toolchains="${NAX_TOOLCHAIN_DIR:-$ROOT/.toolchain}"
        export NAX_ROOT="${NAXUI_BENCH_LEGACY_NAX_ROOT:-$toolchains/nax-src}"
        export NAX_BIN="$NAX_ROOT/build/nax"
        if [[ ! -x "$NAX_BIN" ]]; then
            NAX_TOOLCHAIN_DIR="$toolchains" "$HISTORICAL_TREE/scripts/bootstrap-nax.sh" >&2
        fi
        if [[ "$1" == baseline ]]; then
            "$historical_bench/run-recorded.sh" "$output" "${@:3}"
        else
            "$historical_bench/run.sh" -build-dir "$WORK/bin" >&2
            (cd "$HISTORICAL_TREE" && git apply --no-index "$EXPERIMENTS/idle-poll.diff")
            "$historical_bench/run.sh" -only naxui -build-dir "$WORK/idle" >&2
            mv "$WORK/idle/naxui" "$WORK/bin/naxui-idle-experiment"
            caffeinate -di python3 "$EXPERIMENTS/idle-probe.py" "$WORK"
        fi
        ;;
    background-ab|layout-row-ab)
        output="${2:?pass an output directory}"
        records="$BENCH/results/macmini-2026-12-09/records"
        if [[ "$1" == background-ab ]]; then
            revision="$records/background-ab/1-damage/implementation.diff.gz"
        else
            revision="$records/layout-row-ab/1-optimized-list/implementation.diff.gz"
        fi
        prepare_historical_tree
        gzip -dc "$revision" | (cd "$HISTORICAL_TREE" && git apply --no-index -)
        export NAX_TOOLCHAIN_DIR="${NAX_TOOLCHAIN_DIR:-$ROOT/.toolchain}"
        "$historical_bench/experiments/$1.sh" "$output"
        ;;
    wrap)
        xcrun clang -O2 -framework CoreText -framework CoreFoundation \
            "$EXPERIMENTS/wrap-probe.c" -o "$WORK/wrap-probe"
        "$WORK/wrap-probe"
        ;;
    wrap-native)
        xcrun clang -O2 -fobjc-arc -fblocks -Wno-deprecated-declarations \
            -c "$ROOT/native/macos.m" -o "$WORK/macos.o"
        xcrun clang -O2 -c "$ROOT/native/glyph_atlas.c" -o "$WORK/glyph_atlas.o"
        xcrun clang -O2 -DNAXUI_TEST_NATIVE_WRAP \
            "$EXPERIMENTS/wrap-probe.c" "$WORK/macos.o" "$WORK/glyph_atlas.o" \
            -framework Cocoa -framework Carbon -framework CoreText -framework ImageIO \
            -framework IOSurface -framework Metal -framework QuartzCore -framework ServiceManagement \
            -framework UserNotifications -o "$WORK/wrap-probe"
        "$WORK/wrap-probe" "${@:2}"
        ;;
    background|a11y-reuse|present-reuse|present-poc|grid-gpu-poc|list-scroll-poc)
        xcrun clang -O2 -Wno-deprecated-declarations -fobjc-arc -fblocks \
            "$EXPERIMENTS/$1-check.m" "$ROOT/native/glyph_atlas.c" \
            "$ROOT/native/platform.c" \
            -framework Cocoa -framework Carbon -framework CoreText -framework ImageIO \
            -framework IOSurface -framework Metal -framework QuartzCore -framework ServiceManagement \
            -framework UserNotifications -o "$WORK/$1-check"
        if [[ "$1" == grid-gpu-poc ]]; then
            variants=(verify reference gpu buffered buffered-no-poll buffered-offscreen
                      buffered-offscreen buffered-no-poll buffered gpu reference)
            if [[ $# -gt 1 ]]; then variants=("${@:2}"); fi
            for variant in "${variants[@]}"; do
                "$WORK/$1-check" "$EXPERIMENTS/grid-gpu-poc.metal" "$variant"
            done
        elif [[ "$1" == list-scroll-poc ]]; then
            variants=(verify verify-surfaces verify-live reference surfaces surfaces-jumps reference-jumps
                      reference-jumps surfaces-jumps surfaces reference)
            if [[ $# -gt 1 ]]; then variants=("${@:2}"); fi
            for variant in "${variants[@]}"; do
                "$WORK/$1-check" "$variant"
            done
        elif [[ "$1" == present-poc ]]; then
            for variant in current retained-sync retained-async retained-async retained-sync current; do
                "$WORK/$1-check" "$variant"
            done
        else
            "$WORK/$1-check"
        fi
        ;;
    idle-wake|refresh-granularity)
        probe="$1"
        toolchains="${NAX_TOOLCHAIN_DIR:-$ROOT/.toolchain}"
        export NAX_ROOT="${NAX_ROOT:-$toolchains/weekly.2026.51/nax}"
        export NAX_BIN="${NAX_BIN:-$NAX_ROOT/bin/nax}"
        if [[ ! -x "$NAX_BIN" ]]; then "$BENCH/bootstrap-nax-macos.sh" "$toolchains"; fi
        if [[ "$probe" == "refresh-granularity" ]]; then
            NAXUI_BUILD_SUPPORT_BINARIES=1 NAXUI_COPY_RUN_BINARIES=0 \
                NAXUI_MACOS_SMOKE_OUTPUT="$WORK/$probe-smoke" \
                NAXUI_MACOS_SNAPSHOT_OUTPUT="$WORK/snapshot" \
                NAXUI_MACOS_PROTOCOLS_OUTPUT="$WORK/protocols" \
                "$ROOT/scripts/build-native-macos.sh" "$EXPERIMENTS/$probe.n" "$WORK/$probe"
            export NAXUI_MACOS_CONTROL_FILE="$WORK/controls.txt"
            touch "$NAXUI_MACOS_CONTROL_FILE"
            probe="$probe-smoke"
        else
            NAXUI_BUILD_SUPPORT_BINARIES=0 \
                "$ROOT/scripts/build-native-macos.sh" "$EXPERIMENTS/$probe.n" "$WORK/$probe"
        fi
        python3 - "$WORK/$probe" <<'PY'
import os
from pathlib import Path
import subprocess
import sys

binary = sys.argv[1]
subprocess.run([binary], check=True, timeout=45)
if Path(binary).name == "refresh-granularity-smoke":
    Path(os.environ["NAXUI_MACOS_CONTROL_FILE"]).write_text("")
    subprocess.run([binary], env=dict(os.environ, NAXUI_PROBE_REACTIVE="1"), check=True, timeout=45)
PY
        if [[ "$probe" == refresh-granularity-smoke ]]; then
            python3 "$EXPERIMENTS/retained-controls.py" "$WORK/$probe" "${NAXUI_STRUCTURE_OUTPUT:-$WORK/structure}"
        fi
        ;;
    profile)
        scene="${2:?pass a scene: counter, list, grid, or document}"
        output="${3:?pass an output directory}"
        case "$scene" in
            counter|list|grid|document) ;;
            *) printf 'Unknown NaxUI benchmark scene: %s\n' "$scene" >&2; exit 2 ;;
        esac
        mkdir -p "$output"
        "$BENCH/run.sh" -only naxui -build-dir "$WORK/bin" >&2
        BENCH_WARMUP="${BENCH_WARMUP:-2}" BENCH_FRAMES="${BENCH_FRAMES:-600}" \
            "$WORK/bin/naxui" "$scene" -_NS_4445425547 NO \
            > "$output/naxui-$scene.log" 2>&1 &
        APP_PID=$!
        sleep 2
        /usr/bin/sample "$APP_PID" 6 2 -file "$output/naxui-$scene.sample.txt"
        ;;
    verify)
        output="${2:?pass an output directory}"
        mkdir -p "$output"
        output="$(cd "$output" && pwd)"
        toolchains="${NAX_TOOLCHAIN_DIR:-$ROOT/.toolchain}"
        export NAX_ROOT="${NAX_ROOT:-$toolchains/weekly.2026.51/nax}"
        export NAX_BIN="${NAX_BIN:-$NAX_ROOT/bin/nax}"
        if [[ ! -x "$NAX_BIN" ]]; then "$BENCH/bootstrap-nax-macos.sh" "$toolchains"; fi
        "$NAX_BIN" --version | tee "$output/compiler.txt"
        "$EXPERIMENTS/run.sh" session > "$output/display-before.txt"
        NAXUI_MACOS_AQUA_SMOKE=0 "$ROOT/scripts/test-nax-macos.sh" \
            > "$output/unit.log" 2>&1
        python3 - "$output/unit.log" <<'PY'
from pathlib import Path
import re
import sys

log = Path(sys.argv[1]).read_text()
suites = re.findall(r"^== tests/.* ==$", log, re.M)
passed = re.findall(r"^All (\d+) tests? passed\.$", log, re.M)
if not suites or len(suites) != len(passed) or re.search(r"\bFAILED\b", log):
    sys.exit(f"Check the Nax test results in {sys.argv[1]}")
print(f"Passed {sum(map(int, passed))} Nax tests in {len(suites)} suites.")
PY
        "$EXPERIMENTS/run.sh" wrap-native 2>&1 | tee "$output/wrap-native.log"
        "$EXPERIMENTS/run.sh" background 2>&1 | tee "$output/background.log"
        "$EXPERIMENTS/run.sh" a11y-reuse 2>&1 | tee "$output/a11y-reuse.log"
        "$EXPERIMENTS/run.sh" idle-wake > "$output/idle-wake.log" 2>&1
        NAXUI_STRUCTURE_OUTPUT="$output/structure" "$EXPERIMENTS/run.sh" refresh-granularity > "$output/refresh-granularity.log" 2>&1
        for example in native_counter multiwindow tooltip overlays; do
            example_source="$ROOT/examples/$example/$example.n"
            if [[ "$example" == tooltip ]]; then
                example_source="$ROOT/examples/tooltip/native.n"
            fi
            NAXUI_MACOS_SMOKE_OUTPUT="$WORK/$example-smoke" \
                NAXUI_MACOS_SNAPSHOT_OUTPUT="$WORK/snapshot" \
                NAXUI_MACOS_PROTOCOLS_OUTPUT="$WORK/protocols" \
                "$ROOT/scripts/build-native-macos.sh" \
                "$example_source" "$WORK/$example" \
                > "$output/$example-build.log" 2>&1
        done
        (cd "$WORK" && ./protocols) > "$output/protocols.log" 2>&1
        python3 "$EXPERIMENTS/window-controls.py" "$output/in-process" \
            --counter "$WORK/native_counter-smoke" \
            --multiwindow "$WORK/multiwindow-smoke" \
            --tooltip "$WORK/tooltip-smoke" \
            --overlays "$WORK/overlays-smoke" | tee "$output/in-process.log"
        "$ROOT/scripts/build-portable-macos.sh" \
            "$ROOT/examples/native_counter/native_counter.n" "$WORK/portable" \
            > "$output/portable.log" 2>&1
        "$EXPERIMENTS/run.sh" session > "$output/display-after.txt"
        ;;
    session)
        xcrun clang -O2 -fobjc-arc -Wno-deprecated-declarations \
            -framework AppKit -framework CoreGraphics -framework CoreVideo \
            "$EXPERIMENTS/display-check.m" -o "$WORK/display-check"
        "$WORK/display-check"
        ;;
    *)
        printf 'Usage: %s {idle|idle-wake|refresh-granularity|wrap|wrap-native|background|a11y-reuse|present-reuse|present-poc|grid-gpu-poc [VARIANT ...]|list-scroll-poc [VARIANT ...]|session|baseline OUTPUT_DIRECTORY [OPTIONS]|background-ab OUTPUT_DIRECTORY|layout-row-ab OUTPUT_DIRECTORY|verify OUTPUT_DIRECTORY|profile SCENE OUTPUT_DIRECTORY}\n' "$0" >&2
        exit 2
        ;;
esac
