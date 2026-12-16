# NaxUI Week 8 — live heap and unnamed mappings after idle release — 2026-12-16

## Summary

This slice starts from Week 7 tip `f3b27b6` on
`wzzc-dev/naxui-counter-rss` and reuses the Xvfb idle harness, `smaps`
parser, pointer-aware `LD_PRELOAD` ledger, and two-second idle-release
point. Every number below is a Linux/Cairo measurement; macOS Aqua is
still unmeasured.

- The production candidate now measures **31,158.0 KiB** mean idle process
  Rss over six fresh runs (three-run set **31,149.3 KiB**; worst observed
  six-run candidate **31,204 KiB**). The 29,696 KiB gate is **not met**; the
  six-run gap is **1,462.0 KiB**.
- The only safe production cut in this slice is **fontconfig release with
  `FcFini()` at the existing two-second idle point**. It is skipped when
  GTK is active, is opt-out with `NAXUI_IDLE_FONTCONFIG_RELEASE=0`, and
  lowers six-run idle Rss from **31,497.3 KiB to 31,158.0 KiB**
  (**−339.3 KiB**). The pointer ledger shows **−235,371 B / −7,600 live
  allocations**, of which fontconfig is **−196,392 B** and libc
  **−38,979 B**.
- Pango font-map shutdown, dropping the default Pango/Cairo font map,
  forcing immediate `FcInit()`, Cairo surface/context destruction, pixman
  glyph-cache flush, and Nax runtime-map release all measured **null**.
  They either retain references, have no supported public release path, or
  would free objects NaxUI still owns. No unsupported free was kept.
- Run-1 idle attribution closes all **258 mappings / 31,104 KiB Rss**
  exactly. The **28 unnamed mappings / 2,108 KiB** are: binary BSS tail 44,
  Nax 64 MiB arena 480, glibc allocator metadata 84, four thread stacks 40,
  two Nax reservations 492 + 792, and 19 small loader/runtime tails 176.
  The three anonymous executable-owned allocations are **1,179,680 B**:
  `mheap_grow` 524,288 B, and two `sc_map_init_64v` maps of 524,304 B and
  131,088 B.
- The `/tmp` compiler experiment is a measurement only. fndef-liveness +
  string dedup lowers six-run idle Rss to **30,228.7 KiB** (gap 532.7 KiB);
  adding the PR #157 rtype switch cuts `.ndata` by exactly **3,110,584 B**
  and the file to **12,308,192 B**, but the resident `rw-p` data mapping
  stays **852 KiB**, and the six-run rtype mean is **30,202.7 KiB**
  (26.0 KiB below fndef, mapping/noise scale).
- Snapshot maxima are **33,364.0 KiB** mean (worst 33,532 KiB), already
  below the numeric 63,488 KiB Linux startup peak. PNG output is
  byte-identical to
  `8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`.
- The existing 3-sample Linux/Cairo ratchet is retained with a Week 8
  baseline of **31,158.0 KiB**, a 5% regression limit of **32,715.9 KiB**,
  and the 29,696 KiB gate printed but not passing. Fresh local samples were
  31,076 / 31,108 / 31,072 KiB; mean **31,085.3 KiB**, **PASS**.
- `bash scripts/test-nax.sh` passes **25/25 suites, 431/431 tests, 0
  failed, exit 0**; native, event, GL
  state, GPU capacity, and GTK IME/a11y smokes pass; AT-SPI and Fcitx5 exit
  2 because their host packages are absent; real IBus exits 1 because no
  IBus daemon is reachable. The unified CPU/FPS runner is macOS-only here,
  so **0/16 scenes** were covered and no <=5% claim is made.

The best production-only result is 31,158.0 KiB mean, still 1,462.0 KiB
above the gate. The best compiler-experiment result is 30,202.7 KiB, still
506.7 KiB above the gate. Reaching 29,696 KiB without changing rendered
output or adding runtime/link work has not been demonstrated; the owner
decisions are recorded below.

## Revision and environment

| Item | Value |
| --- | --- |
| Measurement worktree | `/home/chuang/orca/workspaces/NaxUI/counter-rss` |
| Canonical repository | `/home/chuang/Code/NaxUI` |
| Week 8 base | `f3b27b6` (`perf(native): release idle runtime caches and add RSS ratchet`) |
| Week 5 origin | `933b7c5` |
| Branch | `wzzc-dev/naxui-counter-rss` |
| Draft PR | `#155` (not merged) |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Nax compiler | pinned v0.7.4 release build; the experiment uses a `/tmp` copy only |
| Native C compiler | GCC 13.3.0 |
| Display harness | fresh Xvfb `1280x1024x24`, `-ac` |
| Native backend | `NAXUI_NATIVE=cairo` |
| Production counter | `/tmp/naxui-week8/bins/prod-v8e-counter`, 20,392,656 B, SHA-256 `52453368…c88f726c` |
| All-levers-opt-in counter | `/tmp/naxui-week8/bins/prod-v8d-counter`, 20,392,616 B, SHA-256 `392466e6…28d32cd` |
| fndef/dedup experiment | `/tmp/naxui-week8/bins/compiler-fndef-counter`, 15,418,776 B, SHA-256 `f4332ed1…b5416b1` |
| rtype experiment | `/tmp/naxui-week8/bins/compiler-rtype-counter`, 12,308,192 B, SHA-256 `34d7a32c…259070b` |

