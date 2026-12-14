#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if [[ ! -x "$ROOT/.toolchain/nax-src/build/nax" ]]; then
    "$ROOT/scripts/bootstrap-nax.sh"
fi

source "$ROOT/scripts/lib.sh"
NAX_ROOT="${NAX_ROOT:-$ROOT/.toolchain/nax-src}"
NAX_BIN="${NAX_BIN:-$NAX_ROOT/build/nax}"

if [[ ! -x "$NAX_BIN" ]]; then
    echo "error: nax was not found at $NAX_BIN" >&2
    exit 2
fi

tests=(
    tests/openui_renderer/openui_renderer.n
    tests/openui_stream/openui_stream.n
)
if [[ $# -gt 0 ]]; then
    tests=("$@")
fi

for path in "${tests[@]}"; do
    naxui_run_nax_test_suite "$path"
done
