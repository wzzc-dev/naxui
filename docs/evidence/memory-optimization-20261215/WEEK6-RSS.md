# NaxUI Week 6 — remaining counter RSS, lazy-font evaluation, and compiler coupling — 2026-12-16

## Summary

This slice starts from Week 5's branch at `c2fd9c6` and measures the remaining
Linux/Cairo counter idle RSS with the same Xvfb, `smaps`, and allocation-tracking
harness.

- The fresh Week 6 release-compiler baseline is **35,640.0 KiB** mean idle
  process Rss (runs: 35,664, 35,680, 35,576 KiB). The complete attribution
  below closes to **35,664 KiB** on run 1: 260 mappings, including
  **5,384 KiB** of unnamed `[anon]` mappings, **4,392 KiB** `[heap]`, and
  **3,836 KiB** resident in the 64 MiB Nax arena.
- `malloc_trim(0)` at the existing two-second idle-release point is a real
  but small production cut: mean idle Rss falls **35,640.0 → 35,397.3 KiB**
  (**−242.7 KiB**), while `[heap]` and `RssAnon` each fall **110.7 KiB**.
  The remaining **132.0 KiB** RssFile change is mapping/cache movement and
  is not attributed to the trim call. This does not approach the 29,696 KiB
  gate.
- The CJK font lever is unavailable without changing output. The counter's
  first paint contains Chinese text and `native/text.c` selects
  `"Noto Sans CJK SC"`; the required Regular and Bold face mappings remain
  **4,504 + 920 = 5,424 KiB**. Deferring them would change the first-paint
  glyph coverage. Week 5 already removed duplicate second mappings
  (**816 + 568 = 1,384 KiB**).
- A temporary compiler experiment using the Week 5 fndef-liveness /
  string-dedup patch and a sectioned `/tmp` native archive reduces the
  resident `r-xp` counter mapping **7,036 → 5,600 KiB** (**−1,436 KiB**), the
  resident `rw-p` data mapping **912 → 752 KiB** (**−160 KiB**), and mean
  idle process Rss **35,640.0 → 33,674.7 KiB** (**−1,965.3 KiB**). This is a
  measurement of the compiler/linker work only; the compiler patch is not a
  NaxUI production change.
- The combined compiler experiment plus trim is **33,516.0 KiB** mean idle
  Rss, leaving **3,820.0 KiB** above the 29,696 KiB gate (worst run 33,556
  KiB, leaving 3,860 KiB). The production-only trim build remains
  **5,701.3 KiB** above the gate. **The gate is not met.**
- Snapshot max RSS means are **33,684.0 KiB** baseline, **33,753.3 KiB**
  trim, **31,996.0 KiB** compiler experiment, and **32,000.0 KiB** combined.
  All are Linux/Cairo measurements, not the macOS physical-footprint gate.
  All 24 idle/snapshot PNGs are byte-identical to the established
  `8b28b757…55003cb` 480×620 RGB image.

The result is a Linux/Cairo result. macOS, Metal, Wayland, Web, GTK+GL and the
unified 16-scene CPU/FPS suite were not measured and are not claimed.

## Revision and environment

| Item | Value |
| --- | --- |
| Measurement worktree | `/home/chuang/orca/workspaces/NaxUI/counter-rss` |
| Canonical repository | `/home/chuang/Code/NaxUI` |
| Week 6 base | `c2fd9c6` (`perf(native): release Cairo and Pango caches at idle`) |
| Week 5 branch base | `933b7c5` |
| Branch | `wzzc-dev/naxui-counter-rss` |
| Draft PR | `#155` |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Nax compiler | v0.7.4 release build, 2026-12-16 for the temporary experiment |
| Release compiler | Nax v0.7.4 release build used for the baseline and trim builds |
| Native C compiler | GCC 13.3.0 |
| Display harness | fresh Xvfb `1280x1024x24`, `-ac` |
| Native backend | `NAXUI_NATIVE=cairo` |

PRs `#148`, `#149`, `#151`, and `#155` were not merged. The only production
source edit in this slice is the guarded glibc trim call in `native/shim.c`.
The compiler experiment lives only in `/tmp`; it is not committed to NaxUI.

## Measurement harness

The Week 5 harness was reused unchanged:

- `/tmp/naxui-week5/measure/run_window_trace.sh <binary> <outdir> <display>`
- `/tmp/naxui-week5/measure/parse_smaps.py`
- `/tmp/naxui-week5/measure/libmalloc_trace.so`