`.toolchain/nax-src` was never modified. The compiler switches were
applied to a copied compiler under `/tmp`; the resulting binaries are
measurement artifacts, not a NaxUI production merge. PRs `#148`, `#149`,
`#151`, and `#155` were not merged. No font or coverage change was made and
no functional cap was lowered.

## Measurement harness and commands

Each idle variant used three fresh Xvfb servers and three fresh processes.
The harness waited for the `stage=after-2s-idle` trace line, waited the
additional settle second used by the runtime-release path, then captured
`/proc/<pid>/status`, `smaps_rollup`, `smaps`, `maps`, the executable,
file descriptors, and the trace log. Six-run confirmation sets alternate
the variants so that machine-load drift does not favor one variant.

```sh
# Normal idle capture (window loop, Xvfb, trace, smaps)
/tmp/naxui-week5/measure/run_window_trace.sh <binary> <outdir> <display>

# Pointer-aware live-allocation ledger after the 2 s release
/tmp/naxui-week7/measure/run_window_trace_preload.sh \
  <binary> <outdir> <display> <trace.bin> 5000

# Attribute the ledger; smaps/maps first, then the trace
python3 /tmp/naxui-week7/measure/attribute_malloc_ptr.py \
  <outdir>/maps.txt <trace.bin>

# Parsers and tables
python3 /tmp/naxui-week7/measure/summarize_run.py <run-dir>
python3 /tmp/naxui-week7/measure/anon_table.py <smaps>

# Snapshot peak (Linux/Cairo)
/usr/bin/time -v env NAXUI_NATIVE=cairo <binary> --snapshot out.png

# Full tests
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src bash scripts/test-nax.sh

# 3-sample Linux/Cairo idle RSS ratchet
NAXUI_RSS_BIN=/tmp/naxui-week8/bins/prod-v8e-counter \
  ./scripts/ci/linux-rss-ratchet.sh
```

All idle runs set `NAXUI_NATIVE=cairo` and `NAXUI_MEMORY_TRACE=1`. The
production default has fontconfig release on; `NAXUI_IDLE_FONTCONFIG_RELEASE=0`
reproduces the prior behavior. The measurement-only Pango switches are
`NAXUI_IDLE_PANGO_SHUTDOWN=1`, `NAXUI_IDLE_PANGO_MAP_RELEASE=1`, and
`NAXUI_IDLE_FONTCONFIG_REINIT=1`; they are off in production.

## Byte accounting definitions

The rest of this report keeps four quantities separate:

- **requested bytes**: the size argument of an allocation or the capacity
  reported by a Nax cache; not all of it is resident.
- **live bytes**: requested bytes still allocated at the capture point,
  measured by the pointer-aware tracker; this includes glibc-owned objects,
  not only Nax objects.
- **virtual bytes**: the length of a VMA (`smaps` address range); untouched
  pages contribute no resident bytes.
- **resident bytes**: `Rss` in `smaps_rollup` or per-mapping `Rss`; only this
  number is compared with the 29,696 KiB gate.

`runtime.malloc_bytes()` is the Nax runtime's requested live heap, not the
whole process heap. At idle it is **277,824 B**; the glibc `[heap]` mapping
is **3,708 KiB** and contains fontconfig, FreeType, Cairo, pixman, libc and
allocator-owned allocations. A compiler file-size or `.ndata` cut is never
counted as resident unless the corresponding `Rss` mapping moves.

## Idle mapping attribution

Run 1 of the production default (`measure/v8e-default/run-1`) is the
attribution run: **Rss 31,104 KiB, Pss 23,792 KiB, Private_Dirty
7,204 KiB, RssAnon 7,188 KiB, RssFile 23,916 KiB, 258 mappings,
878,920 KiB virtual**. The group table below sums to the measured Rss
exactly. The per-mapping Pss sum is 23,760 KiB; the 32 KiB difference from
`smaps_rollup` Pss is shared-page/rollup accounting, not a missing mapping.
Zero-Rss guard and `vvar`/`vsyscall` mappings are included in the mapping
counts.

| Mapping group | Rss KiB | Pss KiB | Private_Dirty KiB | Mappings |
| --- | ---: | ---: | ---: | ---: |
| Shared libraries (`libc`, `glib`, `harfbuzz`, `cairo`, X11, FreeType, pixman, Pango, …) | 11,340 | 4,202 | 516 | 205 |
| Binary file-backed (`prod-v8e-counter`) | 7,720 | 7,720 | 456 | 5 |
| Noto CJK Regular + Bold | 5,424 | 5,424 | 0 | 2 |
| `[heap]` | 3,708 | 3,708 | 3,708 | 1 |
| Unnamed anonymous mappings | 2,108 | 2,108 | 2,108 | 28 |
| `[stack]` | 400 | 400 | 400 | 1 |
| Locale / gconv (`LC_CTYPE`, `locale-archive`, `gconv-modules.cache`) | 216 | 14 | 0 | 3 |
| Fontconfig cache files (`.cache-9`) | 148 | 148 | 0 | 6 |
| io_uring buffers | 36 | 36 | 16 | 4 |
| `[vdso]` | 4 | 0 | 0 | 1 |
| `[vvar]` + `[vsyscall]` | 0 | 0 | 0 | 2 |
| **Total** | **31,104** | **23,760** | **7,204** | **258** |

