# NaxUI Week 2 — lazy layout caches — 2026-12-16

## Summary

This slice removes the fixed layout-cache cost measured in Week 1 without
lowering the maximum capacities or changing cache semantics.

- The tracked-layout path table now starts at 256 entries and doubles at 50%
  load, up to the existing 131,072-entry maximum.
- The measure and leaf caches now start at 256 entries and double at 50% load,
  up to the existing 32,768-entry maximum. Measure probing, revision checks,
  accounting and full-table replacement are unchanged. The leaf cache stays
  four-way set associative and keeps its capacity divisible by four.
- `layout_cache_stats_t` exposes live path size/capacity plus live measure and
  leaf capacity. The opt-in `NAXUI_MEMORY_TRACE=1` lines now print
  `layout_path=<size>/<capacity>`; default output is unchanged.
- Linux Cairo counter results: snapshot max RSS **46,080 → 34,048 KiB**
  (−26.1%), window `VmHWM` **71,856 → 36,660 KiB** (−35,196 KiB, −49.0%),
  first-window-paint malloc **39,647,712 → 3,903,696 bytes** (−90.1%),
  and the 64 MiB Nax arena idle RSS **38,396 → 3,776 KiB**.
- The measured window peak is **35.80 MiB**, below the 38 MiB target. The
  lazy-path-only experiment from Week 1 was 50,156 KiB; this slice's combined
  lazy path/measure/leaf build is 36,660–37,732 KiB across runs.
- `tests/tests.n` is **127/127**, including five new focused lazy-cache tests;
  `tests/smoke/native_smoke.sh` passes, including trace default/opt-in checks.

This is a Linux/Cairo result. macOS, GTK+GL memory, Wayland and Web were not
measured in this slice and are not claimed.

## Revision and environment

