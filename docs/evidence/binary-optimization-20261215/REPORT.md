# NaxUI Week 1 binary attribution and link/metadata experiment

Measured on Linux x86_64 on 2026-12-16. Baseline HEAD is
`06746d052027423d9f4b950d01398a91f50868a9` (`feat(native): wire async image
prefetch into paint (#143)`, 2026-12-15 22:55:24 +0800), which was
`origin/main` at measurement time. Work was done on
`wzzc-dev/naxui-binary-attribution`; `/home/chuang/Code/NaxUI` was not
modified. That checkout was independently dirty at `f18def3` and is not the
baseline HEAD.

## 1. Summary

- The event-probe binary is 19,914,456 bytes. Nax-generated functions account
  for 12,345,052 bytes (61.99%), Nax `rt_*` metadata for 5,967,066 bytes
  (29.96%), and matched C shim symbols for 129,576 bytes (0.65%).
- `rt_data` plus `rt_strtable_data` alone are 5,236,130 bytes (26.29% of the
  event-probe file). This is the dominant size target.
- `strip --strip-all` removes 1,008,360 bytes (5.063%) from event-probe and
  1,011,728 bytes (4.984%) from native_counter. This is a packaging lever, not
  a code-size fix.
- Sectioning the six C shim objects and adding `--gc-sections` is real but
  small: 27,320 bytes unstripped / 20,512 bytes stripped on a controlled
  event-probe re-link. The C shims are only 0.65% of the binary.
- Nax emits one `.text` per module object. `nax build --archive` produced 45
  members, every member had exactly one `.text`, and no member had a
  `.text.*` section. `--gc-sections` therefore cannot remove unused Nax
  functions; the 120 observed section removals were all C/runtime sections
  and zero were from `libmain.a`.
- The highest-impact work is compiler-side: per-closure/per-symbol sections,
  live-root call-graph pruning, and serializing only live `rt_*` metadata and
  strings. It is not a Week 1 NaxUI-only change. The NaxUI-side module split
  is useful but cannot reach its full expected range until the core wrappers
  and `node_t` coupling are addressed.

## 2. Scope and toolchain

### 2.1 Baseline

| Item | Value |
|---|---|
| Project HEAD | `06746d052027423d9f4b950d01398a91f50868a9` |
| Branch | `wzzc-dev/naxui-binary-attribution` |
| Host | Linux 6.8.0-147-generic, x86_64, Ubuntu 24.04.3 LTS |
| C compiler | GCC 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.2) |
| Linker/strip/readelf | GNU ld, strip, readelf 2.42 |
| Python analyzer | Python 3.12.3 |
| Nax | `nax v0.7.4 - release build 2026-12-14` |
| Nax pin | `weekly.2026.50`, commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce` |
| Nax tarball SHA-256 | `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568` |

The Nax pin and tarball hash match `.nax-pin` and the local
`nax-weekly.2026.50.tar.gz`. The toolchain source tree is embedded in the
dirty parent checkout at `f18def3`; this blobless clone has no tracked files
under `.toolchain/nax-src`. Source lineage therefore cannot be independently
proven from git metadata. The compiler version, pin metadata, and tarball
hash are recorded in `raw/toolchain.txt`.

### 2.2 Measurement method

The analyzer is `scripts/analyze-elf-binary.py`. It measures:

- file size and SHA-256;
- `size` text/data/bss columns;
- `readelf -SW` section sizes;
- per-function Nax spans from the Nax `<fn>` / `<fn>.end` symbol pairs;
- `rt_*` metadata symbols;
- C shim attribution from the native archive.

`rt_caller_data` is special. The ELF serializer writes
`ct_caller_list->length * sizeof(caller_t)` bytes into `.data.caller` at
`src/build/build.c:135`, but gives the symbol `st_size = ct_rtype_size` at
`src/build/build.c:141`. `nm -S` therefore reports 162,720 bytes for
event-probe while the allocated address span is 415,000 bytes. The analyzer
uses the address span only for `rt_caller_data`; all other metadata uses
`st_size`, so alignment gaps are not counted as metadata. The uncorrected
event-probe metadata total would be 5,714,786 bytes; the corrected total is
5,967,066 bytes.

Representative analyzer command:

```sh
python3 scripts/analyze-elf-binary.py build-linux/event-probe \
  --native-archive /tmp/naxui-binary-attribution-exp.dPWdFW/native/lib-normal/libnaxui_native.a \
  --nax-archive /tmp/naxui-binary-attribution-exp.dPWdFW/libmain.a \
  --json docs/evidence/binary-optimization-20261215/raw/event-probe-archive.json \
  --top 30