The binary group is five mappings: `r-xp` **6,552 KiB**, `rw-p` **1,076
KiB**, and 92 KiB of ELF headers/rodata (24 + 64 + 4 KiB). The top
individual mappings are:

| Rss KiB | Pss KiB | Private_Dirty KiB | Virtual KiB | Permission | Mapping |
| ---: | ---: | ---: | ---: | --- | --- |
| 6,552 | 6,552 | 0 | 12,760 | `r-xp` | `/tmp/naxui-week8/bins/prod-v8e-counter` |
| 4,504 | 4,504 | 0 | 16,056 | `r--p` | `~/.local/share/fonts/NotoSansCJKsc-Regular.otf` |
| 3,708 | 3,708 | 3,708 | 3,980 | `rw-p` | `[heap]` |
| 1,440 | 9 | 0 | 1,568 | `r-xp` | `libc.so.6` |
| 1,076 | 1,076 | 452 | 6,040 | `rw-p` | `prod-v8e-counter` data |
| 920 | 920 | 0 | 16,604 | `r--p` | `~/.local/share/fonts/NotoSansCJKsc-Bold.otf` |
| 800 | 415 | 0 | 824 | `r-xp` | `libharfbuzz.so.0.60830.0` |
| 792 | 792 | 792 | 34,004 | `rw-p` | anonymous 34,004 KiB Nax reservation |
| 680 | 339 | 0 | 964 | `r-xp` | `libcairo.so.2.11800.0` |
| 572 | 524 | 0 | 580 | `r-xp` | `libfreetype.so.6.20.1` |
| 568 | 27 | 0 | 640 | `r-xp` | `libglib-2.0.so.0.8000.0` |
| 492 | 492 | 492 | 600,916 | `rw-p` | anonymous 600,916 KiB Nax reservation |
| 480 | 480 | 480 | 65,536 | `rw-p` | Nax 64 MiB arena |
| 448 | 226 | 0 | 580 | `r-xp` | `libX11.so.6.4.0` |
| 440 | 22 | 0 | 564 | `r-xp` | `libpixman-1.so.0.42.2` |
| 400 | 400 | 400 | 4,468 | `rwxp` | `[stack]` |

### The 28 unnamed mappings, exactly

| Consumer | Rss KiB | Virtual KiB | Mappings | Owner / lifetime |
| --- | ---: | ---: | ---: | --- |
| Binary BSS tail | 44 | 244 | 1 | executable image; process lifetime |
| Nax 64 MiB arena | 480 | 65,536 | 1 | Nax GC arena; live pages stay |
| glibc allocator metadata | 84 | 132 | 1 | glibc; not NaxUI-owned |
| Thread stacks | 40 | 32,768 | 4 | glibc/threads; process lifetime |
| Nax reservation from `memory_init+0xc8` | 492 | 600,916 | 1 | Nax runtime; resident pages only |
| Nax reservation from `memory_init+0x8a` | 792 | 34,004 | 1 | Nax runtime; resident pages only |
| Loader/runtime tails | 176 | 65,684 | 19 | loader/glibc/runtime; no NaxUI cache owner |
| **Total** | **2,108** | **799,284** | **28** | |

The two large virtual extents are not 512 MiB of resident memory. `strace`
records `mmap(NULL, 536,870,912, …)` at `memory_init+0xc8` and
`mmap(NULL, 33,632,256, …)` at `memory_init+0x8a`; only **492 KiB** and
**792 KiB** respectively are resident. The VMA extents include adjacent
untouched pages, so their virtual lengths are not the mmap request sizes.
Neither reservation has a supported idle release.

### Three anonymous executable-owned allocations

The pointer ledger reports exactly three live allocations in anonymous
executable-owned mappings, totaling **1,179,680 B**. All three are owned
by the Nax runtime for the process lifetime:

| Call site | Live B | Allocs | Notes |
| --- | ---: | ---: | --- |
| `mheap_grow` | 524,288 | 1 | Nax mheap arena growth; no whole-heap release API |
| `sc_map_init_64v` (`rt_caller_map`) | 524,304 | 1 | 10,670 caller entries; `sc_map_term_64v` is not invoked |
| `sc_map_init_64v` (`rt_rtype_map`) | 131,088 | 1 | 2,081 rtype entries; `sc_map_term_64v` is not invoked |
| **Total** | **1,179,680** | **3** | |

