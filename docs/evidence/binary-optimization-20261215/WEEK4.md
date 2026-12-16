# NaxUI Week 4: Nax per-closure sections and metadata-size spike

Measured on Linux x86_64 on 2026-12-16. The worktree is
`/home/chuang/orca/workspaces/NaxUI/binary-spike` on
`wzzc-dev/naxui-binary-spike`, based on `5d94cd2`
(`docs(evidence): attribute Linux binary size and measure C-shim GC`, the
Week 1 evidence commit). The compiler source was copied to `/tmp`; the
canonical checkout at `/home/chuang/Code/NaxUI/.toolchain/nax-src` was never
modified.

This spike is an experiment. The default compiler output is preserved. The
per-closure section mode and the metadata-string mode are both opt-in
environment switches, and no compiler change is proposed for merge here.
The patch is archived under
`docs/evidence/binary-optimization-20261215/patches/`.

## 1. Summary

- Per-closure ELF sections work: `NAX_ELF_FUNCTION_SECTIONS=1` changes the
  archive from 45 module `.text` sections to 1,781 `.text.<linkident>`
  sections, with correct symbols and cross-section PC32 relocations.
- The real, runtime-valid link still cannot remove Nax code. Every closure
  is rooted by one of the 1,781 relocations in `.data.fndef`; the linker keeps
  every Nax `.text.*` section even with `ld -O1 --gc-sections`.
- A controlled link-only proof that removes only `.rela.data.fndef` lets the
  linker remove 574 of 1,781 Nax sections, or 2,950,341 bytes. The proof is
  not runtime-valid because the remaining fndef bases are unrelocated. It
  isolates the section-GC upper bound; it is not a shippable result.
- The real sectioned+GC binary is 19,890,576 B unstripped / 18,888,952 B
  stripped, only 10,936 B / 4,128 B below the rebuilt baseline. GC removed
  120 sections, all native C/runtime; zero Nax sections were removed.
- `rt_strtable_data` is 2,020,199 B but contains only 4,354 distinct strings.
  `strtable_put()` looks up `ct_startable_map` but never inserts into it, so
  every call appends a duplicate: 140,899 duplicate instances / 1,873,553
  duplicate bytes. An opt-in dedup mode shrinks the table to 146,646 B and
  the stripped event-probe from 18,888,952 B to 17,015,400 B.
- Function-level liveness from the controlled proof accounts for 183,651 B
  of provably dead metadata after dedup (574 fndef records, 2,565 caller
  records, fndef gc bits, and dead-only strings). The remaining `rt_data`
  (mostly rtype gc bits/hashes/field arrays) is not safely attributable
  without a compiler-owner whole-program type/global liveness pass.
- The observed runtime-valid Linux reduction is 1.88 MB stripped (9.9%).
  Even arithmetic projection of the full section-GC proof, string dedup, and
  measured dead metadata leaves approximately 13.86 MB stripped, about
  1.80 MB above the 11.5 MiB (12,058,624 B) target on this Linux event-probe.
  A macOS result was not measured; no target claim is made.
- Optional package split: Markdown is the only safe incremental candidate
  (W1 measured spans 253,765 B, not re-measured post-split). SVG, rich, and
  editor remain coupled to `node_t`; they are no-go without an opaque payload
  or side-table refactor.

## 2. Toolchain and baseline

### 2.1 Pinned compiler copy

| Item | Value |
|---|---|
| Nax pin | `weekly.2026.50`, commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce` |
| Canonical source | `/home/chuang/Code/NaxUI/.toolchain/nax-src` |
| Temporary copy | `/tmp/nax-src-week4.4cm3a0` |
| Patched compiler | `/tmp/nax-src-week4.4cm3a0/build/nax` |
| `nax --version` | `nax v0.7.4 - release build 2026-12-16` |
| Patched compiler SHA-256 | `2f368d87e2927252801dcd51d6a9850dc49c64aeb77dce57cfcaf57c85174322` |
| Canonical release version | `nax v0.7.4 - release build 2026-12-14` |
| Canonical release SHA-256 | `6f7ec2c4410e6e1a756ff941fb9e1dde39c0260ad7bd2dc16787e7653b4dc433` |

The rebuild uses the same pin and version but is not byte-identical to the
release compiler because it was built on 2026-12-16 and embeds a different
build date. It was used only for this experiment.

Copy and build:

```sh
rsync -a --exclude 'build/' --exclude 'build-runtime/' --exclude '.git/' \
  /home/chuang/Code/NaxUI/.toolchain/nax-src/ /tmp/nax-src-week4.4cm3a0/
