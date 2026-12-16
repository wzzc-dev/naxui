# NaxUI Week 6: conservative rtype-owned `.ndata` liveness

Measured on Linux x86_64 on 2026-12-16. The worktree is
`/home/chuang/orca/workspaces/NaxUI/fndef-liveness` on a branch created from
`a6877be` (`docs(evidence): add Week 5 raw build and test logs`), which is the
Week 5 liveness branch based on `f652886`. The compiler source was copied to
`/tmp`; the canonical checkout at
`/home/chuang/Code/NaxUI/.toolchain/nax-src` was never modified.

This is an experiment. Every pruning action is behind a default-off switch.
The Week 6 switch is `NAX_RTYPE_LIVENESS=1`. It is independent of the Week 5
`NAX_FNDEF_LIVENESS=1`, the Week 4 `NAX_ELF_FUNCTION_SECTIONS=1`, and the
Week 4 `NAX_ELF_METADATA_DEDUP=1` switches. The cumulative patch is archived at
`docs/evidence/binary-optimization-20261215/patches/nax-rtype-liveness.patch`.

## 1. Summary

- The implementation is deliberately the smallest sound subset: it isolates
  reflection scratch allocations made by `reflect_type()` in `lir_stack_alloc`
  so they never enter the final `.ndata` or `.nstrtable` image. The final rtype
  records, symdef records, rtype-owned arrays, and fndef/caller arrays are
  unchanged.
- The Week 5 liveness `.ndata` image is 3,186,184 B. The combined
  function-section + fndef-liveness + string-dedup + rtype-switch image is
  154,216 B. Exactly 3,031,968 B (95.16%) is removed. The retained 135,972 B
  of owned metadata is unchanged: rtype GC bits 5,040 B, rtype hash/field
  arrays 71,432 B, fndef GC bits 59,212 B, and the errset table 288 B.
- The removed region is the 3,031,975 B large unowned gap in Week 5
  (offsets 90,177..3,122,152), which trace attribution ties to transient
  `lir_stack_alloc` reflection payloads plus alignment. The measured net
  removal is 7 B smaller than the gross gap because the compact image adds 7 B
  of small alignment padding.
- The real runtime-valid link uses the patched compiler, sectioned C shims,
  and `ld -O1 --gc-sections`: 11,740,496 B unstripped / 10,828,128 B stripped.
  Deltas from the Week 4 baseline (19,901,512 / 18,893,080 B) are
  `-8,161,016` / `-8,064,952` B. The stripped size is **1,230,496 B below the
  11.5 MiB target (12,058,624 B)**. The unstripped artifact remains 318,128 B
  above the target, so no unstripped target claim is made.
- The final rtype/symdef records were **not pruned**: `rt_rtype_count` remains
  2,034 and `rt_symdef_count` remains 1,226. The two record arrays occupy
  162,720 B and 39,232 B. Full record pruning is blocked by arbitrary runtime
  metadata lookup and by the fact that every symdef is a GC root; Section 3
  states the exact boundary.
- `nax test tests/tests.n` passed 122/122 on the fully combined switch set,
  `event_linux_smoke.sh` passed, `native_smoke.sh` passed, and the Xvfb desktop
  proxy started successfully. No crash, missing symbol, or relocation failure
  was observed in the final runs.
- macOS and other non-Linux targets were not measured. The stripped target
  result is Linux x86_64 only.

## 2. Consumer enumeration (written before the pruning design)

The full enumeration is archived at `raw/WEEK6-consumers.txt`. Paths are in the
pinned compiler/runtime copy unless marked NaxUI.

### 2.1 Closure contracts inherited from Week 5

Week 6 does not change the fndef/caller contracts established in Week 5:

- `runtime/memory.c:22-54` deserializes contiguous `rt_fndef_data` and
  `rt_caller_data` arrays and converts each caller's fndef index to an fndef
  pointer.
- `runtime/collector.c:123-148` `find_fn` scans the contiguous fndef array by
  PC range.
- `runtime/collector.c:465,496,569,579`, `runtime/processor.c:128,196`, and
  `runtime/nutils/nutils.c:34-41,159` consume fndef records for frame,
  signal, crash, and backtrace lookup.
- `runtime/nutils/nutils.c:177-204` reads the caller map/array for panic
  dumps.

The final combined binary keeps the Week 5 counts and contracts:
`rt_fndef_count=1,207`, `rt_caller_count=7,810`, and a contiguous caller array
of 7,810 x 40 = 312,400 B. The caller symbol's `st_size` reports 162,720 B
because of the pre-existing `ct_rtype_size` bug documented in Week 5; the
logical caller size is 312,400 B. Week 6 did not touch this field.

### 2.2 Runtime rtype record consumers