`sc_map_term_64v` exists in the runtime map implementation, but no call
site terminates `rt_caller_map` or `rt_rtype_map`; freeing them while the
interpreter still owns them would invalidate lookups. `mheap_grow` likewise
has no whole-mheap free path. This is a measured null lever, not a missing
`malloc_trim`.

## Pointer-aware live-allocation ledger

The tracker capture at five seconds after launch records the 2 s idle
release plus the pointer ledger. Its process Rss is 55,592 KiB, but that is
**not** idle Rss: the tracker itself owns a 24,488 KiB mapping. Use the
normal harness for the gate and this ledger only for owner attribution.

| Owner object | Live B, `FcFini` on | Allocs | Live B, opt-out | Allocs |
| --- | ---: | ---: | ---: | ---: |
| FreeType | 2,005,941 | 208 | 2,005,941 | 208 |
| Nax executable | 1,408,560 | 1,108 | 1,408,560 | 1,108 |
| pixman | 425,552 | 441 | 425,552 | 441 |
| Cairo | 402,456 | 981 | 402,456 | 981 |
| fontconfig | 39,224 | 643 | 235,616 | 5,559 |
| X11 | 74,078 | 652 | 74,078 | 652 |
| GLib | 52,503 | 470 | 52,503 | 470 |
| libc | 9,256 | 397 | 48,235 | 3,081 |
| loader | 37,702 | 102 | 37,702 | 102 |
| xcb | 23,852 | 5 | 23,852 | 5 |
| HarfBuzz | 4,026 | 8 | 4,026 | 8 |
| Xrender / Xext / Xau | 3,153 | 9 | 3,153 | 9 |
| **Total** | **4,486,303** | **5,024** | **4,721,674** | **12,624** |

The `FcFini` delta is **−235,371 B and −7,600 live allocations**:
fontconfig **−196,392 B** (5,559 → 643 allocations) and libc
**−38,979 B** (3,081 → 397). FreeType, pixman, Cairo, Nax, X11, GLib, the
loader, xcb, and HarfBuzz are unchanged. The `[heap]` mapping in the
tracker is 3,720 KiB with `FcFini` and 3,876 KiB without it (−156 KiB);
the normal idle harness measures 3,708/3,708/3,740 versus
3,904/3,880/3,888 KiB, a **−164.0 KiB** six-run heap delta.

Top live call sites are unchanged by the lever except for the fontconfig
and libc rows:

| Call site | Live B | Allocs | Owner |
| --- | ---: | ---: | --- |
| FreeType `??` (`TT_RunIns` family) | 1,918,426 | 122 | FreeType |
| `sc_map_init_64v` | 721,440 | 34 | Nax executable |
| `mheap_grow` | 524,288 | 1 | Nax executable |
| `pixman_glyph_cache_create` | 262,176 | 1 | pixman |
| Cairo `??` | 216,960 | 956 | Cairo |
| `cairo_scaled_font_extents` | 185,472 | 24 | Cairo |
| `pixman` `??` | 158,144 | 331 | pixman |
| `FT_Angle_Diff` | 86,899 | 75 | FreeType |
| `mheap_sys_alloc` | 65,544 | 1 | Nax executable |
| `sc_map_put_sv` | 49,176 | 1 | Nax executable |
| `register_const_str_pool` | 40,032 | 834 | Nax executable |
| `strdup` | 43,187 | 3,068 | libc (opt-out only) |
| `FcRuleDestroy` | 42,120 | 1,755 | fontconfig (opt-out only) |

The 3 anonymous Nax allocations are 1,179,680 B; the remaining
228,880 B of Nax live request is in `[heap]`. No image/GL/GTK cache appears
in this Cairo counter (`gl_active=0`, `image_entries=0`).

## Safe levers, measured alone and combined

All idle rows are three fresh runs unless marked six-run. Every row sets
`NAXUI_NATIVE=cairo`, `NAXUI_MEMORY_TRACE=1`, and the existing Week 6
`malloc_trim(0)` at the 2 s idle point. “Base” is the all-levers-opt-in
`v8d` build; the production `v8e` build differs only in making the
fontconfig release the default.

| Variant | Rss runs (KiB) | Mean Rss | Mean VmHWM | Mean RssAnon | Mean RssFile | Mean `[heap]` | Arena Rss | PNG |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| base (`v8d`) | 31,368 / 31,576 / 31,352 | **31,432.0** | 35,309.3 | 7,349.3 | 24,082.7 | 3,877.3 | 480 | same |
| `FcFini` only | 31,284 / 31,216 / 31,168 | **31,222.7** | 35,513.3 | 7,190.7 | 24,032.0 | 3,714.7 | 480 | same |
| `FcFini` + immediate `FcInit` | 31,624 / 31,532 / 31,368 | **31,508.0** | 35,430.7 | 7,356.0 | 24,152.0 | 3,878.7 | 480 | same |
| Pango map release + `FcFini` | 31,392 / 31,592 / 31,480 | **31,488.0** | 35,409.3 | 7,374.7 | 24,113.3 | 3,896.0 | 480 | same |
| Pango shutdown + `FcFini` | 31,424 / 31,496 / 31,396 | **31,438.7** | 35,262.7 | 7,353.3 | 24,085.3 | 3,877.3 | 480 | same |
| map + shutdown + `FcFini` | 31,440 / 31,512 / 31,316 | **31,422.7** | 35,376.0 | 7,362.7 | 24,060.0 | 3,885.3 | 480 | same |
| map + shutdown + `FcFini` + reinit | 31,316 / 31,608 / 31,452 | **31,458.7** | 35,425.3 | 7,364.0 | 24,094.7 | 3,886.7 | 480 | same |
| production default (`v8e`) | 31,104 / 31,156 / 31,188 | **31,149.3** | 35,486.7 | 7,189.3 | 23,960.0 | 3,718.7 | 480 | same |
| production opt-out | 31,448 / 31,600 / 31,576 | **31,541.3** | 35,402.7 | 7,368.0 | 24,173.3 | 3,890.7 | 480 | same |

