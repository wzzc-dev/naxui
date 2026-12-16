# NaxUI Week 5: runtime-valid fndef/caller liveness

Measured on Linux x86_64 on 2026-12-16. The worktree is
`/home/chuang/orca/workspaces/NaxUI/fndef-liveness` on
`wzzc-dev/naxui-fndef-liveness`, based on `f652886`
(`docs(evidence): measure compiler per-closure sections and GC blocker`).
The compiler source was copied to `/tmp`; the canonical checkout at
`/home/chuang/Code/NaxUI/.toolchain/nax-src` was never modified.

This is an experiment. The default compiler path is preserved behind
default-off switches. The Week 5 switch is `NAX_FNDEF_LIVENESS=1`; the
prerequisite Week 4 function-section switch is
`NAX_ELF_FUNCTION_SECTIONS=1`. The cumulative patch is archived at
`docs/evidence/binary-optimization-20261215/patches/nax-fndef-liveness.patch`.

## 1. Summary

- The runtime-valid design is a conservative whole-program closure
  reachability pass in the compiler. Live roots are `main`, compiler-emitted
  global-data relocations to closures (interface vtables and other function
  values stored in data), and all transitive call/address-taken references
  from reachable LIR. Dead closures are not assembled or emitted into
  `.data.fndef`.
- For the event-probe, 1,207 closures are live and 1,184 are dead of 2,391
  total. The 574 dead closures that had text sections account for
  2,950,776 B of the 12,389,879 B sectioned Nax code. The Week 4
  link-only no-fndef proof removed 574 sections / 2,950,341 B; the fresh
  dead-only set differs by 435 B because of build/content drift.
- The real runtime-valid link uses the patched compiler plus sectioned C
  shims and `ld -O1 --gc-sections`. The dead closures are absent before the
  link; `ld` itself therefore reports zero Nax `.text.*` removals. The
  runtime-valid event-probe is 16,565,360 B unstripped / 15,653,128 B
  stripped, deltas `-3,336,152` / `-3,239,952` B from the Week 4 baseline
  (19,901,512 / 18,893,080 B).
- Adding the measured Week 4 string dedup gives 14,772,336 B unstripped /
  13,860,096 B stripped, deltas `-5,129,176` / `-5,032,984` B. This is
  runtime-valid for the measured event-probe and its smoke test. The
  stripped gap to 11.5 MiB (12,058,624 B) is exactly 1,801,472 B.
- `event_linux_smoke.sh`, `native_smoke.sh`, the Xvfb desktop proxy, and
  `nax test tests/tests.n` passed: 122/122 tests. No crash, missing symbol,
  or relocation failure was observed. The only linker warning was the
  pre-existing executable-stack warning from `acosw.S.o`.
- fndef/caller pruning alone does not close the 11.5 MiB gap. With the
  measured dedup it leaves 1,801,472 B. The remaining work is a conservative
  rtype/symdef and rtype-owned `.ndata` liveness pass, which was not
  implemented or measured here. No final <=11.5 MiB claim is made.
- macOS was not measured. The result is Linux x86_64 only.

## 2. Consumer enumeration (written before the pruning design)

The complete enumeration is also in `raw/WEEK5-consumers.txt`. Paths are in
the pinned compiler copy unless marked NaxUI.

### 2.1 Runtime array and lookup consumers

