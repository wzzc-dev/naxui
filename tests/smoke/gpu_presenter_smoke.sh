#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/scripts/lib.sh"
naxui_init_linux_build

OUT_DIR="${NAXUI_GPU_PRESENTER_OUT_DIR:-$ROOT/build-linux/gpu-presenter-smoke}"
mkdir -p "$OUT_DIR"

"$ROOT/scripts/build-gpu.sh" \
    "$ROOT/examples/gpu_presenter/gpu_presenter.n" "$OUT_DIR/gpu_presenter"
"$ROOT/scripts/build-gpu.sh" \
    "$ROOT/examples/gpu_presenter_ref/gpu_presenter_ref.n" "$OUT_DIR/gpu_presenter_ref"

cd "$OUT_DIR"
"$OUT_DIR/gpu_presenter" >"$OUT_DIR/presenter.out" 2>"$OUT_DIR/presenter.err"
cat "$OUT_DIR/presenter.out"
cat "$OUT_DIR/presenter.err" >&2
grep -Eq 'frames=\{\} full=\{\} damaged=\{\} skipped=\{\} last_area=\{\} last_rects=\{\} 3 1 1 1 [0-9]+ 1' \
    "$OUT_DIR/presenter.out" || {
    echo "FAIL: presenter stats did not show 3 frames (1 full, 1 damaged, 1 skipped)" >&2
    exit 1
}
"$OUT_DIR/gpu_presenter_ref" >"$OUT_DIR/ref.out" 2>"$OUT_DIR/ref.err"
cat "$OUT_DIR/ref.out"
cat "$OUT_DIR/ref.err" >&2

python3 - "$OUT_DIR/gpu-presenter-damaged.png" "$OUT_DIR/gpu-presenter-ref.png" <<'PY'
import sys
from PIL import Image

ref = Image.open(sys.argv[2]).convert('RGBA')
dmg = Image.open(sys.argv[1]).convert('RGBA')
if ref.size != dmg.size:
    raise SystemExit(f'FAIL: size mismatch {ref.size} vs {dmg.size}')
rp, dp = ref.load(), dmg.load()
diffs = [(x, y) for y in range(ref.height) for x in range(ref.width)
         if rp[x, y] != dp[x, y]]
if diffs:
    raise SystemExit(
        f'FAIL: damaged frame differs from full frame in {len(diffs)} pixels '
        f'at {diffs[:5]}')
print('PASS: GPU damage frame is pixel-identical to a full frame')
PY

echo "artifacts=$OUT_DIR"
