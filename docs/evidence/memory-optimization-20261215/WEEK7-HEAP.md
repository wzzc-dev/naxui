# NaxUI Week 7 — live heap attribution and a Linux RSS ratchet — 2026-12-16

## Summary

This slice starts from Week 6 tip `454dc4f` on
`wzzc-dev/naxui-counter-rss` and reuses the Xvfb idle harness, the `smaps`
parser, the pointer-aware `LD_PRELOAD` tracker, and the existing two-second
idle-release point. Every number below is a Linux/Cairo measurement; macOS
Aqua is still unmeasured.

- The fresh Week 7 baseline is **34,709.3 KiB** mean idle process Rss
  (34,704 / 34,736 / 34,688 KiB). Lazy XIM creation alone is
  **34,157.3 KiB** (**−552.0 KiB**). The one-shot idle runtime release alone
  is **31,985.3 KiB** (**−2,724.0 KiB**). The combination is
  **31,413.3 KiB** mean (*n*=3), **−3,296.0 KiB** from baseline; a six-run
  confirmation of that combination is **31,467.3 KiB** mean (min 31,312,
  max 31,544 KiB).
- The 29,696 KiB gate is **not met**. The three-run combination leaves
  **1,717.3 KiB**; the six-run confirmation leaves **1,771.3 KiB**; the worst
  observed candidate run leaves **1,848 KiB**.
- Run-1 attribution closes all **259 mappings / 31,544 KiB Rss** exactly:
  binary file-backed 7,720 KiB, Noto CJK Regular 4,504 KiB + Bold 920 KiB,
  `[heap]` 3,888 KiB, the 64 MiB Nax arena 480 KiB resident, and 2,112 KiB
  of unnamed mappings. There is no 3.8 MiB arena left to release: after the
  idle release the arena is 480 KiB and `runtime.malloc_bytes()` is
  277,824 B.
- The Nax trace attributes **2,757,632 B** to the layout caches,
  **77,824 B** to the text measure cache, **31,984 B** to the paint cache,
  and **150,688 B** to the retained view tree at the two-second idle point.
  The remaining **1,115,688 B** is not identified by a named cache counter;
  it is reported as unattributed, not guessed. After the release only
  277,824 B remains: 150,688 B retained view plus 127,136 B unattributed
  runtime baseline.
- The pointer ledger at idle records **4,721,700 B / 12,624 live
  allocations**. **3,542,020 B / 12,621** are in `[heap]` and
  **1,179,680 B / 3** are in anonymous executable-owned mappings. The
  largest owners are FreeType 2,005,941 B, the Nax executable 1,408,560 B,
  pixman 425,552 B, Cairo 402,456 B, and fontconfig 235,632 B. Lazy XIM
  removes **424,257 B** of X11 live request (498,335 B → 74,078 B), mostly
  `_XimLcctstowcs` locale tables.
- The PR #157 rtype-liveness experiment is included as a measurement only.
  On top of fndef liveness + string dedup it cuts native_counter `.ndata`
  from **3,271,128 B to 160,544 B** (**−3,110,584 B**) and the file from
  **15,418,352 B to 12,307,768 B**, but the resident `rw-p` data mapping
  stays **852 KiB** in both builds and `r-xp` stays **5,756 KiB**. The
  six-run idle means are 30,470.7 KiB (fndef) and **30,393.3 KiB** (rtype),
  a 77.3 KiB difference that is mapping/noise scale, not a 3 MiB resident
  saving. The best compiler experiment is still **697.3 KiB** above the
  gate on six runs (676.0 KiB on the first three).
- Snapshot maxima are **33,365.3 KiB** mean for the production combination
  (worst 33,536 KiB), already below the numeric 62 MiB / 63,488 KiB Linux
  startup gate. All **45/45** captured PNGs, including the 36 production
  idle/snapshot captures, are byte-identical to
  `8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`.
- `scripts/test-nax.sh` passes **25/25 suites, 431/431 tests, 0 failed,
  exit 0**. Native, event, GL state, GPU capacity, and GTK IME/a11y smokes
  pass. The unified CPU/FPS suite is macOS-only here, so **0/16 scenes**
  were covered; no <=5% claim is made. The Xvfb idle sample is 1.597248%
  over 5.008614 s.
- A 3-sample Linux/Cairo RSS ratchet is now in CI. It fails only on a mean
  regression above the recorded six-run candidate baseline
  **31,467.3 KiB** by more than 5% (limit **33,040.7 KiB**), prints the
  exact gap to 29,696 KiB, and uploads raw `smaps`/trace artifacts. The
  29,696 KiB gate is deliberately **not** a passing threshold.

The best production-only result is 31,413.3 KiB mean; the best result that
includes the compiler experiment is 30,393.3 KiB on six runs. Neither meets
29,696 KiB. Reaching the gate without changing rendered output has not been
demonstrated; the owner decision is recorded below.

## Revision and environment

| Item | Value |
| --- | --- |
| Measurement worktree | `/home/chuang/orca/workspaces/NaxUI/counter-rss` |
| Canonical repository | `/home/chuang/Code/NaxUI` |
| Week 7 base | `454dc4f` (`perf(native): trim idle heap and document Week 6 RSS`) |
| Week 5 origin | `933b7c5` |
| Branch | `wzzc-dev/naxui-counter-rss` |
| Draft PR | `#155` (not merged) |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Nax compiler | pinned v0.7.4 release build; the experiment uses a `/tmp` copy only |
| Native C compiler | GCC 13.3.0 |
| Display harness | fresh Xvfb `1280x1024x24`, `-ac` |
| Native backend | `NAXUI_NATIVE=cairo` |
| Counter binary | `/tmp/naxui-week7/bins/v4-counter`, 20,392,480 B, SHA-256 `a4ace2ca…a605190` |
| fndef/dedup experiment | `/tmp/naxui-week7/bins/fndef-dedup-counter-v4`, 15,418,352 B, SHA-256 `ebf92979…` |
| rtype experiment | `/tmp/naxui-week7/bins/rtype-counter-v4`, 12,307,768 B, SHA-256 `39aa52ae…` |

