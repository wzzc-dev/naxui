#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
if [[ -x /opt/homebrew/bin/brew ]]; then
    eval "$(/opt/homebrew/bin/brew shellenv)"
fi
if [[ -x /usr/local/go/bin/go ]]; then
    PATH="/usr/local/go/bin:$PATH"
fi
if [[ -d "$HOME/.cargo/bin" ]]; then
    PATH="$HOME/.cargo/bin:$PATH"
fi
export PATH
UPSTREAM_COMMIT="904a74239c5fb0b0d1843abaf6d5aa7c485f3912"
BENCH_WORKDIR="${NAXUI_BENCH_WORKDIR:-${HOME}/.cache/naxui-ui-benchmark}"
unset CARGO_TARGET_DIR
MYGO_ROOT="$BENCH_WORKDIR/mygo"
RESULT_DIR="$ROOT/benchmarks/ui/results"
STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUTPUT="${NAXUI_BENCH_OUTPUT:-$RESULT_DIR/macmini-$STAMP.json}"
[[ "$OUTPUT" = /* ]] || OUTPUT="$PWD/$OUTPUT"
TOOLCHAIN_DIR="${NAX_TOOLCHAIN_DIR:-$ROOT/.toolchain}"
NAX_ROOT="${NAX_ROOT:-$TOOLCHAIN_DIR/weekly.2026.51/nax}"
NAX_BIN="${NAX_BIN:-$NAX_ROOT/bin/nax}"

if [[ ! -x "$NAX_BIN" ]]; then
    "$ROOT/benchmarks/ui/bootstrap-nax-macos.sh" "$TOOLCHAIN_DIR"
fi

if [[ -d "$MYGO_ROOT/.git" ]]; then
    if [[ "$(git -C "$MYGO_ROOT" rev-parse HEAD)" != "$UPSTREAM_COMMIT" ]]; then
        git -C "$MYGO_ROOT" fetch --depth 1 origin "$UPSTREAM_COMMIT"
        git -C "$MYGO_ROOT" checkout --detach "$UPSTREAM_COMMIT"
    fi
elif [[ -f "$MYGO_ROOT/go.mod" ]]; then
    if [[ "$(cat "$MYGO_ROOT/.naxui-source-commit" 2>/dev/null || true)" != "$UPSTREAM_COMMIT" ]]; then
        printf 'MyGo source at %s is not the pinned commit %s.\n' \
            "$MYGO_ROOT" "$UPSTREAM_COMMIT" >&2
        exit 2
    fi
else
    mkdir -p "$BENCH_WORKDIR"
    git clone https://github.com/egoist/mygo.git "$MYGO_ROOT"
    git -C "$MYGO_ROOT" fetch --depth 1 origin "$UPSTREAM_COMMIT"
    git -C "$MYGO_ROOT" checkout --detach "$UPSTREAM_COMMIT"
fi
python3 "$ROOT/benchmarks/ui/extend-runner.py" "$MYGO_ROOT"

mkdir -p "$RESULT_DIR" "$(dirname "$OUTPUT")"
export NAXUI_ROOT="$ROOT"
export NAX_ROOT
export NAX_BIN
export NAXUI_BENCH_BUILD="$ROOT/benchmarks/ui/build-naxui-macos.sh"
export NAXUI_BENCH_FRAMEWORKS="$ROOT/benchmarks/ui/frameworks"
export NAXUI_BENCH_MYGO_APP="$ROOT/benchmarks/ui/frameworks/mygo/main.go"
export NAXUI_BENCH_MYGO_COMMIT="$UPSTREAM_COMMIT"
export NAXUI_BENCH_CPUI_COMMIT="638eed7d53a919abb87050f67c29e1450f68acbb"
export NAXUI_BENCH_START_DIR="$PWD"
NAXUI_BENCH_GPUI_SHADERS="precompiled"
if ! xcrun --find metal >/dev/null 2>&1 || ! xcrun --find metallib >/dev/null 2>&1; then
    NAXUI_BENCH_GPUI_SHADERS="runtime"
fi
export NAXUI_BENCH_GPUI_SHADERS
NAXUI_VERSION="$(sed -n 's/^version = "\([^"]*\)"/\1/p' "$ROOT/package.toml")"
NAXUI_COMMIT="$(git -C "$ROOT" rev-parse HEAD)"
if [[ -n "$(git -C "$ROOT" status --porcelain -- core desktop native package.toml)" ]]; then
    NAXUI_COMMIT="${NAXUI_COMMIT}+dirty"
fi
NAXUI_SOURCE_HASH="$(
    cd "$ROOT"
    git ls-files --cached --others --exclude-standard -z -- core desktop native package.toml |
        xargs -0 shasum -a 256 | LC_ALL=C sort | shasum -a 256 | awk '{print $1}'
)"
NATIVE_SOURCE="${NAXUI_BENCH_NATIVE_SOURCE:-$ROOT/benchmarks/ui/naxui-frames.m}"
BENCH_SOURCE_FILES=("$ROOT/benchmarks/ui/ui.n" "$NATIVE_SOURCE")
if [[ -f "$ROOT/benchmarks/ui/grid_values.x" ]]; then
    BENCH_SOURCE_FILES+=("$ROOT/benchmarks/ui/grid_values.x")
fi
BENCH_SOURCE_HASH="$(cat "${BENCH_SOURCE_FILES[@]}" | shasum -a 256 | awk '{print $1}')"
UNIFIED_SOURCE_HASH="$(
    cd "$ROOT/benchmarks/ui"
    UNIFIED_SOURCE_FILES=(
        frameworks/common.rs frameworks/mygo/main.go
        frameworks/{cpui,gpui}/{Cargo.toml,Cargo.lock,src/main.rs}
        ui.n naxui-frames.m extend-runner.py run.sh \
        run-recorded.sh build-naxui-macos.sh bootstrap-nax-macos.sh \
        validate-results.py report.py experiments/run.sh
    )
    if [[ -f grid_values.x ]]; then
        UNIFIED_SOURCE_FILES+=(grid_values.x)
    fi
    shasum -a 256 "${UNIFIED_SOURCE_FILES[@]}" | shasum -a 256 | awk '{print $1}'
)"
NAX_COMPILER_VERSION="$("$NAX_BIN" --version)"
if [[ -n "${NAXUI_BENCH_SYSTEM_LOG:-}" ]]; then
    {
        (cd "$MYGO_ROOT" && go version)
        rustc --version
        cargo --version
        echo "$NAX_COMPILER_VERSION"
    } >> "$NAXUI_BENCH_SYSTEM_LOG"
fi
export NAXUI_BENCH_VERSION="NaxUI $NAXUI_VERSION @ $NAXUI_COMMIT, implementation-source=$NAXUI_SOURCE_HASH, benchmark-source=$BENCH_SOURCE_HASH, unified-suite-source=$UNIFIED_SOURCE_HASH, $NAX_COMPILER_VERSION"
export GOTOOLCHAIN="${GOTOOLCHAIN:-auto}"

cd "$MYGO_ROOT"
exec go run ./benchmarks/naxui-run -only mygo,gpui,naxui,cpui -out "$OUTPUT" \
    -runs 3 -warmup 20 -frames 120 "$@"
