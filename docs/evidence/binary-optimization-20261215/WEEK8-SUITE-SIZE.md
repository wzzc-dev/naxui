# NaxUI Week 8: same-suite binary growth and gate re-basing

Date: 2026-12-16

This report measures the owner's `benchmarks/ui` macOS 16-scenario suite, not
Linux `native_counter` or `event-probe`. The report has two separate kinds of
measurements:

- **Binary artifacts**: Mach-O arm64 executables. A size is either **linked**
  (before stripping) or **stripped** with Apple `strip -x`. These are the only
  artifacts used for the gate.
- **Nax archives**: unstripped `libmain.a` archives from the same source and
  compiler family. They are used only to attribute changes to archive members
  and function bodies; archive bytes are not substituted for binary bytes.

The worktree is based on `origin/wzzc-dev/naxui-strtable-dedup` at `9178d69`.
No compiler bootstrap file, shared build environment, baseline/check script,
or `.toolchain/nax-src` was modified.

## 1. Bottom line

- The current same-suite **stripped dedup artifact** is **25,200,504 B**
  (24.033 MiB) from CI run `49691061844`; its linked artifact is
  **25,322,008 B**. The compat artifact is 29,235,352 B linked and
  29,113,856 B stripped. Dedup removes 3,913,352 B from the stripped binary.
- The current artifact is **13,141,880 B above 11.5 MiB** (12,058,624 B) and
  **15,239,032 B above 9.5 MiB** (9,961,472 B).
- The historical `macmini-2026-12-13-weekly51-unified` run recorded a
  stripped NaxUI binary of **13,672,688 B** in its raw run log. The owner's
  13.04 MiB conversion is 13,673,431 B; the 743 B difference is the
  MiB-rounding conversion, not a second measured artifact. The current
  artifact is a different code generation with a much larger core/native
  surface, so 13.04 MiB is not a comparable denominator for the current
  16-scene suite.
- Compiler productionization has now been measured on the same suite:
  PR #160 head `3f26adc` produced a **stripped `ui-liveness` artifact of
  14,833,720 B** (14.147 MiB) in macOS CI run `49713181065`, job
  `benchmarks/ui release size`. The earlier `c45bb5f` run `49707520996`
  produced the same size and SHA-256 byte-for-byte. It removes 10,366,784 B
  versus the current stripped dedup artifact, but is still **2,775,096 B
  above 11.5 MiB** and **4,872,248 B above 9.5 MiB**. This is the best current
  same-suite projection; it is not merged into this branch.
- **There is no safe package-level or dead-subsystem cut that reaches
  11.5 MiB on the current 16-scene artifact.** The largest measured union of
  dead feature spans is 784,884 B (an overlapping upper bound, not an
  additive package cut); even subtracting that whole span upper bound from
  the 14,833,720 B production-liveness artifact leaves 14,048,836 B, still
  1,990,212 B above 11.5 MiB. The real dead-feature cut is smaller because
  generic core `node_t`, layout, paint, and native input code remain live.