| Consumer | Contract |
|---|---|
| `runtime/memory.c:61-91` `rtypes_deserialize` | Iterates `rt_rtype_data[0..rt_rtype_count)`; registers every record hash in `rt_rtype_map`; captures builtin/global special rtypes such as null, string, vec, and uint8. |
| `runtime/rtype.c:45-49` `rt_find_rtype(int64_t hash)` | Arbitrary hash lookup in `rt_rtype_map`; returns a pointer into the record array. There is no name validation or closed-world check. |
| `runtime/allocator.c:1476-1499` `gc_malloc(uint64_t rhash)` | Arbitrary hash lookup used by allocation sites; a missing record is an assertion failure. |
| `runtime/memory.h:197-203` `rt_rtype_stack_size` | Hash lookup used for allocator sizing; asserts if the record is absent. |
| `runtime/rtype.h:109-152` `builtin_rtype_init` | Registers runtime builtin rtypes (`string_element`, `uint64`, `string`, `string_ref`, `errort_trace`, `envs`, `env_value`, `std_arg`, `os_env`, `vec`, `fn`, `pointer_slot`) in the map. |
| `runtime/memory.c:94-118` `register_const_str_pool` | Scans every symdef, calls `rt_find_rtype(s.hash)`, and dereferences `rtype->kind`; missing rtype records break initialization, and missing raw-string symdefs can remove const-string-pool entries. |
| `runtime/memory.c:128-143` `symdefs_deserialize` | Iterates the contiguous symdef array, resolves every `s.hash`, and may rewrite union globals by base address. |
| `runtime/collector.c:960-1019` `scan_global` | Iterates every symdef, resolves its rtype, and treats every GC-scannable global as a root. |
| `runtime/memory.c:120-126` `rt_find_errset` | Scans the errset table by arbitrary C-visible name; called from `runtime/processor.c:656`. The errset table is separate and was retained. |
| `runtime/nutils/tuple.c:7`, `vec.c:48,88,134,224,242,322,352,384,437`, `struct.c:11`, `map.c:30,31,44,45,83,84,85,111,137,148,197,250,251`, `set.c:15,50,66,101,102`, `hash.h:68`, `nutils.c:259,282,361,396,462,496,542,603,830,1007,1018`, `rt_chan.c:13,205,207` | Generic containers, reflection helpers, and runtime builtins resolve element/key/value/field types by hash at runtime. Hashes can come from values, not only static compiler constants. |
| `runtime/allocator.c:1258-1272` `runtime_deserialize_init` | Deserializes fndefs, callers, rtypes, and symdefs in order. |

### 2.3 Compiler emission and generated-code references

- `src/build/build.c:89-160` `elf_custom_links` emits `.data.rtype`,
  `.data.caller`, `.data.fndef`, `.data.symdef`, `.ndata`, and `.nstrtable`,
  and emits `rt_rtype_count`, `rt_symdef_count`, `rt_fndef_count`, and
  `rt_caller_count`. `rt_rtype_data` and `rt_symdef_data` are the array bases
  consumed by the runtime.
- `utils/custom_links.h:130-170` serializes the complete rtype and symdef
  arrays. There is no compaction in the switch-unset path or in the Week 6
  path.
- `src/binary/linker.h:235-271` `collect_symdef_list` emits one symdef per
  non-local global variable and a data-section relocation from `symdef.base`
  to the global symbol. The runtime later uses that base in `scan_global`.
- `src/rtype.h:957-985` `ct_register_rtype` / `ct_rtype_index` maintains
  registration-order indices into `rt_rtype_data`.
- `src/linear.c:3386-3457` `linear_interface_vtable` emits a direct relocation
  to `rt_rtype_data + ct_rtype_index(rtype_hash) * sizeof(rtype_t)` for every
  interface vtable. This is generated-code access to an rtype record, not just
  a runtime hash lookup.
- `src/rtype.h:891-985` `reflect_type` allocates per-rtype gc-bit arrays,
  hashes arrays, and struct-field arrays in `ct_data`. Struct-field entries
  carry `name_offset` values into `.nstrtable`. A final-record liveness pass
  would therefore have to remap hashes/field offsets and compact the arrays,
  not only shrink the record array.
- `src/lir.h:938-982` `lir_stack_alloc` calls `reflect_type` only to read GC
  bits and then discards the reflection result. This is the scratch allocation
  isolated by Week 6.
- `src/build/build.c:558-570` and the global-data relocation path store closure
  addresses for interface vtables and dispatch vectors. Those are closure
  roots handled by `NAX_FNDEF_LIVENESS`, not rtype roots.

### 2.4 NaxUI dispatch tables and entry points

- NaxUI `core/core.n:3712-3744`, `core/signal.n:57-90,126-127,484-492`, and
  `core/core.n:1933-1951` store function values in globals and dispatch
  vectors. They make closures live; they do not look up rtypes or symdefs by
  name.