```

All binaries were copied to `/tmp` before `strip --strip-all`; no baseline
artifact was modified. Raw section and symbol output is in `raw/`.

## 3. Baseline measurements

### 3.1 File size, `size`, and strip delta

`main` is the suite test binary produced by the test path and is statically
linked. `build-linux/native_counter` and `build-linux/event-probe` are
dynamic native applications. The `main-build` row is an additional static
same-HEAD non-test control; its exact original command was not retained, so
it is context, not a directly comparable app build.

| Binary | File size | SHA-256 | `size` text / data / bss | `strip --strip-all` | Delta | Delta % |
|---|---:|---|---:|---:|---:|---:|
| `main` (`tests/tests.n`) | 29,504,744 | `b9984d997baa3bc3f2dfdbb874209cccaecd0197a8daf55a22f8f090355b1245` | 19,090,837 / 9,862,337 / 23,284 | 28,960,712 | 544,032 | 1.844% |
| `/tmp/naxui-main-build-head` (static control) | 21,804,432 | `25848101f97184204fd084eb9387c36383e38f4f0f4559456b6094b6e3321cf9` | 11,878,922 / 9,403,855 / 23,284 | 21,293,264 | 511,168 | 2.344% |
| `build-linux/native_counter` | 20,298,040 | `56cae5a269ac1fdab54230bb84ea9b39c6bf5dfbff8e746962e66ce1bf72099f` | 13,125,796 / 6,153,638 / 31,905,680 | 19,286,312 | 1,011,728 | 4.984% |
| `build-linux/event-probe` | 19,914,456 | `7eaad0950e557310539cbc5126d22f93be8220f16949976e29d468fd14911970` | 12,863,412 / 6,035,562 / 31,905,680 | 18,906,096 | 1,008,360 | 5.063% |
| Desktop proxy (auxiliary) | 20,179,696 | `fce1060948f442241bb79ece8c5719984c49be1aa786dd3187c18d40c73da562` | 12,987,252 / 6,168,461 / 31,905,680 | 19,161,872 | 1,017,824 | 5.044% |

The 31,905,680-byte bss in dynamic builds is a `NOBITS` virtual reservation
and does not consume file bytes. For static `main`, the bss is only 23,284
bytes. The 9.86 MB data column in `main` includes Nax metadata and static
runtime data.

The test binary contains far more Nax code than a normal app because it
links the test suite and the web/HTML implementation. The static control
build is 7.7 MB (7.34 MiB) smaller than the test binary. The dynamic native
apps are 19.9-20.3 MB.

### 3.2 Section layout

Primary `readelf -SW` sections, in bytes:

| Binary | `.text` | `.rodata` | `.data` | `.ndata` | `.nstrtable` | `.bss` |
|---|---:|---:|---:|---:|---:|---:|
| `main` | 19,019,455 | 14,580 | 1,126,224 | 5,420,752 | 3,314,593 | 23,284 |
| `main-build` | 11,807,871 | 14,452 | 918,416 | 5,328,648 | 3,156,023 | 23,284 |
| `native_counter` | 13,005,356 | 33,860 | 802,536 | 3,278,352 | 2,068,814 | 31,905,680 |
| `event-probe` | 12,742,972 | 33,860 | 795,496 | 3,207,112 | 2,029,018 | 31,905,680 |
| Desktop proxy | 12,866,876 | 33,796 | 806,760 | 3,280,736 | 2,077,029 | 31,905,680 |

The `.rodata` column is only the primary section; static libc produces many
`.rodata.*` sections that are included in the `size` text/data columns.
`.ndata` and `.nstrtable` are the two large writable metadata sections.

### 3.3 Attribution

Event-probe attribution:

| Group | Bytes | Share of file |
|---|---:|---:|
| Nax functions (1,779 spans) | 12,345,052 | 61.99% |
| `rt_*` metadata | 5,967,066 | 29.96% |
| Matched C shims (411 symbols) | 129,576 | 0.65% |
| Other text / runtime / CRT / padding | 268,344 | 1.35% |
| Remaining non-code ELF sections | 1,204,418 | 6.05% |

The remaining ELF bytes include `.symtab`, `.strtab`, dynamic sections,
debug sections, notes, and alignment. The four text groups above sum to
18,710,038 bytes; the full file is 19,914,456 bytes.

Grouped measurements across the required binaries:

| Group | `event-probe` | `native_counter` | `main` |
|---|---:|---:|---:|
| `rt_data` | 3,207,112 | 3,278,352 | 5,420,752 |
| `rt_strtable_data` | 2,029,018 | 2,068,814 | 3,314,593 |
| Other `rt_*` metadata | 730,936 | 737,840 | 915,392 |
| Total `rt_*` metadata | 5,967,066 | 6,085,006 | 9,650,737 |
| core markdown spans | 253,765 | 253,765 | 534,252 |
| SVG spans | 118,330 | 118,330 | 118,330 |
| `node_t` core spans | 3,472,957 | 3,472,957 | 3,472,957 |
| `node_any` spans (overlapping) | 3,583,724 | 3,583,724 | 3,583,724 |
| rich spans | 146,974 | 146,974 | 93,205 |
| editor/rich-runs spans | 218,677 | 218,677 | 140,933 |
| web/HTML spans | 0 | 0 | 2,853,931 |
| Matched C shims | 129,576 | 129,576 | n/a |

Feature matchers overlap and are not a partition. For example, `node_any`
contains `node_t` matches, and editor matches contain rich-text helpers.
`main` has no native C shim archive attribution because it is the static
suite binary.

The large Nax function groups in event-probe are:

| Function | Bytes |
|---|---:|
| `native.handle_window_key` | 721,422 |
| `core.paint_alpha_body` | 418,347 |
| `native.handle_window_event` | 417,941 |
| `native.handle_window_pointer_press` | 301,056 |
| `native.draw_state_ui` | 167,950 |
| `examples.event_probe.lambda_3_closure_201` | 155,285 |
| `core.node_t.collect_hits_at` | 142,494 |
| `core.layout_fingerprint_result` | 128,705 |
| `native.run_open_windows` | 119,689 |
| `native.apply_binding_updates` | 110,905 |

The largest single function is 721 KB, but the total core object is much
larger; function size alone does not explain the binary.

## 4. Metadata composition and whole-package inclusion

Event-probe metadata detail:

| Symbol | Bytes | Note |
|---|---:|---|
| `rt_data` | 3,207,112 | global data |
| `rt_strtable_data` | 2,029,018 | constant string table |
| `rt_fndef_data` | 113,984 | function definitions |
| `rt_rtype_data` | 162,720 | runtime types |
| `rt_caller_data` | 415,000 | address span; `nm st_size` 162,720 |
| `rt_symdef_data` | 39,232 | symbol definitions |
| Total | 5,967,066 | includes the caller correction |

All `rt_*` allocated data is 5,967,226 bytes in the analyzer output; the
remaining 160 bytes are the small `rt_errset_*` data. `rt_data` plus
`rt_strtable_data` are 5,236,130 bytes, 87.75% of the metadata and 26.29% of
the whole event-probe file.

Package/module spans in event-probe:

| Package | Spans | Bytes |
|---|---:|---:|
| `core` | 1,211 | 8,595,166 |
| `native` | 158 | 3,393,968 |
| `examples` | 5 | 158,064 |
| `desktop` | 97 | 85,735 |
| `std/non-package` | 238 | 45,733 |
| `package-unknown` | 35 | 35,012 |
| `utils` | 30 | 30,884 |
| `heap_t` / `buffer` | 5 | 490 |

The event-probe imports `naxui.core` and `naxui.native`
(`examples/event_probe/event_probe.n:3-4`) and does not import web. Its
web/HTML span is zero. The suite test imports web
(`tests/tests.n:3-4`), and `main` contains 2,853,931 bytes of web/HTML code
plus 7,080,466 bytes of `tests` code. This is the expected module behavior:
web is already an opt-in module and is absent when not imported.

The core app still carries the full core object. A small app importing
`naxui.core` gets 8.6 MB of core code before any app code. This is not only
dead public API: the compiler emits one object per module, and the external
linker sees that object's single `.text` as indivisible. The core module
contains markdown, SVG, rich text, editor helpers, layout, paint,
accessibility, and IME support. This is the whole-package inclusion that the
module split must address.

## 5. C-shim section/GC experiment

### 5.1 C shim baseline

Normal archive:

`/tmp/naxui-binary-attribution-exp.dPWdFW/native/lib-normal/libnaxui_native.a`

| Object | Matched symbols | Matched bytes | Object `.text` | `.text.*` |
|---|---:|---:|---:|---:|
| `shim.o` | 188 | 39,750 | 41,205 | 0 |
| `gl.o` | 44 | 26,311 | 26,585 | 9 |
| `image.o` | 108 | 51,817 | 52,412 | 261 |
| `text.o` | 23 | 8,041 | 8,212 | 0 |
| `platform.o` | 31 | 606 | 857 | 0 |
| `diagnostics.o` | 17 | 3,051 | 3,132 | 18 |
| Total | 411 | 129,576 | 132,403 | 288 |

Archive size: 360,224 bytes
(`e56e79281d5d1cde14edbc297395a0a60d9f1aadd097bb443bc1c8417c2e03d2`).

The matched bytes are the C shim symbols present in the final event-probe
binary. The object `.text` total includes compiler-generated fragments and
padding, which is why it is slightly larger than the matched symbol bytes.

### 5.2 Controlled A/B re-link

All variants below use the same preserved event-probe Nax objects and the
same C sources. The absolute size of variant A is 19,939,800 bytes, which is
25,344 bytes larger than the original event-probe (19,914,456); the original
binary was built earlier. Compare deltas within this matrix, not variant A
against the baseline table.

`-O1` is the linker optimization flag, not the C compilation optimization
flag. C shims were compiled with `-O2 -fPIC` as in
`scripts/build-native.sh`; sectioned variants added
`-ffunction-sections -fdata-sections`.

| Variant | Link/compile condition | Unstripped | Stripped |
|---|---|---:|---:|
| A | Normal C objects, no linker `-O1` | 19,939,800 | 18,931,432 |
| B | Normal C objects, linker `-O1` | 19,943,896 | 18,935,528 |
| C | B plus `--gc-sections` | 19,942,632 | 18,935,528 |
| D | Sectioned C objects plus `-O1` | 19,943,896 | 18,935,528 |
| E | Sectioned C objects plus `-O1` plus GC | 19,916,576 | 18,915,016 |
| F | E plus `--build-id=none` | 19,916,576 | 18,915,016 |
| G | F plus scoped `--as-needed` around `-lxcb` | 19,916,576 | 18,915,016 |
| H | Archive plus `--whole-archive` plus GC plus scoped `--as-needed` | 19,916,576 | 18,915,016 |

Measured deltas:

- Sectioning alone (D versus B): 0 bytes stripped and 0 bytes unstripped.
- GC on the normal objects (C versus B): 0 bytes stripped; 1,264 bytes
  unstripped only.
- Sectioning plus GC (E versus B): `-27,320` unstripped and `-20,512`
  stripped. Relative to B, that is 0.137% unstripped and 0.108% stripped.
- `--build-id=none` (F versus E): 0 bytes. This toolchain emitted no
  build-id note for either artifact, so it is not a size lever here.
- Scoped `--as-needed` (G versus F): 0 bytes, but removes `libxcb.so.1` and
  `libX11-xcb.so.1` from `DT_NEEDED`.
- Whole-archive archive link (H versus G): byte-identical output.

Key stripped SHA-256 values:

- B `b24fadd00401ad345fd1e3ee8bccfb7c90e7cad024aa35bd68c5a189f3bf24dd`
- E `2f8b1ed5ea861ef2513e055f9967aafdc9d5319d1b6a350a3f58571962d391bd`
- G/H `8d673c6b7e434728ab4c05a1d0114c6430e9b389767d38e06ea87b94b5362302`

The sectioned archive is 485,760 bytes
(`cd2cf0bfab3a7bb5cf2d8626cd12387ad54a5ce05dac311e5a838824490fee20`),
up from 360,224 normal. The archive grew 125,536 bytes because per-function
sections add section headers and symbols; the final linked binary still
saved 20,512 stripped bytes.

### 5.3 Exact link command

Nax invokes `ld` directly, so the tested command used `-O1 --gc-sections`
without a `-Wl,` prefix. The equivalent GCC-driver spelling is
`-Wl,-O1,--gc-sections,--build-id=none`.

```sh
LIB=/home/chuang/Code/NaxUI/.toolchain/nax-src/lib/linux_amd64
OBJ=/tmp/nax-build.dUKGKC/objects.txt
NATIVE=/tmp/naxui-binary-attribution-exp.dPWdFW/native/lib-gc/libnaxui_native.a
XCB=/usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libX11-xcb.so.1
CAIRO=/usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libcairo.so.2
GCCLIB=/usr/lib/gcc/x86_64-linux-gnu/13/libgcc.a
DYN=/usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/ld-linux-x86-64.so.2