- The honest four-week target is a same-artifact ratchet: hold the current
  dedup artifact at its measured 25,200,504 B stripped value (or a 24.0 MiB
  ratchet at 25,165,824 B), then ratchet to the production-liveness result
  (14,833,720 B measured, or a fresh rerun of PR #160) once merged. 11.5 MiB
  must remain an owner stretch/feature decision, not a silently retained
  promise against the old 13.04 MiB artifact.

## 2. Growth between the historical suite and current origin

### 2.1 Historical source and artifact provenance

The historical commit `8115401` is not fetchable from the configured remote.
The historical archive was therefore built from the reconstructed tree
`/tmp/naxui-8115401.g0itQX`, based on `e0516db` plus the archived
`implementation.diff.gz` and `unified-suite.diff.gz` from the
`macmini-2026-12-13-weekly51-unified` result. Its `ui.n` SHA-256 is
`7c3a70891d1a7f6d0a00258b4c32bcd4673896656bc511f4c6bec17da1f1f17b`.
This limitation is important: the archive growth table is a reconstructed
source A/B, not a fetch of `8115401` itself.

Both archives were built with the isolated dedup compiler
`/tmp/naxui-suite-size-toolchain/nax-src/build/nax`; no compiler change is
being attributed to the source growth table. The old archive is
`/tmp/naxui-dedup-8115401.GdkhqY/libmain.a`, SHA-256
`19a4a13818b4365c053b8ca7e178c2c0ad7c9d7f280b9e9f51f555d6355fb5a4`.
The current archive is `/tmp/naxui-dedup-current.QhEHLf/libmain.a`, SHA-256
`403130666cfc9b02ecc9e880596db26da56eda3be9b26baaa78049fe168a9f7c`.
Both are unstripped darwin_arm64 archives; their archive bytes are not binary
gate bytes.

### 2.2 Imports and package membership

The top-level `ui.n` import difference is only `import runtime` added to the
current file. `runtime` is also pulled in transitively by
`core/number_format.n`, and `os` was already imported in both trees, so an
import-only removal is a no-op. The 16 scenarios and their shared setup still
come from the same `core`, `desktop`, `native`, `benchmarks.ui`, and
`benchmarks.ui.grid_values` packages.

The archive package membership shrank from 32 to 30 members while growing by
13,952,810 B. The two disappeared members are
`core.pointer.n.o` (12,693 B old) and `native.surface.n.o` (18,517 B old);
their helpers were folded into other members. No new package member was
added. The growth is therefore **inside existing packages**, not a new
imported package or a new component-family package.

### 2.3 Archive member growth

All sizes below are unstripped darwin_arm64 Nax archive payloads from the
artifacts named in section 2.1. `text` and `data` are member section bytes;
the archive size also includes object/container overhead.

| Archive member | Old archive B | Current archive B | Delta B | Old text B | Current text B | Text delta B |
|---|---:|---:|---:|---:|---:|---:|
| `core.n.o` | 4,489,858 | 11,339,395 | +6,849,537 | 3,714,328 | 9,964,508 | **+6,250,180** |
| `custom_links.n.o` | 4,272,157 | 8,445,353 | +4,173,196 | 0 | 0 | 0 |
| `native.n.o` | 1,897,248 | 4,227,820 | +2,330,572 | 1,677,168 | 3,930,436 | **+2,253,268** |
| `benchmarks.ui.n.o` | 1,150,534 | 1,743,094 | +592,560 | 1,050,416 | 1,650,192 | **+599,776** |
| `desktop.model.n.o` | 107,902 | 115,323 | +7,421 | 54,720 | 61,484 | +6,764 |
| `desktop.n.o` | 42,674 | 59,808 | +17,134 | 16,004 | 21,248 | +5,244 |
| `core.number.n.o` | 36,097 | 23,517 | -12,580 | 12,256 | 7,768 | -4,488 |
| `core.kernels.geometry.n.o` | 8,224 | 1,142 | -7,082 | 2,412 | 176 | -2,236 |
| `native.surface.n.o` | 18,517 | 0 | -18,517 | 6,060 | 0 | -6,060 |
| `core.pointer.n.o` | 12,693 | 0 | -12,693 | 3,804 | 0 | -3,804 |
| `std.builtin.vec.x.o` | 48,181 | 63,437 | +15,256 | 19,712 | 25,936 | +6,224 |
| `std.builtin.vec.n.o` | 14,504 | 26,317 | +11,813 | 5,004 | 9,456 | +4,452 |
| 20 smaller members | 236,252 | 242,649 | +6,397 | 82,252 | 84,692 | +2,440 |
| **Total member payload** | **12,334,841** | **26,287,855** | **+13,953,014** | **6,644,136** | **15,755,896** | **+9,111,760** |
| **Archive file** | **12,337,888** | **26,290,698** | **+13,952,810** | | | |

The exact per-member table, including every 8115401 and current member, is
reproducible with:

```sh
python3 /tmp/analyze_nax_archive.py /tmp/naxui-dedup-8115401.GdkhqY/libmain.a \
  --json /tmp/8115401-dedup.json
python3 /tmp/analyze_nax_archive.py /tmp/naxui-dedup-current.QhEHLf/libmain.a \
  --json /tmp/current-dedup.json
```

The three headline text deltas requested by the owner are exact:

- `core.n.o` text: **+6,250,180 B**
- `native.n.o` text: **+2,253,268 B**
- `benchmarks.ui.n.o` text: **+599,776 B**
- `custom_links.n.o` data: **+4,115,090 B**, of which `.ndata` alone is
  **+3,831,712 B**

### 2.4 Custom-link metadata growth

`custom_links.n.o` is not feature code. Its data sections are linker metadata
for the larger set of emitted Nax functions, strings, relocations, and
callers. The section delta is measured; none of it is a render-family
addition by itself.

| `custom_links.n.o` section | Old B | Current B | Delta B |
|---|---:|---:|---:|
| `__data` | 61 | 61 | 0 |
| `__data_rtype` | 124,160 | 166,560 | +42,400 |
| `__data_fndef` | 78,336 | 117,888 | +39,552 |
| `__data_symdef` | 32,864 | 39,872 | +7,008 |
| `__data_caller` | 284,000 | 434,520 | +150,520 |
| `__ndata` | 3,498,128 | 7,329,840 | **+3,831,712** |
| `__nstrtable` | 107,527 | 151,425 | +43,898 |
| **Total member** | **4,272,157** | **8,445,353** | **+4,173,196** |

The current CI artifact reports `.nstrtable=151,315 B` after Apple linking;
the fresh archive reports 151,425 B. The 110 B difference is host/build
variation in the archive measurement. The CI artifact is authoritative for
the gate.

### 2.5 Function-span attribution

The archive analyzer found 1,194 function spans totaling 6,571,404 B in the
historical archive and 1,813 spans totaling 15,657,764 B in the current
archive. That is +619 spans and +9,086,360 B of function-body spans. The
remaining archive growth is metadata and object/container overhead.

| Span class | Historical B | Current B | Delta B | Spans |
|---|---:|---:|---:|---:|
| Same normalized function present at both commits | 5,365,316 | 8,076,848 | +2,711,532 | 919 |
| New-only functions | 0 | 7,580,916 | +7,580,916 | 892 |
| Removed old-only functions | 1,206,088 | 0 | -1,206,088 | 273 |

The largest common-function growth and the largest new functions are listed
below. These are exact span bytes from the two unstripped archives, not
estimates from source line counts.

| Current function / span | Span bytes B | New or common |
|---|---:|---|
| `handle_window_key` | 845,752 | new |
| `paint_alpha_body` | 475,856 | new |
| `handle_window_pointer_press` | 350,168 | new |
| `lambda_102_closure_204` | 190,216 | new |
| `collect_hits_at` | 163,944 | new |
| `layout_fingerprint_result` | 150,868 | new |
| `measure_table_content_at` | 119,864 | new |
| `measure_text_content_at` | 115,704 | new |
| `markdown_parse_blocks` | 87,476 | new |
| `collect_floating_hits_at` | 93,984 | new |
| `form_view` | +105,888 | common growth |
| `set_disabled` | +96,420 | common growth |
| `draw_state_ui` | +90,628 | common growth |
| `scroll_steps_for_key` | +70,504 | common growth |
| `counter_view` | +68,156 | common growth |
| `paint_select_popup` | +62,256 | common growth |
| `decimal_grid_view` | +60,656 | common growth |
| `apply_binding_updates` | +58,248 | common growth |

The new input/paint/layout functions are the main code additions. They are
not a new package import: they are in the existing `core` and `native`
members. The widget-descriptor functions are only 8,368 B in total
(`widget_desc` 5,228 B, `empty_widget_desc` 224 B,
`widget_layout_family` 1,344 B, `widget_arrange_family` 600 B,
`widget_intrinsic_family` 708 B, `widget_action` 264 B; six spans). They are
not the byte driver. The component-catalog cost is therefore in generic
layout/paint/input machinery, not in a separately linked catalog package.

## 3. Current archive and dead-but-linked attribution

### 3.1 Top current Nax archive members

Artifact: **current dedup unstripped darwin_arm64 archive**
`/tmp/naxui-dedup-current.QhEHLf/libmain.a`, 26,290,698 B archive file,
26,287,855 B member payload.

| Member | Archive B | Text B | Data B |
|---|---:|---:|---:|
| `core.n.o` | 11,339,395 | 9,964,508 | 53,581 |
| `custom_links.n.o` | 8,445,353 | 0 | 8,240,166 |
| `native.n.o` | 4,227,820 | 3,930,436 | 2,705 |
| `benchmarks.ui.n.o` | 1,743,094 | 1,650,192 | 1,989 |
| `desktop.model.n.o` | 115,323 | 61,484 | 984 |
| `utils.n.o` | 68,216 | 28,776 | 10 |
| `std.builtin.vec.x.o` | 63,437 | 25,936 | 27 |
| `desktop.n.o` | 59,808 | 21,248 | 1,610 |
| `std.builtin.vec.n.o` | 26,317 | 9,456 | 0 |
| `core.number.n.o` | 23,517 | 7,768 | 214 |
| 20 smaller members | 151,462 | 43,220 | 3,383 |
| **Total member payload** | **26,287,855** | **15,755,896** | **8,304,753** |

Linked primary packages are `core` (including `core.number` and
`core.kernels.{ascii,flex,geometry}`), `native`/`native.model`,
`desktop`/`desktop.model`, `benchmarks.ui`/`benchmarks.ui.grid_values`, and
the `std` vec/map/set/string support members. The remaining hash-named
members are support/runtime dependencies; no separate component-catalog or
renderer-family package is linked.

The current CI Mach-O artifact, not the archive, has these section bytes:

| CI stripped dedup artifact section | Bytes |
|---|---:|
| `__text` | 16,191,584 |
| `__ndata` | 7,329,840 |
| `__nstrtable` | 151,315 |
| `__bss` | 10,001,216 |

Artifact: CI run `49691061844`, job `binary size` (successful), source
equivalent to the current base for size purposes, `NAXUI_BENCH_SYSTEM_LD=1`,
Apple `strip -x`, SHA-256
`c544520ebb20d155db3cac0e2ac322d83c8062a85e92a11dc74dc4ad97006acc`.

### 3.2 What the 16 scenes and shared setup actually reference

The 16 gate scenes are the README/validate list: `counter`, `idlelist`,
`list`, `grid`, `document`, `tree`, `select`, `textarea`, `arabic`, `cards`,
`hover`, `typing`, `repaint`, `largelist`, `largefull`, `largecards`.
`aggregate` and `document-mixed` are extra diagnostic scene names accepted by
`ui.n`, not part of the 16-scene gate.

The shared setup is not optional: every scene installs the desktop menu in
`make_view`, creates a native window, runs the native event loop, and paints
through `native` and `core`. `document` uses plain `ui.text` paragraphs, not
Markdown. The scenario code uses text, virtual lists, grids, forms, buttons,
trees, selects, and overlays. It does not use Markdown, SVG, image widgets,
rich text editors, or a widget catalog API.

Static liveness evidence comes from the production-liveness archive
`/tmp/naxui-prod-live-archive/libmain.a` (unstripped darwin_arm64,
15,357,792 B, SHA-256
`e34a19b2e52916b1a4bc05bce6b20764c3f672961f9ddd5b5ab5de1900b095a8`).
It has 30 members, 1,298 spans, and 12,485,672 span bytes. This is a
compiler liveness closure from native roots, not runtime profiling of the
16 scenes. It is therefore a conservative "unreachable" classification;
absence means unreachable under the closure, not merely unobserved in a
sample.

Archive-member comparison from current to liveness:

| Member | Current archive B | Liveness archive B | Removed B |
|---|---:|---:|---:|
| `core.n.o` | 11,339,395 | 7,983,457 | -3,355,938 |
| `native.n.o` | 4,227,820 | 4,096,134 | -131,686 |
| `custom_links.n.o` | 8,445,353 | 1,152,820 | -7,292,533 |
| `benchmarks.ui.n.o` | 1,743,094 | 1,743,094 | 0 |
| `desktop.model.n.o` | 115,323 | 91,604 | -23,719 |
| `desktop.n.o` | 59,808 | 20,388 | -39,420 |
| 24 smaller members | 357,062 | 267,452 | -89,610 |
| **Total archive** | **26,290,698** | **15,357,792** | **-10,932,906** |

The liveness archive removes **10,932,906 B** of archive bytes and
**3,172,092 B** of function spans (515 spans). The gap between those two
numbers is custom-link metadata and container overhead, not executable
feature code. This is the measured upper envelope for "linked but
unreachable"; it is not a safe package cut and is much broader than the
named feature subsystems below.

### 3.3 Dead-but-linked feature groups

The matcher below uses normalized function names in the same two archives.
The groups **overlap**; their bytes must not be summed as an additive
feature budget. The "removed" column is the part absent from the
production-liveness archive. It is an exact span-byte difference for the
matcher, not a claim that the whole feature can be removed without changing
`node_t` or renderer behavior.

| Feature matcher | Historical B | Current B | Removed by liveness B | Current spans | Removed spans |
|---|---:|---:|---:|---:|---:|
| Markdown | 0 | 290,876 | **290,876** | 31 | 31 |
| SVG | 99,656 | 111,972 | **100,732** | 77 | 73 |
| Rich text | 8,680 | 155,944 | **42,704** | 84 | 14 |
| Rich text (core-only) | 6,376 | 85,780 | 42,396 | 66 | 13 |
| Editor / rich runs | 8,680 | 239,212 | 51,828 | 90 | 15 |
| A11y | 114,216 | 630,436 | 68,952 | 37 | 9 |
| Image | 2,292 | 17,256 | 848 | 7 | 1 |
| Widget descriptor | 0 | 8,368 | **0** | 6 | 0 |
| Editor widget | 0 | 201,964 | 31,416 | 54 | 9 |

The union of Markdown + SVG + rich/editor + image + a11y + widget-descriptor
matches is **1,297,272 B / 247 spans** in the current archive. The
production-liveness archive still contains **512,388 B / 119 spans** from
that union; **784,884 B / 128 spans** are removed. The overlap means the
784,884 B is an upper bound for a named-feature cut, not a package budget.

The practical classification is:

- **Markdown:** 290,876 B matched, all removed by liveness. The 16 scenes'
  `document` path is plain text. This is the clearest dead subsystem, but it
  is inside `core/core.n`/the public `core` module and `node_t` has Markdown
  fields, so removing it is a type/public-surface change. Owner decision.
- **SVG:** 100,732 B removed (11,240 B remains). `svg.n` is in the same
  `core` module and `node_t.svg_doc` participates in layout/paint hashing.
  A package-level split requires changing those shared types. Owner
  decision.
- **Rich/editor:** 42,704 B of the broad matcher is removed, but 113,240 B
  remains reachable through native hooks and generic node fields. Removing
  the rest changes editor/public behavior. Owner decision.
- **A11y:** 68,952 B is removed, but 561,484 B remains because the native
  window loop publishes accessibility state. It is not dead in the native
  closure; cutting it changes user-facing behavior. Owner decision.
- **Desktop services/menu:** current `desktop.n.o` + `desktop.model.n.o`
  are 175,131 B of unstripped archive payload; liveness removes 63,139 B.
  The menu setup runs for every scene and `native` dispatches desktop
  events, so the remaining 111,992 B is shared-setup, not safely cuttable.
  Owner decision if the menu is allowed to disappear.
- **Image decoders:** Nax image spans are 17,256 B and only 848 B are
  removed by liveness. `native/image.c` is additionally linked as a C
  object in `build-naxui-macos.sh`; its bytes are not representable in the
  Nax archive and were not cut. Removing the image backend changes the
  native feature surface. Owner decision.
- **Widget catalog/descriptors:** descriptor spans are only 8,368 B and
  none are removed by liveness. They are generic dispatch used by paint,
  hit testing, and focus. There is no separately linked catalog package to
  delete, and the byte win is noise. Not a candidate.

No function in this report is removed merely because its name looks
unused. The byte costs above are the evidence for the owner decision, not
an implementation proposal.

## 4. Safe package-level options and what was implemented

The safe-subset answer is **no reducing safe subset was found**. The
candidates and their measured or source-verified outcomes are:

| Candidate | Byte evidence | Why it is not a safe reduction |
|---|---:|---|
| Remove explicit `import runtime` / `import os` from `ui.n` | 0 B archive/binary impact (both are transitively imported; `core/number_format.n` imports runtime and `native/native.n` imports os) | Safe but a no-op; no artifact change |
| Remove `grid_values.x` and the batch-grid path | `grid_values.n.o` is 2,840 B archive / 848 B text; the batch-grid branch is only reached with `NAXUI_BENCH_BATCH_GRID=1` | Changes `ui.n` behavior/coverage and the benchmark's optional grid mode; owner decision |
| Split Markdown out of `core` | 290,876 B matched, all liveness-dead | `core/core.n` is `mod core`; `node_t` carries Markdown fields; split changes public type surface/renderer behavior |
| Split SVG out of `core` | 100,732 B liveness-dead | `core/svg.n` is `mod core`; `node_t.svg_doc` is used by layout/paint hashing; type change needed |
| Split rich/editor code | At most the overlapping rich/editor matches; only 51,828 B liveness-dead | Native rich hooks and editor fields are reachable; removal changes public editor/render behavior |
| Remove a11y from native | 68,952 B liveness-dead, 561,484 B remains | Native window loop publishes a11y; changes user-facing accessibility behavior |
| Remove desktop/menu services | 63,139 B liveness-dead, 111,992 B remains | Menu install is shared setup and user-visible; changes every scene |
| Remove `native/image.c` / image widgets | 848 B liveness-dead Nax spans; C object not in archive | Changes image feature; build wiring is owner/build-owned |
| Remove widget descriptors/catalog entries | 8,368 B current; 0 B removed | Generic dispatch remains live; no meaningful or safe package cut |
| Remove `aggregate`/`document-mixed` diagnostics only | UI member is 1,743,094 B archive, but diagnostic text is not separately attributed | Changes accepted `ui.n` scene behavior; owner decision |

No code change was committed for these candidates. The explicit-import
removal would be safe but would not change the binary, and all meaningful
byte reductions require a behavior, type-surface, or feature decision.
Consequently there is **no before/after binary delta to claim**; the
measured before artifact remains the 25,200,504 B stripped dedup artifact
and the projected compiler artifact remains 14,833,720 B stripped.

The 16-scene build was not rebuilt locally in this worker because this is a
macOS arm64 task and no macOS runner is present. The current CI size job
`49691061844` successfully built the same complete `benchmarks/ui/ui.n`
artifact with Apple `strip -x`; the production-liveness CI job
`49713181065` separately built the liveness candidate. No scenario output
or renderer behavior was changed here, so there is no new 16-scene behavior
to validate. Linux `event-probe` and `native_counter` were not used as
substitutes and are unchanged by this report's no-op analysis.

## 5. Gate re-basing and four-week target

### 5.1 Comparable same-suite measurements

| Artifact | Source / compiler | Strip state | Bytes | MiB |
|---|---|---:|---:|---:|
| Historical unified run log, `macmini-2026-12-13-weekly51-unified` | `e0516db` + archived perf patches, weekly.2026.51 | Apple `strip -x` | 13,672,688 | 13.039 |
| Owner's 13.04 MiB conversion used by the old gate | same historical run, rounded | stripped | 13,673,431 | 13.040 |
| Current dedup, CI `49691061844`, `macos-binary-size-evidence` | current base equivalent, dedup compiler | linked | 25,322,008 | 24.149 |
| Current dedup, same CI artifact | current base equivalent, dedup compiler | Apple `strip -x` | **25,200,504** | **24.033** |
| Current compat, same CI artifact | `NAX_STRTABLE_DEDUP=0` | Apple `strip -x` | 29,113,856 | 27.765 |
| Current dedup Nax archive | reconstructed/current source, isolated dedup compiler | unstripped archive | 26,290,698 | 25.074 |
| Production liveness, PR #160 `3f26adc`, CI `49713181065` `macos-ui-benchmark-size` | compiler productionization stack | Apple `strip -x` | **14,833,720** | **14.147** |
| Production liveness canonical control, same CI artifact | compiler productionization stack | **linked/unstripped; canonical `strip -x` failed** | 25,608,768 | 24.422 |
| Production liveness Nax archive | same source, compiler liveness enabled | unstripped archive | 15,357,792 | 14.646 |

The latest `macos.json` records `canonical_strip_status=unstripped-fallback`
and `canonical_stripped_bytes=null`; the CI log shows Apple `strip -x`
failing on the canonical control. The only genuine PR #160 stripped number
is `ui-liveness` = 14,833,720 B. Never describe 25,608,768 B as stripped.
An earlier local JSON extract mislabeled that control as
`canonical_stripped_bytes=25608768`; the artifact status fields and CI log
are authoritative.

### 5.2 Exact gaps

Constants:

- 11.5 MiB = **12,058,624 B**
- 9.5 MiB = **9,961,472 B**

| Artifact | Gap to 11.5 MiB B | Gap to 9.5 MiB B | Result |
|---|---:|---:|---|
| Current dedup stripped 25,200,504 B | +13,141,880 | +15,239,032 | not met |
| Production-liveness stripped 14,833,720 B | **+2,775,096** | **+4,872,248** | not met |
| Current dedup linked 25,322,008 B | +13,263,384 | +15,360,536 | analysis only |
| Current dedup archive 26,290,698 B | +14,232,074 | +16,329,226 | archive only; not a gate comparison |

Production liveness saves 10,366,784 B versus the current stripped dedup
artifact (41.14%). It is still 2,775,096 B over 11.5 MiB. The safe named
dead-feature upper bound is only 784,884 B; an arithmetic subtraction from
the stripped liveness number, used only as a ceiling, gives:

```
14,833,720 - 784,884 = 14,048,836 B
14,048,836 - 12,058,624 = 1,990,212 B still above 11.5 MiB
```

That is not a proposed build result because the feature spans overlap and
many generic `node_t`/layout/paint functions remain live. It establishes the
**no** answer even under the most generous named-feature accounting.

### 5.3 Honest re-based target

The old 13.04 MiB denominator is not comparable to the current artifact:
the current same-suite stripped artifact is 25,200,504 B, and the old run
log itself measured 13,672,688 B. Re-basing should be explicit:

1. **Immediate ratchet:** use the current stripped dedup artifact as the
   baseline, 25,200,504 B, with the existing 128 KiB tolerance. A round
   24.0 MiB (25,165,824 B) target is only 34,680 B tighter and is realistic
   only after another measured compiler/toolchain change.
2. **After the compiler productionization lands:** ratchet to the fresh
   same-suite production-liveness measurement. The measured value now is
   14,833,720 B (14.147 MiB); a 14.2 MiB (14,889,779 B) cap leaves 56 KiB
   of headroom. Do not use 25,608,768 B as the control baseline because it
   is the unstripped failed-strip artifact.
3. **Four-week target:** the honest target is **<=14.2 MiB stripped on the
   current 16-scene artifact once production liveness is merged**, or a
   pure no-regression ratchet at 25,200,504 B if the compiler patch slips.
   11.5 MiB remains **2,775,096 B away even with production liveness** and
   requires an owner-approved feature/coverage reduction or additional
   compiler work, not a safe package cut. 9.5 MiB is 4,872,248 B farther
   away and remains out of scope for this four-week target.

The PR #160 head `3f26adc` gate completed with the same 14,833,720 B as the
earlier `c45bb5f` run; the size evidence is therefore reproduced on the
current productionization head. If a later rerun lands at a different
value, that fresh same-suite stripped number supersedes the projection while
the conclusion is unchanged unless it falls below 12,058,624 B.

## 6. Reproduction commands and artifact index

The archive analysis used:

```sh
python3 /tmp/analyze_nax_archive.py /tmp/naxui-dedup-8115401.GdkhqY/libmain.a \
  --json /tmp/8115401-dedup.json
python3 /tmp/analyze_nax_archive.py /tmp/naxui-dedup-current.QhEHLf/libmain.a \
  --json /tmp/current-dedup.json
python3 /tmp/analyze_nax_archive.py /tmp/naxui-prod-live-archive/libmain.a \
  --json /tmp/prod-live-archive.json
```

The CI artifacts are:

- `/tmp/macos-size-974039e.log`: current dedup/compat binary and section
  evidence; CI run `49691061844`, job `binary size` (successful).
- `/tmp/naxui-week8-artifact-49713181065.nHK3hB/macos-ui-benchmark-size/`:
  PR #160 `3f26adc` `ui-liveness` and `ui-canonical` binaries, `macos.json`,
  and strip-status files; CI run `49713181065`, job `benchmarks/ui release
  size` (successful). `ui-liveness` SHA-256 starts `40911099...`; the
  `c45bb5f` run produced the same artifact hash.
- `/tmp/naxui-week8-macos-ui-size-new.log`: the earlier PR #160 job log
  showing `live=1322 dead=1114`, closure-guard PASS, and the canonical strip
  failure.

The historical baseline source is
`benchmarks/ui/results/macmini-2026-12-13-weekly51-unified/records/run.log`
and its README. It records 13,672,688 B for the actual binary and 13.04 MiB
after display rounding. The 13,673,431 B value used in the old gate is the
owner's exact 13.04 MiB conversion, not a second binary measurement.

No release, compiler productionization, bootstrap, or baseline/check file
is changed by this branch. PR #153, #154, #156, #157, #158, and #159 are not
merged by this work.