- The measured program's entry point is `main`; the Week 5 root scan pins it
  by `FN_MAIN_NAME` / `FN_MAIN_LINKID`. Week 6 inherits the live closure set
  and does not re-run closure liveness.
- `#linkid`-exported Nax functions other than `main` exist in test sources but
  are not linked by the measured Linux programs. A linked C-callable Nax export
  would be a root; the measured native archive has no such symbol (below).

### 2.5 Arbitrary runtime reflection entry points exposed to Nax

These are the critical consumers for soundness:

- `std/reflect/reflect.n:96` exports `#linkid rt_find_rtype`.
- `std/reflect/reflect.n:99` exports `#linkid rt_find_data`.
- `std/reflect/reflect.n:102` exports `#linkid rt_find_strtable`.
- `std/reflect/reflect.n:105-141` `typeof_hash(i64 hash)` calls
  `find_rtype(hash)`, then reads `r->hashes_offset` via `find_data` and field
  name offsets via `find_strtable`. The hash is an arbitrary runtime `i64`
  argument.
- `std/reflect/reflect.n:148-149` `typeof<T>()` uses `@reflect_hash(T)` and
  calls the same path.

Consequence: user Nax code can ask the runtime for an arbitrary rtype hash,
read an arbitrary `.ndata` offset, and read an arbitrary `.nstrtable` offset.
This is an explicit unsoundness boundary for final record/array pruning. It is
not merely a hypothetical future extension: the reflection API is linked in
the measured program.

### 2.6 Native/C boundary

The measured native archive is
`/tmp/nax-week4/native-sectioned/libnaxui_native.a`. It has 188 undefined
symbols. The live Nax archive defines 3,849 of them; the unpruned control
archive defines 5,101. The native-undefined versus Nax-defined intersection is
empty in both cases. See `raw/WEEK6-native-boundary.txt`,
`raw/WEEK6-native-undef.txt`, `raw/WEEK6-nax-defined.txt`,
`raw/WEEK6-nax-control-defined.txt`, and the two intersection files.

This boundary is used so a pruned native-referenced symbol cannot make the
intersection look empty. No measured native relocation names a Nax closure,
rtype, or symdef. A future native archive that takes such an address would
have to be added as a root, or its relocations parsed; this report does not
generalize to it.

## 3. Conservative rtype/symdef live-root design

### 3.1 Intended root set for a full pass

A sound final-record pass would start from:

1. **Live closure type uses**: rtype IDs in the signatures, locals, captures,
   and casts of closures that survive `NAX_FNDEF_LIVENESS`. This includes
   parameters, return types, stack values, `fn` captures, and interface
   conversions after CFG/peephole passes.
2. **Live data layouts and vtables**: struct/vec/interface field layouts and
   every interface vtable rtype slot reachable from a live closure or global
   data relocation.
3. **Live globals and runtime builtins**: symdefs for globals that live code
   or data can address, plus the runtime builtin rtypes registered by
   `builtin_rtype_init`.
4. **String/global handling**: symdefs of raw-string globals consumed by
   `register_const_str_pool`, and global roots scanned by `scan_global`.
5. **Transitive metadata**: hashes/field arrays and string offsets of every
   live rtype, and any rtype referenced by a live symdef.
6. **Native/C relocations**: any native reference to a Nax rtype, symdef, or
   closure. The measured archive has none, but the pass would need a
   closed-world native proof or relocation parsing to be general.

The pass would then assign compact indices, compact the record arrays, rewrite
`caller->data`-style indices and `hashes_offset` / field-name offsets, and
update the runtime counts. Week 5 already has the corresponding count/index
discipline for fndefs and callers.

### 3.2 Arbitrary runtime lookup makes full pruning unsound

The measured runtime can resolve arbitrary rtypes and arbitrary data/string
offsets:

- `rt_find_rtype(hash)` and `gc_malloc(hash)` accept any runtime hash.
- `typeof_hash(i64 hash)` is exported Nax API and forwards an arbitrary hash.
- `find_data(offset)` and `find_strtable(offset)` are exported Nax API and
  forward arbitrary offsets into the retained arrays.
- `symdefs_deserialize` and `register_const_str_pool` traverse every symdef;
  `scan_global` uses every symdef as a GC root.
- `rt_find_errset(name)` resolves an errset by arbitrary C-visible name; that
  table was retained.

Therefore a whole-program pass that drops final rtype or `.ndata` bytes is
**unsound** unless it can prove that no runtime path can request the dropped
hash/offset. With the reflection APIs linked and callable from user code, the
sound conservative root set is effectively all final rtype records and all
final arrays. Keeping all records is exactly what this slice does.

For symdefs, there is no runtime name-to-symdef lookup, but every symdef is a
GC root and `symdefs_deserialize` / `register_const_str_pool` traverse every
record. A final symdef pass would need a separate live-global analysis plus a
closed-world native/C proof. That was not implemented in this timebox.