Each idle run starts a fresh Xvfb server, waits for the
`stage=after-2s-idle` trace line, waits one additional second, then captures
`/proc/<pid>/status`, `/proc/<pid>/smaps_rollup`,
`/proc/<pid>/smaps`, `/proc/<pid>/maps`, the process image, and the trace log.
The Week 6 idle directories are:

- `/tmp/naxui-week6/measure/baseline/run-{1,2,3}`
- `/tmp/naxui-week6/measure/trim/run-{1,2,3}`
- `/tmp/naxui-week6/measure/gc-clean/run-{1,2,3}`
- `/tmp/naxui-week6/measure/gc-trim/run-{1,2,3}`

The snapshot command was:

```sh
xvfb-run -a -s "-screen 0 900x700x24" \
  /usr/bin/time -v env NAXUI_NATIVE=cairo <binary> --snapshot out.png
```

Three fresh snapshots were taken per build in
`/tmp/naxui-week6/snapshot-{baseline,trim,gc-clean,gc-trim}/run-{1,2,3}`.

## Attribution of the release baseline

Authoritative run: `/tmp/naxui-week6/measure/baseline/run-1`.
The `smaps_rollup` capture reports **Rss 35,664 KiB**, **Pss 28,273 KiB**,
and **Private_Dirty 11,160 KiB**. The 260 `smaps` mappings sum to the same
Rss and Private_Dirty; their Pss rows sum to 28,241 KiB, a 32 KiB difference
from the sequential rollup read. Virtual sizes are kept separate from
resident bytes throughout.

### Largest named mappings

KiB. `Virtual` is mapping `VmSize`; `Rss`, `Pss`, and `PD` are resident
values measured by `smaps`.

| Mapping | Virtual | Rss | Pss | PD |
| --- | ---: | ---: | ---: | ---: |
| binary `r-xp` | 12,732 | 7,036 | 7,036 | 0 |
| `NotoSansCJKsc-Regular.otf` | 16,056 | 4,504 | 4,504 | 0 |
| `[heap]` | 4,912 | 4,392 | 4,392 | 4,392 |
| Nax 64 MiB arena (`c000000000-c004000000`) | 65,536 | 3,836 | 3,836 | 3,836 |
| libc `r-xp` | 1,568 | 1,440 | 9 | 0 |
| `NotoSansCJKsc-Bold.otf` | 16,604 | 920 | 920 | 0 |
| binary `rw-p` data | 6,024 | 912 | 912 | 452 |
| Nax runtime anonymous reservation | 35,284 | 876 | 876 | 876 |
| libharfbuzz `r-xp` | 824 | 800 | 415 | 0 |
| libcairo `r-xp` | 964 | 752 | 387 | 0 |
| libfreetype `r-xp` | 580 | 572 | 524 | 0 |
| libglib `r-xp` | 640 | 568 | 27 | 0 |
| libX11 `r-xp` | 580 | 448 | 226 | 0 |
| libpixman `r-xp` | 564 | 432 | 25 | 0 |
| Nax 512 MiB-family anonymous reservation | 599,636 | 400 | 400 | 400 |
| main `[stack]` | 4,468 | 396 | 396 | 396 |

### Complete mapping grouping

All 260 mappings from run 1 are assigned exactly once. The table is generated
from `/tmp/naxui-week6/classify_smaps.py`; `Other anonymous/loader tails` is
19 unnamed mappings with no individual mapping larger than 20 KiB.