# The unanchored build/ exclude also skipped src/build; copy it back.
rsync -a /home/chuang/Code/NaxUI/.toolchain/nax-src/src/build/ \
  /tmp/nax-src-week4.4cm3a0/src/build/

cmake -B build -S . -DCMAKE_BUILD_TYPE=Release \
  -DNAX_BUILD_NLS=OFF -DNAX_BUILD_NPKG=OFF \
  -DNAX_VERSION_OVERRIDE=v0.7.4 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build --target runtime -- -j8
cmake --build build --target nax -- -j8
```

### 2.2 Baseline reproduction

The baseline link used the same runtime built from the pinned source and the
normal, already-sectioned native archive used by Week 1:

```sh
NAX_ROOT=/tmp/nax-src-week4.4cm3a0 \
/tmp/nax-src-week4.4cm3a0/build/nax build \
  examples/event_probe/event_probe.n -o /tmp/nax-week4/base/event-probe \
  --ld "$(command -v ld)" \
  --ldflags "-lc -ldl -lm -lX11 -lxcb \
    /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libX11-xcb.so.1 \
    /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libcairo.so.2 \
    /tmp/naxui-binary-attribution-exp.dPWdFW/native/lib-normal/libnaxui_native.a \
    /usr/lib/gcc/x86_64-linux-gnu/13/libgcc.a \
    -dynamic-linker /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/ld-linux-x86-64.so.2"
```

Result:

| Artifact | Size | SHA-256 |
|---|---:|---|
| baseline event-probe, unstripped | 19,901,512 B | `994e0f2c43460fb10b561a89eefa5b11f4d62490ec5770e4da5058a428cc3be5` |
| baseline event-probe, `strip --strip-all` | 18,893,080 B | `59022627439c2badf92e8044d5be26184bc5fe19bd3bce366b8e8c522b9d58ff` |

This is 12,944 B below the Week 1 artifact (19,914,456 B) because it is a
fresh runtime/compiler rebuild; the W1 attribution and this repro remain the
same order and section layout. All deltas below use this rebuilt baseline,
not the W1 byte count.

The baseline archive, `/tmp/nax-week4/base/libmain.a`, is 20,548,480 B with
45 members, 45 `.text` sections (19 empty), zero `.text.*` sections, and
12,388,447 B of code. The archive's custom-links metadata has
`.nstrtable = 2,020,199 B`.

### 2.3 Default-output preservation

After the final patch, a default-environment rebuild produced
`/tmp/nax-week4/default-check-final/event-probe` at exactly 19,901,512 B.
The complete binary SHA-256 differs because Nax embeds randomized build paths
such as `/tmp/nax-build.xLNUhC/...`, but the emitted metadata and code are
byte-identical at section granularity:

| Section | Baseline SHA-256 | Patched default SHA-256 |
|---|---|---|
| `.text` | `87e96ba4e754858a5cbf50c86e8be536d742f35b847d3b8fac0729b1686cde69` | same |
| `.data` | `e03bb66b2a600a6fa2a00a3c8f1fc8c3add2f6ec6565597e04002a5a95349653` | same |
| `.ndata` | `05d78f7b834e2ad343d8fd2993fabc1b30080724df0d9262928cd6be3158ccda` | same |
| `.nstrtable` | `c68035b61ed3809f5ed91425fd6db38efa8580bb609fc7aa478091c5a56d5fb7` | same |

The patched default binary has one `.text` and zero `.text.*` sections. The
default archive also remains one `.text` per module.

## 3. Per-closure ELF sections

### 3.1 Implementation

Patch:
`docs/evidence/binary-optimization-20261215/patches/nax-elf-function-sections.patch`

Files changed in the `/tmp` compiler copy:

- `src/types.h`: adds `struct section_t *text_section` to `closure_t` so the
  closure remembers where its instructions were emitted.
- `src/binary/arch/amd64.h`: adds an opt-in `NAX_ELF_FUNCTION_SECTIONS=1`
  mode. It creates one `SHF_ALLOC | SHF_EXECINSTR` section named
  `.text.<linkident>` per closure, resets section-relative offsets per
  closure, emits symbols against the correct section, and keeps PC32
  relocations for cross-section calls and jumps instead of baking the
  pre-GC distance into the instruction.
- `utils/custom_links.h`: adds the separate, default-off
  `NAX_ELF_METADATA_DEDUP=1` string-table experiment described in section 4.

The default path was preserved with an explicit predicate:

```c
bool defined = fn_sections ? (sym->st_shndx != SHN_UNDEF)
                           : (sym->st_value > 0);
