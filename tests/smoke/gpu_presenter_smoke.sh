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
import struct
import zlib


def decode_rgba(path):
    """Decode an 8-bit RGB/RGBA non-interlaced PNG to raw RGBA bytes."""
    with open(path, 'rb') as handle:
        data = handle.read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise SystemExit(f'FAIL: {path} is not a PNG')
    pos, width, height, bit_depth, color_type = 8, 0, 0, 0, 0
    idat = bytearray()
    while pos < len(data):
        (length,) = struct.unpack('>I', data[pos:pos + 4])
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            width, height, bit_depth, color_type = struct.unpack(
                '>IIBB', chunk[:10])
        elif kind == b'IDAT':
            idat += chunk
        elif kind == b'IEND':
            break
        pos += 12 + length
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color_type]
    if bit_depth != 8:
        raise SystemExit(f'FAIL: {path} bit depth {bit_depth} not supported')
    stride = width * channels
    raw = zlib.decompress(bytes(idat))
    rows = []
    prev = bytearray(stride)
    offset = 0
    for _ in range(height):
        filter_type = raw[offset]
        offset += 1
        line = bytearray(raw[offset:offset + stride])
        offset += stride
        if filter_type == 1:
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 0xff
        elif filter_type == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xff
        elif filter_type == 3:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + (left + prev[i]) // 2) & 0xff
        elif filter_type == 4:
            for i in range(stride):
                a = line[i - channels] if i >= channels else 0
                b = prev[i]
                c = prev[i - channels] if i >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pred) & 0xff
        rows.append(bytes(line))
        prev = line
    rgba = bytearray()
    for row in rows:
        for i in range(width):
            px = row[i * channels:(i + 1) * channels]
            if channels == 4:
                rgba += px
            elif channels == 3:
                rgba += px + b'\xff'
            elif channels == 2:
                rgba += px[:1] * 3 + px[1:2]
            elif color_type == 0:
                rgba += px * 3 + b'\xff'
            else:
                raise SystemExit(f'FAIL: {path} palette PNG not supported')
    return width, height, bytes(rgba)


rw, rh, ref = decode_rgba(sys.argv[2])
dw, dh, dmg = decode_rgba(sys.argv[1])
if (rw, rh) != (dw, dh):
    raise SystemExit(f'FAIL: size mismatch {(rw, rh)} vs {(dw, dh)}')
diffs = [i // 4 for i in range(0, len(ref), 4) if ref[i:i + 4] != dmg[i:i + 4]]
if diffs:
    first = diffs[0]
    raise SystemExit(
        f'FAIL: damaged frame differs from full frame in {len(diffs)} pixels; '
        f'first at pixel {first} ({first % rw}, {first // rw}) '
        f'ref={list(ref[first * 4:first * 4 + 4])} '
        f'dmg={list(dmg[first * 4:first * 4 + 4])}')
print('PASS: GPU damage frame is pixel-identical to a full frame')
PY

echo "artifacts=$OUT_DIR"