| Group | Rss KiB | Pss KiB | PD KiB | Virtual KiB | Count |
| --- | ---: | ---: | ---: | ---: | ---: |
| Binary file-backed mappings | 8,040 | 8,040 | 456 | 18,876 | 5 |
| Noto CJK Regular face | 4,504 | 4,504 | 0 | 16,056 | 1 |
| glibc `[heap]` | 4,392 | 4,392 | 4,392 | 4,912 | 1 |
| Nax 64 MiB arena | 3,836 | 3,836 | 3,836 | 65,536 | 1 |
| GLib/GIO/system support | 2,900 | 640 | 200 | 5,652 | 85 |
| Font/Pango shaping libraries | 2,524 | 1,863 | 96 | 2,772 | 35 |
| libc + loader | 2,048 | 52 | 40 | 2,300 | 10 |
| Cairo/pixman/png/zlib | 1,884 | 783 | 76 | 2,328 | 20 |
| X11/XCB/Xrender | 1,184 | 667 | 84 | 1,720 | 45 |
| Noto CJK Bold face | 920 | 920 | 0 | 16,604 | 1 |
| Nax runtime anonymous reservation | 876 | 876 | 876 | 35,284 | 1 |
| libm | 648 | 59 | 8 | 932 | 5 |
| locale/fontconfig/gconv caches | 476 | 293 | 0 | 3,632 | 11 |
| Nax 512 MiB-family reservation | 400 | 400 | 400 | 599,636 | 1 |
| main `[stack]` | 396 | 396 | 396 | 4,468 | 1 |
| fontconfig runtime + cache | 324 | 212 | 12 | 324 | 5 |
| Other anonymous/loader tails | 100 | 100 | 100 | 65,604 | 19 |
| Nax 128 KiB allocator metadata | 84 | 84 | 84 | 132 | 1 |
| Binary anonymous BSS tail | 52 | 52 | 52 | 240 | 1 |
| Thread stacks (4 × 8 MiB virtual) | 36 | 36 | 36 | 32,768 | 4 |
| io_uring rings | 36 | 36 | 16 | 36 | 4 |
| vdso/vvar | 4 | 0 | 0 | 28 | 3 |
| **Total** | **35,664** | **28,241** | **11,160** | **879,840** | **260** |

### Anonymous and allocator detail

The complete unnamed `[anon]` set is 28 mappings and **5,384 KiB** resident.
It decomposes exactly as follows; these are resident bytes, not the much
larger virtual reservation sizes.

| Anonymous consumer | Rss KiB | Virtual KiB | Count | Notes |
| --- | ---: | ---: | ---: | --- |
| Nax 64 MiB arena | 3,836 | 65,536 | 1 | `c000000000-c004000000` |
| Nax runtime reservation | 876 | 35,284 | 1 | caller `0x101f13a` in Week 5 mmap trace |
| Nax 512 MiB-family reservation | 400 | 599,636 | 1 | caller `0x101f178`; large virtual reservation |
| Nax allocator metadata | 84 | 132 | 1 | caller `0x101f27e` |
| Binary anonymous BSS tail | 52 | 240 | 1 | `166f000-16ab000` |
| Thread stacks | 36 | 32,768 | 4 | each 8 MiB virtual, only touched pages resident |
| Other anonymous/loader tails | 100 | 65,604 | 19 | largest individual mapping 20 KiB |
| **`[anon]` total** | **5,384** | **799,200** | **28** | |

`[heap]` is a separate 4,392 KiB resident mapping. No additional large
malloc arena appears in `smaps`; the 19 `Other anonymous/loader tails` mappings
are all at most 20 KiB after excluding the named Nax and thread-stack rows.
The four `anon_inode:[io_uring]` rows add another 36 KiB and are not part of
`[anon]`.

## Malloc/runtime owner split

This dump is from the same pre-Week-6 candidate runtime used by Week 5:
`/tmp/naxui-week5/measure/alloc-candidate2-final/attrib.txt`. It is an
`LD_PRELOAD` live-requested-byte attribution, not process RSS and not a
release saving. It contains 12,652 live allocations and **5,145,785 requested
bytes**.

| Functional owner | Owner rows | Requested bytes |
| --- | --- | ---: |
| Fonts | libfreetype + libfontconfig | 2,241,549 |
| Cairo surfaces and glyph caches | libcairo + libpixman | 828,008 |
| Text layout/shaping bookkeeping | libglib + libharfbuzz | 56,529 |
| Nax executable/heap allocations | executable | 1,408,368 |
| X11/XIM/XCB/Xrender | libX11, libxcb, libXrender, libXext, libXau | 525,340 |
| libc and loader | libc + ld-linux | 85,991 |
| Image decode | libpng had no live owner row at the 3 s dump | 0 |
| GTK/GL | not linked in the Cairo counter | 0 |
| **Total** | all owner rows | **5,145,785** |

The Nax trace's `runtime.malloc_bytes()` is a separate allocator counter. At
the 2 s idle stage it is **3,998,408 bytes** for baseline and
**3,998,397.3 bytes** mean for trim (three runs). It does not include Cairo,
Pango, fontconfig, font, or libc allocations.

The largest live requested blocks remained the Nax hash map
`sc_map_init_64v` **524,304 B**, `mheap_grow` **524,288 B**, XIM
`_XimLcctstowcs` **314,928 B**, and `pixman_glyph_cache_create`
**262,176 B**. No measured owner cache beyond the Week 5 Pango/cairo release
was safely removable in this slice.