`.toolchain/nax-src` was never modified. The compiler patches were applied
to a copied compiler under `/tmp`; the resulting binaries are measurement
artifacts, not a NaxUI production merge. PRs `#148`, `#149`, `#151`, and
`#155` were not merged.

## Measurement harness and commands

Each idle variant used three fresh Xvfb servers and three fresh processes.
The harness waited for the `stage=after-2s-idle` trace line, waited the
additional settle second used by the runtime-release path, then captured
`/proc/<pid>/status`, `smaps_rollup`, `smaps`, `maps`, the executable
target, file descriptors, and the trace log. The production idle captures
are in `/tmp/naxui-week7/measure/final-v4b/{baseline,lazyxim,releaseonly,
combined}/run-{1,2,3}` plus the confirmation set in
`/tmp/naxui-week7/measure/v4-final/run-{1,2,3}`.

```sh
# Week 5/7 idle harness (window loop, Xvfb, trace, smaps capture)
/tmp/naxui-week5/measure/run_window_trace.sh <binary> <outdir> <display>

# Pointer-aware live-allocation capture (5 s delay, after the 2 s release)
/tmp/naxui-week7/measure/run_window_trace_preload.sh \
  <binary> <outdir> <display> <trace.bin> 5000

# Parsers and tables
python3 /tmp/naxui-week5/measure/parse_smaps.py <smaps>
python3 /tmp/naxui-week7/measure/summarize_run.py <run-dir>
python3 /tmp/naxui-week7/measure/anon_table.py <smaps>
python3 /tmp/naxui-week7/measure/attribute_malloc_ptr.py \
  <live.txt> <maps.txt> <exe.txt>

# Snapshot peak (Linux/Cairo)
/usr/bin/time -v env NAXUI_NATIVE=cairo <binary> --snapshot out.png

# Full tests
bash scripts/test-nax.sh

# New CI ratchet (3 samples by default)
./scripts/ci/linux-rss-ratchet.sh native_counter
```

The four production variants differ only in two environment switches:

| Variant | XIM | Runtime release |
| --- | --- | --- |
| baseline | eager (`NAXUI_XIM_EAGER=1`) | off (`NAXUI_IDLE_RUNTIME_RELEASE=0`) |
| lazyxim | lazy (default) | off |
| releaseonly | eager | on (default) |
| combined | lazy | on |

All idle runs set `NAXUI_NATIVE=cairo` and `NAXUI_MEMORY_TRACE=1`.

## Idle mapping attribution

Run 1 of the combined candidate (`v4-final/run-1`) is the attribution run:
**Rss 31,544 KiB, Pss 24,135 KiB, Private_Dirty 7,380 KiB,
RssAnon 7,364 KiB, RssFile 24,180 KiB, 259 mappings,
879,028 KiB virtual**. The per-mapping Pss sum is 24,106 KiB; the
`smaps_rollup` Pss is 24,135 KiB. The 29 KiB difference is rollup
rounding/shared-page accounting, not a missing mapping. The table below
sums to the measured process Rss exactly.

| Mapping group | Rss KiB | Pss KiB | Private_Dirty KiB | Virtual KiB | Mappings |
| --- | ---: | ---: | ---: | ---: | ---: |
| Binary file-backed (`v4-counter`) | 7,720 | 7,720 | 456 | 18,920 | 5 |
| Noto CJK Regular (`NotoSansCJKsc-Regular.otf`) | 4,504 | 4,504 | 0 | 16,056 | 1 |
| `[heap]` | 3,888 | 3,888 | 3,888 | 3,972 | 1 |
| Font/Pango stack (`pango`, `pangocairo`, `pangoft2`, `freetype`, `fontconfig`, `harfbuzz`, `fribidi`, `thai`, `datrie`) | 2,772 | 2,039 | 112 | 3,024 | 45 |
| libc + loader + libm | 2,732 | 89 | 48 | 3,232 | 15 |
| GLib/GIO core (`glib`, `gio`, `gobject`, `gmodule`) | 1,868 | 265 | 68 | 3,584 | 20 |
| Cairo/pixman/png/zlib | 1,864 | 777 | 76 | 2,328 | 20 |
| X11/XCB/Xrender/Xext/Xau | 1,224 | 707 | 84 | 1,720 | 45 |
| Anonymous runtime and tails | 1,092 | 1,092 | 1,092 | 101,040 | 21 |
| Other named indirect libs, cache files, io_uring | 1,064 | 407 | 144 | 2,176 | 64 |
| Noto CJK Bold (`NotoSansCJKsc-Bold.otf`) | 920 | 920 | 0 | 16,604 | 1 |
| Nax 512 MiB reservation | 500 | 500 | 500 | 599,940 | 1 |
| Nax 64 MiB arena | 480 | 480 | 480 | 65,536 | 1 |
| Locale/fontconfig/gconv mappings | 480 | 286 | 0 | 3,632 | 11 |
| `[stack]` | 392 | 392 | 392 | 4,468 | 1 |
| Thread stacks | 40 | 40 | 40 | 32,768 | 4 |
| Nax runtime / vdso / vvar | 4 | 0 | 0 | 28 | 3 |
| **Total** | **31,544** | **24,106** | **7,380** | **879,028** | **259** |