ld --no-warn-mismatch --no-warn-search-mismatch \
  -O1 --gc-sections --build-id=none \
  -o /tmp/ab-final \
  "$LIB/crt1.o" "$LIB/crti.o" "$LIB/crtn.o" "@$OBJ" \
  "$LIB/libruntime.a" "$LIB/libuv.a" \
  -lc -ldl -lm -lX11 \
  --as-needed -lxcb "$XCB" --no-as-needed \
  "$CAIRO" "$NATIVE" "$GCCLIB" \
  -dynamic-linker "$DYN"
```

Compile the six C objects with:

```sh
gcc -O2 -fPIC -ffunction-sections -fdata-sections \
  -c native/shim.c -o native/lib-gc/shim.o
# repeat for gl.c, image.c, text.c, platform.c, diagnostics.c
ar rcs native/lib-gc/libnaxui_native.a \
  native/lib-gc/shim.o native/lib-gc/gl.o native/lib-gc/image.o \
  native/lib-gc/text.o native/lib-gc/platform.o native/lib-gc/diagnostics.o
```

Global `--as-needed` was rejected as a default: it drops cairo's lazy
dependencies and produces unresolved `cairo_*` references. The tested
scoped form keeps `--no-as-needed` around cairo and only applies
`--as-needed` to `-lxcb` and the explicit `libX11-xcb.so.1` path.

### 5.4 GC removals

`--print-gc-sections` reported 120 removed sections:

| Archive/member | Removed sections |
|---|---:|
| `image.o` | 53 |
| `shim.o` | 49 |
| `gl.o` | 5 |
| `text.o` | 4 |
| `platform.o` | 4 |
| `diagnostics.o` | 4 |
| `libruntime.a(rt_mutex.c.o)` `.bss` | 1 |

By section prefix: 113 `.text`, 4 `.bss`, 3 `.rodata`. There were zero
removals from `libmain.a`; no Nax code section was removable because every
member exposes only one `.text`.

## 6. Compiler/archive limitation

### 6.1 What `nax build --archive` exposes

Command:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/build/nax build --archive \
  examples/event_probe/event_probe.n -o /tmp/naxui-binary-attribution-exp.dPWdFW/libmain.a
```