## Top measured changeable consumers

Ranked by resident bytes that NaxUI owns or can influence. The status column
states whether the lever was measured, not whether it is safe to ship.

| Rank | Consumer | Measured resident bytes | Week 6 status |
| ---: | --- | ---: | --- |
| 1 | Binary text + data mappings | **7,948 KiB** (7,036 text + 912 data); including headers, 8,040 KiB | Compiler/linker experiment reduced resident text **−1,436 KiB** and data **−160 KiB**, total **−1,596 KiB** |
| 2 | Noto CJK Regular + Bold faces | **5,424 KiB** (4,504 + 920) | Lazy deferral unavailable without changing first-paint CJK output; subsetting/smaller UI font remains a risked lever |
| 3 | glibc `[heap]` | **4,392 KiB** | `malloc_trim(0)` at idle returned **110.7 KiB** mean; remaining fragmentation/live heap stayed resident |
| 4 | Nax 64 MiB arena | **3,836 KiB** resident (not 64 MiB) | Page release/`madvise` remains the main next lever; allocator correctness risk |
| 5 | Nax runtime + 512 MiB-family reservations | **1,276 KiB** resident (876 + 400) | Could potentially release unused reservation pages; runtime/ownership risk |

The font/Pango shaping library mappings (2,524 KiB), Cairo/pixman library
mappings (1,884 KiB), and X11 library mappings (1,184 KiB) are code mappings,
not optional idle caches; they are not presented as removable RSS without a
larger build change.

## Lever A: glibc idle trim

### Change

`native/shim.c` now includes `<malloc.h>` under `__GLIBC__` and calls
`malloc_trim(0)` at the end of `nu_release_idle_caches()`, after the Week 5
Cairo/Pango release. The existing window-loop one-shot path calls this only
after at least 2,000 ms without animation or scheduled work; it is never
called during paint.

The trim build is `/tmp/naxui-week6/bins/trim-counter`, size
**20,343,576 bytes**, SHA-256
`d2d71f0c7a5fa03e68f50eeac332a3534fdf90649a507357ad1df2e5acf69cb7`.
`readelf` and disassembly confirm `malloc_trim@GLIBC_2.2.5` is called from
`nu_release_idle_caches`.

### Result

Three fresh runs, KiB unless noted:

| Run | VmHWM | Rss | Pss | PD | RssAnon | RssFile | `[heap]` | arena Rss | runtime malloc B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| baseline 1 | 36,476 | 35,664 | 28,273 | 11,160 | 11,144 | 24,520 | 4,392 | 3,836 | 3,998,408 |
| baseline 2 | 36,420 | 35,680 | 28,287 | 11,164 | 11,148 | 24,532 | 4,392 | 3,836 | 3,998,408 |
| baseline 3 | 36,484 | 35,576 | 28,210 | 11,160 | 11,144 | 24,432 | 4,388 | 3,836 | 3,998,408 |
| **baseline mean** | **36,460.0** | **35,640.0** | **28,256.7** | **11,161.3** | **11,145.3** | **24,494.7** | **4,390.7** | **3,836** | **3,998,408** |
| trim 1 | 36,456 | 35,404 | 28,097 | 11,036 | 11,020 | 24,384 | 4,268 | 3,836 | 3,998,408 |
| trim 2 | 36,232 | 35,416 | 28,112 | 11,060 | 11,044 | 24,372 | 4,288 | 3,836 | 3,998,376 |
| trim 3 | 36,220 | 35,372 | 28,084 | 11,056 | 11,040 | 24,332 | 4,284 | 3,836 | 3,998,408 |
| **trim mean** | **36,302.7** | **35,397.3** | **28,097.7** | **11,050.7** | **11,034.7** | **24,362.7** | **4,280.0** | **3,836** | **3,998,397.3** |
| **delta** | **−157.3** | **−242.7** | **−159.0** | **−110.7** | **−110.7** | **−132.0** | **−110.7** | **0** | **−10.7 B** |

The trim is a near-null lever for the five-MiB-scale gap. `malloc_trim(0)`
returns free pages above the top of the heap and from free arenas; it cannot
return live allocations or pages trapped below/fragmenting the top of the
main heap. The measured heap reduction is **110.7 KiB**, matching the
`RssAnon`/`Private_Dirty` reduction. The process Rss reduction is 242.7 KiB
because file-backed mappings also moved by 132.0 KiB; that file portion is not
claimed as a trim saving. The remaining heap mapping is still 4,280.0 KiB
mean.

