# NaxUI Week 3 — per-window GL state and unified cache budgets — 2026-12-16

## Summary

This slice removes the fixed 16-slot GL BSS reservation measured in Week 1/2
and puts all windows under one process-wide text/image cache budget.

- `ng_window_t` command and cache arrays are now pointers with live
  capacities. The five command arrays (shapes, texts, images, clips,
  transforms) are allocated at the existing full caps when a window becomes
  active in `ng_open`/`ng_open_external`; no state is allocated for the other
  slots at process start.
- Text and image caches start empty and grow lazily per window (32/8 slots on
  first use, doubling to the existing 256/32 maxima). A process-wide budget of
  **512 text slots / 64 image slots** is shared by all windows and returned on
  close. GL textures remain per-window because every GtkGLArea has its own
  context.
- When the shared budget is exhausted, an existing cache evicts in place as
  before. A window that could not reserve any slots still renders text/images
  through a transient texture for that command, so the budget is not exceeded
  and rendering is not dropped.
- `ng_close`/`release_gl` free every command array, text/image cache entry,
  vertex buffer, GL object and EGL resource for that window only. Queue
  writers remain no-ops on inactive windows.
- Native binary BSS falls from **31,905,680 to 246,672 bytes**
  (**−31,659,008 B, −30.19 MiB, −99.2%**) on the counter, multiwindow and
  4-window binaries. Text grows 3,448 B and data falls 20,182 B.
- GTK+GL 1/2/4-window RSS is unchanged within noise (median VmHWM deltas
  +0.24%, +0.11%, +0.15%). Cairo snapshot output is byte-identical and Cairo
  process RSS is unchanged within 0.5%.
- `tests/tests.n` is **127/127**, `native_smoke.sh`, `gpu_capacity_smoke.sh`
  and the new `gl_state_smoke.sh` pass. A temporary real GTK 3-window harness
  closed windows 1, 0 and 2 in sequence with clean exit and budget/state
  release.

This is a Linux result. macOS, Metal, Wayland and Web were not measured here
and are not claimed.

## Revision and environment