Result:

| Property | Value |
|---|---:|
| Archive size | 20,582,944 bytes |
| Archive SHA-256 | `b26c65274d77dafa1c4083d18b5cadc4b944cf20f9e17c1327af534997a4057b` |
| Members | 45 |
| Members with exactly one `.text` | 45 |
| Members with `.text.*` sections | 0 |
| Total member `.text` | 12,388,661 bytes |
| `core.n.o` `.text` | 8,614,192 bytes |
| `native.n.o` `.text` | 3,398,918 bytes |
| `examples.event_probe.n.o` `.text` | 160,188 bytes |
| `desktop.n.o` `.text` | 20,446 bytes |

With `--whole-archive`, the archive link plus `--gc-sections` produced the
same 120 C/runtime removals and was byte-identical to the sectioned C + GC
link (H = G). Without `--whole-archive`, the link failed with unresolved
`rt_strtable_data`, `rt_data`, `rt_caller_data`, `rt_fndef_count`,
`rt_symdef_count`, `rt_rtype_count`, `rt_errset_offset`, `rt_errset_count`,
`main_is_fn`, and `main.main` references. The archive path therefore needs
whole-archive inclusion to satisfy the runtime metadata contract, but that
does not give the linker per-function granularity.

### 6.2 Why `--gc-sections` cannot prune Nax functions