### 3.3 What this slice can safely remove

The one measured range that is safe to remove without changing any consumer
contract is the transient reflection scratch region:

- `lir_stack_alloc` swaps `ct_data` to a scratch image before calling
  `reflect_type`, reads only the requested GC bits, frees the scratch image,
  and restores the final `ct_data`. The scratch rtype is never registered in
  `ct_rtype_table` and no final record points into it.
- During transient reflection, `strtable_put` returns 0, so scratch field names
  do not append dead strings to the final `.nstrtable` image.
- The final rtype records, symdef records, fndef/caller arrays, hashes/field
  offsets, counts, and GC-bit allocations are unchanged. No compact index
  remapping is needed because no final record is removed.

This preserves the runtime contracts in Section 2 and is runtime-valid for the
measured program.

## 4. Exact `.ndata` byte attribution

### 4.1 Parser and maps

The parser is archived at `raw/WEEK6-ndata-map.py`. It reconstructs every
`data_put()` range from the final rtype/fndef records and the errset offset,
sorts the ranges, and reports overlaps and gaps. It was run on:

- Week 5 liveness binary: `/tmp/nax-week5/live-gc/event-probe.unstripped`
- Week 6 combined binary: `/tmp/nax-week6-rtype/combo-gc/event-probe.unstripped`

Exact outputs are archived as `raw/WEEK6-ndata-week5.*` and
`raw/WEEK6-ndata-combo.*`. The parser found 3,836 owned ranges,
`OVERLAP_RANGES=0`, and no large gap in the combined image. The exact
per-rtype rows are in `*.rtypes.tsv`; exact per-range rows are in
`*.ranges.tsv`.

### 4.2 Byte-budget table

| Category | Week 5 B | Week 6 B | Delta B | Status |
|---|---:|---:|---:|---|
| rtype GC bits | 5,040 | 5,040 | 0 | retained |
| rtype hashes / struct-field arrays | 71,432 | 71,432 | 0 | retained |
| fndef GC bits | 59,212 | 59,212 | 0 | retained |
| errset table | 288 | 288 | 0 | retained |
| owned subtotal | 135,972 | 135,972 | 0 | retained |
| large transient reflection scratch + alignment | 3,031,975 | 0 | -3,031,975 | dead-attributable, removed |
| small alignment / padding | 18,237 | 18,244 | +7 | structural, not independently dead |
| **total `.ndata`** | **3,186,184** | **154,216** | **-3,031,968** | measured |

The Week 5 large gap is exactly `start=90,177`, `end=3,122,152`,
`size=3,031,975`. Final rtype metadata ends at 90,176; final fndef GC bits begin
at 3,122,152. In the combined image, the compact fndef GC bits begin at 90,192
and the final `.ndata` ends at 154,216, exactly where `.nstrtable` begins.

The retained metadata categories are not dead-attributable without changing
the runtime contracts:

- rtype GC bits and hashes/field arrays are addressed by the retained rtype
  records and by `find_data` offsets.
- fndef GC bits are addressed by the retained fndef records.
- errset names are resolved at runtime by arbitrary C-visible name.
- `.data.rtype` (162,720 B) and `.data.symdef` (39,232 B) are outside `.ndata`
  and remain in place.

### 4.3 Trace attribution of the large gap

A temporary instrumented compiler (not archived) logged 19,430 allocation
records totaling 3,112,936 B. The owner summary is archived at
`raw/WEEK6-trace-owners-summary.tsv`:

| Owner | Records | Bytes |
|---|---:|---:|
| `lir_stack_alloc` | 15,418 | 2,976,964 |
| `reduction_type_visited` | 2,803 | 76,471 |
| `collect_fndef_list` | 1,207 | 59,212 |
| `errsets_put` | 1 | 288 |
| `reflect_type` | 1 | 1 |
| **total** | **19,430** | **3,112,936** |

The final 135,972 B of metadata is exactly
`reduction_type_visited` + `reflect_type` (76,472) + `collect_fndef_list`
(59,212) + `errsets_put` (288). The remaining 2,976,964 B of
`lir_stack_alloc` payload plus 55,011 B of allocation alignment is the
3,031,975 B Week 5 large gap. That is the range the switch removes.

### 4.4 Per-rtype ownership by kind

Exact per-record ownership is in `raw/WEEK6-ndata-combo.rtypes.tsv`. The
by-kind summary (also archived as `raw/WEEK6-ndata-combo.ownership-by-kind.tsv`)
is:

| Kind | Records | GC ranges | GC B | Hash/field ranges | Hash/field B | Owned B |
|---|---:|---:|---:|---:|---:|---:|
| any | 1 | 1 | 1 | 0 | 0 | 1 |
| anyptr | 6 | 6 | 6 | 0 | 0 | 6 |
| arr | 11 | 11 | 663 | 11 | 88 | 751 |
| bool | 1 | 1 | 1 | 0 | 0 | 1 |
| enum | 29 | 29 | 29 | 0 | 0 | 29 |
| f32 | 1 | 1 | 1 | 0 | 0 | 1 |
| f64 | 1 | 1 | 1 | 0 | 0 | 1 |
| fn | 1,194 | 1,194 | 1,194 | 0 | 0 | 1,194 |
| i16 | 1 | 1 | 1 | 0 | 0 | 1 |
| i32 | 2 | 2 | 2 | 0 | 0 | 2 |
| i64 | 5 | 5 | 5 | 0 | 0 | 5 |
| i8 | 1 | 1 | 1 | 0 | 0 | 1 |
| interface | 9 | 9 | 9 | 0 | 0 | 9 |
| map | 8 | 8 | 8 | 8 | 128 | 136 |
| null | 1 | 1 | 1 | 0 | 0 | 1 |
| ptr | 154 | 154 | 154 | 154 | 1,232 | 1,386 |
| raw_string | 1 | 1 | 1 | 0 | 0 | 1 |
| ref | 52 | 52 | 52 | 52 | 416 | 468 |
| set | 1 | 1 | 1 | 1 | 8 | 9 |
| string | 1 | 1 | 1 | 0 | 0 | 1 |
| struct | 391 | 391 | 2,616 | 389 | 67,296 | 69,912 |
| tagged_union | 32 | 32 | 46 | 32 | 848 | 894 |
| tuple | 3 | 3 | 4 | 3 | 48 | 52 |
| u16 | 1 | 1 | 1 | 0 | 0 | 1 |
| u32 | 3 | 3 | 3 | 0 | 0 | 3 |
| u64 | 1 | 1 | 1 | 0 | 0 | 1 |
| u8 | 1 | 1 | 1 | 0 | 0 | 1 |
| union | 50 | 50 | 165 | 50 | 800 | 965 |
| vec | 71 | 71 | 71 | 71 | 568 | 639 |
| void | 1 | 0 | 0 | 0 | 0 | 0 |
| **total** | **2,034** | **2,033** | **5,040** | **771** | **71,432** | **76,472** |

The rtype-only owned total is 76,472 B; adding fndef GC bits 59,212 B and the
errset table 288 B gives the 135,972 B owned subtotal. `void` is the one record
with no GC range. The 176 fndefs with zero stack GC bits are why the fndef
GC-bit range count is 1,031 rather than 1,207.

## 5. Implementation

### 5.1 Toolchain