| Consumer | Contract |
|---|---|
| `runtime/memory.c:22-43` `callers_deserialize` | `rt_caller_ptr = &rt_caller_data`; iterate `[0, rt_caller_count)`; treat `caller->data` as an fndef index, add `fndef->base` to `caller->offset`, replace `caller->data` with the fndef pointer, and insert into `rt_caller_map` by return address. |
| `runtime/memory.c:45-54` `fndefs_deserialize` | `rt_fndef_ptr = &rt_fndef_data`; the fndef array is contiguous for `rt_fndef_count` records. |
| `runtime/allocator.c:1258-1269` `runtime_deserialize_init` | Deserializes counts and then fndefs, callers, rtypes, and symdefs in order. |
| `runtime/collector.c:123-148` `find_fn` | Checks `p->caller_cache`, then linearly scans `rt_fndef_ptr[0..rt_fndef_count)` and matches `[base, base+size)`. |
| `runtime/collector.c:465,496,569,579` | Stack debug scan, frame return-address lookup, return-address assertion, and per-frame lookup all call `find_fn`. |
| `runtime/processor.c:128,196` | Signal/preemption RIP (amd64) and PC (riscv64) lookup call `find_fn`. |
| `runtime/nutils/nutils.c:159` | Backtrace frame lookup calls `find_fn`. |
| `runtime/nutils/nutils.c:34-41` | Windows crash handler scans `rt_fndef_count` and matches PC ranges. |
| `runtime/nutils/nutils.c:177-204` | `caller_from_return_address` reads `rt_caller_map` or scans `rt_caller_ptr[0..rt_caller_count)`; `panic_dump` reads `caller->data` as an fndef pointer and its `relpath_offset`. Call sites are `nutils.c:670,676,867,874-875,917-919`. |

Consequences:

- Every executable closure address that can become a PC or return address
  must remain in the fndef array.
- Every caller record for a live frame must remain in the caller array, and
  `caller->data` must be renumbered to the compact fndef index.
- The runtime does not require the fndef array to preserve source order; it
  requires contiguity and valid indices.

### 2.2 Name and hash lookups

Fndef `name_offset`, `relpath_offset`, `line`, and `column` are consumed only
for debug/backtrace output: `runtime/memory.c:37-41`,
`runtime/collector.c:465,496,579`, and
`runtime/nutils/nutils.c:47-54,159-170,188-204`.

There is no runtime map from a closure name or closure hash to a closure
address. `rt_rtype_map` and the symdef/string metadata are type/global
metadata, not closure-name resolution. `fndefs_deserialize` does not build a
name-to-fndef map. The fndef name is emitted with
`strtable_put(c->linkident)` and read through `STRTABLE`.

This matters for soundness: a runtime that could resolve an arbitrary closure
name from user code would make whole-program closure pruning unsound, because
every name would have to be a root. The measured runtime has no such path.
That is an explicit boundary, not a claim about every possible future runtime
extension.

### 2.3 Compiler emission and generated code

- `src/binary/linker.h:163-239` `collect_fndef_list`: walks
  `symbol_fn_list`, skips closures with `text_count == 0`, assigns
  `c->rt_fndef_index`, serializes one `fndef_t`, and emits one ELF relocation
  to `c->linkident` at `offsetof(fndef_t, base)`. This is the Week 4 root:
  one relocation per closure in `.data.fndef`.
- `src/build/build.c:89-145` `elf_custom_links`: serializes
  `.data.rtype`, `.data.fndef`, `.data.caller`, `.data.symdef`, `.ndata`, and
  `.nstrtable`; emits `rt_fndef_count` and `rt_caller_count` globals. The
  caller symbol's `st_size` is set from `ct_rtype_size`, a pre-existing bug;
  the logical caller array is `ct_caller_list->length * sizeof(caller_t)`.
- `utils/custom_links.h:141-205` `fndefs_serialize` / `callers_serialize`:
  copies the compact fndef records and rewrites each caller's owner closure
  pointer to an fndef index.
- `src/linear.c:1086-1107`: a function used as a value loads the closure
  address with `LIR_OP_LEA` on a symbol label and calls runtime `fn_new`.
- `src/linear.c:3386-3457`: interface vtables are global data symbols with
  one function relocation per interface method.
- `src/linear.c:4191-4322`: fn declarations and async closure creation store
  `fn_addr` through `LIR_OP_LEA`/`fn_new`; captures are environment data, not
  closure-name lookups.
- `src/build/build.c:558-570`: global data relocations emit the function
  addresses for vtables and other function values into `.data`.

### 2.4 NaxUI dispatch tables and exported entry points

These are representative NaxUI uses of function values stored in data. They
are not runtime name lookups.