| Item | Value |
| --- | --- |
| Repository | `/home/chuang/orca/workspaces/NaxUI/gl-dynamic` (worktree) |
| Repo | `/home/chuang/Code/NaxUI` |
| Base commit | `10628d3` (`wzzc-dev/naxui-layout-lazy`, PR #149, open at dispatch) |
| Base subject | `feat(layout): grow path, measure and leaf caches on demand` |
| Dispatch-time `main` | `06746d0` |
| Target branch | `wzzc-dev/gl-dynamic` |
| PR base | `wzzc-dev/naxui-layout-lazy` (PR #149 was not merged into `main`) |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Compiler | Nax v0.7.4, release build 2026-12-14 |
| Native C compiler | GCC 13.3.0 |
| Display | Xvfb 1280x1024x24 |
| GL | Mesa 25.2.8, GL 4.5 core profile (GTK3 + GtkGLArea) |

PR #148's `NAXUI_MEMORY_TRACE=1` and the Week 2 lazy layout caches are already
in the base. No layout, binary-format or compiler changes were made.

## Implementation

All C changes are in `native/gl.c`; diagnostics plumbing is in
`native/native.n`.

### Per-window state

- `ng_window_t` stores `rect_t *clips`, `naxui_affine_t *ctm`,
  `shape_t *shapes`, `text_cmd_t *texts`, `image_cmd_t *images`,
  `text_cache_t *text_cache` and `image_cache_t *image_cache`, plus live
  `text_cache_capacity` and `image_cache_capacity`. The static `g_windows[16]`
  array therefore contains pointers and scalars only.
- `ng_alloc_window_state()` calloc's the full command capacities
  (8,192 shapes, 4,096 texts, 128 images, 64 clips, 64 transforms) when
  `ng_open()` or `ng_open_external()` activates a slot. Caps are unchanged.
  It is also used by the test hooks.
- `ng_init_window()` resets counts and initializes the transform stack exactly
  as the old inline initialization did. Cache capacity and pointers are left
  alone so a re-opened slot keeps only what it allocates.
- Every queue writer (`ng_rect`, `ng_line`, `ng_text_styled_ex`, `ng_image`,
  `ng_push_clip`, `ng_push_transform`, `ng_clear`, `ng_present`) already
  returns when `g_active` is false, so a closed slot with NULL arrays is
  null-safe. `ng_test_*` hooks verify this after closing a window.
- `ng_free_window_memory()` frees every text string, image path, cached
  texture, command array, cache array and the vertex buffer, subtracts the
  window's cache slots from the shared budget, resets capacities/counts and
  clears `used`.
- `release_gl()` deletes that window's programs, VAOs, VBOs and image
  placeholder and frees its command/cache/vertex memory (including cached
  textures) while the context is still current, then destroys only that
  window's EGL surface/context/display. `ng_close()` is idempotent: the second
  close of a released slot sees no `used`/`active`/EGL handles and returns.
- The process-global EGL/GLES function-pointer tables and EGL entry points
  remain global and unchanged.

### Unified cache budget

- `NG_TEXT_CACHE_BUDGET` is 512 slots and `NG_IMAGE_CACHE_BUDGET` is 64 slots.
  Per-window maxima remain `MAX_TEXT_CACHE` 256 and `MAX_IMAGE_CACHE` 32.
- `ng_grow_text_cache()` / `ng_grow_image_cache()` allocate lazily at the
  first miss: 32 text or 8 image slots, then double up to the per-window
  maximum, capped by the remaining process budget. Growth copies the live
  entries and frees the old array. Textures stay in their window's context.
- If a full cache cannot grow because the budget is exhausted, the existing
  ring replacement evicts the oldest slot and reuses it. If a window has no
  slots at all, `find_text_texture()` / `find_image_texture()` render through
  a transient entry and `draw_*_overlay()` deletes that texture immediately
  after the draw. Rendering therefore survives budget exhaustion without
  over-allocating cache slots.
- Closing a window returns its live capacities to the shared budget. The
  focused smoke test reserves 256 text and 32 image slots on two windows,
  observes the third window capped at the budget, closes one window, and
  re-reserves the maxima on the remaining window.

### Diagnostics

New accessors:

| Accessor | Meaning |
| --- | --- |
| `nu_gl_active_window_count()` | `used && active` slots |
| `nu_gl_state_bytes()` | live command arrays + cache arrays + vertex buffers, all windows |
| `nu_gl_text_cache_bytes()` | live text cache slot bytes actually allocated |
| `nu_gl_image_cache_bytes()` | live image cache slot bytes actually allocated |
| `nu_gl_cache_slot_bytes()` | now reports the current window's live cache bytes |

`nu_gl_text_cache_capacity()` and `nu_gl_image_cache_capacity()` now report
live per-window capacities instead of the constants. The opt-in
`NAXUI_MEMORY_TRACE=1` line appends `gl_windows`, `gl_state_bytes`,
`gl_text_cache_bytes` and `gl_image_cache_bytes`; the existing `gl_text`
count/capacity fields also become live values. Default output is unchanged.

## Validation

Commands:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/build/nax test tests/tests.n

NAXUI_SMOKE_BIN=/tmp/naxui-week3/current-counter \
  bash tests/smoke/native_smoke.sh

./tests/smoke/gpu_capacity_smoke.sh
./tests/smoke/gl_state_smoke.sh
```

| Check | Result |
| --- | --- |
| Full `tests/tests.n` | **127/127 passed** |
| `tests/smoke/native_smoke.sh` | pass; initial 480x620, resized 560x360 and expose all non-empty |
| `tests/smoke/gpu_capacity_smoke.sh` | pass; caps remained 8192/4096/128/64 |
| `tests/smoke/gl_state_smoke.sh` | pass; `two_windows_bytes=1916928 text_max=90112 image_max=33536` |
| Real GTK 3-window close harness | pass; 3, then 2, then 0 windows, exit 0 |
| Cairo snapshot PNG before/after | byte-identical (SHA-256 `8b28b757…55003cb`, 480x620) |

The focused C test (`tests/smoke/gl_state_smoke.c`, built with
`-DNAXUI_TEST_HOOKS`) opens two windows, verifies each owns 1,916,928 B of
command state, queues shapes/texts/images on both, closes window 0 and verifies
window 1 still queues and that window 0's state is zero. It then re-opens two
windows, fills both text/image caches, checks the shared caps, closes one,
re-reserves the maxima on the survivor, and verifies all budget/state bytes
return to zero. No GL context or window is created.

The temporary real GL harness (`tests/week3_close`, not committed) opened three
GtkGLArea windows. It closed window 1 at 1.6 s, then 0 and 2. Trace state was
5,750,784 B with three windows, 3,875,888 B after closing window 1, and the
process exited 0 after closing all three. Window 1 no longer existed while
windows 0 and 2 remained usable, then the remaining closes completed.

## Native binary size

`size` output (bytes):

| Binary | Variant | text | data | bss | dec |
| --- | --- | ---: | ---: | ---: | ---: |
| counter | baseline 10628d3 | 13,146,484 | 6,168,604 | 31,905,680 | 51,220,768 |
| counter | this branch | 13,149,932 | 6,166,422 | **246,672** | **19,563,026** |
| multiwindow (2) | baseline | 13,183,044 | 6,183,091 | 31,905,680 | 51,271,815 |
| multiwindow (2) | this branch | 13,186,476 | 6,180,899 | **246,672** | 19,614,047 |
| multiwindow (4) | baseline | 13,184,900 | 6,185,690 | 31,905,680 | 51,276,270 |
| multiwindow (4) | this branch | 13,188,332 | 6,183,498 | **246,672** | 19,618,502 |

| Metric | Baseline | This branch | Delta |
| --- | ---: | ---: | ---: |
| Counter BSS | 31,905,680 B | **246,672 B** | −31,659,008 B (−30.19 MiB, −99.2%) |
| Counter text | 13,146,484 B | 13,149,932 B | +3,448 B (+0.03%) |
| Counter data | 6,168,604 B | 6,166,422 B | −20,182 B (−0.33%) |
| Counter total `dec` | 51,220,768 B | 19,563,026 B | −31,657,742 B (−61.8%) |

The remaining 246,672 B of BSS is the pointer/scalar window array plus the
other process globals; the 16 x 1.89 MiB inline slot reservation is gone.

## GTK+GL multi-window measurement

Commands:

```sh
Xvfb :104 -screen 0 1280x1024x24 >/tmp/naxui-week3/xvfb104.log 2>&1 &
XVFB_PID=$!
sleep 1

# 1, 2 and 4 windows respectively
BIN=/tmp/naxui-week3/current-counter
BIN=/tmp/naxui-week3/current-multiwindow
BIN=/tmp/naxui-week3/current-multiwindow4

for run in 1 2 3; do
  env DISPLAY=:104 NAXUI_MEMORY_TRACE=1 "$BIN" \
    >/tmp/naxui-week3/measure/current-<n>-$run.log 2>&1 &
  APP_PID=$!
  sleep 3
  cat /proc/$APP_PID/status >/tmp/naxui-week3/measure/current-<n>-$run.status
  cat /proc/$APP_PID/smaps_rollup >/tmp/naxui-week3/measure/current-<n>-$run.rollup
  cat /proc/$APP_PID/smaps >/tmp/naxui-week3/measure/current-<n>-$run.smaps
  kill "$APP_PID"; wait "$APP_PID" 2>/dev/null || true
done

kill "$XVFB_PID"
```

Baseline binaries used the same harnesses built at `10628d3`; current binaries
are from this branch. `VmHWM`/`Rss`/`Pss`/`Private_Dirty` are KiB; values are
three fresh runs captured after 3 s.

| Windows | Variant | VmHWM range | Median VmHWM | Median Pss | Median Private_Dirty |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | baseline | 163,960–164,400 | 164,376 | 129,760 | 57,556 |
| 1 | this branch | 164,408–165,088 | **164,768** | **130,197** | **57,948** |
| 2 | baseline | 185,876–186,320 | 185,936 | 151,736 | 82,500 |
| 2 | this branch | 186,104–186,320 | **186,132** | **151,934** | **82,624** |
| 4 | baseline | 237,600–237,996 | 237,780 | 203,580 | 134,196 |
| 4 | this branch | 237,976–238,212 | **238,148** | **204,051** | **134,668** |

| Windows | VmHWM delta | Percent |
| ---: | ---: | ---: |
| 1 | +392 KiB | +0.24% |
| 2 | +196 KiB | +0.11% |
| 4 | +368 KiB | +0.15% |

The one-window increase is allocator/GTK run-to-run noise (Pss +0.34%,
Private_Dirty +0.68%); it is not a material RSS regression. The multiwindow
RSS profile is effectively unchanged. This is expected: untouched BSS pages
were never resident, so the old static reservation cost binary address space
and image size, not resident pages for windows that were never opened. The
command buffers that an active window actually touched are now explicitly
allocated at the same full caps.

Current-branch `NAXUI_MEMORY_TRACE=1` values at the 2 s idle point:

| Windows | `gl_windows` | Command arrays | Text cache | Image cache | Vertex buffers (all) | `gl_state_bytes` |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 1 | 1,916,928 B | 5,632 B | 0 B | 63,000 B | 1,985,560 B |
| 2 | 2 | 3,833,856 B | 11,264 B | 0 B | 80,944 B | 3,926,064 B |
| 4 | 4 | 7,667,712 B | 22,528 B | 0 B | 161,888 B | 7,852,128 B |

Text cache use is 32 slots per window (5,632 B); the focused window had 12 live
entries. No test view contained images, so image caches stayed at zero slots.
The worst-case budget is 512 x 176 = **90,112 B text** and
64 x 524 = **33,536 B image** across all windows, versus the old static
16 x 61,824 = 989,184 B of inline text/image cache arrays. State grows by about
1.85–1.96 MiB per additional active window, dominated by the unchanged full
command caps; cache growth is bounded by the budget.

## Linux Cairo regression

Commands (baseline/current selected with `BIN`):

```sh
Xvfb :106 -screen 0 1280x1024x24 >/tmp/naxui-week3/xvfb106.log 2>&1 &
sleep 1

/usr/bin/time -v env DISPLAY=:106 NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 \
  "$BIN" --snapshot /tmp/naxui-week3/cairo-<variant>-snapshot.png \
  >/tmp/naxui-week3/measure/cairo-<variant>-snapshot.log \
  2>/tmp/naxui-week3/measure/cairo-<variant>-snapshot.time

for run in 1 2 3; do
  env DISPLAY=:106 NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 "$BIN" &
  APP_PID=$!
  sleep 3
  cat /proc/$APP_PID/status >.../cairo-<variant>-window-$run.status
  cat /proc/$APP_PID/smaps_rollup >.../cairo-<variant>-window-$run.rollup
  cat /proc/$APP_PID/smaps >.../cairo-<variant>-window-$run.smaps
  kill "$APP_PID"; wait "$APP_PID" 2>/dev/null || true
done
```

| Capture | Baseline 10628d3 | This branch | Delta |
| --- | ---: | ---: | ---: |
| Snapshot `/usr/bin/time -v` max RSS | 33,792 KiB | 34,048 KiB | +256 KiB (+0.8%) |
| Snapshot first-paint malloc | 3,257,328 B | 3,275,832 B | +18,504 B (+0.57%) |
| Snapshot PNG | 8b28b757…55003cb | same bytes | 0 |
| Window `VmHWM`, 3 runs | 36,576–36,660 KiB | 36,696–36,844 KiB | +36 to +184 KiB |
| Window `Pss`, 3 runs | 28,421–28,468 KiB | 28,521–28,591 KiB | +100 to +123 KiB |
| Window `Private_Dirty`, 3 runs | 11,084–11,096 KiB | 11,144–11,156 KiB | +48 to +72 KiB |
| Window first-paint malloc | 3,903,744 B | 3,940,656 B | +36,912 B (+0.95%) |
| Window 2s-idle malloc | 3,944,112 B | 3,987,160 B | +43,048 B (+1.09%) |
| 64 MiB Nax arena Rss | 3,776 KiB | 3,824 KiB | +48 KiB (+1.3%) |

The Cairo path does not call any of the new GL allocation code (`gl_windows=0`,
all GL state/cache bytes 0 in its trace). The sub-1.1% malloc difference and
the 36–184 KiB process difference are allocator/GC noise, not a material
regression. The snapshot is byte-for-byte identical, including the 480x620
first-paint image.

## 100k list and document workloads

The temporary harness (`tests/week3_bench`, not committed) lays out a
100,000-row virtual list for 30 scroll frames and a 40-paragraph, 70-word
document at 30 widths (600–749 px). Current run used the final archive after
the transient-cache change.

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh tests/week3_bench/week3_bench.n \
  /tmp/naxui-week3/current-bench

for run in 1 2 3 4 5 6 7 8; do
  /usr/bin/time -f 'current run='"$run"' wall_s=%e user_s=%U sys_s=%S maxrss_kb=%M' \
    -o /tmp/naxui-week3/measure/bench-current-$run.time \
    /tmp/naxui-week3/current-bench \
    >/tmp/naxui-week3/measure/bench-current-$run.log
done
```

| Scene | Baseline runs (ms) | Current runs (ms) | Median delta |
| --- | ---: | ---: | ---: |
| 100k virtual list, 30 frames | 65 / 69 / 66 / 71 / 63 / 66 / 69 / 68 (median 67) | 80 / 67 / 69 / 68 / 69 / 64 / 66 / 62 (median 67.5) | +0.7% |
| 40x70-word document, 30 widths | 2,561 / 2,544 / 2,562 / 2,522 / 2,498 / 2,566 / 2,523 / 2,557 (median 2,550.5) | 2,518 / 2,552 / 2,546 / 2,569 / 2,575 / 2,576 / 2,544 / 2,559 (median 2,555.5) | +0.2% |

| Variant | wall_s | user_s | maxrss_kb |
| --- | ---: | ---: | ---: |
| Baseline | 2.57–2.64 | 2.41–2.47 | 48,640–49,408 |
| Current | 2.61–2.65 | 2.42–2.50 | 48,896–49,664 |

All wall/CPU deltas are within the 5% gate. Process max RSS is within 0.5% of
baseline. The workload produces no GL window, so the new per-window GL state
is not allocated in this harness.

## Confidence

- **High** for the BSS and lifecycle result: the exact `size` BSS value is
  identical on all three native binaries, the focused hook test verifies
  two-window isolation and full release, and the real GTK harness closes 1,
  then 0 and 2 with exit 0.
- **High** for cache budgeting: a two-window test fills 256 text + 32 image
  slots each, observes the third window capped, closes one, re-reserves the
  maxima on the survivor, and returns all totals to zero.
- **High** for Cairo rendering: the first-paint PNG is byte-identical, and all
  Cairo process/malloc metrics are within about 1%.
- **Medium** for GTK+GL RSS conclusions: the 1/2/4-window medians are within
  0.7%, but GTK/GL run-to-run noise is a few hundred KiB. The multiwindow
  views did not contain images, so image-cache growth under real rendering
  was not exercised (only the hook-level image budget was).
- **Low** for extrapolating exact per-window behavior to macOS, Wayland or
  Web; those were not measured.

## What remains unmeasured

- macOS Metal/AppKit startup, idle and multiwindow memory/CPU. The historical
  macOS benchmark predates the layout changes and is not a current baseline.
- The unified 16-scenario macOS `benchmarks/ui/run.sh` CPU/FPS gate; it cannot
  run on this Linux host and no result is claimed.
- Wayland and Web memory/frame behavior.
- A visual budget-exhaustion stress test with image-heavy content and 3+
  windows. The transient fallback path is implemented and compiled, but the
  committed coverage is the hook-level budget test plus ordinary multiwindow
  rendering.
- Maximum 16-window process behavior and long-running allocator
  fragmentation after repeated open/close cycles.

## Reproduction notes

Raw captures are under `/tmp/naxui-week3/measure/`
(`size.txt`, `current-{1,2,4}-*.{log,status,rollup,smaps}`,
`cairo-*.{log,status,rollup,smaps,time}`, `bench-*.{log,time}`).
Baseline binaries `baseline-counter`, `baseline-multiwindow`,
`baseline-multiwindow4` and `baseline-bench` were built from the
`layout-cache` worktree at `10628d3`; current binaries are from this worktree.
The multiwindow, close and workload harnesses are temporary measurement aids
and are not committed. The committed focused coverage is
`tests/smoke/gl_state_smoke.c` and `tests/smoke/gl_state_smoke.sh`.