The binary group is five mappings, not just text and data:
`r-xp` **6,552 KiB**, `rw-p` **1,076 KiB**, and 92 KiB of ELF headers/rodata
(24 + 64 + 4 KiB). The top individual mappings are:

| Rss KiB | Pss KiB | Private_Dirty KiB | Virtual KiB | Permission | Mapping |
| ---: | ---: | ---: | ---: | --- | --- |
| 6,552 | 6,552 | 0 | 12,760 | `r-xp` | `/tmp/naxui-week7/bins/v4-counter` |
| 4,504 | 4,504 | 0 | 16,056 | `r--p` | `~/.local/share/fonts/NotoSansCJKsc-Regular.otf` |
| 3,888 | 3,888 | 3,888 | 3,972 | `rw-p` | `[heap]` |
| 1,440 | 9 | 0 | 1,568 | `r-xp` | `libc.so.6` |
| 1,076 | 1,076 | 452 | 6,040 | `rw-p` | `v4-counter` data |
| 920 | 920 | 0 | 16,604 | `r--p` | `~/.local/share/fonts/NotoSansCJKsc-Bold.otf` |
| 800 | 415 | 0 | 824 | `r-xp` | `libharfbuzz.so.0.60830.0` |
| 784 | 784 | 784 | 34,980 | `rw-p` | anonymous Nax runtime |
| 752 | 387 | 0 | 964 | `r-xp` | `libcairo.so.2.11800.0` |
| 572 | 524 | 0 | 580 | `r-xp` | `libfreetype.so.6.20.1` |
| 512 | 290 | 0 | 580 | `r-xp` | `libX11.so.6.4.0` |
| 500 | 500 | 500 | 599,940 | `rw-p` | anonymous 512 MiB-family reservation |
| 480 | 480 | 480 | 65,536 | `rw-p` | anonymous 64 MiB Nax arena |
| 392 | 392 | 392 | 4,468 | `rwxp` | `[stack]` |

### Unnamed mappings

There are **27 unnamed mappings / 2,112 KiB Rss / 799,284 KiB virtual**.
They account for all of the anonymous bytes, including the arena:

| Unnamed group | Rss KiB | Virtual KiB | Mappings | Measured location/notes |
| --- | ---: | ---: | ---: | --- |
| Nax 64 MiB arena | 480 | 65,536 | 1 | `0xc000000000-0xc004000000`, Nax GC arena |
| Nax runtime reservation | 784 | 34,980 | 1 | `0x…30b600000-…30d829000`, largest anonymous block |
| 512 MiB-family reservation | 500 | 599,940 | 1 | `0x…6c1f000-…b600000`, mostly untouched |
| Allocator metadata | 88 | 132 | 1 | glibc malloc bookkeeping |
| BSS tail | 44 | 244 | 1 | executable BSS remainder |
| Thread stacks | 40 | 32,768 | 4 | four 8 MiB `rwxp` stacks, 8–12 KiB resident each |
| Anonymous/loader tails | 176 | 65,684 | 18 | small runtime/loader reservations |
| **Total** | **2,112** | **799,284** | **27** | |

The 64 MiB arena is the live Nax heap, not 3.8 MiB of free pages: after the
release `runtime.malloc_bytes()` is 277,824 B and arena Rss is 480 KiB.
Releasing more arena pages cannot recover the gate.

### Top five remaining consumers NaxUI can change

| Rank | Consumer | Measured Rss | Why it is changeable | Owner/risk |
| ---: | --- | ---: | --- | --- |
| 1 | Binary file-backed text + data | **7,720 KiB** | The resident `r-xp`/`rw-p` pages follow the linked binary. The Week 7 compiler experiment reduced resident binary mappings to 6,704 KiB (fndef and rtype both). | Compiler/linker work; measurement only, no production merge |
| 2 | Noto CJK Regular + Bold faces | **5,424 KiB** | These are the two font files mapped for the counter's Chinese text; a smaller/subset UI font or reduced fallback coverage would change them. | Output/metrics change; owner decision |
| 3 | glibc `[heap]` | **3,888 KiB** | Lazy XIM removed 390.7 KiB of heap; the rest is live font/Cairo/fontconfig/pixman allocation plus allocator metadata. | Allocator/runtime work; freeing live objects is unsafe |
| 4 | libc + loader + libm mappings | **2,732 KiB** | Static linking could remove named loader/libc mappings, but the upper bound is not a 1:1 resident saving. | Platform/link risk; owner decision |
| 5 | Anonymous runtime and arena reservations | **1,852 KiB** (Nax runtime 784 + 512 MiB reservation 500 + arena 480 + glibc metadata 88) | Only 480 KiB is arena; the 512 MiB reservation is mostly virtual. No supported runtime capacity-release API exists. | Nax runtime/allocator work; bounded upside |

The 1,852 KiB sum excludes the 40 KiB thread stacks and 44 KiB BSS tail;
those are not independently owned levers. The 64 MiB arena's 480 KiB
resident is included because its pages are live.

## Nax `runtime.malloc_bytes()` trace

The production `v4-counter` emits opt-in trace counters. They report
requested vector capacity and struct bytes, not resident pages. At the
two-second idle point the baseline trace is:

| Stage | `malloc_bytes` B | Layout cache B | Text cache B | Paint cache B | Retained view B | Unattributed residual B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| main-start | 25,600 | 0 | 0 | 0 | 0 | 25,600 |
| after window view build | 3,505,072 | 2,705,408 | 0 | 31,984 | 150,688 | 616,992 |
| after window first layout | 3,876,960 | 2,757,632 | 77,824 | 31,984 | 150,688 | 858,832 |
| after window first paint | 4,066,152 | 2,757,632 | 77,824 | 31,984 | 150,688 | 1,048,024 |
| after 2 s idle (baseline) | 4,133,816 | 2,757,632 | 77,824 | 31,984 | 150,688 | 1,115,688 |
| after 2 s idle + runtime release | 277,824 | 0 | 0 | 0 | 150,688 | 127,136 |