- `core/core.n:3712-3744`: `node_t` callback vectors such as `vec<fn()>`
  clicks/actions, `vec<fn(string)>` inputs, and
  `vec<fn(event_t, ref<propagation_t>)>` event captures/bubbles.
- `core/signal.n:57-90,126-127,484-492`: global invalidation hooks
  (`g_view_invalidation`, `g_signal_invalidation`) are function values
  assigned by `set_view_invalidation` / `set_signal_invalidation` and invoked
  through the stored value.
- `core/core.n:1933-1951`: `g_clock` and related motion hooks are
  function-valued globals assigned by `set_clock` and invoked later.
- The measured program's exported entry point is `main`, pinned by
  `FN_MAIN_NAME` or `FN_MAIN_LINKID` in the root scan. The test runner
  injects a main fndef; the same pin applies.

NaxUI native C callbacks are C function pointers (GTK/X11/Win32/Cocoa/WebView
shims), not Nax fndef values. The measured native archive has no direct
undefined Nax closure symbol. The archive-symbol intersection check is empty:
188 native undefined symbols versus 5,101 defined symbols in the unpruned
control Nax archive, with zero overlap. The comparison uses the control
archive so a pruned native-referenced closure cannot make the check look
empty. This covers `__pkg_*`, `main.main`, and custom `#linkid` exports.
See `raw/WEEK5-native-nax-intersection.txt`, `raw/WEEK5-native-undef.raw.txt`,
and `raw/WEEK5-native-undef.txt`. The `nu_rect`/`nu_stroke`/`nu_text` names
undefined in `platform.o` are C shim functions defined by `shim.o` in the
same native archive, not Nax closures. Native `dlsym`/`dlopen` calls are for
system and native libraries, not Nax closure lookup. The image wakeup hook is
the native C function `nu_image_completed`, not a Nax closure.

Nax `#linkid`-exported closures other than `main` exist in
`tests/macos_protocols/*.n` but are not linked by the measured Linux
programs. The root scan pins `main`; any other linked, C-callable Nax export
would need to be added as a root. That is part of the native/export boundary
below.

## 3. Sound live-root analysis

### 3.1 Roots

The implementation is conservative: a closure is live if any of the
following reaches it.

1. **Entry root.** The `main` fndef, matched by `FN_MAIN_NAME`,
   `FN_MAIN_LINKID`, or the main symbol/linkid.
2. **Global-data function addresses.** Every `asm_global_symbol_t` relocation
   whose name resolves to a closure. This covers interface vtables and any
   function value stored in a global or aggregate data symbol.
3. **Transitive code references.** From every live closure, scan both
   `c->operations` and each post-pass `block->operations` for symbol-label
   operands in the operation's first, second, addend, and output positions.
   Symbol-label references include direct calls, jumps, and address-taken
   function values produced by `LIR_OP_LEA`.
4. **Duplicate symbol names.** `collect_fndef_list` emits an fndef once per
   closure even when several symbols point at the same closure. Callers are
   filtered against the closure's assigned compact `rt_fndef_index`.

Scanning both the operation list and the block lists is intentionally
conservative: the operation list predates CFG pruning, and over-approximating
live closures can only retain more code. It cannot keep an unreachable
closure from being omitted.

### 3.2 Why a pruned closure is unreachable

For this measured program:

- A closure address can enter the runtime only through a compiler-generated
  function value (`LEA`/`fn_new`) or a global-data relocation. Both are
  discovered by roots 2 and 3.
- The runtime resolves an executing address with `find_fn`, which searches
  the fndef array by PC range. It does not resolve a closure from a string or
  hash.
- The runtime obtains callers through the return-address map built from the
  contiguous caller array. A dead closure cannot execute, so it cannot
  produce a live frame or caller record.
- Interface vtables and NaxUI dispatch tables are function values stored in
  data, so their target closures are global-relocation roots.

Therefore a closure with no path from the roots cannot be entered. Omitting
its code, fndef record, gc-bit record, and caller records preserves the
observable behavior of the measured program.

### 3.3 Soundness limits that must be stated

