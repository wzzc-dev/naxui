#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/scripts/lib.sh"
naxui_init_linux_build

cd "$ROOT"
OUT="${NAXUI_PERF_CORE_BIN:-$ROOT/build-linux/perf_core}"
mkdir -p "$(dirname "$OUT")"

NAX_ROOT="$NAX_ROOT" "$NAX_BIN" build tests/perf_core/perf_core.n -o "$OUT"
"$OUT"