| Item | Value |
| --- | --- |
| Repository | `/home/chuang/orca/workspaces/NaxUI/layout-cache` |
| Base commit | `4c99b7f` (`wzzc-dev/naxui-memory-attribution`, PR #148) |
| Base subject | `feat(native): add opt-in startup memory trace` |
| Dispatch-time `main` | `06746d0` |
| Target branch | `wzzc-dev/naxui-layout-lazy` |
| Dependency | PR #148; do not merge either PR |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Compiler | Nax v0.7.4, release build 2026-12-14 |
| Native C compiler | GCC 13.3.0 |
| Display | Xvfb `:98`, screen 1280x1024x24 |
| Native backend | `NAXUI_NATIVE=cairo` |

The historical macOS benchmark (binary 13.04 MiB, idle 34.17 MiB, peak
84.53 MiB, CPUI 3.05/17.78/17.94) is context only. It predates the 2026-12-14
measure-cache change, is not a current-main baseline, and was not re-measured.
The unified 16-scenario `benchmarks/ui/run.sh` runner is a macOS harness and
could not run on this Linux host; no CPU/FPS gate from it is claimed.

## Implementation

All changes are in `core/layout.n`, `native/native.n` and `tests/tests.n`.
Maximum caps and public Nax APIs are unchanged.

- `layout_path_table_t` gained `size` and `capacity`. The table starts at 256,
  grows at 50% load, and rehashes valid path entries into the next table. Every
  slot/find/put/probe loop uses the runtime capacity. At 131,072 entries the
  bounded full-table failure behavior is unchanged, and the table is still
  freed by `reset_layout_cache()`.
- The measure cache starts at `LAYOUT_MEASURE_CACHE_INITIAL_CAPACITY` (256) and
  grows only on insert, preserving the 64-step probe bound, revision validity,
  hit/miss accounting and start-slot replacement at the 32,768 maximum.
- The leaf cache starts at 256 (64 sets), grows only on insert, and recomputes
  set/way placement during rehash. It also grows when an insert's target set is
  full, retrying doubling until no live entry overflows, so a below-maximum
  insert does not self-evict. At 32,768 entries the existing four-way
  replacement behavior remains.
- New stats fields: `path_size`, `path_capacity`; `measure_capacity` and
  `leaf_capacity` now report live values. Path stats are `0/0` until the first
  tracked/path-keyed layout allocates the table; the Cairo window shows
  `path=17/256`, `measure=25/256`, `leaf=26/256` after its first layout.
- No periodic shrink was added. No paint, text or GL cache changes were made.

## Validation

Commands:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/build/nax test tests/tests.n

NAXUI_SMOKE_BIN=/tmp/naxui-lazy-current-counter \
  bash tests/smoke/native_smoke.sh
```

| Check | Result |
| --- | --- |
| Full `tests/tests.n` | **127/127 passed** |
| Baseline before this slice | 122/122 passed |
| New focused tests | 5 |
| `tests/smoke/native_smoke.sh` | pass |
| Smoke trace default suppression | pass, 0 `[memory]` lines |
| Smoke trace stages with `NAXUI_MEMORY_TRACE=1` | `main-start`, `after-view-build`, `after-first-layout`, `after-first-paint` emitted |
| Public API / a11y / IME / Web tests | unchanged, covered by 127-test suite |

New focused tests:

1. `lazy layout caches start at 256 and grow by load`
2. `tracked 20k-node layout retains every path and measure entry`
3. `lazy layout caches produce identical boxes on repeat`
4. `reset frees lazy layout tables and reinitializes them`
5. `lazy cache stats preserve counter and document hit counts`

The growth test observed 4/256 for a small tracked tree, 201/512 at 200 leaves,
401/1024 at 400 leaves, and 20,001/65,536 path plus 20,001/32,768 measure for a
tracked 20,000-node tree. Repeated layout of 1,000 nodes produced identical
boxes and `root_hits=2`, `root_misses=1`. Reset returned path `0/0`, measure
`0/256`, leaf `0/256`, then reinitialized at those values on the next layout.

Existing counter/document scenarios retained their hit/miss behavior. The
official 5,000-node benchmarks in this suite reported `prepare_nodes=3`,
`subtree_hits=542`, `leaf_hits=497`, `arrange_calls=9` for prepare;
`measure_calls=2`, `measure_hits=9,999`, `measure_size=5,003` for path-keyed
measure; and `full_nodes=5,001`, `incremental_nodes=2`, `fallbacks=0`,
`dirty_paths=1` for scoped layout. The 5,000-leaf single-edit benchmark kept
`leaf_hits=4,991` with `single_edit_arrange_calls=5,011`.

## Linux Cairo counter measurements

Build commands:

```sh
# Baseline diagnostics worktree (4c99b7f)
cd /home/chuang/orca/workspaces/NaxUI/mem-attribution
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/native_counter/native_counter.n \
  /tmp/naxui-lazy-baseline-counter

# This worktree
cd /home/chuang/orca/workspaces/NaxUI/layout-cache
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/native_counter/native_counter.n \
  /tmp/naxui-lazy-current-counter
```

Snapshot and window capture commands (the baseline/current binary is selected
with `BIN`):

```sh
Xvfb :98 -screen 0 1280x1024x24 >/tmp/xvfb98.log 2>&1 &
XVFB_PID=$!
sleep 1

BIN=/tmp/naxui-lazy-current-counter

/usr/bin/time -v env DISPLAY=:98 NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 \
  "$BIN" --snapshot /tmp/current-snapshot.png \
  >/tmp/current-snapshot.log 2>/tmp/current-snapshot.time

env DISPLAY=:98 NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 \
  "$BIN" >/tmp/current-window.log 2>&1 &
APP_PID=$!
sleep 3
cat /proc/$APP_PID/status >/tmp/current-window.status
cat /proc/$APP_PID/smaps_rollup >/tmp/current-window.rollup
cat /proc/$APP_PID/smaps >/tmp/current-window.smaps
kill "$APP_PID"; wait "$APP_PID" 2>/dev/null || true
kill "$XVFB_PID"
```

`VmHWM`/`Rss`/`Pss`/`Private_Dirty` are KiB. Malloc values are bytes from
`runtime.malloc_bytes()`; they can fall after a GC, so they are reported
separately from process RSS.

### Snapshot and window results

| Capture | Baseline 4c99b7f | This branch | Delta |
| --- | ---: | ---: | ---: |
| Snapshot `/usr/bin/time -v` max RSS | 46,080 KiB | **34,048 KiB** | −12,032 KiB (−26.1%) |
| Snapshot first-paint malloc | 15,989,864 B | **3,257,328 B** | −12,732,536 B (−79.6%) |
| Window `VmHWM`, 3 fresh runs | 71,532–71,856 KiB | **36,660–36,780 KiB** | about −49% |
| Window `VmHWM`, representative | 71,856 KiB | **36,660 KiB** | −35,196 KiB (−49.0%) |
| Window `smaps_rollup` Rss | 71,856 KiB | **36,660 KiB** | −35,196 KiB |
| Window `smaps_rollup` Pss | 63,460 KiB | **28,467 KiB** | −34,993 KiB |
| Window `smaps_rollup` Private_Dirty | 46,052 KiB | **11,100 KiB** | −34,952 KiB |
| Window first-paint malloc | 39,647,712 B | **3,903,696 B** | −35,744,016 B (−90.1%) |
| Window 2s-idle malloc | 39,126,464–40,006,256 B | **3,168,896–3,944,064 B** | about −90% |
| 64 MiB Nax arena Rss/Pss/Private_Dirty | 38,396 KiB | **3,776 KiB** | −34,620 KiB |

The representative window row is the first of the three fresh runs. The three
fresh baseline `VmHWM` values were 71,856 / 71,532 / 71,780 KiB; the three fresh
current values were 36,660 / 36,740 / 36,780 KiB. An earlier baseline capture
was 73,148 KiB and an earlier current capture was 37,732 KiB, showing the
normal run-to-run range. The current peak is 35.8 MiB, below both the 38 MiB
measure/leaf target and the 50 MiB lazy-path target.

The idle malloc range is dominated by whether a GC has run by the 2-second
trace point. Three fresh current runs all reported 3,944,064 bytes; an earlier
current run reported 3,168,896 bytes after GC. Baseline idle runs ranged from
39,126,464 to 40,006,256 bytes. The first-paint malloc reduction is stable.

Trace stages after the native window existed (bytes; capacities after the
first layout):

| Stage | Baseline | This branch |
| --- | ---: | ---: |
| after-view-build | 16,126,912 | 3,397,024 |
| after-first-layout | 39,488,528 | 3,741,784 |
| after-first-paint | 39,647,712 | 3,903,696 |
| after-2s-idle | 39,126,464 | 3,944,064 |
| first-layout capacities | measure 25/32768, leaf 26/32768 | path 17/256, measure 25/256, leaf 26/256 |

The snapshot trace likewise falls from 15,882,024 bytes at first layout and
15,989,336 bytes at first paint to 3,146,840 and 3,256,800 bytes respectively.
Snapshot mode does not allocate the path table, so its `layout_path` stays
`0/0`; the window path table shows `17/256` after first layout.

### `smaps` mapping detail

| Mapping | Baseline | This branch |
| --- | ---: | ---: |
| 64 MiB Nax arena (`c000000000-c004000000`) Rss | 38,396 KiB | 3,776 KiB |
| Largest anonymous mapping by virtual size | 599,412 KiB (Rss 332 KiB) | 600,148 KiB (Rss 564 KiB) |
| `[heap]` Rss | 4,384 KiB | 4,392 KiB |

The largest-by-size anonymous mappings are lightly resident runtime mappings,
not layout storage. The layout reduction is visible in the 64 MiB arena.

## Large-tree layout benchmark

The 20,000-node harness created a 320-wide column with 20,000 12px text rows,
reset the caches, ran one `ui.layout()` pass (`first_ms`), then ran 20 repeated
layouts (`repeat_ms`; `root_hits=20`). The same temporary harness source and
toolchain were built in both worktrees and are not committed.

Build and run shape:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/build/nax \
  build tests/lazy_cache_bench/lazy_cache_bench.n \
  -o /tmp/naxui-week2-measure/baseline-lazy-bench

for i in 1 2 3; do
  /usr/bin/time -f 'variant=baseline run='"$i"' user_s=%U sys_s=%S wall_s=%e maxrss_kb=%M' \
    /tmp/naxui-week2-measure/baseline-lazy-bench
done
```

The current binary used the same command with the current worktree and
`/tmp/naxui-week2-measure/current-lazy-bench`.

| Variant | Run | first_ms | repeat_ms (20 layouts) | user_s | wall_s | maxrss_kb |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Baseline | 1 | 765 | 650 | 1.86 | 2.09 | 167,932 |
| Baseline | 2 | 790 | 632 | 1.85 | 2.11 | 168,444 |
| Baseline | 3 | 766 | 656 | 1.84 | 2.09 | 167,420 |
| Current | 1 | 773 | 652 | 1.86 | 2.12 | 180,220 |
| Current | 2 | 792 | 637 | 1.87 | 2.11 | 180,476 |
| Current | 3 | 797 | 620 | 1.85 | 2.12 | 181,500 |

| Metric | Baseline median | Current median | Delta |
| --- | ---: | ---: | ---: |
| First layout | 766 ms | 792 ms | +3.4% |
| 20 repeated layouts | 650 ms | 637 ms | −2.0% |
| User CPU | 1.85 s | 1.86 s | +0.5% |
| Wall time | 2.09 s | 2.12 s | +1.4% |

All wall/CPU deltas are below the 5% regression gate. Cache counts and hit
rates were identical in every run:

| Counter | Value |
| --- | ---: |
| measure_calls | 20,001 |
| measure_hits | 20,000 |
| measure_misses | 20,001 |
| measure_size / capacity | 20,001 / 32,768 |
| arrange_calls | 20,001 |
| leaf_misses | 20,000 |
| leaf_evictions | 1,338 |
| leaf_size / capacity | 18,662 / 32,768 |
| root_hits / root_misses | 20 / 1 |

The flat 20,000-node repeat is served by the root cache, so `leaf_hits=0`
there; the 5,000-leaf single-edit test above is the leaf-hit comparison and
kept `4,991` hits. The measured hit rates are 99.995% for measure
(20,000/20,001), 95.2% for root (20/21), and unchanged `4,991` leaf hits in the
single-edit scenario.

The synthetic harness's process `maxrss` rose from about 168 MiB to about
181 MiB (+7.7%). This is a transient lazy-growth/rehash effect: the harness
allocates both tables to their full caps in one process and holds old and new
vectors during doublings, with GC timing making the peak visible. It is not a
wall/CPU regression, and it is not part of the counter acceptance target. The
counter process peak falls by 49%. A future slice could reuse growth buffers
or choose a larger growth factor for very large trees without changing caps.

## 100k list, document and scoped workloads

The workload harness (temporary, not committed) ran:

- a 100,000-row virtual list, 600px viewport, 30 scroll frames (8px per frame);
- a 40-paragraph document with 70-word paragraphs, 30 widths from 600 to 749.

Commands:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/build/nax \
  build tests/lazy_workload_bench/lazy_workload_bench.n \
  -o /tmp/naxui-week2-measure/baseline-lazy-workloads

for i in 1 2 3; do
  /usr/bin/time -f 'run='"$i"' wall_s=%e user_s=%U sys_s=%S maxrss_kb=%M' \
    /tmp/naxui-week2-measure/baseline-lazy-workloads
done
```

The current binary used the same command with the current worktree and
`/tmp/naxui-week2-measure/current-lazy-workloads`.

| Scene | Baseline ms | Current ms | Delta | Process maxrss |
| --- | ---: | ---: | ---: | ---: |
| 100k virtual list, 30 frames | 54 / 54 / 55 (median 54) | 43 / 42 / 43 (median 43) | −20.4% | 51,200 → 28,160–28,672 KiB |
| 40x70-word document, 30 widths | 2,907 / 2,893 / 2,877 (median 2,893) | 2,885 / 2,879 / 2,921 (median 2,885) | −0.3% | 51,200 → 28,160–28,672 KiB |

Counts were identical in both variants:

- List: `measure_calls=168`, `measure_hits=0`, `measure_misses=168`,
  `arrange_calls=145`, `root_hits=0`, `root_misses=30`, `leaf_misses=69`.
- Document: `measure_calls=1,260`, `measure_hits=1,230`,
  `measure_misses=1,260`, `arrange_calls=1,260`, `root_hits=0`,
  `root_misses=30`, `leaf_misses=1,200`.

The list improvement is an allocation/GC effect; the document scene is
text-measurement dominated and is unchanged. Neither shows a layout-cache
regression.

The existing scoped-layout and leaf-cache scenarios also kept their hit
counts: `full_nodes=5,001`, `incremental_nodes=2`, `full_walks=1`,
`incremental_walks=1`, `fallbacks=0`, `dirty_paths=1`; `leaf_hits=4,991`
after the single-leaf edit; `measure_calls=2`, `measure_hits=9,999`,
`measure_size=5,003` for the 5,000-leaf path-measure scenario.

## Confidence

- **High** for Linux/Cairo memory: `runtime.malloc_bytes()`, process peak
  RSS, `smaps_rollup` and the 64 MiB arena RSS move together and by matching
  magnitudes. The first-paint reduction is stable across runs; idle malloc
  varies with GC timing and is reported as a range.
- **High** for cache behavior and correctness: all 127 tests pass, the new
  tests cross 256/512/1024 boundaries, a tracked 20,000-node tree retains
  20,001 path and measure entries, and the 20,000-node/5,000-leaf hit counts
  match baseline.
- **High** for the 20,000-node wall/CPU gate: first layout +3.4%, repeated
  layouts −2.0%, user CPU +0.5%, wall time +1.4%; all below 5%.
- **Medium** for the synthetic large-tree peak-RSS caveat: the transient
  rehash +7.7% is explainable and does not affect the counter target, but it
  was not separately optimized in this slice.
- **Low** for extrapolating exact byte counts to macOS, GTK+GL, Wayland or
  Web; those were not measured.

## What remains unmeasured

- macOS startup/idle footprint and CPU. The historical 13.04/34.17/84.53 MiB
  and CPUI 3.05/17.78/17.94 numbers predate the measure-cache change and were
  not re-measured; they must not be treated as this branch's result.
- GTK+GL memory. The smoke test exercised GTK3 + GtkGLArea rendering, but no
  RSS/smaps comparison was made for that backend.
- Wayland and Web memory or frame behavior.
- The unified 16-scenario macOS `benchmarks/ui/run.sh` CPU/FPS gate; it cannot
  run on this Linux host and was not claimed.
- Idle CPU and long-running frame latency beyond the existing test suite.

## Reproduction notes

Raw capture files used for the tables are under
`/tmp/naxui-week2-measure/` (`week2-*.log`, `week2-*.status`,
`week2-*.rollup`, `week2-*.smaps`, workload and benchmark logs). The 20k and
100k harnesses were temporary measurement aids and are not part of the
committed slice; the committed focused coverage is in `tests/tests.n`.