- **Arbitrary closure-name lookup.** If user code or the runtime could look
  up an arbitrary Nax closure by name, every closure would need to be live.
  The measured runtime has no such path. This evidence does not generalize
  to one that adds it.
- **Native/C closure relocations.** The liveness pass does not parse an
  arbitrary native archive's relocations. If native code takes a Nax closure
  address, that closure must be a root (or the native relocation must be
  parsed). The measured native archive has no direct undefined Nax closure
  symbol: the archive intersection check found zero native-undefined symbols
  defined by the Nax archive. This program is therefore safe under that
  boundary. A future native archive with a Nax closure relocation is outside
  this proof.
- **Runtime metadata consumers.** All consumers found in Section 2 require
  contiguous arrays and valid fndef indices. The pruning preserves those
  contracts by compacting both arrays and remapping `caller->data`.

The result is therefore runtime-valid for the measured Linux event-probe,
native-counter, desktop-proxy, and test program, under the native-archive
boundary above.

## 4. Implementation

### 4.1 Toolchain

| Item | Value |
|---|---|
| Nax pin | `weekly.2026.50`, commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce` |
| Canonical source | `/home/chuang/Code/NaxUI/.toolchain/nax-src` (untouched) |
| Temporary copy | `/tmp/nax-src-week5.EsyumY` (symlink `/tmp/nax-src-week5`) |
| Patched compiler | `/tmp/nax-src-week5/build/nax` |
| Compiler SHA-256 | `1cc36835cf5507ce7f461778bbf2c12fd871153e179f65170fd2ce84a1683659` |
| `nax --version` | `nax v0.7.4 - release build 2026-12-16` |
| Base commit | `f652886` |
| Branch | `wzzc-dev/naxui-fndef-liveness` |

The copy and build recipe was the Week 4 recipe, against the Week 5 `/tmp`
copy:

```sh
rsync -a --exclude 'build/' --exclude 'build-runtime/' --exclude '.git/' \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/ /tmp/nax-src-week5.EsyumY/
# The unanchored build/ exclude also skipped src/build; copy it back.
rsync -a /home/chuang/Code/NaxUI/.toolchain/nax-src/src/build/ \
  /tmp/nax-src-week5.EsyumY/src/build/

cmake -B build -S . -DCMAKE_BUILD_TYPE=Release \
  -DNAX_BUILD_NLS=OFF -DNAX_BUILD_NPKG=OFF \
  -DNAX_VERSION_OVERRIDE=v0.7.4 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build --target runtime -- -j8