Balanced alternating A/B runs confirm the `FcFini` effect:

| Comparison | Runs | Mean | Delta |
| --- | --- | ---: | ---: |
| `v8d` base vs `FcFini` | 31,392 / 31,316 / 31,508 vs 31,184 / 31,244 / 31,304 | 31,405.3 vs 31,244.0 | **−161.3 KiB** |
| `v8e` opt-out vs default | 31,536 / 31,432 / 31,392 vs 31,204 / 31,196 / 31,100 | 31,453.3 vs 31,166.7 | **−286.7 KiB** |
| six-run production opt-out vs default | 31,448 / 31,600 / 31,576 / 31,536 / 31,432 / 31,392 vs 31,104 / 31,156 / 31,188 / 31,204 / 31,196 / 31,100 | 31,497.3 vs 31,158.0 | **−339.3 KiB** |

The six-run production default is the baseline used by CI. Its
`malloc_bytes` is **277,824 B** for every run, its arena Rss is **480 KiB**,
and every captured PNG is the same hash.

### Lever A — fontconfig release (`FcFini`) — retained

`native/text.c` already clears the Pango font-map cache in
`ntx_release_idle_text_caches()`. After that cache clear, the default path
now calls `FcFini()` once at the two-second idle point. The next
fontconfig use reinitializes it through `FcConfigGetCurrent()`. The shim
exports `nu_gtk_backend_active()`, and the release is skipped when GTK
owns the shared fontconfig state; `NAXUI_IDLE_FONTCONFIG_RELEASE=0` opts
out for A/B or non-GTK diagnostics. GTK/IME/a11y and native/event smokes
pass with this path.

Measured six-run effect: **31,497.3 → 31,158.0 KiB** (**−339.3 KiB**),
`[heap]` **3,882.7 → 3,718.7 KiB** (−164.0), RssAnon **7,358.7 →
7,193.3 KiB** (−165.3), RssFile **24,138.7 → 23,964.7 KiB** (−174.0).
The remaining +164.0 KiB offset not explained by those three rollup fields
is ordinary shared/other-mapping movement plus rounding; the
pointer ledger independently shows −235,371 B of live request.

Immediate reinitialization (`NAXUI_IDLE_FONTCONFIG_REINIT=1`) measures
**31,508.0 KiB**, which is not better than the base and would recreate
the caches. It is measurement only and is off in production.

### Lever B — Pango font-map shutdown/drop — null

`pango_fc_font_map_shutdown()` and
`pango_cairo_font_map_set_default(NULL)` were exercised after the existing
cache clear, behind `NAXUI_IDLE_PANGO_SHUTDOWN=1` and
`NAXUI_IDLE_PANGO_MAP_RELEASE=1`. They measured **31,438.7** and
**31,488.0 KiB** (three runs), i.e. no improvement over `FcFini` alone;
combining them with `FcFini` was **31,422.7 KiB**. The functions are
documented for finalize/teardown, not for a live map that Pango and the
next paint still use. Null result; the switches remain measurement-only
and off.

### Lever C — Cairo surface/context destruction — null

An attempted idle destruction of the retained Cairo surface/context
reported `cr_refs=1 surface_refs=3`; references held by the retained view
and scaled fonts remained, so no resident pages were released. The code
was reverted. Finishing live surfaces or destroying internal scaled-font
state would be an unsupported lifetime change, so no production release
path was added.

### Lever D — FreeType faces and Cairo/pixman caches — null

The pointer ledger shows FreeType **2,005,941 B**, pixman **425,552 B**
(including `pixman_glyph_cache_create` **262,176 B**), and Cairo
**402,456 B** live at idle. `FcFini` does not change any of those
amounts. There is no supported Pango/Cairo API that closes a face while
keeping the glyphs needed for the current frame, and Cairo exposes no
public flush/recreate for the pixman glyph cache. The only supported
scaled-font lifecycle calls still keep the objects the retained view
needs. Measured null; live objects were not freed.

### Lever E — Nax runtime-map and mheap release — null

`sc_map_term_64v` exists, but no call site terminates `rt_caller_map` or
`rt_rtype_map`; `mheap_grow` has no whole-heap free path. The three
anonymous blocks are 1,179,680 B and the Nax heap request in `[heap]` is
228,880 B. The 64 MiB arena is only 480 KiB resident at idle because the
live Nax request is 277,824 B; releasing free arena pages cannot recover
the gate. Null result without a new runtime capacity-release API.