The residual is computed as `malloc_bytes − layout − text − paint − view`;
it is not assigned to a subsystem because the trace does not name it. The
release removes 988,552 B of that residual, but the trace cannot say which
allocator site owns it. This is reported as unattributed rather than
guessed.

The named reducible live allocations at the baseline idle point are:

1. **Layout path/root/measure/subtree/leaf tables: 2,757,632 B.** These are
   lazy caches and were reset at idle; the next paint rebuilds them.
2. **Text measure cache: 77,824 B.** Reset at idle; entries are rebuilt on
   demand.
3. **Paint display-list cache: 31,984 B.** Reset at idle; the display list
   is rebuilt on the next paint.

The retained view tree (150,688 B, 17 nodes, 24,208 B of style storage) is
not released because it is the live UI model at idle. The image cache is
empty at idle (`image_entries=0`, `image_bytes=0`); this Cairo counter has
no GL text/image caches (`gl_active=0`, `gl_cache_bytes=0`).

## Pointer-aware live allocation ledger

The `LD_PRELOAD` tracker captured the combined candidate at the five-second
delay (`/tmp/naxui-week7/alloc-ptr-v4-final`). It records **4,721,700 B
across 12,624 live allocations**: **3,542,020 B / 12,621** in `[heap]` and
**1,179,680 B / 3** in anonymous executable-owned mappings. The capture
process Rss is **55,992 KiB**, but that figure is **not** idle Rss: the
tracker itself owns a **24,488 KiB** mapping in that process. Use the normal
harness idle Rss for the gate; use this ledger only for owner attribution.

| Owner object | Live requested B | Allocs | Of which `[heap]` B | Notes |
| --- | ---: | ---: | ---: | --- |
| FreeType | 2,005,941 | 208 | 2,005,941 | 122 `TT_RunIns` sites plus 75 `FT_Angle_Diff` |
| Nax executable (`v4-counter`) | 1,408,560 | 1,108 | 228,880 | 1,179,680 B in anon + 228,880 B in heap |
| pixman | 425,552 | 441 | 425,552 | includes `pixman_glyph_cache_create` 262,176 B |
| Cairo | 402,456 | 981 | 402,456 | includes `cairo_scaled_font_extents` 185,472 B |
| fontconfig | 235,632 | 5,559 | 235,632 | pattern/rule/font-set caches |
| X11 | 74,078 | 652 | 74,078 | lazy-XIM build; no `_XimLcctstowcs` left |
| GLib | 52,503 | 470 | 52,503 | `g_malloc`/`g_malloc0`/`g_realloc` |
| libc | 48,245 | 3,081 | 48,245 | mostly `strdup` 43,197 B / 3,068 |
| loader | 37,702 | 102 | 37,702 | dynamic loader/TLS |
| xcb | 23,852 | 5 | 23,852 | `xcb_connect_to_fd` 23,788 B |
| HarfBuzz | 4,026 | 8 | 4,026 | buffers and font funcs |
| Xrender | 2,800 | 2 | 2,800 | format query |
| Xext | 328 | 6 | 328 | extension bookkeeping |
| Xau | 25 | 1 | 25 | auth file name |
| **Total** | **4,721,700** | **12,624** | **3,542,020** | anon remainder 1,179,680 B / 3 |

Grouped by owner, the live request is:

| Group | Live requested B | Share |
| --- | ---: | ---: |
| Fonts (FreeType + fontconfig) | 2,241,573 | 47.5% |
| Nax executable | 1,408,560 | 29.8% |
| Cairo + pixman | 828,008 | 17.5% |
| X11 family (X11/xcb/Xrender/Xext/Xau) | 101,083 | 2.1% |
| libc + loader | 85,947 | 1.8% |
| GLib + HarfBuzz | 56,529 | 1.2% |
| Image/GTK/GL caches | 0 | 0% |

The `[heap]` mapping in that capture is **3,900 KiB**, while live requested
heap bytes are 3,542,020 B (3,458.0 KiB). The **451,580 B** difference is
glibc chunk headers, alignment, free chunks, and mapping/run-noise; it is
not live requested data. The normal run-1 idle heap is 3,888 KiB, 12 KiB
below the capture because the tracker changes allocation timing.

### Executable-owned call sites

Only the Nax executable owns anonymous live allocations. Its **1,408,560 B
/ 1,108 allocations** split exactly as follows. The anonymous total is
**655,392 B (`sc_map_init_64v`) + 524,288 B (`mheap_grow`) = 1,179,680 B**;
there is no third anonymous row.

| Call site | Live B | Allocs | Anonymous B | `[heap]` B |
| --- | ---: | ---: | ---: | ---: |
| `sc_map_init_64v` | 721,440 | 34 | 655,392 | 66,048 |
| `mheap_grow` | 524,288 | 1 | 524,288 | 0 |
| `mheap_sys_alloc` | 65,544 | 1 | 0 | 65,544 |
| `sc_map_put_sv` | 49,176 | 1 | 0 | 49,176 |
| `register_const_str_pool` | 40,032 | 834 | 0 | 40,032 |
| `global_loop_init` | 4,000 | 100 | 0 | 4,000 |
| `arena_hints_init` | 3,072 | 128 | 0 | 3,072 |
| `uv_loop_init` | 480 | 1 | 0 | 480 |
| `slice_new` | 160 | 4 | 0 | 160 |
| `uv_async_sleep_register` | 152 | 1 | 0 | 152 |
| `uv__realloc` | 128 | 1 | 0 | 128 |
| `memory_init` | 72 | 1 | 0 | 72 |
| `table_new` | 16 | 1 | 0 | 16 |
| **Total** | **1,408,560** | **1,108** | **1,179,680** | **228,880** |