cmake --build build --target nax -- -j8
```

The compiler target built successfully (`Built target nax`). The later
default `cmake --build build -- -j8` also attempted unrelated test targets
and hit a pre-existing `test_gc_write_barrier` link failure; that did not
affect the `nax` binary used here.

### 4.2 Switch and files

The new switch is set in `src/build/build.c`:

```c
char *fndef_liveness = getenv("NAX_FNDEF_LIVENESS");
ct_fndef_liveness = fndef_liveness && str_equal(fndef_liveness, "1");
```

`ct_fndef_liveness` defaults to `false` in `utils/custom_links.c`. The
prerequisite Week 4 `NAX_ELF_FUNCTION_SECTIONS` switch also defaults off.

Files changed in the `/tmp` copy:

- `src/types.h`: adds `rt_live` and the Week 4 `text_section` field.
- `src/lir.c`: initializes `rt_fndef_index` to `UINT64_MAX` and `rt_live` to
  false.
- `src/build/build.c`: adds the switch, pre-registers global data symbols,
  runs the conservative BFS, skips dead closure assembly, and scans both
  operation forms.
- `src/binary/linker.h`: emits only live fndef records and one relocation per
  live closure; assigns each closure a compact fndef index.
- `utils/custom_links.c/.h`: declares the switch; compacts the caller list and
  remaps each owner to the compact fndef index; keeps the Week 4 metadata
  dedup switch separate.
- `src/binary/arch/amd64.h`: prerequisite Week 4 per-closure section mode.

The cumulative patch is
`docs/evidence/binary-optimization-20261215/patches/nax-fndef-liveness.patch`.
It applies with `patch -p1` to a clean canonical copy and produces a
byte-for-byte match with the build source for all seven files; see
`raw/WEEK5-patch-dry-run.txt`.

### 4.3 Metadata consistency

When `ct_fndef_liveness` is true:

- `collect_fndef_list` skips `!c->rt_live` and assigns compact indices only to
  emitted closures. `ct_fndef_count` is the compact count.
- The fndef relocation loop emits exactly one relocation per live fndef.
- `fndefs_serialize` copies `ct_fndef_count` compact records.
- `callers_serialize` keeps only callers whose owner is live and has a valid
  compact fndef index, rewrites `caller->data` to that index, and updates
  `ct_caller_list->length`.
- `elf_custom_links` emits `rt_caller_count` from the compacted list length.
- `calc_gc_bits_size` and `data_put` for fndef gc bits run only inside the
  per-record loop for live records, so gc-bit allocation follows the compact
  fndef array.

The runtime consumers continue to see contiguous arrays with valid indices;
only the count and index values changed.

### 4.4 Default-output preservation

Every pruning action is guarded by `ct_fndef_liveness`. With the switch unset,
the original global-symbol registration path is executed and no dead closure
is filtered. The Week 4 section mode is separately guarded by
`NAX_ELF_FUNCTION_SECTIONS`.

Fresh default builds are not byte-identical because Nax embeds randomized
build paths and build-date/toolchain variation. Measured controls:

| Control | Unstripped | Stripped |
|---|---:|---:|
| patched compiler, switches unset | 19,908,528 B | 18,900,112 B |
| patched compiler, repeat | 19,908,528 B | 18,900,112 B |
| canonical release compiler | 19,908,472 B | 18,900,112 B |
| Week 4 compiler, fresh | 19,908,528 B | 18,900,112 B |

The report claims mechanism/default-path preservation and these measured
default sizes, not binary identity. The archived Week 4 baseline remains the
authoritative baseline for all size deltas.

## 5. Measurement commands

Archive controls:

```sh
NAX_ROOT=/tmp/nax-src-week5 NAX_ELF_FUNCTION_SECTIONS=1 \
  /tmp/nax-src-week5/build/nax build --archive \
  examples/event_probe/event_probe.n -o /tmp/nax-week5/fnsec-ref/libmain.a

NAX_ROOT=/tmp/nax-src-week5 NAX_ELF_FUNCTION_SECTIONS=1 \
NAX_FNDEF_LIVENESS=1 \
  /tmp/nax-src-week5/build/nax build --archive \
  examples/event_probe/event_probe.n -o /tmp/nax-week5/live-archive/libmain.a
```

The runtime-valid event-probe link used the Week 4 sectioned native shims and
the same `--ldflags` recipe as Week 4 section 3.3, with the Week 5 compiler
and switch:

```sh
NAX_ROOT=/tmp/nax-src-week5 NAX_ELF_FUNCTION_SECTIONS=1 \
NAX_FNDEF_LIVENESS=1 \
  /tmp/nax-src-week5/build/nax build \
  examples/event_probe/event_probe.n \
  -o /tmp/nax-week5/live-gc/event-probe.unstripped \
  --ld "$(command -v ld)" \
  --ldflags "-O1 --gc-sections --print-gc-sections -lc -ldl -lm -lX11 -lxcb \
    /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libX11-xcb.so.1 \
    /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libcairo.so.2 \
    /tmp/nax-week4/native-sectioned/libnaxui_native.a \
    /usr/lib/gcc/x86_64-linux-gnu/13/libgcc.a \
    -dynamic-linker /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/ld-linux-x86-64.so.2"
```

The liveness+dedup variant added `NAX_ELF_METADATA_DEDUP=1` and wrote
`/tmp/nax-week5/live-dedup/event-probe.unstripped`. The final binaries were
stripped with:

```sh
cp /tmp/nax-week5/live-gc/event-probe.unstripped \
   /tmp/nax-week5/live-gc/event-probe.stripped
