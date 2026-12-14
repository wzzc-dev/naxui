#!/usr/bin/env bash
set -euo pipefail

REPORT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$REPORT/../../../.." && pwd)"
OUTPUT="${1:?pass a new output directory}"
mkdir "$OUTPUT"
OUTPUT="$(cd "$OUTPUT" && pwd)"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/naxui-document-pipeline.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

cd "$ROOT"
for variant in before text final; do
    mkdir "$WORK/$variant"
    tar --exclude=benchmarks/ui/results -cf - package.toml naxui.n core native desktop \
        headless web webview third_party scripts tests benchmarks/ui \
        | tar -xf - -C "$WORK/$variant"
done
mkdir -p "$WORK/common/native"
gzip -dc "$REPORT/records/native-common.n.gz" > "$WORK/common/native/native.n"
for variant in before text final; do
    cp "$WORK/common/native/native.n" "$WORK/$variant/native/native.n"
done
for variant in before text; do
    gzip -dc "$REPORT/records/background.diff.gz" | (cd "$WORK/$variant" && git apply --reverse)
done
gzip -dc "$REPORT/records/text.diff.gz" | (cd "$WORK/before" && git apply --reverse)
(cd "$WORK" && shasum -a 256 -c "$REPORT/records/sources.sha256")

printf '#define NAXUI_BENCH_RETAINED_VERIFY 1\n#include "naxui-frames.m"\n' > "$WORK/pixels.m"
for variant in before text final; do
    (
        cd "$WORK/$variant"
        ./benchmarks/ui/build-naxui-macos.sh "$WORK/bin/$variant"
        ./benchmarks/ui/build-naxui-macos.sh "$WORK/bin/$variant-pixels" "$WORK/pixels.m"
    ) > "$OUTPUT/build-$variant.log" 2>&1
done
(cd "$WORK" && shasum -a 256 bin/*) > "$OUTPUT/binaries.sha256"

export NAXUI_BENCH_RETAINED_REPORT=1
for pair in 'before text text-ab' 'text final background-ab' 'before final total-ab'; do
    read -r old new label <<< "$pair"
    options=(--mixed-pixels)
    if [[ "$label" == total-ab ]]; then options=(--phase timing); fi
    caffeinate -di python3 "$WORK/final/benchmarks/ui/experiments/document-reflow-production.py" \
        "$OUTPUT/$label" "$WORK/bin/$old" "$WORK/bin/$new" "${options[@]}"
done
for variant in text final; do
    caffeinate -di python3 "$WORK/$variant/benchmarks/ui/experiments/frame-stages.py" \
        "$OUTPUT/$variant-stages" --scene document --blocks 1 --document-details
done

cd "$WORK/final"
caffeinate -di ./benchmarks/ui/experiments/run.sh background > "$OUTPUT/background.log" 2>&1
./benchmarks/ui/experiments/run.sh wrap-native --paragraph-parity > "$OUTPUT/break-parity.log" 2>&1
for suite in layout_primitives alignment widgets accessibility_labels; do
    "$NAX_BIN" test "tests/$suite/$suite.n" > "$OUTPUT/test-$suite.log" 2>&1
done