| Item | Value |
|---|---|
| Nax pin | `weekly.2026.50`, commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce` |
| Canonical source | `/home/chuang/Code/NaxUI/.toolchain/nax-src` (untouched) |
| Temporary source | `/tmp/nax-src-week6.WU97r4` |
| Patched compiler | `/tmp/nax-src-week6.WU97r4/build/nax` |
| Compiler SHA-256 | `e94374f0eb3c6bb55d04b96800ee07765c71c26e921a0941683563cb443f999f` |
| `nax --version` | `nax v0.7.4 - release build 2026-12-16` |
| Base commit | `a6877be` |
| Branch | `wzzc-dev/naxui-rtype-liveness` |

The `/tmp` copy was made with the same rsync recipe used in Week 5, followed by
the CMake release build for the `nax` target. The full umbrella build also
attempted unrelated test targets and hit the pre-existing
`test_gc_write_barrier` fortify-link failure (`__fprintf_chk`); the compiler
target used here built successfully. Details are in `raw/WEEK6-toolchain.txt`
and `raw/WEEK6-build-nax.log`.

### 5.2 Switches and files

`src/build/build.c` reads:

```c
char *rtype_liveness = getenv("NAX_RTYPE_LIVENESS");
ct_rtype_liveness = rtype_liveness && str_equal(rtype_liveness, "1");
```

`ct_rtype_liveness` and `ct_rtype_transient_build` default to `false` in
`utils/custom_links.c`. `NAX_FNDEF_LIVENESS`,
`NAX_ELF_FUNCTION_SECTIONS`, and `NAX_ELF_METADATA_DEDUP` remain independent
default-off switches.

The eight files changed by the cumulative patch are:

- `src/binary/arch/amd64.h`
- `src/binary/linker.h`
- `src/build/build.c`
- `src/lir.c`
- `src/lir.h`
- `src/types.h`
- `utils/custom_links.c`
- `utils/custom_links.h`

The patch is
`docs/evidence/binary-optimization-20261215/patches/nax-rtype-liveness.patch`
(648 lines, SHA-256
`356e5e51d0707d81620873a84d5be2e860a39d40bb0d3f524230a6a39e987fed`).
It applies with `git apply --check` and `git apply` to a clean canonical copy
and matches the experimental source byte-for-byte after applying, excluding
`build/`, `build-runtime/`, `.git/`, and the rebuilt `libruntime.a`. See
`raw/WEEK6-patch-dry-run.txt`.

### 5.3 Scratch isolation

When `NAX_RTYPE_LIVENESS=1`, `lir_stack_alloc`:

1. saves the final `ct_data` pointer/length/capacity;
2. installs an empty scratch `ct_data` and sets `ct_rtype_transient_build`;
3. calls `reflect_type(t)` into that scratch image;
4. reads only the GC bits needed for `c->stack_gc_bits`;
5. frees the scratch image and restores the final `ct_data`.

During step 3, `strtable_put` returns 0, so transient struct-field names are not
appended to the final string table. The GC-bit loop executes after either the
transient or normal branch, so the final and default paths still allocate and
use their original GC bits.

### 5.4 Counts and consistency

Week 6 intentionally does **not** change:

- `rt_rtype_count=2,034` or `rt_rtype_data=162,720 B`;
- `rt_symdef_count=1,226` or `rt_symdef_data=39,232 B`;
- `rt_fndef_count=1,207`, `rt_caller_count=7,810`, or the compact fndef/caller
  arrays from Week 5;
- any final `hashes_offset`, field-name offset, or GC-bit allocation.

Only the transient `.ndata`/`.nstrtable` scratch writes are eliminated. There
is therefore no record-index remapping to perform and no new contract for
`callers_deserialize`, `find_fn`, `rtypes_deserialize`, `symdefs_deserialize`,
or `scan_global`.

### 5.5 Default-output preservation

With all switches unset, the patched compiler reproduces the original
switch-unset emission path. The measured default build is 19,908,664 B
unstripped / 18,900,112 B stripped, with `.text` 12,742,300 B, `.data`
795,432 B, `.ndata` 3,207,112 B, and `.nstrtable` 2,023,101 B. The stripped
size matches the Week 5 default control (18,900,112 B); the unstripped size
differs by +136 B because Nax embeds build paths/date/toolchain variation. The
claim is mechanism/default-path preservation and measured default sizes, not
byte identity.

## 6. Measurement results

### 6.1 Archive

The combined archive has 45 members and 1,207 Nax `.text.*` sections totaling
9,439,103 B. Week 4's sectioned control had 1,781 sections / 12,389,879 B. The
Week 4 no-fndef link-only ceiling removed 574 sections / 2,950,341 B; it is
**link-only and not runtime-valid** and was not used as a shipped binary here.
Week 5/6 omit the dead closures before linking.

| Archive | Nax `.text.*` sections | Nax `.text.*` B | `.data.rtype` | `.data.caller` | `.data.fndef` | `.data.symdef` | `.rela.data.fndef` |
|---|---:|---:|---:|---:|---:|---:|---:|
| Week 4 sectioned control | 1,781 | 12,389,879 | - | - | - | - | 1,781 entries |
| Week 5/6 liveness + Week 6 switches + dedup | 1,207 | 9,439,103 | 162,720 B | 312,400 B | 77,248 B | 39,232 B | 1,207 entries / 28,968 B |

The combined archive's `.rela.data.symdef` is 1,226 entries / 29,424 B. Week 6
does not remove any additional Nax code sections; the 1,207 live sections and
the 574-section ceiling were already realized by the Week 5 closure pass.

### 6.2 Real runtime-valid link

The link used the Week 4 sectioned C shim archive,
`ld -O1 --gc-sections`, and the four switches. The exact recipe is in
`raw/WEEK6-reproduction.txt`.

| Variant (event-probe) | Unstripped | Delta vs baseline | Stripped | Delta vs baseline | Stripped gap/headroom to 12,058,624 |
|---|---:|---:|---:|---:|---:|
| Week 4 baseline | 19,901,512 | - | 18,893,080 | - | +6,834,456 |
| Week 5 liveness | 16,565,360 | -3,336,152 | 15,653,128 | -3,239,952 | +3,594,504 |
| Week 5 liveness + dedup | 14,772,336 | -5,129,176 | 13,860,096 | -5,032,984 | +1,801,472 |
| Week 6 combo, no dedup control | 12,024,208 | -7,877,304 | 11,111,840 | -7,781,240 | -946,784 |
| **Week 6 combo, fndef + rtype + dedup** | **11,740,496** | **-8,161,016** | **10,828,128** | **-8,064,952** | **-1,230,496 (met)** |

The combined stripped delta versus Week 5 liveness + dedup is exactly
`-3,031,968 B`, matching the `.ndata` reduction. The unstripped delta is
`-3,031,840 B`; the 128 B difference is metadata/section-layout drift
(`.symtab` +72 B, `.strtab` +61 B, and a 5 B residual). The final stripped
binary is **10,828,128 B**, which is below
11.5 MiB (12,058,624 B) by **1,230,496 B**. The unstripped binary is
**11,740,496 B**, which is 318,128 B **above** 11.5 MiB; no unstripped target
claim is made.

The linker log reports 150 removed `.text.*` sections from the native/C shim
library (`nax_*`, `nu_*`, `stb*`, etc.). It reports no Nax closure section
removals: the Nax dead closures were already omitted before the link by
`NAX_FNDEF_LIVENESS`.

### 6.3 Final sections and metadata

| Section / symbol | Bytes or count |
|---|---:|
| `.text` | 9,771,097 B |
| `.data` | 656,072 B |
| `.ndata` | 154,216 B |
| `.nstrtable` | 121,233 B |
| `.bss` | 31,901,392 B (NOBITS, not file bytes) |
| `rt_rtype_count` | 2,034 |
| `rt_rtype_data` | 162,720 B |
| `rt_symdef_count` | 1,226 |
| `rt_symdef_data` | 39,232 B |
| `rt_fndef_count` | 1,207 |
| `rt_fndef_data` | 77,248 B |
| `rt_caller_count` | 7,810 |
| `rt_caller_data` logical | 312,400 B (7,810 x 40) |
| `rt_caller_data` symbol `st_size` | 162,720 B (pre-existing bug) |

The `.data` section contains 162,720 B rtype + 39,232 B symdef + 77,248 B
fndef + 312,400 B caller = 591,600 B of metadata and 64,472 B of other globals.
The logical caller array is 312,400 B; do not use the caller symbol `st_size`
as a count. The pre-existing bug is in `src/build/build.c`, which sets the
caller symbol size from `ct_rtype_size`; Week 6 did not introduce or fix it.

The final `.ndata` image has 3,836 owned ranges, 135,972 owned bytes, 2,975
small gaps totaling 18,244 B, no large gap, and no overlap. `.ndata` ends
exactly at the `.nstrtable` start. The exact maps are the archived
`raw/WEEK6-ndata-combo.*` files.

### 6.4 No-dedup control and string effect

The no-dedup control keeps `NAX_ELF_FUNCTION_SECTIONS`,
`NAX_FNDEF_LIVENESS`, and `NAX_RTYPE_LIVENESS`, but leaves
`NAX_ELF_METADATA_DEDUP` unset. It is 12,024,208 B unstripped / 11,111,840 B
stripped, with `.ndata` 154,216 B and `.nstrtable` 404,945 B.

Compared with the Week 5 liveness-only binary (`.nstrtable` 1,914,259 B), the
`NAX_RTYPE_LIVENESS` scratch isolation alone removes 1,509,314 B of transient string data
when dedup is off. With dedup on, the final `.nstrtable` is 121,233 B for both
Week 5 and Week 6, so this string effect is not incremental in the final
combined number. The stripped no-dedup control still meets 11.5 MiB by
946,784 B; the final combined version meets it by 1,230,496 B.

### 6.5 Link-only ceiling

The Week 4 no-fndef proof removed 574 sections / 2,950,341 B by stripping
`.rela.data.fndef` at link time. It left unrelocated fndef bases and is
explicitly **not runtime-valid**. Week 6 does not use or revive that proof; it
uses the same compiler-generated live closure set as Week 5 and the real link
above. The 574 / 2,950,341 B figure is retained only as the historical ceiling
for comparison.

## 7. Runtime validation and tests

| Check | Result |
|---|---|
| `event_linux_smoke.sh`, combined event-probe | PASS: GTK window 2097155, GTK propagation PASS; X11 window 4194305, X11 propagation PASS; rc 0 |
| `native_smoke.sh`, combined native-counter | PASS: initial 480x620, resized 560x360, expose non-empty framebuffer; rc 0 |
| Desktop proxy under Xvfb | Started GTK3/GtkGLArea backend at `:134`, color-emoji monochrome; 8 s Xvfb watchdog stopped it with rc 124; stderr empty |
| `nax test tests/tests.n` with all four switches | **All 122 tests passed (122/122)**; rc 0 |

The 122-test command used the canonical runtime root and the patched compiler;
the suite was run on the fully combined switch set, not just event smoke. The
log is `raw/WEEK6-tests.log`. A preliminary attempt with `NAX_ROOT` pointing at
the `/tmp` rebuilt runtime produced an unrelated fortify-link mismatch
(`undefined __fprintf_chk`); rerunning with the canonical runtime root passed
122/122. This was a build-runtime/link mismatch, not a pruning failure.

No crash, missing symbol, or relocation failure was observed in the final
runs. The only linker warning was the pre-existing
`acosw.S.o: missing .note.GNU-stack section implies executable stack` warning.

## 8. Gap analysis and next lever

The target is 11.5 MiB = 12,058,624 B.

- Combined stripped: 10,828,128 B; **target met with 1,230,496 B headroom**.
- Combined unstripped: 11,740,496 B; 318,128 B above the target.
- Week 5 liveness + dedup stripped gap was 1,801,472 B; this slice removes
  3,031,968 B and therefore closes the stripped gap with headroom.

The stripped target does not require rtype/symdef record pruning. The remaining
file composition is:

| Part | Bytes |
|---|---:|
| `.text` | 9,771,097 |
| `.data` | 656,072 |
| `.ndata` (all retained) | 154,216 |
| `.nstrtable` | 121,233 |
| other file-backed sections + ELF headers | 1,037,878 unstripped / 125,510 stripped |

Of the `.data` total, 591,600 B is retained metadata (rtype 162,720, symdef
39,232, fndef 77,248, caller 312,400) and 64,472 B is other global data. The
unstripped excess over target is dominated by debug/symbol tables (about
0.9 MB). The stripped binary has no remaining gap to close.

A Markdown package split (~0.25 MB upper bound) is **not needed** to meet the
stripped target and was not measured. It is not claimed as a measured result.
For the unstripped artifact, a 0.25 MB upper bound would not be assumed to
close a 318,128 B gap, so no such claim is made.

If further reduction is pursued later, final rtype/symdef liveness would still
need:

- the root set in Section 3.1, including live closure signatures/locals/
  captures/casts, vtable rtype slots, live globals, builtins, and transitive
  field/hash metadata;
- compact record indices and counts, plus remapping of `hashes_offset`,
  field-name offsets, gc-bit allocations, and symdef base relocations;
- a closed-world resolution of the arbitrary `rt_find_rtype` /
  `find_data` / `find_strtable` / `gc_malloc` paths, or a runtime contract
  change that is outside this experiment.

The measured final records are 201,952 B combined (162,720 B rtype + 39,232 B
symdef), so record pruning alone would not be a large lever. The retained
`.ndata` is 154,216 B (rtype-owned 76,472 B, fndef GC 59,212 B, errset 288 B,
and 18,244 B of padding) and the retained string table is 121,233 B.
Given the stripped target is already met, no unsound record pruning was
shipped.

## 9. Confidence, blockers, and unmeasured items

**Confidence:** high for the measured Linux x86_64 event-probe result. The exact
`.ndata` map is derived from the final ELF and the compiler's records; the
scratch-region removal is measured both by the byte map and by the trace; the
real link executed; and all listed smoke/tests passed. Confidence is lower for
generalizing beyond the measured program because final record pruning was not
implemented and the native boundary is a closed-world assumption.

**Blockers / boundaries:**

- Final rtype records cannot be pruned soundly while `rt_find_rtype`,
  `gc_malloc`, `find_data`, `find_strtable`, and `typeof_hash` can resolve
  arbitrary hashes/offsets from user code.
- Final symdefs cannot be pruned without a live-global analysis and a
  closed-world native/C proof; every symdef is a GC root today.
- The measured native archive has no Nax closure/rtype/symdef undefined
  symbol, but a future native archive with such a relocation is outside this
  proof.
- The caller `st_size` bug is pre-existing and was not fixed.
- Default-output byte identity across fresh rebuilds was not established;
  mechanism/default-path preservation and default sizes were measured.

**Unmeasured:**

- macOS and all non-Linux targets.
- A full desktop UX pass; only an 8 s Xvfb startup/run check was measured.
- Any final rtype/symdef record pruning or compact-index remapping.
- A Markdown package split or any further package-level reduction.
- Behavior under an arbitrary native archive that directly references Nax
  metadata.
- The no-dedup combined artifact was linked and measured for size but was not
  run through the full 122-test suite or smoke tests; the final combined
  dedup artifact was validated.

## 10. Evidence map

Patch:

- `docs/evidence/binary-optimization-20261215/patches/nax-rtype-liveness.patch`

Report and raw evidence:

- `docs/evidence/binary-optimization-20261215/WEEK6-RTYPE.md`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-toolchain.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-consumers.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-ndata-map.py`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-ndata-summary.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-ndata-week5.*`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-ndata-combo.*`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-trace-owners-summary.tsv`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-trace-nax.nm.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-archive-counts.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-final-sections.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-metadata.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-metadata-nodedup.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-sizes.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-default-output.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-smoke-summary.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-tests-summary.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-tests.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-boundary.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-undef.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-nax-defined.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-nax-control-defined.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-nax-intersection.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-control-intersection.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-nax-intersection.meta.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-control-intersection.meta.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-patch-dry-run.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-reproduction.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-build-nax.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-build-nax-target.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-archive-build.err.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-archive-build.out.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-link-build.err.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-link-build.out.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-link-nodedup.err.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-link-nodedup.out.txt`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-event-smoke.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-build.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-native-smoke.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-desktop-build.log`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-desktop-proxy.out`
- `docs/evidence/binary-optimization-20261215/raw/WEEK6-desktop-proxy.err`