if (defined) { ... }
```

No public CLI flag was added. With `NAX_ELF_FUNCTION_SECTIONS` unset, the
compiler uses `ctx->text_section` and the old relative-relocation behavior.

### 3.2 Archive structure

Commands:

```sh
NAX_ROOT=/tmp/nax-src-week4.4cm3a0 \
  /tmp/nax-src-week4.4cm3a0/build/nax build --archive \
  examples/event_probe/event_probe.n -o /tmp/nax-week4/base/libmain.a

NAX_ROOT=/tmp/nax-src-week4.4cm3a0 NAX_ELF_FUNCTION_SECTIONS=1 \
  /tmp/nax-src-week4.4cm3a0/build/nax build --archive \
  examples/event_probe/event_probe.n -o /tmp/nax-week4/fnsec/libmain.a

NAX_ROOT=/tmp/nax-src-week4.4cm3a0 NAX_ELF_FUNCTION_SECTIONS=1 \
  NAX_ELF_METADATA_DEDUP=1 \
  /tmp/nax-src-week4.4cm3a0/build/nax build --archive \
  examples/event_probe/event_probe.n -o /tmp/nax-week4/dedup/libmain.a
```

| Archive | Size | Members | Section headers | `.text` | empty `.text` | `.text.*` | Code bytes | custom-links `.nstrtable` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| baseline | 20,548,480 | 45 | 396 | 45 | 19 | 0 | 12,388,447 | 2,020,199 |
| function sections | 21,068,408 | 45 | 3,882 | 45 | 45 | 1,781 | 12,388,447 | 2,020,199 |
| function sections + dedup | 19,194,856 | 45 | 3,882 | 45 | 45 | 1,781 | 12,388,447 | 146,646 |

The function-section archive gains 519,928 B of section headers/symbols
(21,068,408 - 20,548,480 = 519,928 B); the code bytes are unchanged. The
dedup archive is 1,873,552 B smaller than the otherwise identical
function-section archive.

### 3.3 Real link: Nax GC blocker

The runtime-valid link used sectioned C shims and `ld -O1 --gc-sections`:

```sh
NAX_ROOT=/tmp/nax-src-week4.4cm3a0 NAX_ELF_FUNCTION_SECTIONS=1 \
  /tmp/nax-src-week4.4cm3a0/build/nax build \
  examples/event_probe/event_probe.n \
  -o /tmp/nax-week4/fnsec-link/event-probe.unstripped \
  --ld "$(command -v ld)" \
  --ldflags "-O1 --gc-sections --print-gc-sections -lc -ldl -lm -lX11 -lxcb \
    /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libX11-xcb.so.1 \
    /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/libcairo.so.2 \
    /tmp/nax-week4/native-sectioned/libnaxui_native.a \
    /usr/lib/gcc/x86_64-linux-gnu/13/libgcc.a \
    -dynamic-linker /usr/lib/gcc/x86_64-linux-gnu/13/../../../x86_64-linux-gnu/ld-linux-x86-64.so.2"
```

The C-shim archive was built with `-ffunction-sections -fdata-sections` from
the six native objects (`shim.o`, `gl.o`, `image.o`, `text.o`, `platform.o`,
`diagnostics.o`), using the W1 section 5.3 recipe:

```sh
cd /tmp/naxui-binary-attribution-exp.dPWdFW
gcc -O2 -fPIC -ffunction-sections -fdata-sections \
  -c native/shim.c -o /tmp/nax-week4/native-sectioned/shim.o