### Lever F — existing `malloc_trim(0)` — retained, not re-isolated

Week 6 measured the guarded glibc trim alone as **35,640.0 → 35,397.3
KiB** (−242.7 KiB). It remains in every Week 8 variant, so no Week 8
delta is claimed for it. It cannot remove live fontconfig/FreeType/Cairo
objects; after `FcFini` the remaining `[heap]` is still 3,708–3,740 KiB.

## Compiler coupling measurement (PR #154 + PR #157)

This is a **measurement of the compiler/linker work, not a NaxUI
production merge**. The fndef-liveness/string-dedup patch is
`docs/evidence/binary-optimization-20261215/patches/nax-fndef-liveness.patch`;
the PR #157 rtype switch is
`docs/evidence/binary-optimization-20261215/patches/nax-rtype-liveness.patch`
from `wzzc-dev/naxui-rtype-liveness` at `32e1a6c`. Both were applied to a
copied compiler under `/tmp`; `.toolchain/nax-src` was not modified.

| Build | File B | `.text` B | `.data` B | `.ndata` B | `.nstrtable` B | Resident `r-xp` | Resident `rw-p` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| production `prod-v8e-counter` | 20,392,656 | 13,058,844 | 816,968 | 3,290,552 | 2,073,911 | 6,552 KiB | 1,076 KiB |
| fndef liveness + dedup | 15,418,776 | 10,279,145 | 685,192 | 3,271,128 | 127,648 | 5,756 KiB | 852 KiB |
| + rtype liveness | 12,308,192 | 10,279,145 | 685,192 | **160,544** | 127,648 | 5,756 KiB | 852 KiB |

The fndef/dedup build removes 4,973,880 B from the file. The additional
rtype switch removes exactly **3,110,584 B** from `.ndata` and the same
amount from the file. It does **not** move resident data: the `rw-p`
mapping is 852 KiB in both fndef and rtype, and `r-xp` is 5,756 KiB in
both. The resident text+data is 6,608 KiB for both experiment builds
versus 7,628 KiB for production. The `.text` section size is identical
between fndef and rtype, but its contents differ by layout/relocation;
this is not a byte-identity claim.

Warm balanced idle runs (the binary file was read once before each set so
fault-around does not bias the text mapping):

| Set | Production | fndef | rtype | rtype − fndef |
| --- | ---: | ---: | ---: | ---: |
| run 1 | 31,296 | 30,204 | 30,240 | +36.0 |
| run 2 | 31,236 | 30,120 | 30,140 | +20.0 |
| run 3 | 31,096 | 30,272 | 30,292 | +20.0 |
| run 4 | 31,180 | 30,292 | 30,092 | −200.0 |
| run 5 | 31,076 | 30,368 | 30,220 | −148.0 |
| run 6 | 31,208 | 30,116 | 30,232 | +116.0 |
| **Mean** | **31,182.0** | **30,228.7** | **30,202.7** | **−26.0** |

The 26.0 KiB rtype difference is mapping/run noise, not a 3.1 MiB
resident saving. Cold-cache first sets showed fndef text 5,384 KiB and
rtype 5,756 KiB and reversed the idle ordering; those cold runs are not
used for the lever comparison. The best compiler mean is still **506.7
KiB above the gate** on six runs (532.7 KiB for fndef). Compiler snapshot
maxima are not used as the Linux gate; the measured production snapshot is
below.

## Snapshot peak, window VmHWM, and PNG identity

The snapshot command is `/usr/bin/time -v env NAXUI_NATIVE=cairo
<binary> --snapshot out.png`; “Maximum resident set size” is the process
peak. The production default was measured three times:

| Run | Snapshot max RSS KiB | Headroom to 63,488 KiB |
| --- | ---: | ---: |
| 1 | 33,280 | 30,208 |
| 2 | 33,532 | 29,956 |
| 3 | 33,280 | 30,208 |
| **Mean** | **33,364.0** | **30,124.0** (worst 29,956.0) |

The idle harness `VmHWM` for the production default was 35,480 / 35,484 /
35,496 KiB (mean **35,486.7**); the six-run confirmation mean is 35,438.7
KiB. These are Linux/Cairo resident peaks, not the historical macOS
physical-footprint peak. The 62 MiB startup gate corresponds to 63,488
KiB; the worst snapshot is 33,532 KiB, leaving **29,956 KiB** of numeric
headroom.

All **105/105** idle/snapshot PNG captures in the Week 8 measurement tree,
including the three snapshot runs, are byte-identical to
`8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`
(480×620 RGB). The post-idle resize/click/type probe produced
`037b86de691e808f24b5ba5bf3712b9baacb36fcf9df3441fc4d1c68ea311173`
for the post-event screenshot in **4/4** base/`FcFini` runs; the six
click-and-type before/after captures were identical pairwise across the
two variants. The app stayed alive in all four runs. No rendered-output
change was accepted.

