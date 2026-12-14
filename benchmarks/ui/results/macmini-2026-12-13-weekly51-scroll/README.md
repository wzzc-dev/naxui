# Mac mini integration checks, December 13, 2026

The X-mode and retained rendering changes were integrated with `wzzc-dev/naxui` at `f3eb4d3`. The Mac mini ran macOS 26.5.2 on Apple M4 with Nax `weekly.2026.51`. The CLI counter and benchmark both linked as arm64 executables. [System](records/system.txt) · [Package layout check](records/nax-weekly-2026.51-package-import-check.md)

The pixel probe reads back both renderers at 800 × 600 points and 2× scale. Each pair includes 20 warmup frames and 120 measured frames. The probe compares the ordered frame numbers and BGRA hashes, and checks that the accelerated backend handled every measured frame.

| Workload | Matching frames | Standard renderer | Accelerated renderer |
| --- | ---: | --- | --- |
| Continuous list scroll | 140 / 140 | [Log](records/1-list-standard.log) | [Tiled list](records/1-list-retained.log) |
| List scroll with large jumps | 140 / 140 | [Log](records/1-list-jumps-standard.log) | [Tiled list](records/1-list-jumps-retained.log) |
| 600-cell dashboard | 140 / 140 | [Log](records/1-grid-standard.log) | [Metal decimal batch](records/1-grid-retained.log) |

Native input checks passed for scrolling, clicking row 203, rebuilding tiles after resize and switching to regular rendering. The dashboard click exposed `43.21` in the native accessibility tree on both Metal and Core Graphics. The long-document and CPU-batched dashboard smoke runs each completed 8 frames after 3 warmup frames.

The five Nax suites passed 167 tests in total. The 5,000-leaf single-edit case recorded 4,995 leaf hits. The widget suite compared mounted scroll offsets with a fresh layout, including the first 5-point scroll and a cache clear.

The two-window probe observed one view evaluation in the window reading a background signal and zero in the other window. Two writes to the same fixed-size text binding resulted in one read and zero layouts. A reactive click performed zero root evaluations, while the default window evaluated its view once. Moving the keyed text field preserved its focus and caret. Removing row B disposed its observer.

Readback and interaction checks exercise correctness. The [four-framework timing report](../macmini-2026-12-13-weekly51-unified/README.md) covers the earlier `8115401` implementation. Its 192 sample rows were checked against the original log.

## Reproduce from the repository root

Use an unlocked macOS desktop with `NAX_ROOT` and `NAX_BIN` set to the weekly.2026.51 toolchain. Choose fresh output directories for the pixel and input checks.

```sh
source scripts/lib.sh
for suite in tests/tests.n tests/widgets/widgets.n tests/layout_primitives/layout_primitives.n \
    tests/rtl_transform/rtl_transform.n tests/accessibility_labels/accessibility_labels.n
do
    naxui_run_nax_test_suite "$suite" || exit 1
done
NAXUI_BUILD_SHARED_BINARIES=0 ./benchmarks/ui/experiments/run.sh refresh-granularity
python3 benchmarks/ui/experiments/retained-render.py build-macos/pixels --pixels
python3 benchmarks/ui/experiments/retained-render.py build-macos/input --input
./benchmarks/ui/build-naxui-macos.sh "$PWD/build-macos/bench"
export BENCH_WARMUP=3 BENCH_FRAMES=8 NAXUI_BENCH_RETAINED_REPORT=1
./build-macos/bench document
NAXUI_BENCH_BATCH_GRID=1 ./build-macos/bench grid
records=benchmarks/ui/results/macmini-2026-12-13-weekly51-unified/records
python3 benchmarks/ui/validate-results.py "$records/results.json" "$records/run.log" --unified
```