## Lever B: lazy CJK/fallback font faces

### Evaluation

The counter's first paint is not Latin-only. `examples/native_counter/native_counter.n`
contains `点击输入框，用输入法输入中文试试。`, `已完成`, `你的名字`, and
`备注（支持多行、Ctrl+C/X/V）`; `native/text.c` has the base family
`"Noto Sans CJK SC"` at line 154 and uses it for the default text and
Cairo paths. The first-paint window therefore genuinely shapes CJK text
through Pango/HarfBuzz/FreeType.

The measured resident font mappings are identical in baseline and trim:
`NotoSansCJKsc-Regular.otf` **4,504 KiB** and
`NotoSansCJKsc-Bold.otf` **920 KiB**, total **5,424 KiB**. Week 5 had already
removed the duplicate second Regular/Bold mappings (**816 + 568 = 1,384
KiB**) by clearing the Pango font-map cache after paint. The remaining first
faces are needed for the visible text.

Deferring the first Regular/Bold face load until a glyph needs it would
either remove CJK glyph coverage from the first paint or force a fallback
face with different metrics/output. No such code change was made; this is a
measured null lever, not a failed build. PNG identity after the trim and
compiler variants confirms the retained faces preserve the 480×620 output.

### Font result

| Build | Regular Rss | Bold Rss | Total | PNG |
| --- | ---: | ---: | ---: | --- |
| baseline | 4,504 | 920 | 5,424 | `8b28b757…55003cb` |
| trim | 4,504 | 920 | 5,424 | identical |
| compiler experiment | 4,504 | 920 | 5,424 | identical |
| combined | 4,504 | 920 | 5,424 | identical |

The next font-side option is a smaller/subsetted UI font or a deliberate
coverage change, not a lazy-load change. Its measured upper bound is the
5,424 KiB face mapping; realized savings are not measured or claimed.

## Lever C: compiler resident coupling (measurement only)

### Build

A clean detached worktree at `c2fd9c6` was created at
`/tmp/naxui-week6-clean`. It contains Week 5's runtime but **not** the Week 6
trim patch, so this lever is independent. The Week 5 fndef-liveness/string-
dedup patch was applied only to the temporary compiler copy
`/tmp/nax-src-week5` (never to `/home/chuang/Code/NaxUI/.toolchain/nax-src`).
The patched compiler is `nax v0.7.4 - release build 2026-12-16`.

The native archive was rebuilt with:

```sh
gcc -O2 -fPIC -ffunction-sections -fdata-sections \
  -c /tmp/naxui-week6-clean/native/<file>.c \
  -o /tmp/naxui-week6/sectioned/<file>.o
ar rcs /tmp/naxui-week6/sectioned/libnaxui_native.a \
  /tmp/naxui-week6/sectioned/*.o
```

and linked with the temporary compiler using:

```sh
NAX_ROOT=/tmp/nax-src-week5 \
NAX_ELF_FUNCTION_SECTIONS=1 \
NAX_FNDEF_LIVENESS=1 \
NAX_ELF_METADATA_DEDUP=1 \
/tmp/nax-src-week5/build/nax build \
  examples/native_counter/native_counter.n \
  -o /tmp/naxui-week6/bins/gc-clean-counter \
  --ld "$(command -v ld)" --ldflags \
  "-O1 --gc-sections --print-gc-sections -lc -ldl -lm -lX11 -lxcb \
   $(gcc -print-file-name=libX11-xcb.so.1) \
   $(gcc -print-file-name=libcairo.so.2) \
   /tmp/naxui-week6/sectioned/libnaxui_native.a \
   $(gcc -print-libgcc-file-name) \
   -dynamic-linker $(gcc -print-file-name=ld-linux-x86-64.so.2)"
```

The binary is **15,373,328 bytes**, SHA-256
`b3ee27c1623b1ae0bd360037c86ba8ccc55315fbcfb4ed36ef47ce06bac1849e`.
This experiment is not a NaxUI production merge; the compiler patch remains
outside the repository.

### Result

Three fresh runs, KiB:

| Run | VmHWM | Rss | Pss | PD | RssAnon | RssFile | `[heap]` | arena Rss | runtime malloc B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| gc-clean 1 | 34,320 | 33,592 | 26,329 | 10,804 | 10,788 | 22,804 | 4,392 | 3,836 | 3,998,512 |
| gc-clean 2 | 34,324 | 33,604 | 26,321 | 10,792 | 10,776 | 22,828 | 4,384 | 3,836 | 3,998,512 |
| gc-clean 3 | 34,580 | 33,828 | 26,430 | 10,796 | 10,780 | 23,048 | 4,388 | 3,836 | 3,998,512 |
| **gc-clean mean** | **34,408.0** | **33,674.7** | **26,360.0** | **10,797.3** | **10,781.3** | **22,893.3** | **4,388.0** | **3,836** | **3,998,512** |
| **vs baseline** | **−2,052.0** | **−1,965.3** | **−1,896.7** | **−364.0** | **−364.0** | **−1,601.4** | **−2.7** | **0** | **+104 B** |

Resident binary mappings, measured from the same runs:

| Build | text `r-xp` Rss | text virtual | data `rw-p` Rss | data virtual |
| --- | ---: | ---: | ---: | ---: |
| baseline `candidate2-counter` | 7,036 | 12,732 | 912 | 6,024 |
| gc-clean | **5,600** | **10,016** | **752** | **3,980** |
| **delta** | **−1,436** | **−2,716** | **−160** | **−2,044** |

GNU `size` also shows the section-accounting change, but section sizes are
virtual bytes, not resident bytes: baseline text/data **13,149,868 /
6,168,605 B**; gc-clean text/data **10,362,758 / 4,075,309 B**. The measured
resident mapping drop is the 1,596 KiB text+data figure above, not the
2,787,110 + 2,093,296 byte section-size drop.

The process Rss drop is 1,965.3 KiB, while the binary file-backed mapping drop
is 1,596 KiB; the remaining 369.3 KiB is other file mappings and run noise.
No BSS-to-RSS inference is made.

## Combined trim + compiler measurement

The combined binary `/tmp/naxui-week6/bins/gc-trim-counter` was built from
the current trim source with the same temporary compiler/sectioned archive
recipe. It is **15,373,408 bytes**, SHA-256
`fb31651cbd3e442aa7c3a56d263d9cd9bcf06fb2a293143fa02cbc38f9364435`.
It is an experiment, not a production merge.

| Run | VmHWM | Rss | Pss | PD | RssAnon | RssFile | `[heap]` | arena Rss | runtime malloc B |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| gc-trim 1 | 34,580 | 33,556 | 26,241 | 10,688 | 10,672 | 22,884 | 4,272 | 3,836 | 3,998,528 |
| gc-trim 2 | 34,328 | 33,492 | 26,188 | 10,696 | 10,680 | 22,812 | 4,284 | 3,836 | 3,998,480 |
| gc-trim 3 | 34,336 | 33,500 | 26,196 | 10,704 | 10,688 | 22,812 | 4,288 | 3,836 | 3,998,512 |
| **gc-trim mean** | **34,414.7** | **33,516.0** | **26,208.3** | **10,696.0** | **10,680.0** | **22,836.0** | **4,281.3** | **3,836** | **3,998,506.7** |
| **vs baseline** | **−2,045.3** | **−2,124.0** | **−2,048.4** | **−465.3** | **−465.3** | **−1,658.7** | **−109.3** | **0** | **+98.7 B** |
| **vs gc-clean** | **+6.7** | **−158.7** | **−151.7** | **−101.3** | **−101.3** | **−57.3** | **−6.7** | **0** | **−5.3 B** |

The trim lever and compiler lever are additive only approximately: trim
alone reduces 242.7 KiB and the compiler alone 1,965.3 KiB, while the
combination reduces 2,124.0 KiB from the fresh baseline. The best measured
combination remains **3,820.0 KiB above the 29,696 KiB idle gate**.

## Snapshot, identity, and startup peak

Fresh three-run `/usr/bin/time -v` maximum RSS, KiB:

| Build | Run 1 | Run 2 | Run 3 | Mean | Delta vs baseline |
| --- | ---: | ---: | ---: | ---: | ---: |
| baseline | 33,536 | 33,724 | 33,792 | **33,684.0** | — |
| trim | 33,784 | 33,720 | 33,756 | **33,753.3** | +69.3 |
| gc-clean | 31,988 | 32,000 | 32,000 | **31,996.0** | −1,688.0 |
| gc-trim | 32,000 | 32,000 | 32,000 | **32,000.0** | −1,684.0 |