# repeat for native/gl.c, native/image.c, native/text.c,
# native/platform.c, native/diagnostics.c
ar rcs /tmp/nax-week4/native-sectioned/libnaxui_native.a \
  /tmp/nax-week4/native-sectioned/{shim,gl,image,text,platform,diagnostics}.o
```

Result:

| Variant | Unstripped | Delta | Stripped | Delta |
|---|---:|---:|---:|---:|
| baseline | 19,901,512 | - | 18,893,080 | - |
| function sections + sectioned C + `--gc-sections` | 19,890,576 | -10,936 | 18,888,952 | -4,128 |

`.text` is 12,733,977 B, 6,851 B below baseline. `--print-gc-sections`
reported 120 removals:

- 119 native C/runtime sections, 12,244 B;
- one runtime `.bss` from `libruntime.a(rt_mutex.c.o)`;
- **zero Nax `.text.*` sections**.

Blocker: `collect_fndef_list()` in `src/binary/linker.h` emits one 64-bit
relocation per closure into `.data.fndef` (1,781 relocations for this build).
The runtime's `callers_deserialize()` and `find_fn()` consume the contiguous
`rt_fndef_ptr[0..rt_fndef_count)` array. The linker sees every fndef base
relocation as a live root, so all 1,781 Nax code sections are retained.
`--gc-sections` is working correctly; the metadata graph is what prevents
the code sections from becoming unreferenced.

### 3.4 Controlled no-fndef proof (link-only, not runtime-valid)

To isolate section-level GC potential, one link-only object was made:

```sh
cp /tmp/nax-week4/fnsec/ar/custom_links.n.o \
   /tmp/nax-week4/proof/custom_links.nofndef.n.o
objcopy --remove-section=.rela.data.fndef \
   /tmp/nax-week4/proof/custom_links.nofndef.n.o
```

Then the proof link used the 44 original archive objects plus the modified
custom-links object:

```sh
ld --no-warn-mismatch --no-warn-search-mismatch -O1 --gc-sections \
  --print-gc-sections --build-id=none \
  -o /tmp/nax-week4/proof/event-probe-nofndef \
  "$LIB/crt1.o" "$LIB/crti.o" "$LIB/crtn.o" @/tmp/nax-week4/proof/objects.txt \
  "$LIB/libruntime.a" "$LIB/libuv.a" \
  -lc -ldl -lm -lX11 -lxcb XCB CAIRO \
  /tmp/nax-week4/native-sectioned/libnaxui_native.a \
  "$GCCLIB" -dynamic-linker "$DYN"