### XIM before/after

The eager baseline capture (`measure/alloc-baseline`) has **498,335 B /
684** X11 live request. The lazy-XIM combined capture has **74,078 B /
652**. The **424,257 B** difference is the deferred XIM locale tables:
the eager call sites are `_XimLcctstowcs` 314,928 B, 52,488 B, 26,244 B,
and 26,244 B. No `_XimLcctstowcs` row remains in the lazy capture. The
production idle Rss delta from lazy XIM alone is **−552.0 KiB**, with
`[heap]` −390.7 KiB and RssFile −158.7 KiB; the extra file-page movement
is surrounding locale/fontconfig cache mapping, not a second XIM copy.

## Safe levers, measured alone and combined

### Lever A — lazy XIM creation

`native/shim.c` now defines `open_xim()` and calls it from `nu_poll()` on
`FocusIn` and `KeyPress`; window creation no longer opens XIM unless
`NAXUI_XIM_EAGER=1`. The callbacks, preedit/status attributes, focus
handling, and fallback `XIMPreeditNothing | XIMStatusNothing` path are the
same as before, just deferred until the window can receive input. No XIM
feature was removed.

Measured alone (3 runs): **34,709.3 → 34,157.3 KiB** mean idle Rss,
**−552.0 KiB**; heap 4,273.3 → 3,882.7 KiB (**−390.7 KiB**). The
production X11 live request falls 424,257 B. This is the largest safe
production cut in this slice.

### Lever B — one-shot idle runtime release

At the existing two-second idle-release tick, `native/native.n` now resets
the lazy layout, paint, and text caches, calls `runtime.gc()`, and waits a
bounded one second before the trace stage is reported. The resets are the
existing `ui.reset_layout_cache()`, `ui.reset_paint_cache()`, and
`ui.reset_text_cache()` entry points; the next paint rebuilds them. The
existing guarded glibc `malloc_trim(0)` remains at the end of
`nu_release_idle_caches()`. `NAXUI_IDLE_RUNTIME_RELEASE=0` restores Week 6
behavior for isolation.

Measured alone (3 runs): **34,709.3 → 31,985.3 KiB** mean idle Rss,
**−2,724.0 KiB**; arena Rss 3,272 → 480 KiB; `runtime.malloc_bytes()`
4,133,821.3 → 277,824 B; `[heap]` 4,273.3 → 4,278.7 KiB (a 5.3 KiB
increase, within run noise). The layout cache is 2,757,632 B and the
release removes 988,552 B of the unattributed residual as well.

The trace appears at 3.0–3.1 s instead of 2.0–2.1 s because of the bounded
settle; the release itself still fires at 2 s. This is a trace-timing
change, not a paint-time allocation or a functional cap.

### Lever C — image-cache clear at idle (null)

`nu_release_idle_caches()` calls the existing `naxui_image_cache_clear()`.
At idle the trace already reports `image_entries=0`, `image_bytes=0`, and
the pointer ledger has no image-cache owner. The clear is therefore a
**measured null**: it cannot lower idle Rss because there are no image
entries to release in this counter. It is kept as a defensive lifetime
path, not claimed as a saving.

### Lever D — `malloc_trim(0)` (retained from Week 6)

The guarded `__GLIBC__` `malloc_trim(0)` is still called at idle, never
during paint. Week 6 measured it alone as **35,640.0 → 35,397.3 KiB**
(−242.7 KiB), with `[heap]` and RssAnon each −110.7 KiB. Week 7 did not
re-isolate it because it is present in every Week 7 variant; all Week 7
“alone” deltas are relative to a baseline that already includes the trim.
The remaining `[heap]` is live font/Cairo/fontconfig data plus fragmentation
and allocator metadata, so `malloc_trim(0)` cannot remove the rest.

### Lever E — lazy font/fallback faces (unavailable)

The counter's first paint renders Chinese strings from
`examples/native_counter/native_counter.n` (`你好，…`, `你的名字`), and
`native/text.c` sets `NUX_BASE_FONT_FAMILY` to `"Noto Sans CJK SC"`
(line 154). Both Noto CJK Regular and Bold are therefore required before
the first paint; deferring either face would change first-paint glyph
coverage or metrics. Week 5 already removed the duplicate second mappings
(1,384 KiB). Week 7 leaves the **4,504 + 920 = 5,424 KiB** faces intact
and makes **no lazy-font claim**.

### Null results for the other measured owners

- **pixman glyph cache, 262,176 B:** the allocation survives the Week 5
  top-level Cairo context/surface recreation. Cairo exposes no supported
  public flush/recreate for this cache; destroying the owning scaled-font
  state would be an internal/unsafe path. No supported idle release was
  applied.
- **`sc_map`/`mheap` runtime blocks:** `sc_map_init_64v` 721,440 B and
  `mheap_grow` 524,288 B are live runtime maps. There is no runtime
  capacity-release API, and freeing them while Nax still owns the pointers
  would invalidate the interpreter. Null result; not freed.
- **Thread stacks and loader reservations:** four thread stacks are 40 KiB
  resident total; the 512 MiB-family reservation is 500 KiB resident and
  599,940 KiB virtual. Neither is owned by a NaxUI cache and neither has a
  safe idle release.

## Per-variant idle measurements

All values are KiB unless noted. Each row is three fresh runs. The baseline
already includes the Week 6 `malloc_trim(0)`; “alone” means only the named
Week 7 switch differs from that baseline.