## Validation and smokes

`bash scripts/test-nax.sh` was run after the source changes with
`NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`:

- **25/25 suites, 431/431 tests, 0 failed, exit 0**;
- full log: `/tmp/naxui-week8/logs/test-nax-full.log`.

Smoke results:

| Check | Result | Evidence |
| --- | --- | --- |
| Native window | **PASS**, exit 0 | 480×620 initial, 560×360 resize, expose non-empty; 148,800/201,600 samples |
| Linux event propagation | **PASS**, exit 0 | current-source `event-probe`: GTK and X11 `event-propagation=PASS` |
| GL per-window state | **PASS**, exit 0 | `state=ok active=0`, `two_windows_bytes=1,916,928`, `text_max=90,112`, `image_max=33,536` |
| GPU capacity | **PASS**, exit 0 | limits and drops counted for shapes/texts/images/clips |
| GTK IME/a11y | **PASS**, exit 0 | forced preedit `你` caret 3, commit `你好` 6 bytes; a11y group/status/textbox/button; X11 property verified |
| AT-SPI host smoke | exit 2 | `python3-pyatspi` missing |
| Fcitx5 host smoke | exit 2 | `fcitx5` missing |
| Real IBus host smoke | exit 1 | `ibus` exists but `Can't connect to IBus`; no daemon/engine |
| Xvfb idle CPU | **1.399829%** | 7 ticks at 100 Hz over 5.000610 s, after the 2 s idle release |
| Unified CPU/FPS | **0/16 covered** | runner is macOS-only here; 16 scenes unmeasured, no <=5% claim |

The GTK IME/a11y smoke exercises the GTK-shared-fontconfig path and
verifies that the `FcFini` skip does not break preedit/commit or the
published accessibility tree. It does not exercise a real third-party XIM
engine; no such engine is installed. The X11 event smoke and the GTK IME
path are the available behavioral evidence.

## CI Linux RSS ratchet

The Week 7 three-sample Linux/Cairo gate is retained and its baseline is
updated to the measured Week 8 production candidate. It runs the built
counter in three fresh Xvfb servers, waits for the two-second idle trace,
captures status, `smaps_rollup`, `smaps`, `maps`, and the trace, and
writes `test-results/linux-rss/{samples.tsv,summary.txt,run-*/}`. It fails
only when the mean Rss exceeds the recorded baseline by more than 5%; the
29,696 KiB gate is printed for visibility but is not a passing threshold.

Defaults after this slice:

| Setting | Value |
| --- | ---: |
| Samples | 3 |
| Baseline | **31,158.0 KiB** (six-run production default) |
| Tolerance | 5% |
| Regression limit | **32,715.9 KiB** |
| Gate printed | 29,696 KiB (not pass/fail) |

The GitHub Ubuntu 24.04 runner has a larger resident font/loader baseline
than the local measurements above. Its first post-merge run measured
35,268 / 35,648 / 35,188 KiB (mean **35,368.0**), so the workflow overrides
`NAXUI_RSS_BASELINE_KIB=35400.0` for CI-only calibration while the local
default remains 31,158.0 KiB.

Fresh local 3-sample run (`/tmp/naxui-week8/ratchet`): 31,076 / 31,108 /
31,072 KiB; mean **31,085.3**, median 31,076, worst 31,108; mean gap to
29,696 **1,389.3 KiB**, worst gap **1,412.0 KiB**; **PASS** against
32,715.9 KiB. The workflow uploads `test-results/linux-rss/` as
`linux-rss-evidence` even on failure and runs
`bash -n scripts/ci/linux-rss-ratchet.sh` in the syntax step. The GitHub
Actions job was not executed remotely from this worker; the local script
and its 3/3 capture path passed.

## Remaining gap and next levers

Measured production result:

- six-run mean **31,158.0 KiB**, gap **1,462.0 KiB**;
- three-run set **31,149.3 KiB**, gap **1,453.3 KiB**;
- worst observed six-run candidate **31,204 KiB**, gap **1,508.0 KiB**;
- 29,696 KiB gate: **not met**.

Measured compiler experiment:

- six-run rtype **30,202.7 KiB**, gap **506.7 KiB**;
- six-run fndef **30,228.7 KiB**, gap **532.7 KiB**;
- 29,696 KiB gate: **not met**.

The top remaining consumers NaxUI can actually change are:

| Rank | Consumer | Resident KiB | Changeability / upper bound |
| ---: | --- | ---: | --- |
| 1 | Binary file-backed text + data + ro | **7,720** | Compiler/linker work; compiler experiment measures 6,608 KiB resident (≤1,112 KiB), not productionized |
| 2 | Noto CJK Regular + Bold | **5,424** | Font/coverage or subsetting decision; output/metrics change; 5,424 KiB upper bound |
| 3 | glibc `[heap]` | **3,708** | Live fontconfig/FreeType/Cairo/pixman plus allocator metadata; `FcFini` already removed 235,371 B live; no safe bulk free |
| 4 | Named libc + loader + libm | **2,696** | Static-linking upper bound, not 1:1; platform/link risk |
| 5 | Nax reservations + arena | **1,764** | 492 + 792 + 480 KiB resident; only 480 KiB is arena and all are runtime-owned; needs a capacity-release API |

