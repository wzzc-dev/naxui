# MyGo, NaxUI, GPUI and CPUI benchmarks

[Historical four-framework results, December 13, 2026](results/macmini-2026-12-13-weekly51-unified/README.md) · [Raw samples](results/macmini-2026-12-13-weekly51-unified/records/samples.json) · [Runner](run-recorded.sh)

The archived 192 samples were collected from a working tree based on `e0516db` plus local changes, later saved as `8115401`. The reproduction commands measure the checked-out source. The [integration checks against main](results/macmini-2026-12-13-weekly51-scroll/README.md) cover the updated X-mode implementation, including 420 frame comparisons and native input checks.

The four applications use the same native-window workload and macOS process
sampler. We adapted the [MyGo suite](https://github.com/egoist/mygo/tree/904a74239c5fb0b0d1843abaf6d5aa7c485f3912/benchmarks)
and [CPUI scenarios](https://github.com/DEEIX-AI/cpui/blob/638eed7d53a919abb87050f67c29e1450f68acbb/tools/cpui-bench/src/main.rs)
to one specification. Startup, idle, binary size and the 100,000-row scroll
are measured once per workload. The default run covers 16 scenes, four
frameworks and three interleaved rounds, for 192 process samples.

| Scene | Content size in points | Workload |
| --- | --- | --- |
| `counter` | 360 × 260 | Startup and idle with a count and three working buttons |
| `idlelist` | 800 × 600 | Startup and idle with the list below at offset zero |
| `list` | 800 × 600 | 100,000 virtual rows, 40 pt high, three labels per row, 8 pt per frame |
| `grid` | 800 × 600 | 30 × 20 cells, 40 × 20 pt each. Update every number and derive its background from the new value |
| `document` | 800 × 600 | 40 paragraphs of 70 seeded words. Wrap at `round(600 + 150 × sin(frame / 30))` pt including padding |
| `tree` | 800 × 600 | Expanded view of 100 folders with 100 files each, 10,100 virtual rows, 24 pt high, 8 pt per frame |
| `select` | 800 × 600 | 1,000 options, 28 pt high. Alternate the highlight between the second and third rows |
| `textarea` | 800 × 600 | Virtual view of 10,000 lines, 20 pt high. Update the fifth line with the same string as `typing` |
| `arabic` | 800 × 600 | Three Arabic, Hebrew and English paragraphs with digits, combining marks and a changing frame suffix |
| `cards` | 800 × 600 | 200 virtual rounded cards, 112 pt high, two labels, 7 pt per frame |
| `hover` | 800 × 600 | Alternate the highlighted button in a two-button form |
| `typing` | 800 × 600 | Set a single-line field to `frame % 24` copies of `字` |
| `repaint` | 800 × 600 | Alternate the form background between white and `#f3f4f6` |
| `largelist` | 1600 × 900 | Same scroll and row content as `list` |
| `largefull` | 1600 × 900 | Same scroll as `largelist`, also alternating the background every frame |
| `largecards` | 1600 × 900 | Same scroll and card content as `cards` |

### What the comparison measures

The runner builds release apps, launches each counter once to warm the OS
cache, then runs one process at a time in MyGo, GPUI, NaxUI, CPUI order for
each scene. The first 20 animation frames warm up the app. The following 120
intervals supply FPS, P50, P95, P99 and maximum frame interval. Percentiles
use zero-based `floor(n × p)` in sorted order. Each reported value is the
median of three per-run statistics. JSON also retains their low and high.

- **Startup** runs from process launch to the later of the app's `ready` marker and the first on-screen window observed by the runner. MyGo marks ready in `OnReadyToShow`, GPUI on the next frame, NaxUI after the first presentation and CPUI after the first UI pass.
- **Idle** uses a five-second settling period followed by a five-second sample. The startup peak is the physical footprint high-water mark read two seconds into settling. The runner also records final footprint, process CPU ms/s and frame markers received during the sample. One fully occupied CPU core is 1,000 ms/s.
- **Animation** CPU is the process user plus system CPU delta between `start` and `done`, divided by 120. macOS `proc_pid_rusage` covers all app threads. Peak footprint covers process launch through the last sample. WindowServer and GPU execution are outside the CPU metric.
- **Frame markers** are MyGo's recorder `Draw`, GPUI's `Render`, CPUI's first `App::ui` pass per elapsed timestamp and NaxUI's Metal presentation wrapper. These intervals include pacing and scheduling. The callbacks occur at different pipeline stages, so they cannot establish pixel-to-display latency or isolated render time.
- **Size** is the release executable containing the complete suite. The Rust apps use committed Cargo lockfiles. GPUI uses runtime shaders when the Xcode Metal tools are unavailable.

### How the upstream cases map to this suite

The shared workloads exercise rendering after deterministic state changes.
`hover`, `typing`, `select` and `textarea` drive visual state directly. They
exclude OS event dispatch, IME, caret handling and native control logic.
The tree starts expanded. Cards use rounded backgrounds without shadows.
`repaint` and `largefull` deliberately change visible colors and allow each
renderer to choose its damage strategy. The two idle windows cover CPUI's idle
checks. The Mac mini desktop fits a 1600 × 900 pt large window at 2×. CPUI's
2764 × 1660 pt offscreen 6K buffers, forced RGB subpixel mode and offscreen
budgets are specific to its renderer. This report uses the large visible
windows and default font rasterization on all four frameworks.

[MyGo app](frameworks/mygo/main.go) · [NaxUI app](ui.n) · [GPUI app](frameworks/gpui/src/main.rs) · [CPUI app](frameworks/cpui/src/main.rs) · [Rust fixtures and recorder](frameworks/common.rs)

The MyGo and GPUI apps and common Rust helpers are adapted from the pinned
MyGo benchmarks under the [MyGo MIT license](frameworks/LICENSE-MyGo).

## Earlier performance reports

- [Original NaxUI, MyGo and GPUI baseline](results/macmini-2026-12-09/README.md)
- [List and dashboard hotspots](results/macmini-2026-12-10-main/README.md)
- [Virtual-row layout and painting](results/macmini-2026-12-10-static/README.md)
- [Numeric shaping and glyph atlas](results/macmini-2026-12-10-numeric-rendering/README.md)
- [Retained-frame reuse and GPU dashboard](results/macmini-2026-12-10-frame-reuse/README.md#gpu-生成仪表盘数字和背景)
- [List composition and dashboard interaction](results/macmini-2026-12-10-composition/README.md)
- [Production rendering and accessibility checks](results/macmini-2026-12-10-production-rendering/README.md)
- [Document reflow proof of concept](results/macmini-2026-12-10-document-reflow/README.md)
- [Production document reflow](results/macmini-2026-12-10-document-production/README.md)
- [Coordinate-based document reflow](results/macmini-2026-12-11-document-coordinates/README.md)
- [Document CPU and GPU profile](results/macmini-2026-12-11-document-profile/README.md)
- [Paragraph and background reuse](results/macmini-2026-12-11-document-pipeline/README.md)
- [Current counter, list and grid table](results/macmini-2026-12-11-scenes/README.md)
- [weekly.2026.51 idle CPU comparison](results/macmini-2026-12-13-weekly51-idle/README.md)
- [Libuv event-loop pump proof of concept](results/macmini-2026-12-11-libuv-pump/README.md)
- [Refresh-granularity measurements](results/macmini-2026-12-10-refresh-granularity/README.md)
- [Retained bindings and three-framework throughput](results/macmini-2026-12-10-retained/README.md)
- [X-mode layout, paint and text results](results/macmini-2026-12-10-x-ui/README.md)
- [Signal-capture measurements](results/macmini-2026-12-10-signal-capture/README.md)
- [X mode and ARM64 instruction measurements](results/macmini-2026-12-10-x-mode/README.md)

## Run on macOS arm64

The benchmark downloads a checksum-verified Nax `weekly.2026.51` release archive.
`NAX_ROOT` and `NAX_BIN` can select another installed compiler. Go selects the
version requested by the pinned MyGo checkout. GPUI uses its committed Cargo
lockfile and selects runtime shader compilation when Xcode's `metal` and
`metallib` tools are unavailable. [Nax release](https://github.com/naxlang/nax/releases/tag/weekly.2026.51)

On the Mac mini, export its proxy within the same SSH shell that runs the
benchmark. Leave the desktop unlocked and use the same display mode for each
comparison.

```sh
ssh macmini
cd ~/Code/naxui-ui-benchmark/naxui-src
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export no_proxy=localhost,127.0.0.1,::1 NO_PROXY=localhost,127.0.0.1,::1

./benchmarks/ui/run-recorded.sh build-macos/ui-benchmark
python3 benchmarks/ui/report.py build-macos/ui-benchmark/results.json
```

For a short check of all 64 combinations, use the following command.

```sh
./benchmarks/ui/run-recorded.sh build-macos/ui-smoke -runs 1 -warmup 3 -frames 5 -idle 100ms
```

To reproduce the historical baseline, build the apps or run a single scene, use the corresponding command below.

```sh
./benchmarks/ui/experiments/run.sh baseline build-macos/ui-baseline
./benchmarks/ui/run.sh -build-dir build-macos/ui-benchmark-bins
./benchmarks/ui/run.sh -only naxui -scene document -runs 1 -warmup 5 -frames 20
```

`run-recorded.sh` captures the complete log, JSON result, normalized samples,
source diff, toolchain and display state. The JSON records the NaxUI source
and workload hashes. The script checks the console session before and after
measurement. `--allow-locked` permits a diagnostic run when paired with
`-only naxui`. App frame intervals vary with display cadence and callback
scheduling. Use the median and per-round range to interpret p99 over 120
frames.

`NAXUI_BENCH_WORKDIR` selects the MyGo checkout cache. Direct calls to `run.sh`
accept `NAXUI_BENCH_OUTPUT` to set the output JSON path. The benchmark attempts
Apple `strip -x` and records the linked executable's size when stripping fails.

## Reproduce the performance and correctness probes

```sh
./benchmarks/ui/experiments/run.sh session
./benchmarks/ui/experiments/run.sh profile document build-macos/ui-profile
./benchmarks/ui/experiments/run.sh wrap-native
./benchmarks/ui/experiments/run.sh background
./benchmarks/ui/experiments/run.sh background-ab build-macos/background-ab
./benchmarks/ui/experiments/run.sh layout-row-ab build-macos/layout-row-ab
./benchmarks/ui/experiments/run.sh idle-wake
./benchmarks/ui/experiments/run.sh refresh-granularity
./benchmarks/ui/experiments/run.sh verify build-macos/ui-validation
./benchmarks/ui/experiments/run.sh idle > build-macos/idle.json 2> build-macos/idle.log
```

`wrap-native` compares the production breakpoints with independent Core Text
measurements, including bold text, punctuation, narrow rows and shared Unicode
paths. `background` compares complete Core Graphics rasters with the pixels
uploaded to Metal across eight frames, including repeated backgrounds, clipped
color changes, overlapping rounded rectangles and a changing 600-cell grid.
`idle-wake` exercises background signal delivery, same-thread coroutine
scheduling, toast expiry and idle shutdown in a native window.
`refresh-granularity` counts native view evaluations, layout measurements and
binding evaluations across two windows. It exercises a background write,
coalesced writes to fixed-size text, intrinsic text reflow, an in-process
native click and an explicit refresh of both windows.

`baseline` and `idle` check out `0514f3d` in a temporary worktree and use its
source-built compiler and archived benchmark workload.
`NAXUI_BENCH_LEGACY_NAX_ROOT` selects an existing source build.
`background-ab` and `layout-row-ab` also restore the recorded implementation
patches from the report before running the historical comparisons.
`wrap` runs the standalone Core Text timing probe.

`verify` records the unit suites, the wrap and background probes, native macOS
protocols, and interaction checks for the counter, multiple windows, tooltips
and overlays. It uses native windows and sends test events from inside the
process through the smoke build.

For the headless image comparison, run `./scripts/build-native-macos.sh` in
the baseline and candidate worktrees, then run each `build-macos/macos_snapshot`
binary from its own output directory. Compare the two generated
`naxui-native-macos.png` files with `cmp`. Use the source-built `weekly.2026.49`
compiler for `0514f3d`, and either that compiler or `weekly.2026.51` for the
candidate. The [snapshot log](results/macmini-2026-12-09/records/pr-verification/snapshot.log)
records the dimensions and checksums.

To revalidate a saved run against its console log, use the following command.

```sh
python3 ./benchmarks/ui/validate-results.py results.json run.log --samples-output samples.json
```

The repository includes reproductions for the bundled Mach-O linker issue, the test failure exit status issue, and the `quote` identifier compatibility change. [Mach-O linker](issues/nax-weekly-2026-50-darwin-strip.md) · [Test exit status](issues/nax-weekly-2026-50-test-exit-status.md) · [`quote` identifier](issues/nax-weekly-2026-50-quote-identifier.md)