The relevant compiler path is:

- `src/build/build.c:521` assembles each module.
- `src/build/build.c:549` emits every closure of the module into the output
  object.
- `src/binary/elf/linker.c:1566` creates exactly one `.text` section per ELF
  context.
- `src/binary/arch/amd64.h:688-699` appends every closure's bytes to that
  same `ctx->text_section`.
- `src/build/build.c:1385-1393` skips a closure only when its local
  `symbol->ref_count` is zero (and it is not the entry). This is a
  module-local syntactic check, not global reachability from the application
  entry and FFI/export roots.
- `src/build/build.c:876-969` writes module objects directly to
  `objects.txt` for executable links.
- `src/build/build.c:1761-1805` builds `libmain.a`; `1853-1856` selects the
  archive path.
- `cmd/root.h:18`, `101-102`, and `153` expose and dispatch `--archive`.

ELF section GC works at section granularity. One module object with one
`.text` means all code in that module is one live section to the linker.
The linker can remove a whole C object or a C `.text.*` function, but it
cannot see or remove a Nax function inside the module `.text`. This is why
the archive + GC test removed zero Nax sections.

## 7. Proposed NaxUI module split

### 7.1 Current module boundaries

| File | Size | Current module |
|---|---:|---|
| `core/core.n` | 12,849 lines / 372,995 bytes | `mod core` |
| `core/svg.n` | 1,658 lines / 47,468 bytes | `mod core` |
| `core/layout.n` | 6,598 lines / 226,406 bytes | core submodule |
| `core/paint.n` | 2,753 lines / 101,694 bytes | core submodule |
| `web/html/html.n` | 5,974 lines / 228,384 bytes | `mod html` |
| `web/web.n` | 1,661 lines / 51,536 bytes | `mod web` |