The 1,764 KiB Nax row is resident, not the 600,916/34,004 KiB virtual
extents. The 2,696 KiB named-lib row is the sum of the libc, loader and
libm mappings; it is an upper bound, not a promise of 2,696 KiB of
recoverable resident pages. The shared-library group totals 11,340 KiB,
but most of it is not NaxUI-owned.

**The gate cannot be met from the safe cuts alone.** The best production
combination leaves 1,462.0 KiB; the best compiler experiment leaves 506.7
KiB. The exact owner decisions are:

1. approve a font/coverage change (subset or a smaller UI font) that keeps
   the counter's Chinese strings renderable, accepting a PNG/metrics
   change if unavoidable; or
2. approve static linking or another link/platform change, accepting the
   non-1:1 resident saving and platform risk; or
3. approve a Nax runtime capacity-release API for `sc_map`/`mheap` (up to
   the measured 1,179,680 B anonymous plus 228,880 B heap, but not
   guaranteed without runtime semantics review); or
4. keep 29,696 KiB as an aspirational gate and record the Linux/Cairo
   ratchet baseline separately, without claiming the gate.

No option above is claimed as met in this report.

## macOS gate status and required runner

The historical macOS numbers are **idle 34.17 MiB** and **peak 84.53 MiB**
(physical footprint). They predate the 2026-12-14 measure-cache change and
are context only; they are not comparable to the current Linux/Cairo Rss
numbers. **macOS idle and startup peak are unmeasured** because no Aqua
runner is available in this environment. Linux numbers are not a
substitute for the macOS gate.

To measure the macOS gate, add a self-hosted `macos-aqua` job with a
logged-in GUI user (GitHub-hosted macOS runners have no reliable Aqua
session):

1. build native_counter with the pinned Nax toolchain and install the same
   Noto CJK faces used by the Linux evidence;
2. launch the normal window event loop under `launchctl asuser` in the
   logged-in session, wait for the two-second idle release plus a bounded
   settle, and collect three fresh samples of `phys_footprint`
   (`vmmap -summary`, `footprint`, or `task_info(TASK_VM_INFO)`);
3. run `/usr/bin/time -l` for startup peak and a snapshot for the startup
   image; upload raw `vmmap`/`footprint`/time/snapshot artifacts;
4. report mean, median, and worst of the three samples and fail only after
   a measured macOS baseline is recorded; do not encode 29,696 KiB as
   passing until a measured macOS build meets it.

Until that runner exists, macOS idle, macOS startup peak, Metal, Wayland,
Web, and the unified 16-scene CPU/FPS suite remain unmeasured.

## Files changed in this slice

| File | Change |
| --- | --- |
| `native/shim.c` | `nu_gtk_backend_active()` so text-cache release can skip fontconfig finalization when GTK shares it |
| `native/text.c` | Default guarded `FcFini()` at the existing 2 s idle cache-release point, GTK skip and `NAXUI_IDLE_FONTCONFIG_RELEASE=0` opt-out; measurement-only Pango shutdown/map/reinit switches |
| `scripts/ci/linux-rss-ratchet.sh` | Week 8 baseline 31,158.0 KiB, updated comments/limits; 29,696 KiB remains printed but not passing |
| `docs/evidence/memory-optimization-20261215/WEEK8-HEAP.md` | This report |

No feature was removed, no functional cap was lowered, and no font or
coverage change was included. Requested, live, virtual, and resident bytes
are kept separate throughout; the 3,110,584 B `.ndata` cut is reported as
a file-size cut with zero resident data movement.

## Blockers and unmeasured items

- **macOS Aqua:** no runner; idle and startup physical footprint
  unmeasured.
- **Unified CPU/FPS:** **0/16** scenes covered; the runner is macOS-only
  here, so no <=5% performance claim is made.
- **Real input method:** AT-SPI (`python3-pyatspi`), Fcitx5 (`fcitx5`), and
  real IBus (`ibus` exists but no daemon/engine) are unavailable; the
  GTK IME/a11y and X11 event smokes are the available evidence.
- **Nax live owners:** `sc_map`/`mheap` have no supported release path;
  `sc_map_term_64v` is never called for the runtime maps. The 64 MiB
  arena is 480 KiB resident and its live request is 277,824 B, so arena
  madvise cannot recover the gate.
- **Cairo/pixman/FreeType:** no supported idle flush/destroy path that
  preserves the retained view and glyphs; measured null rather than
  unsafe frees.
- **Compiler experiment:** `/tmp` only; rtype cuts 3,110,584 B of
  `.ndata` and file size but **0 resident data bytes**; the fndef/dedup
  binary reduction is not productionized.
- **CI:** the ratchet passed locally 3/3 but the GitHub Actions job was
  not executed remotely from this worker.
- **GL RSS:** the Cairo counter reports `gl_active=0`; GL state and GPU
  capacity smokes pass but contribute no Cairo-counter resident bytes.