strip --strip-all /tmp/nax-week5/live-gc/event-probe.stripped
```

Section and dead-set accounting:

```sh
readelf -SW ARCHIVE | sed -E 's/^ *\[ *[0-9]+\] //' |
  awk '$1 ~ /^\.text\./ {n++; b+=strtonum("0x"$5)} END{print n,b}'

# Sorted name<TAB>size files for the control and live archives:
comm -23 fnsec-textdot.tsv live-textdot.tsv > dead-textdot.tsv
awk '{s+=strtonum("0x"$2)} END{print NR, s}' dead-textdot.tsv
```

Final metadata and sections:

```sh
readelf -sW /tmp/nax-week5/live-gc/event-probe.unstripped |
  grep -E ' rt_(fndef|caller|rtype|symdef)_(count|data)$'
objdump -s --start-address=0xd80240 --stop-address=0xd80290 \
  /tmp/nax-week5/live-gc/event-probe.unstripped
readelf -SW /tmp/nax-week5/live-gc/event-probe.unstripped |
  sed -E 's/^ *\[ *[0-9]+\] //' |
  awk '$1 ~ /^\.(text|data|ndata|nstrtable|bss)$/ {print $1,$5}'
```

Smoke commands:

```sh
NAXUI_SMOKE_BIN=/tmp/nax-week5/live-gc/event-probe.unstripped \
  tests/smoke/event_linux_smoke.sh

NAXUI_SMOKE_BIN=/tmp/nax-week5/native-gc/native_counter \
  tests/smoke/native_smoke.sh

# Desktop proxy: Xvfb, 8 second watchdog; see raw/WEEK5-smoke-summary.txt.
```

Tests:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAX_FNDEF_LIVENESS=1 \
  /tmp/nax-src-week5/build/nax test tests/tests.n
```

## 6. Archive results

The control archive has 45 members and 1,781 `.text.*` sections. The live
archive has the same 45 members and 1,207 `.text.*` sections.

| Archive | `.text.*` sections | `.text.*` bytes | `.data.fndef` | `.data.caller` | `.rela.data.fndef` |
|---|---:|---:|---:|---:|---:|
| sectioned control | 1,781 | 12,389,879 | 113,984 B | 415,000 B | 1,781 entries / 1,781 symbols |
| `NAX_FNDEF_LIVENESS=1` | 1,207 | 9,439,103 | 77,248 B | 312,400 B | 1,207 entries / 1,207 symbols |
| dead-only difference | 574 | 2,950,776 | 36,736 B | 102,600 B | 574 |

Liveness counts from the compiler log:

| Program | Live | Dead | Total |
|---|---:|---:|---:|
| event-probe | 1,207 | 1,184 | 2,391 |
| native-counter | 1,256 | 1,148 | 2,404 |
| desktop-proxy | 1,292 | 1,116 | 2,408 |
| `tests.n` | 1,377 | 1,012 | 2,389 |

The dead-only fndef/caller bound is:

- 574 fndef records x 64 B = 36,736 B;
- 2,565 caller records x 40 B = 102,600 B;
- total dead fndef/caller metadata: 139,336 B.

The archive `.data.fndef` and logical `.data.caller` sizes shrink by exactly
those amounts.

The Week 4 controlled no-fndef proof removed 574 sections / 2,950,341 B. It
is a **link-only proof and is not runtime-valid**: it removed
`.rela.data.fndef` but left unrelocated fndef bases in the binary. The Week 5
fresh dead-only set is 574 / 2,950,776 B, 435 B larger from build/content
drift. Week 5 does not reproduce the link-only proof as a shipped binary; it
omits the dead closures before linking.

## 7. Real link results

| Variant (event-probe) | Unstripped | Delta | Stripped | Delta | Stripped gap to 12,058,624 |
|---|---:|---:|---:|---:|---:|
| Week 4 baseline | 19,901,512 | - | 18,893,080 | - | 6,834,456 |
| liveness, sectioned C + `ld -O1 --gc-sections` | 16,565,360 | -3,336,152 | 15,653,128 | -3,239,952 | 3,594,504 |
| liveness + measured string dedup | 14,772,336 | -5,129,176 | 13,860,096 | -5,032,984 | 1,801,472 |
| Week 4 no-fndef proof (link-only, NOT valid) | 16,831,616 | -3,069,896 | 15,919,288 | -2,973,792 | 3,860,664 |