`core/core.n` contains the rich editor block at lines 640-1815 and the
Markdown block at lines 3908-4763. `core/svg.n` is a separate source file but
declares `mod core`, so it compiles into the core object. The web modules
are already separate and provide the model to follow: event-probe imports no
web module and has zero web spans.

### 7.2 Target split

Proposed modules:

| Module | Responsibility | Required change |
|---|---|---|
| `naxui.core` | node model, style, signals, layout, paint, theme, accessibility, IME/input | Keep foundational behavior; retain a11y/IME and do not remove user-facing features |
| `naxui.markdown` | Markdown parser and public `markdown()` helper | Move parser + wrapper; core must not retain a public wrapper that calls the parser |
| `naxui.svg` | SVG parser and `svg()` / `svg_file()` helpers | Move parser + wrappers; remove core wrappers and address `node_t.svg_doc` coupling |
| `naxui.rich` | rich text model, normalization, serialization, rich layout | Move model/helpers; keep only a minimal node payload/interface in core |
| `naxui.editor` | rich editor widget, selection/caret, key/event handling | Depend on `naxui.rich`; remove editor widget construction from core |
| `naxui.web` / `naxui.web.html` | existing browser/web exporter | Preserve as opt-in modules; do not remove web for size |

The exact public import migration should be additive where possible:
existing `naxui.core` users keep working for the foundational API, while
`markdown`, `svg`, `rich`, and `editor` become explicit imports for apps that
need them.

### 7.3 Coupling that limits the split

Moving implementation alone will not produce the full saving:

- `core/core.n:4752` defines the public `markdown()` wrapper. It calls
  `markdown_parse_blocks` and keeps the parser reachable from core.
- `core/core.n:5666` and `core/core.n:5676` define `svg()` and `svg_file()`;
  they call `parse_svg` and `parse_svg_file`.
- `core/core.n:3653-3666` embeds `svg_doc_t svg_doc` in `node_t`. The core
  node type therefore still references an SVG document type even if the
  parser moves.
- `core/core.n:3742-3744` embeds `[text_run_t] runs`, `rich_editor_t editor`,
  and editor change callbacks in `node_t`; rich/editor logic must be made
  optional or side-tabled to avoid pulling the model into every core app.
- `core/core.n:4765` and `4784` construct rich editor nodes directly.

The safe Week 1 design is:

1. split parser/editor code into real modules;
2. move the public wrappers with the implementations;
3. use a core-owned opaque payload or side table for SVG/rich docs, or keep
   only the type declarations in core while the parser/renderer lives in the
   optional module;
4. keep layout/paint dispatch checking a small `kind_t` and optional payload
   rather than importing the full implementation at compile time.

Expected unused-feature code saving after a clean split is 0.4-0.8 MiB. The
event-probe feature measurements are 253,765 bytes Markdown, 118,330 bytes
SVG, 146,974 bytes rich, and 218,677 bytes editor/rich-runs. These matchers
overlap, so their sum (737,746 bytes) is not an additive partition. The upper
range assumes the wrappers and most feature-only code are removed; the lower
range assumes node payload/layout support remains in core. This was not
measured after a split.

`node_t` is the main reason a module split alone cannot deliver the
theoretical maximum: `node_t` core spans are 3,472,957 bytes and `node_any`
spans are 3,583,724 bytes. Those measurements overlap and must not be added
to the feature ranges.

## 8. Compiler-side reachability and metadata pruning design

This section is a design proposal for the Nax compiler owner; no compiler
change was implemented in Week 1.

### 8.1 Per-closure sections

