# NaxUI Week 5 — remaining non-arena RSS and Cairo idle cache release — 2026-12-16

## Summary

This slice measures the Linux/Cairo counter after Week 1/2/3 and releases two
Cairo/Pango caches that are only useful while a paint is active.

- Window idle RSS fell from **36,782.7 KiB** (three fresh baseline runs) to
  **35,669.3 KiB** (three fresh candidate runs), a mean reduction of
  **1,113.3 KiB (−3.03%)**. Window `VmHWM` fell **318.7 KiB** and process
  `Pss` fell **278.3 KiB**; the `RssFile` component fell **1,141.3 KiB** while
  `RssAnon` rose **28.0 KiB**. These are separate measured components, not a
  physical-footprint claim.
- The largest measured mapping change is the removal of duplicate resident
  Noto CJK font-file pages: **1,384 KiB** total (`816 KiB` Regular plus
  `568 KiB` Bold second mappings). The mean RSS drop is 1,113.3 KiB, so the
  mapping delta exceeds the net RSS drop by **270.7 KiB**; the difference
  is other mappings moving or growing between runs.
- The release path recreates the top-level Cairo context on the existing
  surface, destroys the 1×1 measure context/surface, and calls the Pango
  fontconfig font-map cache clear. The next paint or measure recreates them
  lazily. No functional cap was lowered and no rendering feature was removed.
- The counter's Cairo snapshot PNG is byte-identical across three baseline and
  three candidate runs:
  `8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`
  (480×620 RGB). Snapshot max RSS changed from **33,586.7 KiB** to
  **33,770.7 KiB** within run noise; this slice does not claim a startup-peak
  improvement.
- The 29 MiB idle gate is **not met**. Candidate mean idle RSS is
  **35,669.3 KiB**, leaving **5,973.3 KiB** above the 29,696 KiB gate; the
  worst candidate run leaves **5,996 KiB**. The 62 MiB startup-peak gate is not
  measured on macOS, and Linux snapshot RSS is not substituted for it.

This is a Linux/Cairo result. macOS, Metal, Wayland, Web, GTK+GL memory and
the unified CPU/FPS suite were not measured in this slice and are not claimed.

## Revision and environment

| Item | Value |
| --- | --- |
| Repository used for this work | `/home/chuang/orca/workspaces/NaxUI/counter-rss` |
| Canonical repository | `/home/chuang/Code/NaxUI` |
| Base commit | `933b7c5` |
| Base subject | `feat(native): allocate per-window GL state and share cache budgets` |
| Dispatch-time `origin/main` | `06746d0` |
| Branch | `wzzc-dev/naxui-counter-rss` |
| PR base | `main` |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Compiler | Nax v0.7.4, release build 2026-12-14 |
| Native C compiler | GCC 13.3.0 |
| Display harness | Xvfb 1280×1024×24, fresh server per run with `-ac` |
| Native backend measured | `NAXUI_NATIVE=cairo` |
| Pango/Cairo | system runtime libraries; no Pango/Cairo development headers |

The base includes PR #148's opt-in memory trace and the Week 2 lazy layout
caches and Week 3 per-window GL state. The worktree remained at `933b7c5`
apart from this slice's four source changes and this evidence file. PRs #148,
#149 and #151 were not merged.

## Implementation

All runtime changes are in `native/native.n`, `native/shim.c` and
`native/text.c`; the regression guard is in `tests/smoke/native_smoke.sh`.

### Idle release trigger

- `memory_trace_after_window_paint()` (already called after the top-level
  window 0 paint) arms a one-shot release.
- `idle_cache_release_tick()` runs from the existing window loop. It waits at
  least **2,000 ms** after paint and requires no animation and no scheduled
  work before calling `nu_release_idle_caches()` once.
- A subsequent window-0 paint clears the released flag and arms the next
  release, so the counter path is one release per paint cycle, not a timer or
  busy loop.
- `idle_cache_releases` is included in the opt-in `NAXUI_MEMORY_TRACE=1`
  stage line. It is the number of text-cache release calls, not a byte count.

### Cairo and text cache release

`nu_release_idle_caches()` in `native/shim.c`:

- In window mode, when the surface and Cairo context exist and the transform
  depth is zero, creates a fresh Cairo context on the existing window surface,
  swaps it in, and destroys the old context. Snapshot mode is deliberately
  excluded.
- Calls `ntx_release_idle_text_caches()`.

`ntx_release_idle_text_caches()` in `native/text.c`:

- destroys the shared 1×1 measure Cairo context and surface;
- resolves `pango_cairo_font_map_get_default` and
  `pango_fc_font_map_cache_clear` with `dlopen`/`dlsym` and clears the default
  Pango fontconfig font-map cache;
- records one release when either action succeeds. Both resources are
  recreated lazily by the existing measure/paint paths.

No cache capacity, command budget, text/image slot maximum or functional cap
was changed. No feature was removed.

Binary sizes from GNU `size`:

| Binary | text | data | bss | dec |
| --- | ---: | ---: | ---: | ---: |
| Baseline `41024f6b…9701` | 13,148,604 | 6,167,725 | 246,672 | 19,563,001 |
| Candidate `7cd5c6ee…99c6b` | 13,149,868 | 6,168,605 | 246,704 | 19,565,177 |
| Delta | +1,264 | +880 | +32 | +2,176 |

The BSS figures are virtual sizes. Week 3's BSS cut was already resident-neutral;
this slice does not claim any RSS reduction from BSS. The resident binary
text mapping was 7,032 KiB baseline and 7,036 KiB candidate, and the binary
data mapping was 916 KiB baseline and 912 KiB candidate, both within the
mapping noise described below.

## Measurement commands

### Builds

Baseline was built from the clean base tree and candidate from this patched
tree with the same command and toolchain:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 NAXUI_FORCE_REBUILD=1 \
./scripts/build-native.sh examples/native_counter/native_counter.n \
  /tmp/naxui-week5/bins/baseline-counter
```

After applying the four source changes, the candidate was built with the same
command as `/tmp/naxui-week5/bins/candidate2-counter` (build log
`/tmp/naxui-week5/build-candidate2.log`); the primary before/after comparison
uses `baseline-counter` and `candidate2-counter`. An earlier candidate build
had a trace-only race: a second paint could re-arm the 2 s window, so the
`after-2s-idle` line printed with `idle_cache_releases=0` in 1 of 5 stress
runs. The final build gates `memory_trace_tick()` on the release flag, and
5 of 5 stress runs then reported one release before the trace line.

Full SHA-256: baseline
`41024f6b87792c14daa35b34b7fb7c59bc0241e3d3463fcadc8e21c246ec9701`;
candidate `7cd5c6eecea93f43bb3778c0accbd45d5403d666d8622beaf55279094dd99c6b`.

### Idle window trace

The harness starts a fresh Xvfb server with `-ac`, waits for `xdpyinfo`, waits
one second for server readiness, launches the counter with
`NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1`, waits for the
`stage=after-2s-idle` line, settles one more second, then captures:

- `/proc/<pid>/status` (`VmHWM`, `VmRSS`, `RssAnon`, `RssFile`);
- `/proc/<pid>/smaps_rollup` (`Rss`, `Pss`, `Private_Dirty`);
- `/proc/<pid>/smaps` and `/proc/<pid>/maps`;
- the counter's memory-trace log.

Harness: `/tmp/naxui-week5/measure/run_window_trace.sh <binary> <outdir> <display>`.
The authoritative runs are:

- baseline: `/tmp/naxui-week5/measure/baseline-cairo2/run-{1,2,3}`;
- candidate: `/tmp/naxui-week5/measure/candidate3/run-{1,2,3}`.

The earlier `baseline-cairo` and `candidate` trees were excluded because their
Xvfb authentication setup made the process fail before the idle capture.

### Mapping attribution

`/tmp/naxui-week5/measure/parse_smaps.py smaps.txt top 30` and the same parser's
`group` mode generated the tables below. Every row is a measured mapping from
the run-1 `smaps.txt`; `Virtual` is the mapping's virtual size, not resident
bytes.

### Malloc/runtime attribution

`/tmp/naxui-week5/measure/malloc_trace.c` was built as
`libmalloc_trace.so` and injected with `LD_PRELOAD` for a 3-second live
allocation dump. It records requested bytes and call sites by owning object.
This tracker adds substantial process overhead and was used only for ownership
attribution, never for the RSS totals.

```sh
LD_PRELOAD=/tmp/naxui-week5/measure/libmalloc_trace.so \
NAXUI_MALLOC_TRACE_FILE=<live.txt> NAXUI_MALLOC_TRACE_DELAY_MS=3000 \
/tmp/naxui-week5/measure/run_window_trace.sh <binary> <outdir> <display>
python3 /tmp/naxui-week5/measure/attribute_malloc2.py maps.txt live.txt
```

The baseline dump is
`/tmp/naxui-week5/measure/alloc-baseline-run5/` and the candidate dump is
`/tmp/naxui-week5/measure/alloc-candidate2-final/`.

`runtime.malloc_bytes()` in the trace is Nax's allocator live-byte counter; it
does not include Cairo, Pango, fontconfig, font or libc allocations. It is
reported separately from process RSS and from the `LD_PRELOAD` live bytes.

### Snapshot

Three fresh snapshot runs per binary used the same Cairo backend and measured
`/usr/bin/time -v` maximum RSS:

```sh
xvfb-run -a -s "-screen 0 900x700x24" \
  /usr/bin/time -v env NAXUI_NATIVE=cairo <binary> --snapshot out.png