The runtime-valid liveness binary is 1,040 B larger in `.text` than the Week 4
no-fndef proof (9,771,097 vs 9,770,057 B) because of fresh-build/content
drift, but it is runtime-valid and its stripped size is lower because the dead
metadata is also absent.

`ld --print-gc-sections` reported no Nax `.text.*` removals in the liveness
link. The 574 Nax sections were omitted before the link by the compiler; the
linker log's removals are native/runtime C sections only. Do not attribute
those removals to Nax GC.

Final liveness event-probe sections:

| Section | Bytes |
|---|---:|
| `.text` | 9,771,097 |
| `.data` | 656,072 |
| `.ndata` | 3,186,184 |
| `.nstrtable` | 1,914,259 |
| `.bss` | 31,901,392 (NOBITS, not file bytes) |

Liveness + dedup changes `.nstrtable` from 1,914,259 B to 121,233 B; `.text`,
`.data`, `.ndata`, and `.bss` are unchanged in the section table.

Final runtime metadata:

| Symbol / count | Value |
|---|---|
| `rt_fndef_count` | 1,207 (`0x4b7`) |
| `rt_caller_count` | 7,810 (`0x1e82`) |
| `rt_rtype_count` | 2,034 (`0x7f2`) |
| `rt_symdef_count` | 1,226 (`0x4ca`) |
| `rt_fndef_data` | 77,248 B |
| `rt_caller_data` logical | 7,810 x 40 = 312,400 B |
| `rt_caller_data` symbol `st_size` | 162,720 B (pre-existing bug; see below) |
| `rt_rtype_data` | 162,720 B |
| `rt_symdef_data` | 39,232 B |

The final executable has no `.rela.data.fndef` section and no separate named
`.data.fndef`/`.data.caller` section header; the data is merged into `.data`
and the global symbols remain. `readelf -r` reported 331 dynamic relocations.
Execution succeeded, so there was no unresolved relocation or missing symbol.

**Caller-size bug:** `src/build/build.c` sets the caller symbol `st_size` from
`ct_rtype_size` instead of the caller array length. The symbol reports
162,720 B while the logical caller array is 312,400 B. This is pre-existing
and was not introduced by Week 5. Do not use the symbol `st_size` as the
caller count.

## 8. Runtime validation and tests

| Check | Result |
|---|---|
| `event_linux_smoke.sh`, liveness event-probe | PASS: GTK window 2097155, GTK propagation PASS; X11 window 4194305, X11 propagation PASS |
| `event_linux_smoke.sh`, liveness + dedup event-probe | PASS: same GTK/X11 results; artifacts `/tmp/nax-week5/smoke/events-dedup` |
| `native_smoke.sh`, liveness native-counter | PASS: initial 480x620, resized 560x360, expose non-empty framebuffer |
| Desktop proxy under Xvfb | GTK3/GtkGLArea backend opened at `:109`, GL_VERSION 4.5; watchdog stopped it after 8 s (rc=124); stderr empty; no crash observed |
| `nax test tests/tests.n` with liveness | `All 122 tests passed.` |

The desktop proxy is a startup/run check, not a full desktop UX pass. The
liveness+dedup binary was smoke-tested with `event_linux_smoke.sh`; it was
not rerun through the 122-test suite.

No crash, missing symbol, or relocation failure was observed. The only linker
warning was:

```text
/usr/bin/ld: warning: acosw.S.o: missing .note.GNU-stack section implies executable stack
```

This is a pre-existing artifact of the runtime assembly and is not specific to
the liveness change.

## 9. Gap analysis and next lever

The target is 11.5 MiB = 12,058,624 B.

- Liveness-only, stripped: 15,653,128 B; gap 3,594,504 B.
- Liveness + measured dedup, stripped: 13,860,096 B; gap **1,801,472 B**.