Change the ELF emitter so each closure gets a distinct allocated section,
for example `.text.<symbol-or-stable-id>`, instead of all closures sharing
`ctx->text_section`. The same treatment is needed for module globals:
`.data.<symbol>`, not one module-wide `.data`. The emitted object should
retain a stable mapping from section to function/symbol for diagnostics.

Then the existing external `ld --gc-sections` can remove unreachable
closures and globals. The C-shim experiment shows the linker works when
granularity exists; the missing piece is Nax granularity.

### 8.2 Live-root call graph

Build a whole-program reference graph over emitted closures and global
symbols, with explicit roots:

- `main` and the runtime entry;
- exported/FFI entry points;
- runtime-required metadata and constructors;
- optional module roots selected by imports (a11y/IME/web remain available
  when the app imports them).

Propagate liveness through closure calls, global references, and type
metadata. Emit only reachable closures. This replaces the local
`ref_count == 0` check at `src/build/build.c:1385-1393` with whole-program
reachability. The local check already drops some unused functions, which is
why archive text is not identical to source size; it does not remove
unreachable functions that are referenced only from another unreachable
function.

### 8.3 Metadata and string pruning

`rt_data`, `rt_strtable_data`, `rt_fndef_data`, `rt_rtype_data`,
`rt_caller_data`, and `rt_symdef_data` are emitted as monolithic arrays
from `src/build/build.c:92-187`. Runtime deserialization expects contiguous
arrays and counts (`runtime/memory.c:22-130`), so the compiler must choose
one of these designs:

1. serialize only live entries after call-graph pruning; or
2. emit per-symbol/per-function metadata sections and have the runtime use
   a linker-generated table of live ranges; or
3. keep a compact directory and dead-strip the metadata sections with the
   same live-root pass.

The first option is the smallest compiler change and directly addresses
`rt_data` + `rt_strtable_data` (5,236,130 bytes in event-probe). It also
avoids shipping strings for functions that cannot be reached.

### 8.4 Expected impact

For event-probe, `rt_*` metadata is 5,967,066 bytes. A live-root pass that
removes 20-50% of the package-wide metadata/string tables would save roughly
1.2-3.0 MB before any code-section savings. The combined code + metadata
target is 1-3+ MB, but it is not measured and depends on the live-root set;
this report does not claim a compiler saving.

The `rt_caller_data` `st_size` bug should be fixed independently:

```c
// src/build/build.c:141
.st_size = ct_caller_list->length * sizeof(caller_t),
```

That is a metadata-correctness fix. It does not change the allocated bytes
or the stripped executable size, but it makes `readelf`/`nm` attribution
correct and avoids future tooling undercounting callers.

## 9. Ranked recommendations

### P0: compiler owner

1. Emit per-closure and per-global allocated sections, then enable
   `--gc-sections` for the final executable and archive links. Add a
   whole-program live-root pass before emission. Expected: 1-3+ MB combined
   code/metadata reduction, not measured in Week 1.
2. Prune `rt_data`, `rt_strtable_data`, `rt_fndef_data`, `rt_rtype_data`,
   `rt_caller_data`, and `rt_symdef_data` to the live set, and update the
   runtime's deserialization contract. This is the dominant opportunity:
   `rt_data` + `rt_strtable_data` are 5,236,130 bytes in event-probe.
3. Fix the Linux ELF `rt_caller_data` `st_size` assignment at
   `src/build/build.c:141`. This is correctness, not a direct size saving.

### P1: NaxUI side

1. Split `markdown`, `svg`, `rich`, and `editor` into opt-in modules, remove
   the core wrappers, and decouple `node_t` payloads. Keep accessibility, IME,
   and web behavior; do not remove user-facing features. Expected: 0.4-0.8
   MiB of unused-feature code, not measured after the split.
2. Add an opt-in C-shim build/link mode in `scripts/build-native.sh`:
   `-ffunction-sections -fdata-sections`, `--gc-sections`, and scoped
   `--as-needed` around `-lxcb`. Measured: 20,512 bytes stripped / 27,320
   bytes unstripped on event-probe. Keep the default build behavior unchanged.
3. Package stripped release binaries and store debug information separately.
   Measured strip delta: 1,008,360 bytes (5.063%) for event-probe and
   1,011,728 bytes (4.984%) for native_counter. Preserve a debug artifact for
   diagnostics.

### Not size levers

- `--build-id=none`: 0-byte delta on this toolchain; no build-id note was
  emitted in the tested artifacts.
- Scoped `--as-needed`: 0-byte delta; it removes unused `libxcb`/`libX11-xcb`
  dependencies only. Global `--as-needed` is unsafe here because it breaks
  cairo references.