All twelve snapshot PNGs and all twelve idle window PNGs had SHA-256
`8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`,
480×620 RGB, non-interlaced. That is **24/24 byte-identical PNGs** across the
four builds. The snapshot maxima are Linux/Cairo process maxima; they are not
macOS physical-footprint samples.

## Tests and smokes

Full suite command:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_TEST_SUITE_TIMEOUT_SECONDS=600 \
bash scripts/test-nax.sh
```

Full log: `/tmp/naxui-week6/logs/test-nax-full.log`.
The run completed with **25/25 suites passed, 431/431 tests passed, 0 failed,
exit 0**. Per-suite counts in runner order: `tests` 127, `keyboard` 8,
`events` 20, `rich_text` 18, `markdown` 14, `rich_editor` 19, `alignment` 13,
`layout_primitives` 23, `serializer` 6, `rtl_transform` 13,
`float_constants` 2, `widgets` 30, `controls_wave1` 13, web
`controls_wave1` 9, `overlays` 20, `tooltip` 10, `visuals` 24,
`typography` 6, `accessibility_labels` 2, `desktop` 4, `multiwindow` 7,
`desktop_shell` 7, `desktop_lifecycle` 14, `svg` 17, `fuzz` 5.

| Check | Result | Evidence |
| --- | --- | --- |
| `native_smoke.sh` with trim build, run 1 | **PASS, exit 0** | Cairo idle release guard; initial 480×620, resized 560×360, expose non-empty |
| `native_smoke.sh` with trim build, run 2 | **PASS, exit 0** | same checks |
| `native_smoke.sh` with pre-Week-5 baseline | **FAIL, exit 1** | expected `idle_cache_releases=1` guard rejection |
| `event_linux_smoke.sh` | **PASS, exit 0** | GTK and X11 event propagation PASS |
| `gl_state_smoke.sh` | **PASS, exit 0** | `two_windows_bytes=1916928 text_max=90112 image_max=33536` |
| `gpu_capacity_smoke.sh` | **PASS, exit 0** | GL/GPU caps unchanged; overflow counts exact |
| `gtk_ime_a11y_smoke.sh` | **PASS, exit 0** | GtkIMContext preedit/commit and `_NAXUI_A11Y` JSON; `real-input-method=not-exercised` |
| `atspi_smoke.sh` | **BLOCKED, exit 2** | `python3-pyatspi` absent |
| `fcitx5_ime_smoke.sh` | **BLOCKED, exit 2** | `fcitx5` absent |
| `real_ime_smoke.sh` | **BLOCKED, exit 1** | IBus is present, but `ibus-libpinyin` is not installed/registered |

The GTK IME/a11y probe verified `你好` preedit/commit, caret 3, six committed
UTF-8 bytes, the `_NAXUI_A11Y` property, and the guest tree/role/value
publication. It did not exercise a real system input method. The AT-SPI,
Fcitx5, and real IBus rows are dependency blockers and are not reported as
passes.

The existing `native_smoke.sh` guard
`stage=after-2s-idle … idle_cache_releases=1` remains the stable regression
guard. No 29,696 KiB RSS threshold is encoded as a passing test because it is
not met.

## Idle CPU sample

With the trim build, a 5.000492 s sample of process `utime+stime` across all
tasks, starting after the 2 s idle trace and one settle second, measured:

| Metric | Value |
| --- | ---: |
| start jiffies | 16 |
| end jiffies | 28 |
| clock ticks per second | 100 |
| elapsed | 5.000492 s |
| CPU | **2.399764%** |

This is one Xvfb/Cairo idle sample, not a CPU/FPS regression comparison; no
pre-trim idle sample was taken in this slice.

## CPU/FPS coverage

`benchmarks/ui/run.sh` is the unified 16-scene runner, but it is macOS-only:
it requires Go/MyGo, Rust/Cargo, `xcrun metal`/`metallib`, a macOS Aqua
window, and the macOS process sampler. It cannot run on this Linux Cairo
host. **Covered: 0/16 scenes. Unmeasured: 16/16 scenes.** The scenes are
`counter`, `idlelist`, `list`, `grid`, `document`, `tree`, `select`,
`textarea`, `arabic`, `cards`, `hover`, `typing`, `repaint`, `largelist`,
`largefull`, and `largecards`. No ≤5% CPU/FPS regression result is claimed.

## Remaining gates

### Linux/Cairo idle

Gate: **29 MiB = 29,696 KiB**.

| Build | Mean Rss | Remaining to gate | Worst run | Worst remaining |
| --- | ---: | ---: | ---: | ---: |
| fresh baseline | 35,640.0 | 5,944.0 | 35,680 | 5,984.0 |
| trim (production candidate) | **35,397.3** | **5,701.3** | 35,416 | 5,720.0 |
| compiler experiment | 33,674.7 | 3,978.7 | 33,828 | 4,132.0 |
| compiler + trim experiment | **33,516.0** | **3,820.0** | 33,556 | 3,860.0 |

The production-only trim still needs **5,701.3 KiB** mean, and the best
measured experimental combination still needs **3,820.0 KiB**. The gate is
not met and is not encoded as passing anywhere.

### Linux/Cairo startup snapshot

Numeric 62 MiB gate: **63,488 KiB**.

| Build | Mean max RSS | Headroom to 63,488 | Worst run | Worst headroom |
| --- | ---: | ---: | ---: | ---: |
| fresh baseline | 33,684.0 | 29,804.0 | 33,792 | 29,696.0 |
| trim | 33,753.3 | 29,734.7 | 33,784 | 29,704.0 |
| compiler + trim | 32,000.0 | 31,488.0 | 32,000 | 31,488.0 |

These are runtime-valid Linux/Cairo snapshot maxima. The historical macOS
numbers are **34.17 MiB idle and 84.53 MiB startup peak**, but they predate
the 2026-12-14 measure-cache change and were not measured here. Linux numbers
are not substituted for the macOS gate.

### What would measure the macOS gate

The current macOS CI has no Aqua GUI memory step. A CI/runner change would
need to launch the built native counter in a logged-in Aqua session, wait for
the first on-screen paint, sample `proc_pid_rusage` / `task_vm_info` physical
footprint and RSS at first paint and after the defined 2 s idle, and collect
`vmmap -summary` for the same process. It should run at least three fresh
processes per build and emit the process identity, first-paint and idle
markers, and raw samples as artifacts. That runner is not present or executed
here; the macOS idle and startup-peak gates remain unmeasured.

## Next defensible levers

No additional production edit was made in this slice. The measured residual
points to the following options, with risks:

| Option | Measured resident headroom | Expected saving range | Risk |
| --- | ---: | --- | --- |
| Nax arena page release/`madvise` | 3,836 KiB arena + 1,276 KiB named reservations | 3,836 KiB upper bound for the arena; page-release correctness unmeasured | Allocator/page-ownership or use-after-release; could add faults during later paints |
| Smaller/subsetted UI font or deliberate coverage change | 5,424 KiB first Noto faces | Upper bound 5,424 KiB; realized saving not measured | Rendered output, CJK/fallback coverage, metrics, and PNG identity change |
| Static linking of libc/loader/libm | 2,048 + 648 = 2,696 KiB named library mappings | Not a 1:1 saving; static pages may be touched differently | Platform/toolchain, TLS/locale/loader behavior, licensing and build complexity |
| GTK-free build | 0 KiB attributable in this Cairo counter | 0 | GTK is already not linked; this is not a lever for the counter |
| Heap allocator/fragmentation change | Remaining ~4,280 KiB `[heap]` after trim | Only 110.7 KiB proven by `malloc_trim(0)`; larger change unmeasured | Allocator policy change, regression, and live-object ownership |

Any future gate claim must repeat the three-run idle harness and validate
25/25 suites, 431/431 tests, PNG identity, event/native/GL smokes, a11y/IME,
and the available CPU/FPS subset. The 29,696 KiB gate remains open.

## Blockers and unmeasured items

- No macOS host, Aqua runner, Metal toolchain, or macOS process sampler was
  available. No macOS number is claimed.
- The unified CPU/FPS runner is macOS-only; 16/16 scenes are unmeasured.
- AT-SPI is blocked by missing `python3-pyatspi`; Fcitx5 by missing
  `fcitx5`/`im-fcitx5.so`; real IBus by missing/registered
  `ibus-libpinyin`. These are environment blockers, not passes.
- The compiler experiment is a `/tmp` measurement of PR #154's compiler work;
  it is not a NaxUI production merge and is not committed.
- The `LD_PRELOAD` owner table reports requested allocation bytes and has
  overhead; it is not process RSS.
- The 64 MiB Nax arena is 3,836 KiB resident. Its 65,536 KiB virtual size is
  not an RSS claim. BSS/section sizes are virtual bytes and are not used as
  resident evidence.