```

The three PNGs in each set were byte-compared with `sha256sum`.

## Smaps attribution

Baseline run 1 and candidate run 1, KiB. Rows are ordered by baseline RSS.
`PD` is `Private_Dirty`; `Virtual` is `VmSize`. `—` means that mapping was
absent from the candidate capture and is a real mapping removal, not an
inferred cache statistic.

| Mapping | Virtual | Base Rss | Base Pss | Base PD | Cand Rss | Cand Pss | Cand PD |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| binary `r-xp` | 12,728 → 12,732 | 7,032 | 7,032 | 0 | 7,036 | 7,036 | 0 |
| `NotoSansCJKsc-Regular.otf` mapping 1 | 16,056 | 4,504 | 4,158 | 0 | 4,504 | 4,504 | 0 |
| `[heap]` | 4,912 → 4,916 | 4,392 | 4,392 | 4,392 | 4,396 | 4,396 | 4,396 |
| Nax 64 MiB arena (`c000000000-c004000000`) | 65,536 | 3,824 | 3,824 | 3,824 | 3,836 | 3,836 | 3,836 |
| libc text | 1,568 | 1,312 | 8 | 0 | 1,440 | 9 | 0 |
| `NotoSansCJKsc-Bold.otf` mapping 1 | 16,604 | 920 | 730 | 0 | 920 | 920 | 0 |
| binary data | 6,024 | 916 | 916 | 452 | 912 | 912 | 452 |
| anonymous main allocation | 35,364 → 35,060 | 896 | 896 | 896 | 796 | 796 | 796 |
| `NotoSansCJKsc-Regular.otf` mapping 2 | 16,056 | 816 | 470 | 0 | — | — | — |
| libharfbuzz text | 824 | 800 | 415 | 0 | 800 | 415 | 0 |
| libcairo text | 964 | 680 | 339 | 0 | 752 | 387 | 0 |
| libfreetype text | 580 | 572 | 524 | 0 | 572 | 524 | 0 |
| `NotoSansCJKsc-Bold.otf` mapping 2 | 16,604 | 568 | 378 | 0 | — | — | — |
| libglib text | 640 | 568 | 27 | 0 | 640 | 30 | 0 |
| libpixman text | 564 | 452 | 23 | 0 | 396 | 18 | 0 |
| libX11 text | 580 | 448 | 226 | 0 | 512 | 290 | 0 |
| `[stack]` | 4,468 | 396 | 396 | 396 | 396 | 396 | 396 |
| anonymous reservation (`599,556` KiB baseline / `599,860` KiB candidate) | 599,556 → 599,860 | 380 | 380 | 380 | 480 | 480 | 480 |
| libpango text | 232 | 232 | 232 | 0 | 232 | 232 | 0 |

Grouped mapping totals, run 1, KiB:

| Group | Base Rss | Cand Rss | Delta |
| --- | ---: | ---: | ---: |
| binary (text + data + other mappings) | 8,040 | 8,040 | 0 |
| anonymous mappings | 5,360 | 5,384 | +24 |
| Noto Regular file | 5,320 | 4,504 | −816 |
| `[heap]` | 4,392 | 4,396 | +4 |
| libc | 1,688 | 1,816 | +128 |
| Noto Bold file | 1,488 | 920 | −568 |
| libglib | 1,020 | 1,000 | −20 |
| libharfbuzz | 980 | 1,032 | +52 |
| libcairo | 896 | 980 | +84 |
| libX11 | 768 | 808 | +40 |
| libfreetype | 720 | 720 | 0 |
| libpixman | 588 | 532 | −56 |
| libpango | 428 | 416 | −12 |
| other mappings (not in the top rows above) | 5,008 | 5,100 | +92 |
| **total process RSS** | **36,696** | **35,648** | **−1,048** |

The two font-file groups account for **−1,384 KiB**; the net run-1 RSS change is
`−1,048 KiB`, so the other mappings grew by a net **336 KiB**. The three-run
means are the aggregate used in the summary, not this single run.

## Malloc/runtime attribution

Live requested bytes and live allocation count by owning object. `LD_PRELOAD`
overhead is excluded from RSS conclusions. The owner rows are exact requested
bytes from the two dumps.

| Owner | Base bytes | Base allocs | Cand bytes | Cand allocs | Delta bytes | Delta allocs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| libfreetype | 2,005,941 | 208 | 2,005,941 | 208 | 0 | 0 |
| executable | 1,408,368 | 1,104 | 1,408,368 | 1,104 | 0 | 0 |
| libX11 | 498,335 | 684 | 498,335 | 684 | 0 | 0 |
| libpixman | 425,820 | 443 | 425,552 | 441 | −268 | −2 |
| libcairo | 403,512 | 1,005 | 402,456 | 981 | −1,056 | −24 |
| libfontconfig | 267,648 | 6,852 | 235,608 | 5,559 | −32,040 | −1,293 |
| libglib | 141,366 | 1,220 | 52,503 | 470 | −88,863 | −750 |
| libc | 71,588 | 4,470 | 48,289 | 3,081 | −23,299 | −1,389 |
| libharfbuzz | 50,490 | 141 | 4,026 | 8 | −46,464 | −133 |
| ld-linux | 37,398 | 101 | 37,702 | 102 | +304 | +1 |
| libxcb | 23,852 | 5 | 23,852 | 5 | 0 | 0 |
| libXrender | 2,800 | 2 | 2,800 | 2 | 0 | 0 |
| libXext | 328 | 6 | 328 | 6 | 0 | 0 |
| libXau | 25 | 1 | 25 | 1 | 0 | 0 |
| **total live** | **5,337,471** | **16,242** | **5,145,785** | **12,652** | **−191,686** | **−3,590** |

The same measured rows grouped by functional owner. The sums are exact; no
row is estimated or inferred from RSS.

| Functional group | Owner rows | Base bytes | Cand bytes | Delta |
| --- | --- | ---: | ---: | ---: |
| Fonts | FreeType + fontconfig | 2,273,589 | 2,241,549 | −32,040 |
| Cairo surfaces and glyph caches | libcairo + libpixman | 829,332 | 828,008 | −1,324 |
| Text layout/shaping bookkeeping | libglib + libharfbuzz | 191,856 | 56,529 | −135,327 |
| Nax executable/heap allocations | executable | 1,408,368 | 1,408,368 | 0 |
| X11/XIM/XCB/Xrender | libX11, libxcb, libXrender, libXext, libXau | 525,340 | 525,340 | 0 |
| libc and loader | libc + ld-linux | 108,986 | 85,991 | −22,995 |
| Image decode | libpng: no live owner row at 3 s | 0 | 0 | 0 |
| GTK/GL | not linked in this Cairo binary | 0 | 0 | 0 |
| **total live** | all rows | **5,337,471** | **5,145,785** | **−191,686** |

No `libpango` owner row remained live in either dump; Pango and layout work
appears here only through the measured GLib and HarfBuzz rows. `libpng16` is
linked for snapshot export but had no live malloc-owned bytes at the 3 s idle
dump. This Cairo binary does not link GTK or GL; GL state lifetime is covered
by `tests/smoke/gl_state_smoke.sh`, not by this allocation dump.

The largest live requested block in both dumps was the Nax hash map
`sc_map_init_64v` at **524,304 bytes**; `mheap_grow` contributed
**524,288 bytes**, `_XimLcctstowcs` **314,928 bytes**, and
`pixman_glyph_cache_create` **262,176 bytes**. FreeType's `TT_RunIns`
allocations remained the dominant font-owned live bytes. None of those four
large blocks was removed by this slice.

The candidate's `runtime.malloc_bytes()` at 2 seconds averaged
**3,998,418.7 bytes** versus baseline **3,987,173.3 bytes**, an increase of
**11,245.3 bytes** (three-run means). This is the Nax allocator counter, not
the `LD_PRELOAD` live-request total and not process RSS. It is consistent with
lazy recreation/bookkeeping around the release path and is not a claimed
reduction.

## Top removable or shrinkable consumers

Row 1 and the row-3 bookkeeping release were implemented; row 2 was evaluated
and left in place.

| Rank | Consumer | Measured bytes | Status |
| ---: | --- | ---: | --- |
| 1 | Duplicate resident Noto CJK font mappings | **1,384 KiB** resident (`816` Regular + `568` Bold second mappings) | Removed by the Pango fontcache clear |
| 2 | Pixman glyph cache | **262,176 bytes** live requested | Not removed: no supported public flush path; it is recreated on the next paint |
| 3 | Pango/fontconfig/glib/harfbuzz bookkeeping | **191,686 bytes** live requested | Released together with the Pango cache clear; this is requested bytes, not a 1:1 RSS drop |

The 191,686 bytes break down as libglib **−88,863**, libharfbuzz **−46,464**,
libfontconfig **−32,040**, libc **−23,299**, libcairo **−1,056**, libpixman
**−268**, and loader **+304**, with executable **0**. The free of these
allocations did not reduce the process heap materially: `RssAnon` rose
**28.0 KiB** on average and the `[heap]` mapping grew by **4 KiB** in run 1.

The remaining large blocks are not safe cache cuts in this slice:
FreeType's owner total **2,005,941 bytes**, Nax hash map **524,304 bytes**, Nax
heap **524,288 bytes**, and the XIM allocation **314,928 bytes**. Removing
those would require runtime changes, closing the display, or changing text
coverage; none was attempted or claimed. The resident CJK font files left at
idle are **5,424 KiB** (`4,504` + `920`), the executable text mapping is
**7,032–7,036 KiB**, and the 64 MiB Nax arena is **3,836 KiB** resident.
Those fixed/retained costs, not the released caches, dominate the remaining gap.

## Before/after idle measurements

Fresh three-run set, same harness, Kibibytes unless noted. `releases` is the
`idle_cache_releases` counter in the trace.

| Build | Run | VmHWM | Rss | Pss | Private_Dirty | RssAnon | RssFile | runtime malloc (bytes) | arena RSS | releases |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| baseline | 1 | 36,696 | 36,696 | 28,491 | 11,136 | 11,120 | 25,576 | 3,987,184 | 3,824 | 0 |
| baseline | 2 | 36,752 | 36,752 | 28,529 | 11,132 | 11,116 | 25,636 | 3,987,184 | 3,824 | 0 |
| baseline | 3 | 36,900 | 36,900 | 28,601 | 11,136 | 11,120 | 25,780 | 3,987,152 | 3,824 | 0 |
| **baseline mean** |  | **36,782.7** | **36,782.7** | **28,540.3** | **11,134.7** | **11,118.7** | **25,664.0** | **3,987,173.3** | **3,824** | **0** |
| candidate | 1 | 36,416 | 35,648 | 28,245 | 11,164 | 11,148 | 24,500 | 3,998,440 | 3,836 | 1 |
| candidate | 2 | 36,492 | 35,668 | 28,258 | 11,164 | 11,148 | 24,520 | 3,998,408 | 3,836 | 1 |
| candidate | 3 | 36,484 | 35,692 | 28,283 | 11,160 | 11,144 | 24,548 | 3,998,408 | 3,836 | 1 |
| **candidate mean** |  | **36,464.0** | **35,669.3** | **28,262.0** | **11,162.7** | **11,146.7** | **24,522.7** | **3,998,418.7** | **3,836** | **1** |

The candidate VmHWM is still above candidate idle RSS because the high-water
mark includes pre-release paint state. The 318.7 KiB VmHWM difference is
within the mapping-level noise and is not presented as a cache-release saving.
The `Private_Dirty`/anonymous difference is the opposite direction: +28.0 KiB.

## Snapshot identity and startup peak

Fresh three-run snapshot measurements, `/usr/bin/time -v` maximum resident set
size:

| Build | Run | Max RSS (KiB) | PNG SHA-256 |
| --- | ---: | ---: | --- |
| baseline | 1 | 33,464 | `8b28b757…003cb` |
| baseline | 2 | 33,792 | `8b28b757…003cb` |
| baseline | 3 | 33,504 | `8b28b757…003cb` |
| **baseline mean** |  | **33,586.7** | identical |
| candidate | 1 | 33,792 | `8b28b757…003cb` |
| candidate | 2 | 33,760 | `8b28b757…003cb` |
| candidate | 3 | 33,760 | `8b28b757…003cb` |
| **candidate mean** |  | **33,770.7** | identical |

All six files were 480×620 RGB and had the full hash
`8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`.
The candidate mean is **+184.0 KiB** in this re-measurement, which is within
the observed spread and is not a startup improvement. The historical macOS
numbers (idle 34.17 MiB, peak 84.53 MiB) predate the 2026-12-14 measure-cache
change and are context only; they are not combined with these Linux numbers.

## Tests and smokes

`scripts/test-nax.sh` was run with the full 25-suite list and
`NAXUI_TEST_SUITE_TIMEOUT_SECONDS=600`. Full log:
`/tmp/naxui-week5/test-nax-full.log`. The run completed with
**25/25 suites passed, 431/431 tests passed, 0 failed, exit 0**.

Per-suite counts, in runner order:
`tests` 127, `keyboard` 8, `events` 20, `rich_text` 18, `markdown` 14,
`rich_editor` 19, `alignment` 13, `layout_primitives` 23, `serializer` 6,
`rtl_transform` 13, `float_constants` 2, `widgets` 30, `controls_wave1` 13,
web `controls_wave1` 9, `overlays` 20, `tooltip` 10, `visuals` 24,
`typography` 6, `accessibility_labels` 2, `desktop` 4, `multiwindow` 7,
`desktop_shell` 7, `desktop_lifecycle` 14, `svg` 17, `fuzz` 5.

| Check | Result | Evidence |
| --- | --- | --- |
| `tests/smoke/native_smoke.sh` with final `candidate2-counter` | **pass, exit 0**, twice | 480×620 initial, 560×360 resize, non-empty expose; Cairo idle-trace guard; 5/5 stress runs released once |
| `native_smoke.sh` with baseline, negative control | **fail, exit 1** | New guard rejects missing `idle_cache_releases=1`; expected |
| `tests/smoke/gl_state_smoke.sh` | **pass, exit 0** | `two_windows_bytes=1916928 text_max=90112 image_max=33536` |
| `tests/smoke/gpu_capacity_smoke.sh` | **pass, exit 0** | caps `8192/4096/128/64` and GPU `4096/2048/128/32` |
| `tests/smoke/event_linux_smoke.sh` | **pass, exit 0** | GTK and X11 event propagation PASS |
| `tests/smoke/gtk_ime_a11y_smoke.sh` | **pass, exit 0** | real GtkIMContext preedit/commit plus `_NAXUI_A11Y` property |
| `tests/smoke/atspi_smoke.sh` | **blocked, exit 2** | `python3-pyatspi` and GTK3/ATK development headers absent |
| `tests/smoke/fcitx5_ime_smoke.sh` | **blocked, exit 2** | `fcitx5` and `im-fcitx5.so` not installed |
| `tests/smoke/real_ime_smoke.sh` | **blocked, exit 1** | IBus present, but `ibus-libpinyin` not installed/registered |

The GTK IME probe exercised the GtkIMContext signal path with forced preedit
and commit, verified the published accessibility JSON, and reported
`real-input-method=not-exercised`. It passed with
`NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`. The AT-SPI, Fcitx5 and
real IBus failures are environment/dependency blockers and are not reported as
passes.

## CPU/FPS coverage

`benchmarks/ui/run.sh` is the unified 16-scene suite, but it is a macOS
harness: it requires Go/MyGo, Rust/Cargo, `xcrun metal`/`metallib`, a macOS
Aqua window and the macOS process sampler. It cannot run on this Linux Cairo
host, and this task did not build or run a substitute benchmark.

**Covered: 0/16 scenes. Not covered: 16/16 scenes.** The unmeasured scenes are
`counter`, `idlelist`, `list`, `grid`, `document`, `tree`, `select`,
`textarea`, `arabic`, `cards`, `hover`, `typing`, `repaint`, `largelist`,
`largefull`, and `largecards`. Consequently there is **no ≤5% CPU/FPS
regression result** for this slice. The existing unit/smoke tests are the only
performance-adjacent checks reported here.

## Remaining gates and unmeasured items

Idle gate: **29 MiB = 29,696 KiB**.

- Candidate mean idle RSS **35,669.3 KiB**: remaining **5,973.3 KiB**.
- Candidate worst run **35,692 KiB**: remaining **5,996 KiB**.
- Baseline mean idle RSS **36,782.7 KiB**: remaining **7,086.7 KiB**.
- The candidate closes **1,113.3 KiB / 7,086.7 KiB = 15.7%** of the prior
  mean gap, or **3.03%** of baseline idle RSS.

Startup-peak gate: **62 MiB = 63,488 KiB**, using runtime-valid Linux numbers:

- Candidate snapshot max RSS mean **33,770.7 KiB**, leaving **29,717.3 KiB**
  of headroom to the numeric 62 MiB gate (worst run **33,792 KiB**, leaving
  **29,696 KiB**);
- baseline snapshot max RSS mean **33,586.7 KiB**, leaving **29,901.3 KiB**.

Those snapshot numbers are Linux/Cairo and do not measure the macOS
`phys_footprint` gate. They must not be used to declare the macOS gate passing.
The Linux window `VmHWM` means are 36,782.7 KiB baseline and 36,464.0 KiB
candidate, but VmHWM is also not the macOS startup physical-footprint metric.

### What would measure the macOS gate

The current macOS CI has no Aqua GUI memory step. A CI or runner change would
need to launch the built native counter in a logged-in Aqua session, wait for
the first on-screen paint, sample `proc_pid_rusage` / `task_vm_info` physical
footprint and RSS at first paint and after the defined idle delay, and collect
`vmmap -summary` (or an equivalent mapping dump) for the same process. It
should run at least three fresh processes per build and emit the sample path,
process identity, first-paint marker, idle marker, and raw samples as an
artifact. That runner is not present or executed in this work; the exact
artifact is unmeasured.

## Blockers and limits

- No macOS host, Aqua runner, Metal toolchain or macOS process sampler was
  available; no macOS number is claimed.
- No `libpango1.0-dev`, Cairo development headers, `python3-pyatspi`,
  `fcitx5`/`im-fcitx5.so`, or `ibus-libpinyin` on this host. The affected
  a11y/IME smokes are explicitly marked blocked above.
- No unified Linux CPU/FPS runner exists in this checkout; all 16 scenes are
  unmeasured and no regression threshold is claimed.
- The `LD_PRELOAD` allocator tracker adds process overhead; its byte tables are
  attribution evidence, not process RSS or a release saving.
- The Pango font-map cache clear uses runtime `dlsym`; it is skipped if the
  symbols are unavailable. The measure-context release still records a release
  when that independent action succeeds.
- The 64 MiB Nax arena mapping is **3,836 KiB** resident, not 64 MiB of RSS.
  The 246,704-byte BSS figure is a virtual section size, not resident memory.
  No BSS-to-RSS inference is made.