- Removing web, accessibility, or IME: explicitly out of scope and not
  allowed. Web is already opt-in; event-probe has zero web spans, while the
  suite test includes web because it imports it.

## 10. Verification

| Check | Result | Evidence |
|---|---|---|
| Nax suite | All 122 tests passed | `raw/main-head-test.txt` |
| Analyzer syntax | `python3 -m py_compile scripts/analyze-elf-binary.py` passed | local check |
| Event Linux smoke on stripped sectioned+GC binary | GTK window `2097155`, X11 window `2097153`, both event propagation `PASS`; `event-linux-smoke PASS` | `raw/smoke.txt` |
| Desktop proxy under Xvfb | Process stayed up with GTK3 + GtkGLArea; no crash observed | `raw/smoke.txt` |
| A/B link/re-link | 8 variants built from the same preserved objects; exact sizes/hashes recorded | `raw/ab-results.txt` |
| Archive section layout | 45 members, 45 single-`.text` members, 0 `.text.*` | `raw/archive-layout.txt` |
| GC removals | 120 removals; zero from `libmain.a` | `raw/gc-sections.txt` |

The smoke validates the stripped sectioned+GC event-probe, not a release
package. The desktop proxy smoke is an auxiliary binary and was not part of
the required baseline.

## 11. Reproduction and artifact index

Baseline/build commands:

```sh
git rev-parse HEAD

NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
NAX_BIN="$NAX_ROOT/build/nax"

"$NAX_BIN" test tests/tests.n

NAX_ROOT="$NAX_ROOT" NAX_BIN="$NAX_BIN" NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/native_counter/native_counter.n \
  build-linux/native_counter

NAX_ROOT="$NAX_ROOT" NAX_BIN="$NAX_BIN" NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/event_probe/event_probe.n \
  build-linux/event-probe
```

The two native commands are the repository native build path; the hashes in
Section 3 are the authoritative artifacts measured here. The earlier
`main-build` control was not rebuilt for this report because its original
command was not retained; it is included only as a static same-HEAD context
row.

Measurement commands:

```sh
stat -c '%s %n' <binary>
sha256sum <binary>
size -A <binary>
size <binary>
readelf -SW <binary>
readelf -d <binary>
cp <binary> /tmp/<name>.stripped
strip --strip-all /tmp/<name>.stripped
python3 scripts/analyze-elf-binary.py <binary> \
  --native-archive <native-archive> --json <output>.json
```

Artifacts committed under `docs/evidence/binary-optimization-20261215/`:

| File | Contents |
|---|---|
| `REPORT.md` | This report |
| `raw/main-head.analysis.txt`, `raw/main-head.json` | `main` baseline analysis |
| `raw/main-head-build.analysis.txt`, `raw/main-head-build.json` | Static control analysis |
| `raw/native-counter.analysis.txt`, `raw/native-counter.json` | native_counter analysis |
| `raw/event-probe.analysis.txt`, `raw/event-probe.json` | event-probe analysis |
| `raw/event-probe-archive.analysis.txt`, `raw/event-probe-archive.json` | event-probe plus Nax archive layout |
| `raw/desktop-proxy.analysis.txt`, `raw/desktop-proxy.json` | Auxiliary desktop proxy analysis |
| `raw/ab-results.txt` | Controlled A-H sizes, hashes, `DT_NEEDED` |
| `raw/gc-sections.txt` | 120 GC removals and per-member counts |
| `raw/archive-layout.txt` | 45-member `libmain.a` `.text` layout |
| `raw/smoke.txt` | Event and desktop smoke output |
| `raw/toolchain.txt` | Toolchain and provenance record |
| `raw/main-head-test.txt` | 122-test suite log |
| `raw/build-event-probe.log`, `raw/build-native-counter.log` | C shim/link logs |

The analyzer is `scripts/analyze-elf-binary.py`. No binaries, archives,
objects, or large logs are committed.

## 12. macOS context, not measured here

The existing macOS benchmark README records NaxUI at 13.04 MiB and CPUI at
3.05 MiB (`benchmarks/ui/results/macmini-2026-12-13-weekly51-unified/README.md:28`).
That is context only. This report did not run macOS builds or measure a
Mach-O binary, so no macOS number here is claimed as measured. The Linux
event-probe metadata result (5,967,066 bytes, 29.96%) is consistent in
magnitude with the earlier approximately 5.7 MB Linux context, but it is a
different platform artifact and should not be treated as a macOS result.