| Variant | Rss runs | Mean Rss | Mean VmHWM | Mean RssAnon | Mean RssFile | Mean `[heap]` | Arena Rss | Mean `malloc_bytes` |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| baseline (eager XIM, release off) | 34,704 / 34,736 / 34,688 | **34,709.3** | 35,993.3 | 10,481.3 | 24,228.0 | 4,273.3 | 3,272 | 4,133,821.3 B |
| lazy XIM alone | 34,212 / 34,120 / 34,140 | **34,157.3** | 35,408.0 | 10,088.0 | 24,069.3 | 3,882.7 | 3,272 | 4,133,821.3 B |
| runtime release alone | 31,900 / 32,036 / 32,020 | **31,985.3** | 35,929.3 | 7,760.0 | 24,225.3 | 4,278.7 | 480 | 277,824 B |
| combined (lazy + release) | 31,408 / 31,312 / 31,520 | **31,413.3** | 35,341.3 | 7,353.3 | 24,060.0 | 3,881.3 | 480 | 277,824 B |

| Comparison | Rss delta KiB | Heap delta KiB | Other observed change |
| --- | ---: | ---: | --- |
| lazy vs baseline | **−552.0** | −390.7 | X11 live request −424,257 B; RssFile −158.7 KiB |
| release vs baseline | **−2,724.0** | +5.3 (noise) | arena −2,792 KiB; `malloc_bytes` −3,855,997 B |
| combined vs baseline | **−3,296.0** | −392.0 | arena −2,792 KiB; RssAnon −3,128.0 KiB |
| combined vs lazy | **−2,744.0** | −1.3 (noise) | release adds the cache/GC cut |
| combined vs release | **−572.0** | −397.3 | lazy XIM remains additive after the release |

Six-run confirmation of the combined candidate:
**31,408 + 31,312 + 31,520 + 31,544 + 31,540 + 31,480 = 188,804 KiB
/ 6 = 31,467.3 KiB**. Min 31,312, max 31,544. The three-run “best” result
and the six-run robust result differ by 54.0 KiB, well inside the observed
run-to-run spread.

## Compiler coupling measurement (PR #154 + PR #157)

This is a **measurement of the compiler/linker work, not a NaxUI production
merge**. The fndef-liveness/string-dedup patch is
`docs/evidence/binary-optimization-20261215/patches/nax-fndef-liveness.patch`
and the rtype-liveness patch is
`docs/evidence/binary-optimization-20261215/patches/nax-rtype-liveness.patch`
from `wzzc-dev/naxui-rtype-liveness` at `32e1a6c`. Both were applied to a
`/tmp` compiler copy; `.toolchain/nax-src` was not modified.

| Build | File B | `.text` B | `.data` B | `.ndata` B | `.nstrtable` B | Resident `r-xp` | Resident `rw-p` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| production `v4-counter` | 20,392,480 | 13,058,396 | 816,968 | 3,290,552 | 2,073,911 | 6,552 KiB | 1,076 KiB |
| fndef liveness + dedup | 15,418,352 | 10,279,193 | 685,224 | 3,271,128 | 127,648 | 5,756 KiB | 852 KiB |
| + rtype liveness | 12,307,768 | 10,279,193 | 685,224 | **160,544** | 127,648 | 5,756 KiB | 852 KiB |

The fndef/dedup build removes 4,974,128 B from the file. The additional
rtype switch removes **3,110,584 B** from `.ndata` and the same amount from
the file, but the resident `rw-p` data mapping is **852 KiB in both
fndef and rtype**. The resident `r-xp` mapping is **5,756 KiB in both**.
The total resident binary group is **6,704 KiB** for both experiment
builds versus **7,720 KiB** production; the 1,016 KiB reduction comes from
the shared fndef/dedup text/data layout, not from the 3,110,584 B
`.ndata` cut.

Idle Rss for the compiler builds, three fresh runs per set:

| Set | fndef mean | rtype mean | rtype − fndef |
| --- | ---: | ---: | ---: |
| first set | 30,456.0 | **30,372.0** | −84.0 KiB |
| retry set | 30,485.3 | 30,414.7 | −70.7 KiB |
| six-run combined | 30,470.7 | **30,393.3** | −77.3 KiB |

The 77.3 KiB six-run difference is the scale of mapping/run noise and is
**not** a 3.1 MiB resident saving. The best compiler mean is still
**676.0 KiB** above the gate on the first three runs and **697.3 KiB** above
it on six runs. Compared with the production combination, fndef reduces
idle Rss by **957.3 KiB** and rtype by **1,041.3 KiB** on the three-run
sets; on the six-run sets the deltas are 996.6 and 1,074.0 KiB.

Compiler snapshot maxima are **32,394.7 KiB** (fndef) and
**32,470.7 KiB** (rtype), both below the 63,488 KiB Linux startup gate.

## Snapshot peak and PNG identity

The snapshot command is `/usr/bin/time -v env NAXUI_NATIVE=cairo <binary>
--snapshot out.png`; the “Maximum resident set size” is the process peak.

| Build | Snapshot max RSS runs (KiB) | Mean KiB | Headroom to 63,488 KiB |
| --- | --- | ---: | ---: |
| baseline | 33,280 / 33,280 / 33,480 | 33,346.7 | 30,141.3 |
| lazy XIM | 33,280 / 33,280 / 33,452 | 33,337.3 | 30,150.7 |
| runtime release | 33,280 / 33,536 / 33,536 | 33,450.7 | 30,037.3 |
| combined | 33,536 / 33,280 / 33,280 | **33,365.3** | **30,122.7** (worst 29,952.0) |
| compiler fndef | 32,512 / 32,196 / 32,476 | 32,394.7 | 31,093.3 |
| compiler rtype | 32,512 / 32,464 / 32,436 | 32,470.7 | 31,017.3 |