```

Proof result:

| Variant | Unstripped | Delta | Stripped | Delta |
|---|---:|---:|---:|---:|
| baseline | 19,901,512 | - | 18,893,080 | - |
| no-fndef proof | 16,831,616 | -3,069,896 | 15,919,288 | -2,973,792 |

`.text` is 9,770,057 B, 2,970,771 B below baseline. GC removed:

| Source | Sections | Bytes |
|---|---:|---:|
| Nax archive objects | 574 | 2,950,341 |
| native C archive | 170 | 24,536 |
| runtime archive | 5 | 5,115 |
| total | 749 | 2,979,992 |

The 574 removed Nax sections are 32.2% of 1,781 functions and 23.8% of the
12,388,447 Nax code bytes. The largest removals were in
`__pkg_1a9a57d861282c96.core.n.o` (378 sections / 2,731,480 B),
`native.n.o` (17 / 100,830 B), `desktop.model.n.o` (34 / 55,964 B),
`desktop.n.o` (43 / 16,858 B), and `std.builtin.vec.x.o` (44 / 8,527 B).

**This binary is not runtime-valid.** Removing `.rela.data.fndef` leaves the
`.data.fndef` bytes in place, so the base fields would be zero and callers
would not map to their functions. It is an upper-bound demonstration only.
The exact blocker is fndef rooting plus the contiguous runtime metadata
contract, not the ELF section emission.

## 4. Metadata and string liveness

### 4.1 Exact metadata sizes

The custom-links object uses the following structures and counts. Sizes were
confirmed with a compiled `sizeof` probe:

| Structure | Size | Count | Section bytes |
|---|---:|---:|---:|
| `rtype_t` | 80 | 2,034 | 162,720 |
| `caller_t` | 40 | 10,375 | 415,000 |
| `fndef_t` | 64 | 1,781 | 113,984 |
| `symdef_t` | 32 | 1,226 | 39,232 |

`rt_data` (`.ndata`) is 3,207,112 B. `rt_strtable_data` (`.nstrtable`) is
2,020,199 B. The six `rt_*` metadata components total 5,958,247 B, or 29.94%
of the baseline event-probe.

Known parts of `rt_data`:

- fndef gc-bit allocations: 78,091 B total;
- errset offset table: 288 B (18 errsets x 2 x 8 B);
- remaining rtype gc bits, hashes arrays, struct-field arrays, and padding:
  3,128,733 B.

The 3,128,733 B remainder is not liveness-attributed by this spike. The
runtime needs the contiguous rtype array and its counts; pruning types
requires a whole-program type/global liveness pass, not a byte-range filter.

### 4.2 The string-table bug and dedup lever

`strtable_put()` in `utils/custom_links.h` does:

```c
uint64_t offset = sc_map_get_s64(&ct_startable_map, str);
if (sc_map_found(&ct_startable_map)) return offset;
...
ct_strtable_len += str_len;
return offset;
```

It never calls `sc_map_put_s64()` after appending. The lookup map is therefore
always empty, and every call appends a duplicate. The measured table has:

- 145,253 string instances;
- 4,354 distinct contents;
- 140,899 duplicate instances / 1,873,553 duplicate bytes.

The experimental `NAX_ELF_METADATA_DEDUP=1` mode inserts a stable key pointer
into `ct_startable_map` after appending (the map does not copy keys, and the
data buffer can move on realloc). This is default-off because it changes
metadata offsets, but it is semantically string-content preserving: all
metadata consumers use offsets to read NUL-terminated strings.

Measured effect:

| Variant | `.nstrtable` | Unique strings | Duplicate bytes | Stripped event-probe |
|---|---:|---:|---:|---:|
| baseline / function sections | 2,020,199 | 145,253 instances, 4,354 distinct | 1,873,553 | 18,888,952 |
| `NAX_ELF_METADATA_DEDUP=1` | 146,646 | 4,354 | 0 | 17,015,400 |

The deduped binary was linked with function sections and `--gc-sections`; its
real runtime smoke passed (section 5). The full dedup link is 18,017,024 B
unstripped / 17,015,400 B stripped, 1,873,552 B below the same sectioned link
without dedup.

### 4.3 Function-level dead metadata

The 574 Nax sections removed by the controlled proof map one-to-one to 574
of the 1,781 fndef records. Every removed section name matched an fndef name.
At that function-level dead set:

| Item | Count / bytes |
|---|---:|
| dead fndef records | 574 x 64 = 36,736 B |
| dead caller records (target is a dead fndef) | 2,565 x 40 = 102,600 B |
| dead fndef gc bits | 18,879 B |
| dead-only strings after dedup | 627 strings / 25,436 B |
| total measured dead metadata after dedup | 183,651 B |
| pre-dedup equivalent upper bound | 266,070 B |

The pre-dedup upper bound includes 107,855 B of duplicate-offset strings
referenced only by the dead fndef/caller set. After dedup, only 25,436 B of
distinct dead-only strings remain. This is a metadata-pruning upper bound,
not a runtime-valid binary: it assumes the same 574-function liveness result
that the no-fndef proof established.

No safe standalone dead-record filter was implemented. Removing fndef
records without relocating their `.data.fndef` entries would leave dangling
closures; removing caller records requires compacting `caller->data` from
fndef indices; the runtime arrays and counts are contiguous. The precise
compiler-owner change is:

1. Run a whole-program live-root/call-graph pass before
   `collect_fndef_list()` / serialization, starting from exported roots,
   `main`, runtime callbacks, and live globals.
2. Emit `.data.fndef` only for live closures, with one relocation per live
   closure; drop dead fndef records and their relocations.
3. Compact `caller_t.data` to the new fndef indices and keep only callers
   whose target closure is live; serialize the compacted arrays and update
   `rt_fndef_count` / `rt_caller_count`.
4. For `rtype` / `symdef` / `ndata`, emit only types and globals reachable
   from live code/data, remap `hashes_offset` and struct field name offsets,
   drop dead gc-bit/hash allocations, and update `rt_rtype_count` /
   `rt_symdef_count`.
5. The existing dedup switch is independent and safe to evaluate first; it
   removes 1,873,553 B without changing code liveness.

The expected byte range for steps 1-3 at this event-probe liveness is
183,651 B after dedup, plus the 2,950,341 B code GC. The rtype/symdef part
(steps 4) remains unmeasured; the ceiling is the 3,128,733 B rtype/ndata
remainder and 39,232 B symdef array, but no proven dead fraction is claimed.

## 5. Runtime smoke and tests

### 5.1 Smoke

Commands:

```sh
NAXUI_SMOKE_BIN=/tmp/nax-week4/fnsec-link/event-probe.unstripped \
  NAXUI_SMOKE_OUTDIR=/tmp/nax-week4/smoke/events \
  tests/smoke/event_linux_smoke.sh