fndef/caller pruning alone therefore does **not** close the gap. Even the
measured dead fndef/caller metadata (139,336 B) and dead code (2,950,776 B)
leave the liveness-only binary at 15,653,128 B.

The remaining 1,801,472 B must come from metadata and/or code that this pass
does not own. The largest remaining Nax metadata pool is `.ndata` at
3,186,184 B, plus `rt_rtype_data` at 162,720 B and `rt_symdef_data` at
39,232 B. The two serialized rtype/symdef record arrays are only 201,952 B
combined, so their records alone cannot account for 1,801,472 B; a useful
rtype/symdef liveness pass must also attribute the rtype-owned `.ndata`
arrays (gc bits, hashes, field metadata) and any remaining code/strings.

What rtype/symdef liveness would need:

- conservative roots from live code/data: rtype IDs used in function
  signatures, struct/vec/interface field layouts, vtable rtype slots, global
  variables, and runtime builtins;
- symdefs referenced by live global/string handling;
- transitive type/field metadata reachable from those roots;
- the same compact-index and count discipline used by this fndef/caller pass;
- a default-off switch and independent runtime validation.

That prototype was not implemented in this timebox. No rtype/symdef reduction
or final <=11.5 MiB result is claimed.

## 10. Confidence, blockers, and unmeasured items

**Confidence:** high for the measured Linux x86_64 event-probe fndef/caller
result. The runtime contracts were checked at the point of consumption, the
compiler patch was dry-run against a clean canonical copy, the real link
executed, and all listed smoke/tests passed.

**Blockers / boundaries:**

- The liveness pass does not parse arbitrary native archive relocations. The
  measured native archive has no direct Nax closure undefined symbol (the
  native-undefined vs Nax-defined intersection is empty), so this program is
  covered; a future native archive that takes a closure address must add it
  as a root.
- A runtime arbitrary closure-name lookup would invalidate whole-program
  pruning. The measured runtime has none.
- The pre-existing caller `st_size` bug makes the symbol size misleading but
  did not affect the measured runtime behavior.
- Default-output byte identity across fresh rebuilds was not established.
  Mechanism/default-path preservation and default sizes were measured.

**Unmeasured:**

- macOS and any non-Linux target.
- A full desktop UX pass; only an 8 s Xvfb proxy run was measured.
- The liveness+dedup 122-test suite (only its event smoke was run).
- rtype/symdef liveness or any final target-size claim.
- Behavior under an arbitrary native archive that directly references Nax
  closures.

## 11. Evidence map

Patch:

- `docs/evidence/binary-optimization-20261215/patches/nax-fndef-liveness.patch`

Report and raw evidence:

- `docs/evidence/binary-optimization-20261215/WEEK5-FNDEF.md`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-toolchain.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-consumers.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-archive-counts.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-dead-text-sections.tsv`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-metadata.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-sizes.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-default-output.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-smoke-summary.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-tests-summary.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-live-gc.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-event-smoke.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-event-smoke-dedup.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-native-smoke.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-desktop-proxy.out`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-desktop-proxy.err`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-tests.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-native-undef.raw.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-native-nax-intersection.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-patch-dry-run.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-live-archive.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-native-gc.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-desktop-gc.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-build-nax.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK5-executable-undef.raw.txt`

The Week 4 report remains the source for the baseline and for the
controlled link-only no-fndef proof:

- `docs/evidence/binary-optimization-20261215/WEEK4.md`

## 12. Conclusion

The Week 5 compiler change makes fndef/caller pruning runtime-valid for the
measured Linux event-probe by removing dead closures before emission,
compacting both runtime arrays, and remapping caller indices. It removes
2,950,776 B of dead Nax code and 139,336 B of dead fndef/caller metadata
without changing the runtime consumers' contiguous-array contract.

It does not close the 11.5 MiB target. After the measured string dedup the
stripped event-probe is 13,860,096 B, 1,801,472 B above target. The next
defensible lever is a conservative rtype/symdef and rtype-owned `.ndata`
liveness pass with the same default-off, runtime-validation rules. macOS and
the final target result remain unmeasured.