The combined worst snapshot is 33,536 KiB, leaving 29,952 KiB to the
numeric 62 MiB Linux gate. This is a Linux/Cairo peak, not the historical
macOS physical-footprint peak.

All captured images are byte-identical to
`8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`
(480×620 RGB):

- **36/36** production idle and snapshot PNGs (12 idle + 24 snapshot);
- **45/45** including the three confirmation idle captures, the six
  compiler snapshot captures, and duplicate `actual.png`/`out.png` files;
- every one of the 45 hashes is the same value, including the compiler
  builds.

## Validation and smokes

`bash scripts/test-nax.sh` was run after the source changes and passed:

- **25/25 suites, 431/431 tests, 0 failed, exit 0**;
- full log: `/tmp/naxui-week7/logs/test-nax-full.log`.

Smoke results:

| Check | Result | Evidence |
| --- | --- | --- |
| Native window | **PASS**, exit 0 | 480×620 initial, 560×360 resize, expose non-empty; 148,800/201,600 samples |
| Linux event propagation | **PASS**, exit 0 | GTK and X11 `gtk-event-propagation=PASS`, `x11-event-propagation=PASS` |
| GL per-window state | **PASS**, exit 0 | `state=ok active=0`, `two_windows_bytes=1,916,928`, `text_max=90,112`, `image_max=33,536` |
| GPU capacity | **PASS**, exit 0 | limits and drops counted for shapes/texts/images/clips |
| GTK IME/a11y | **PASS**, exit 0 | forced preedit `你` caret 3, commit `你好` 6 bytes, a11y JSON role group/status/textbox/button, X11 property verified |
| AT-SPI host smoke | exit 2 | `python3-pyatspi` missing |
| Fcitx5 host smoke | exit 2 | `fcitx5` missing |
| Real IBus host smoke | exit 1 | `ibus-libpinyin` missing/unregistered |
| Xvfb idle CPU | **1.597248%** | ticks 14→22 at 100 Hz over 5.008614 s |
| Unified CPU/FPS | **0/16 covered** | runner is macOS-only here; 16 scenes unmeasured, no <=5% claim |

The GTK IME/a11y smoke verifies forced preedit/commit and the published
a11y tree. It does **not** exercise a real XIM engine; no real XIM engine
is installed in this container. The lazy-XIM change was therefore validated
with the X11 event smoke and the GTK IME path, not with an actual
third-party input method.

## CI Linux RSS ratchet

`scripts/ci/linux-rss-ratchet.sh` runs the built counter in three fresh
Xvfb servers, waits for the two-second idle trace, captures status,
`smaps_rollup`, `smaps`, `maps`, and the trace, and writes
`test-results/linux-rss/{samples.tsv,summary.txt,run-*/}`. It fails only
when the mean Rss exceeds the recorded Week 7 candidate baseline by more
than 5%; the 29,696 KiB gate is printed for visibility but is not a
passing threshold.

Defaults:

| Setting | Value |
| --- | ---: |
| Samples | 3 |
| Baseline | 31,467.3 KiB (six-run combined candidate mean) |
| Tolerance | 5% |
| Regression limit | 33,040.7 KiB |
| Gate printed | 29,696 KiB (not pass/fail) |

Final local 3-sample run after pinning the capture switches
(`/tmp/naxui-week7/ratchet-final2`): 31,636 / 31,404 / 31,548 KiB; mean
**31,529.3**, median 31,548, worst 31,636; mean gap to 29,696 **1,833.3
KiB**, worst gap **1,940.0 KiB**; **PASS** against 33,040.7 KiB. A preceding
3-sample run measured 31,384 / 31,544 / 31,600 KiB (mean 31,509.3), also
PASS. A relative-path invocation was exercised and passed all three
samples. An earlier calibration run measured a 31,438.7 KiB mean against a
31,521.3 KiB baseline; the 70.6 KiB difference from the six-run baseline is
run noise inside the 5% band.

The workflow uploads `test-results/linux-rss/` as `linux-rss-evidence` even
when the ratchet fails, and runs `bash -n scripts/ci/linux-rss-ratchet.sh`
in the shell-syntax step. The GitHub Actions job has not been run remotely
from this worker; the local script and its 3/3 capture path passed.

## Remaining gap and next levers

Measured production result:

- three-run combined mean **31,413.3 KiB**, gap **1,717.3 KiB**;
- six-run combined mean **31,467.3 KiB**, gap **1,771.3 KiB**;
- worst observed candidate **31,544 KiB**, gap **1,848 KiB**;
- 29,696 KiB gate: **not met**.

Measured compiler experiment:

- best three-run rtype mean **30,372.0 KiB**, gap **676.0 KiB**;
- six-run rtype mean **30,393.3 KiB**, gap **697.3 KiB**;
- six-run fndef mean **30,470.7 KiB**, gap **774.7 KiB**;
- 29,696 KiB gate: **not met**.

The best combination still needs **697.3 KiB** on six runs (676.0 KiB on
the first three). The safe production levers in this slice are already
applied: lazy XIM, idle cache reset/GC, image-cache clear (null), and the
Week 6 trim. The remaining measured candidates and their limits:

| Lever | Current resident bytes | Expected recoverable range | Risk / decision |
| --- | ---: | ---: | --- |
| Apply fndef/dedup compiler/linker work to production | Binary 7,720 KiB; experiment 6,704 KiB | **≤1,016 KiB** measured same-build | Compiler semantics; not productionized; rtype adds **0 KiB** resident |
| Smaller/subset UI font or reduced CJK fallback coverage | Noto Regular + Bold **5,424 KiB** | **0–5,424 KiB** upper bound; output/metrics change | Owner must approve rendered-output change; risk of missing glyph coverage |
| Static linking libc/loader/libm | Named mappings **2,732 KiB** | **0–2,732 KiB** upper bound, not 1:1 | Platform/link risk; glibc static duplication; owner decision |
| Nax arena page release/madvise | Arena **480 KiB** resident | **0–480 KiB** upper bound; realistically <100 KiB | Live pages must stay; no supported runtime free-page API |
| pixman glyph cache flush | **262,176 B** | ≤262,176 B upper bound | No supported public Cairo flush; internal destroy unsafe |
| Executable-owned runtime blocks (`sc_map`/`mheap`/all call sites) | **1,179,680 B** anonymous + 228,880 B heap | 0 without runtime API | Freeing live runtime maps would invalidate Nax |
| Further allocator/fragmentation work | `[heap]` **3,888 KiB** | Unquantified; likely hundreds of KiB | Must not free live font/Cairo/fontconfig objects |

**The gate cannot be met from the safe cuts alone.** Even the compiler
experiment leaves a measured 697.3 KiB six-run gap. The only measured
single consumer large enough to close it without further runtime work is
the Noto CJK face pair (5,424 KiB), and changing it changes rendered output
or metrics; static linking's 2,732 KiB upper bound could also close it,
but it is platform-risky and not 1:1. The exact owner decision is:

1. approve a font/coverage change (subset or smaller UI font) that keeps
   the counter's Chinese strings renderable, accepting a PNG/metrics change
   if unavoidable; or
2. approve a platform/link change such as static linking, accepting its
   larger platform risk and non-1:1 resident saving; or
3. keep 29,696 KiB as an aspirational gate and record the Linux/Cairo
   ratchet baseline separately, without claiming the gate.

No option above is claimed as met in this report.

## macOS gate status and required runner

The historical macOS numbers are **idle 34.17 MiB** and **peak 84.53 MiB**
(physical footprint). They predate the 2026-12-14 measure-cache change and
are context only; they are not comparable to the current Linux/Cairo Rss
numbers. **macOS idle and startup peak are unmeasured** because no Aqua
runner is available in this environment. Linux numbers are not a
substitute for the macOS gate.

To measure the macOS gate, add a macOS job with a real Aqua session (a
self-hosted macOS runner with a logged-in GUI user is the reliable option;
`macos-14` GitHub-hosted may work only if its GUI session and fonts match):

1. build native_counter with the pinned Nax toolchain and install the same
   Noto CJK faces used by the Linux evidence so rendered output is
   comparable;
2. launch the normal window event loop, wait for the two-second idle
   release plus a bounded settle, and collect three fresh samples of
   `phys_footprint` (`vmmap -summary`, `footprint`, or
   `task_info(TASK_VM_INFO)`), plus `/usr/bin/time -l` for startup peak and
   a snapshot run for the startup image;
3. upload raw `vmmap`/`footprint`/time/snapshot artifacts and report the
   mean, median, and worst of the three samples;
4. fail only after a measured macOS baseline is recorded, using the same
   explicit tolerance policy; do not encode 29,696 KiB as passing until a
   measured macOS build meets it.

Until that runner exists, the report leaves macOS idle, macOS startup peak,
Metal, Wayland, Web, and the unified 16-scene CPU/FPS suite unmeasured.

## Files changed in this slice

| File | Change |
| --- | --- |
| `native/shim.c` | Lazy `open_xim()` on focus/key (`NAXUI_XIM_EAGER=1` restores eager), image-cache trace accessors and idle clear, existing guarded `malloc_trim(0)` retained |
| `native/native.n` | Idle cache reset + `runtime.gc()` + bounded settle (`NAXUI_IDLE_RUNTIME_RELEASE=0` restores Week 6), view/event trace counters |
| `core/core.n` | `node_tree_stats()` and `text_cache_bytes()` requested-byte counters |
| `core/layout.n` | `layout_cache_bytes()` for root/path/measure/subtree/leaf tables |
| `core/paint.n` | `paint_cache_bytes()` for display-list and hash caches |
| `.github/workflows/linux.yml` | 3-sample RSS ratchet and raw evidence upload |
| `scripts/ci/linux-rss-ratchet.sh` | New Linux/Cairo idle RSS ratchet, gap reporting, artifact capture |
| `docs/evidence/memory-optimization-20261215/WEEK7-HEAP.md` | This report |

No feature was removed, no functional cap was lowered, and no unrelated
fix was included. Requested bytes, live bytes, virtual size, and resident
Rss are kept separate throughout; the `.ndata` file cut is never presented
as a resident saving.

## Blockers and unmeasured items

- **macOS Aqua:** no runner; idle and startup physical footprint unmeasured.
- **Unified CPU/FPS:** 0/16 scenes covered; the runner is macOS-only here,
  so no <=5% performance claim is made.
- **Real input method:** AT-SPI (`python3-pyatspi`), Fcitx5 (`fcitx5`), and
  real IBus (`ibus-libpinyin`) are missing; lazy XIM is covered by the X11
  event smoke and forced GTK IME/a11y smoke only.
- **Nax residual:** 1,115,688 B at baseline and 127,136 B after release is
  not attributed to a named cache. The trace does not guess an owner.
- **pixman/sc_map/mheap:** no supported idle-release path; reported as null
  results rather than freed.
- **Compiler experiment:** `/tmp` only; the 3,110,584 B `.ndata` cut did not
  move resident data, and the fndef/dedup binary reduction is not a NaxUI
  production merge.
- **CI:** the new ratchet passed locally 3/3 but the GitHub Actions job was
  not executed remotely from this worker.
- **GL RSS:** the Cairo counter does not link GL (`gl_active=0`); GL state
  and GPU smokes pass but contribute no Cairo-counter resident bytes.