NAXUI_SMOKE_BIN=/tmp/nax-week4/fnsec-link/native_counter \
  tests/smoke/native_smoke.sh

NAXUI_SMOKE_BIN=/tmp/nax-week4/dedup-link/event-probe.unstripped \
  NAXUI_SMOKE_OUTDIR=/tmp/nax-week4/smoke/dedup-events \
  tests/smoke/event_linux_smoke.sh
```

Results:

- Sectioned+GC event-probe: GTK and X11 event propagation `PASS`;
  `event-linux-smoke PASS`.
- Sectioned+GC native_counter (20,274,056 B): GTK3 + GtkGLArea initialized,
  GL 4.5 core profile, initial/resized/expose framebuffers all non-empty.
- Sectioned+GC+dedup event-probe: GTK and X11 event propagation `PASS`;
  `event-linux-smoke PASS`.

No relocation failure, crash, or missing-symbol failure was observed in these
runtime-valid variants.

### 5.2 Tests

- `nax test tests/tests.n` with the patched compiler and the canonical
  release runtime: **122/122 tests passed**.

  ```sh
  NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
    /tmp/nax-src-week4.4cm3a0/build/nax test tests/tests.n
  ```

- `test_tls_write_all` and `test_signal_handler_deadlock`: both exited 0.
- Full compiler C build: `cmake --build build -- -j8` failed while linking
  `test_gc_write_barrier` because the rebuilt runtime references static-libc
  fortify symbols (`__vsnprintf_chk`, `__vfprintf_chk`, `__snprintf_chk`)
  that are unavailable in the configured static link. This is a host
  static-libc/fortify configuration issue, not a compiler-section change;
  the `nax` target itself built successfully.
- `ctest`: 258 tests registered; only the two non-runtime executables above
  built before the full-build failure. CTest reports 2 passed and 256 failed:
  every one of the 256 failed entries is `Not Run` because its executable is
  missing. No test failure is attributed to the sectioning patch; the Nax
  language suite is the meaningful pass.

The exact full-build error is retained in `raw/WEEK4-tests.txt`; it is
reproducible from a clean `/tmp` build and is outside the scope of this size
spike.

## 6. Secondary NaxUI package-split check

W1's byte map and source coupling were re-read; no large refactor was done.

| Candidate | Evidence | Verdict |
|---|---|---|
| `naxui.markdown` | Parser block `core/core.n:3908-4763`; public wrapper `core/core.n:4752`; W1 measured 253,765 B of Markdown spans; no embedded `node_t` Markdown payload found | **GO, incremental**. Move parser + wrapper; expected upper bound ~0.25 MB before metadata/dependency overlap. Not measured post-split. |
| `naxui.svg` | Wrappers `core/core.n:5666` and `5676`; `node_t` embeds `svg_doc_t svg_doc` at `core/core.n:3653-3666` | **NO-GO without node_t opaque payload/side-table**. Parser move alone leaves node coupling. |
| `naxui.rich` | `node_t` embeds `[text_run_t] runs`; rich spans 146,974 B | **NO-GO without node_t refactor**. |
| `naxui.editor` | `node_t` embeds `rich_editor_t editor` and change callbacks at `core/core.n:3742-3744`; editor/rich-runs spans 218,677 B; nodes constructed at `4765`/`4784` | **NO-GO without node_t refactor**; do not do the large refactor in this spike. |

Markdown is additive and lower risk than the others. Its 253,765 B is an
upper bound on code spans, not a guaranteed post-split delta; wrappers and
shared node-model dependencies remain. It does not close the compiler-side
gap by itself.

## 7. Target plausibility and remaining gap

The target is 11.5 MiB = 12,058,624 B on the macOS same-suite benchmark
(13.04 MiB baseline). The Linux event-probe is a larger, different artifact;
these numbers cannot be substituted for the macOS benchmark.

Runtime-valid Linux reductions measured:

| Lever | Unstripped | Stripped |
|---|---:|---:|
| function sections + native GC | -10,936 | -4,128 |
| plus string dedup | -1,884,488 | -1,877,680 |

The controlled section-GC proof adds a potential 2,950,341 B of Nax code
removal, but it is not runtime-valid. Arithmetic only:

| Projection (not a linked/runtime-valid result) | Stripped | Gap to 11.5 MiB |
|---|---:|---:|
| no-fndef proof | 15,919,288 | 3,860,664 |
| proof + string dedup | 14,045,736 | 1,987,112 |
| proof + dedup + measured dead fndef/caller/gc-bit/string bytes | 13,862,085 | 1,803,461 |
| plus Markdown split upper bound (253,765) | 13,608,320 | 1,549,696 |

Even after full function-level section GC, string dedup, and measured dead
metadata pruning, the Linux event-probe remains roughly 1.8 MB above the
11.5 MiB target. The unmeasured rtype/symdef liveness is the largest
remaining compiler lever; the Markdown split is a small incremental lever.
On the 13.04 MiB macOS baseline, an equivalent percentage reduction would
make the target plausible, but that is a scaling assumption, not a measured
result. **No macOS size or final <=11.5 MiB claim is made.**

What remains unmeasured:

- macOS link/runtime and the same-suite benchmark;
- reachable/dead rtype and symdef liveness, including hashes/gc-bit arrays;
- a runtime-valid implementation of fndef/caller pruning (the proof removes
  relocations only);
- the actual post-split Markdown delta after moving the parser and wrapper;
- native smoke for a deduped native_counter (dedup event-probe smoke passed;
  native smoke was run on the sectioned+GC, non-dedup counter).

## 8. Reproduction notes and raw evidence

Raw evidence files:

- `raw/WEEK4-toolchain.txt`: pin, copy/build commands, versions, hashes.
- `raw/WEEK4-sizes.txt`: artifact sizes, section sizes, GC counts.
- `raw/WEEK4-gc-real.txt`: full `--print-gc-sections` output for the real
  sectioned+GC link.
- `raw/WEEK4-gc-proof.txt`: summarized controlled no-fndef proof.
- `raw/WEEK4-metadata.txt`: metadata sizes, liveness measurements, and
  runtime consumers.
- `raw/WEEK4-smoke.txt`: event/native/dedup smoke logs.
- `raw/WEEK4-tests.txt`: Nax 122-test summary and CTest status.

All temporary artifacts are under `/tmp/nax-week4/`; the compiler source copy
is `/tmp/nax-src-week4.4cm3a0`. The patch is attached in-repo; compiler
changes are not merged into the canonical toolchain.

## 9. Confidence and blockers

- **High confidence** in the archive section counts, default-output hashes,
  real-link blocker, and the 1,873,553 B string-dedup measurement.
- **High confidence** in the controlled proof as a link-level upper bound,
  and in the explicit statement that it is not runtime-valid.
- **Medium confidence** in the 183,651 B dead-metadata projection because it
  depends on the proof's function-level dead set; it was not linked as a
  runtime-valid binary.
- **Low/unmeasured** for rtype/symdef dead fractions, macOS scaling, and the
  actual post-split Markdown delta.

Blockers:

1. `.data.fndef` roots every closure; compiler-owner call-graph pruning must
   happen before section GC can remove Nax code.
2. Removing metadata after linking is unsafe; the runtime consumes
   contiguous fndef/caller/rtype arrays and counts.
3. The static-libc fortify mismatch blocks the full C test build in this
   container; it is unrelated to the compiler experiment and was not fixed.

This is a feasibility spike. It does not claim a production compiler merge,
a macOS result, or that per-closure sections alone reach 11.5 MiB.
