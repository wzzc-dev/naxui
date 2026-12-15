# NaxUI Week 7: per-global data sections and mutual closure/global liveness

Measured on Linux x86_64 on 2026-12-16. The worktree is
`/home/chuang/orca/workspaces/NaxUI/fndef-liveness`, branched from the Week 6
tip `32e1a6c` (`docs(evidence): measure rtype transient ndata liveness`). The
compiler source was copied to `/tmp/nax-src-week7.tXL1n9`; the canonical
checkout at `/home/chuang/Code/NaxUI/.toolchain/nax-src` was never modified.

This is an experiment. Every pruning action is behind a default-off switch.
Week 7 adds `NAX_GLOBAL_LIVENESS=1` and `NAX_ELF_GLOBAL_SECTIONS=1`. They are
independent of the Week 4 `NAX_ELF_FUNCTION_SECTIONS=1` and
`NAX_ELF_METADATA_DEDUP=1`, the Week 5 `NAX_FNDEF_LIVENESS=1`, and the Week 6
`NAX_RTYPE_LIVENESS=1`. The cumulative patch is archived at
`docs/evidence/binary-optimization-20261215/patches/nax-global-liveness.patch`
and applies cleanly to the pinned canonical source.

## 1. Summary

- A real, runtime-valid Linux x86_64 event-probe link with all six switches,
  the sectioned C shims, and `ld -O1 --gc-sections` is **11,640,168 B
  unstripped / 10,774,168 B stripped**. That is `-100,328` / `-53,960` B from
  the Week 6 result (11,740,496 / 10,828,128 B) and `-8,261,344` /
  `-8,118,912` B from the Week 4 baseline (19,901,512 / 18,893,080 B).
- The runtime-valid stripped artifact is **1,284,456 B below the 11.5 MiB
  target (12,058,624 B)** and the unstripped artifact is 418,456 B below it.
  The 4-week target still holds on Linux x86_64 with both artifacts.
- The 8-week **9.5 MiB target (9,961,472 B) is not met**. The stripped gap is
  **812,696 B**.
- The mutual fixed point drops 780 dead module globals / 10,855 B on
  event-probe. It drops **zero additional closure text bytes**: every one of
  the four interface vtables is referenced by live code, and all 1,206 closure
  symbols reachable through globals are already reachable from code roots.
- Per-global sections alone remove nothing on the real event-probe: a control
  link with `NAX_ELF_GLOBAL_SECTIONS=1` and `NAX_GLOBAL_LIVENESS` unset kept
  all 1,230 global sections because each symdef record still carries a
  relocation to its global. The liveness pass, which also omits dead symdef
  records, is what releases the bytes.
- `rt_symdef_count` falls from 1,226 to 446 and `rt_symdef_data` from 39,232
  to 14,272 B. `.nstrtable` falls from 121,233 to 93,464 B as the dead global
  names disappear. `.data` falls from 656,072 to 621,672 B.
- `nax test tests/tests.n` passed **122/122** with all six switches,
  `event_linux_smoke.sh` passed, `native_smoke.sh` passed, and the Xvfb desktop
  proxy started successfully. Default compiler output is preserved: the
  switch-unset canonical and patched binaries are the same size and the same
  normalized sha256.
- macOS and other non-Linux targets were not measured. No final <=9.5 MiB
  result is claimed. This work is draft PR #158; PR #153, #154, and #157 were
  not merged.

## 2. Starting point and switches

Week 6 established the closure, caller, rtype and `.ndata` contracts and the
runtime-valid baseline used here:

| Variant (event-probe) | Unstripped | Stripped |
|---|---:|---:|
| Week 4 baseline | 19,901,512 | 18,893,080 |
| Week 5 fndef liveness | 16,565,360 | 15,653,128 |
| Week 5 + string dedup | 14,772,336 | 13,860,096 |
| Week 6 fndef + rtype + dedup | 11,740,496 | 10,828,128 |
| **Week 7 all six switches** | **11,640,168** | **10,774,168** |

Week 7 keeps every earlier switch and adds:

| Switch | Default | Effect |
|---|---|---|
| `NAX_ELF_FUNCTION_SECTIONS=1` | off | one `.text.<linkident>` per closure (Week 4) |
| `NAX_ELF_METADATA_DEDUP=1` | off | string-table dedup (Week 4) |
| `NAX_FNDEF_LIVENESS=1` | off | drop dead fndef/caller records (Week 5) |
| `NAX_RTYPE_LIVENESS=1` | off | keep transient reflection payloads out of `.ndata` (Week 6) |
| `NAX_GLOBAL_LIVENESS=1` | off | mutual closure/global fixed point; omit dead globals and symdefs |
| `NAX_ELF_GLOBAL_SECTIONS=1` | off | one `.data.global.<linkident>` per live global |

`NAX_GLOBAL_LIVENESS` is Linux/ELF-only. On other targets the analysis falls
back to the Week 5 all-global-roots behavior, and the default path remains the
original compiler behavior. Setting global liveness forces the fndef machinery
on because the fixed point replaces the Week 5 root rule.

## 3. Global data inventory

The inventory was taken from a default (no-liveness-switch) Week 7 compiler
build of `examples/event_probe/event_probe.n`. The archive has 45 members.
`WEEK7-global-inventory.py` extracts section and relocation data from each
object; the exact output is in `raw/WEEK7-global-inventory-all.txt` and the
per-symbol table is `raw/WEEK7-globals.tsv`.

### 3.1 Counts and classification

| Item | Count | Bytes |
|---|---:|---:|
| Module global data symbols | 1,230 | 63,348 |
| Runtime/compiler metadata symbols (`rt_*`, masks, `main_is_fn`) | 9 | 61 |
| Total global data symbols | 1,239 | 63,409 |
| Closure function symbols | 1,206 | 9,438,857 (symbol `st_size` sum) |
| Interface vtables | 4 | 360 |
| Function-valued non-vtable globals | 0 | 0 |
| Plain-data module globals (excluding vtables) | 1,226 | 62,988 |

All four function-valued globals are interface vtables. There are no other
global data objects with closure relocations:

| Global | Bytes | Closure relocations | Live code references |
|---|---:|---:|---:|
| `core.kernels.flex.vtable_34` | 24 | 2 | 1 (`flex.reserve`) |
| `core.vtable_180619` | 112 | 13 | 3 (`paint_display_list`, `paint_record_image_cmd`, `paint_record_svg_cmd`) |
| `core.vtable_194348` | 112 | 13 | 1 (`virtual_row_commands`) |
| `native.vtable_9827` | 112 | 13 | 1 (`draw_state_ui`) |
| **Total** | **360** | **41** | **6** |

The 41 relocations target 41 unique closures. The four vtables carry one
relocation to `rt_rtype_data` and the remaining relocations to interface
methods. There were **zero global-to-global data relocations** in module
`.data` objects, so the fixed point's global->global edge was not exercised by
this artifact.
No separate dispatch-table global was identified: the only globals with
closure relocations are the four interface vtables. All other globals are
plain data.

### 3.2 What survives Week 7

The Week 7 liveness archive contains 450 module globals / 52,493 B plus the 9
metadata symbols / 61 B, for 459 symbols / 52,554 B. It has 1,208 Nax
`.text.*` sections / 9,440,180 B, 450 `.data.global.*` sections / 52,493 B,
and four `.rela.data.global.*` sections / 1,080 B.

The compiler fixed point reports:

| Program | Live closures | Dead closures | Total closures | Live globals | Dead globals | Dead bytes |
|---|---:|---:|---:|---:|---:|---:|
| event-probe | 1,208 | 1,183 | 2,391 | 450 | 780 | 10,855 |
| native counter | 1,257 | 1,147 | 2,404 | 469 | 769 | 10,548 |
| desktop proxy | 1,293 | 1,115 | 2,408 | 597 | 707 | 10,025 |

Only 10,855 B of event-probe global storage is attributable to dead globals.
The rest of the `.data` reduction comes from the symdef records and their
names, not from global payloads.

### 3.3 Closures reachable only through globals

The all-globals object inventory computes two fixed points. With every global
treated as a closure root, all 1,206 closure symbols are reachable. With only
code roots, still 1,206 closure symbols are reachable: **0 closures / 0 text
bytes are lost when code-unreferenced globals are removed**. The four vtables
are referenced by live code and their 41 method targets are also reachable
through live interface use.

That is the key Week 7 negative result on this artifact: global pruning does
not release Nax code text, because this program's interface globals are used.
The win is limited to dead global payloads, dead symdef records, and their
string-table names.

## 4. Implementation

### 4.1 Per-global data sections

`NAX_ELF_GLOBAL_SECTIONS=1` adds `elf_global_section_name()` in
`src/binary/arch/amd64.h`. Each surviving global is written to a sanitized
`.data.global.<linkident>` section with `SHF_ALLOC | SHF_WRITE`; the symbol is
defined in that section, data offsets are per-section, and closure/global
relocations are emitted against the same section rather than `.data`.

The switch is default off. It is independent of global liveness: with liveness
unset it emits one section for every global. The final linked executable merges
the sections into `.data`; the separation exists only to let the linker decide
whether a global is needed.

### 4.2 Mutual fixed point

The fixed point is implemented in `fndef_liveness_analyze()` in
`src/build/build.c`, guarded by `ct_global_liveness`. It adds:

- `asm_global_symbol_t::rt_live` and `symbol_t::rt_live`;
- `fndef_liveness_mark_global()` and a global work queue;
- closure->global edges from `LIR_OPERAND_SYMBOL_VAR` in live closures;
- global->closure and global->global edges from relocations stored in live
  global data;
- a separate `collect_symdef_list()` path in `src/binary/linker.h` that skips
  a non-local dead var when global liveness is active on Linux.

The roots are intentionally conservative:

1. `main` / `main.main` (the exported program entry);
2. every closure with a non-empty `fndef->linkid` — the source-level `#linkid`
   marker makes the function address visible to native/C code;
3. any module global whose name starts `rt_`, plus `main_is_fn` (defensive;
   no such module symbols were measured — the runtime metadata arrays are
   emitted by `elf_custom_links()` outside this list and are always retained);
4. every closure and global reached from those roots by the edges above.

The runtime-required globals that are outside the per-module symbol list are
exactly the custom-links emissions: `rt_rtype_data`, `rt_rtype_count`,
`rt_fndef_data`, `rt_fndef_count`, `rt_caller_data`, `rt_caller_count`,
`rt_symdef_data`, `rt_symdef_count`, `rt_errset_offset`, `rt_errset_count`,
`rt_data`, `rt_strtable_data`, `f32_neg_mask`, `f64_neg_mask`, and
`main_is_fn`. They are never candidates for pruning.

The iteration alternates closure and global queues until both are empty. It
scans both the linear `c->operations` list and the post-CFG `c->blocks[]`
operation lists. Every live closure marks globals named by its operands; every
live global marks closures and globals named by its relocations. Because the
queues are shared and newly marked nodes are appended, the result is a fixed
point rather than a one-pass approximation.

No closure/global record is kept merely because it is an ELF global symbol.
The only retained-symbol rules are the four roots above. This is deliberately
the smallest sound subset: globals that no live closure and no live global
reference cannot be read or have their address taken by the linked Nax
program.

### 4.3 Runtime contracts

Week 7 does not change the Week 5/6 serialization format:

- `collect_fndef_list()` still emits contiguous `fndef_t` records in
  `rt_fndef_data`; only live closures get an index and a relocation.
- `callers_serialize()` still rewrites `caller->data` from the owner closure
  pointer to the compact `rt_fndef_index`; the caller array stays contiguous.
- `rt_fndef_count` and `rt_caller_count` are emitted from the compact counts,
  and `rt_symdef_count` is emitted from the compact symdef list.
- `rt_rtype_count` and `rt_rtype_data` are unchanged in this slice.

The runtime still reads `rt_fndef_ptr[0..rt_fndef_count)`,
`rt_caller_ptr[0..rt_caller_count)`, and `rt_symdef_ptr[0..rt_symdef_count)`.
There are no holes and no stale indices. `rt_caller_data`'s symbol `st_size`
still reports the pre-existing 162,720 B bug; the logical size is
`rt_caller_count * sizeof(caller_t)`, which is 7,814 x 40 = 312,560 B here.

## 5. Soundness boundaries

### 5.1 Native/C visibility

`#linkid` closures are always roots. Module globals have no `#linkid` source
marker; native code can only reference their mangled
`__pkg_<hash>.<name>` ELF names. The measured native shim archive
(`/tmp/nax-week4/native-sectioned/libnaxui_native.a`) has 194 undefined symbols
and **zero** intersections with the 1,207 Nax-defined function symbols or the
1,245 Nax-defined object symbols. The measured artifact therefore cannot
strand native code by dropping a global.

This is not a general native whole-program analysis. A future native object
that directly references a dropped mangled Nax global would fail loudly at
link time with an undefined symbol; the compiler does not parse arbitrary
native archives. That is the exact boundary of the runtime-valid result. The
same limitation applies to external dynamic lookup of a mangled global; no
such path exists in the measured program.

### 5.2 Runtime metadata and GC

The runtime metadata arrays and counts (`rt_fndef_data`, `rt_caller_data`,
`rt_rtype_data`, `rt_symdef_data`, `rt_errset_*`, `rt_data`, `rt_strtable_data`,
`f32_neg_mask`, `f64_neg_mask`, `main_is_fn`) are emitted by custom-links
assembly, not by per-module global pruning, so they are always present.

`scan_global()` and `register_const_str_pool()` iterate the contiguous symdef
array as GC roots. A dead global's symdef is omitted together with the global;
a live global keeps its symdef and relocation. There is no runtime
name-to-global-address resolver in the measured runtime. The hash map in
`rtypes_deserialize()` is rtype metadata, not a global resolver.

### 5.3 Reflection and arbitrary lookup

Week 6 established that runtime rtype lookup by hash can reach arbitrary rtype
records, so rtype records are not pruned in this slice. Week 7 does not change
that boundary. Dropping a dead global removes its symdef record, not its type;
any rtype reachable from live metadata remains present. Week 5's boundary also
still applies: there is no runtime name/hash-to-closure lookup, so closure
pruning is sound for the measured runtime. An arbitrary closure-name lookup
would invalidate both Week 5 and this pass; none was found.

## 6. Measurements

### 6.1 Archive

| Archive | Nax `.text.*` sections | Nax `.text.*` B | Module globals | Global B | `.data.global.*` sections | Closure relocations |
|---|---:|---:|---:|---:|---:|---:|
| Week 6 all-globals archive | 1,207 | 9,439,103 (1,206 closure symbols sum to 9,438,857 B) | 1,230 | 63,348 | 0 | 41 |
| Week 7 combo | 1,208 | 9,440,180 | 450 | 52,493 | 450 | 41 |
| Week 7 all-globals section control | 1,207 | 9,439,097 | 1,230 | 63,348 | 1,230 | 41 |

The Week 7 combo archive has 45 members and four `.rela.data.global.*`
sections (1,080 B) carrying the 41 closure relocations. The extra live closure
versus Week 6 is explained by the conservative `#linkid` roots; it costs about
1 KB of Nax `.text.*` in the archive, not a regression in the fixed point.

### 6.2 Real runtime-valid link

The link used the sectioned C shim archive
`/tmp/nax-week4/native-sectioned/libnaxui_native.a`, the internal compiler
driver with `--ld "$(command -v ld)"`, and
`-O1 --gc-sections --print-gc-sections`. The exact command is in
`raw/WEEK7-reproduction.txt`.

| Variant (event-probe) | Unstripped | Delta vs Week 6 | Stripped | Delta vs Week 6 | Stripped gap to 9,961,472 |
|---|---:|---:|---:|---:|---:|
| Week 6 baseline | 11,740,496 | - | 10,828,128 | - | +866,656 |
| Week 7 all-globals section control | 11,743,632 | +3,136 | 10,831,264 | +3,136 | +869,792 |
| **Week 7 combo** | **11,640,168** | **-100,328** | **10,774,168** | **-53,960** | **+812,696** |

The stripped 9.5 MiB gap is **812,696 B**. The 11.5 MiB result is measured:
12,058,624 - 10,774,168 = **1,284,456 B of stripped headroom**, and
12,058,624 - 11,640,168 = **418,456 B of unstripped headroom**.

The all-globals control is a runtime-valid link of the same event-probe with
per-global sections but without global liveness. It is 3,136 B larger than
Week 6; the section overhead is not a pruning win. It is included to separate
the linker mechanism from the liveness decision.

Both the Week 6 baseline and the Week 7 combo links used a rebuilt
`libruntime.a` from their `/tmp` compiler copies. Those two archives are
byte-identical (sha256
`fa0ab40637d627cd51378561305c0b4ff486c7f5356491f33267b2937034e41e`,
2,604,296 B), so the Week 6 -> Week 7 deltas above are not confounded by a
runtime rebuild. The canonical prebuilt archive differs (2,445,164 B, sha256
`1aaa7543de785406181e8bf73f9c1b6d0efef3f5af041b6b2a6beef6a501102c`), but it
was not used in either compared link. See
`raw/WEEK7-runtime-identity.txt`.

### 6.3 Linker GC behavior

The combined link reports 171 removed sections. All 171 are native/C shim,
runtime, or `.bss`/`.rodata` sections; **zero Nax archive sections were removed
by `ld --gc-sections`**. Nax dead closures and dead globals were already
omitted before the link.

The all-globals control link reports zero removed `.data.global.*` sections
despite having 1,230 of them. Every global remains referenced by its symdef
relocation, which is exactly why `NAX_GLOBAL_LIVENESS` must also prune the
symdef list. This is measured on the real archive, not only inferred.

A separate synthetic proof demonstrates the linker mechanism itself. The
source `globals.s` puts `global_used` and `global_unused` in separate
`.data.global.*` sections, with `fn_used` and `fn_unused` in separate
`.text.*` sections. `ld -O1 --gc-sections` removes `.data.global.unused` and,
with its only relocation gone, also removes `.text.fn_unused`. The final
binary contains `global_used` and `fn_used` only. **This proof is link-only,
not a Nax runtime-valid result**; it is labeled that way in
`raw/WEEK7-gc-proof.txt`.

### 6.4 Final sections and metadata

| Section / symbol | Week 6 | Week 7 | Delta |
|---|---:|---:|---:|
| `.text` | 9,771,097 | 9,776,521 | +5,424 |
| `.data` | 656,072 | 621,672 | -34,400 |
| `.ndata` | 154,216 | 154,232 | +16 |
| `.nstrtable` | 121,233 | 93,464 | -27,769 |
| `.rodata` | 31,636 | 31,668 | +32 |
| `.eh_frame` | 51,516 | 52,268 | +752 |
| `rt_rtype_count` | 2,034 | 2,034 | 0 |
| `rt_symdef_count` | 1,226 | 446 | -780 |
| `rt_fndef_count` | 1,207 | 1,208 | +1 |
| `rt_caller_count` | 7,810 | 7,814 | +4 |
| `rt_rtype_data` | 162,720 | 162,720 | 0 |
| `rt_symdef_data` | 39,232 | 14,272 | -24,960 |
| `rt_fndef_data` | 77,248 | 77,312 | +64 |

`.data` metadata is 566,864 B in Week 7:

| Component | Week 6 | Week 7 |
|---|---:|---:|
| `rt_rtype_data` | 162,720 | 162,720 |
| `rt_symdef_data` | 39,232 | 14,272 |
| `rt_fndef_data` | 77,248 | 77,312 |
| `rt_caller_data` logical | 312,400 | 312,560 |
| Metadata total | 591,600 | 566,864 |
| Other `.data` | 64,472 | 54,808 |
| `.data` total | 656,072 | 621,672 |

The metadata total falls by 24,736 B (symdef -24,960, fndef +64, caller +160)
and other globals fall by 9,664 B. The 10,855 B compiler `dead_bytes` figure
is the sum of dead symbol payload sizes; the final `.data` delta also includes
alignment and layout effects, which is why it is 9,664 B rather than 10,855 B.

`.text` grows 5,424 B. The archive-level Nax closure text grows only about
1.1 KB versus Week 6 (9,439,103 B in the Week 6 report to 9,440,180 B here);
the remaining difference is final section layout/C shim text alignment. The
growth is from conservatively retaining the `#linkid` entry points and is not
a failure of the fixed point.

### 6.5 Remaining 9.5 MiB gap

| Pool | Bytes |
|---|---:|
| `.text` | 9,776,521 |
| `.data` | 621,672 |
| `.ndata` | 154,232 |
| `.nstrtable` | 93,464 |
| `.rodata` | 31,668 |
| `.eh_frame` | 52,268 |
| Named sections | 10,729,825 |
| ELF/other overhead | 44,343 |
| **Stripped total** | **10,774,168** |

The gap is 812,696 B, or 7.56% of the stripped artifact and 8.31% of `.text`.
The complete metadata pool is 566,864 B, and it cannot all be removed:
fndef/caller records are required for every live closure and backtrace, and
rtype/symdef lookup boundaries remain as documented. The rtype/symdef record
arrays are only 176,992 B. Even a hypothetical free removal of those records,
all `.ndata` (154,232 B), and all `.nstrtable` (93,464 B) would still leave
388,008 B; those removals are not free. More dead code (code liveness beyond
this slice) and metadata compaction are still needed.

A Markdown package split has a claimed upper bound of about 0.25 MB
(262,144 B). That is unmeasured here and cannot close an 812,696 B gap even at
its bound. No <=9.5 MiB result is claimed.

### 6.6 `.ndata` note

This slice does not prune `.ndata`. Week 6 attributed 135,972 B of owned
metadata (rtype GC bits 5,040 B, rtype hashes/fields 71,432 B, fndef GC bits
59,212 B, errset 288 B) plus about 18,244 B of unowned/alignment padding in
its 154,216 B image. Week 7's `.ndata` is 154,232 B, a 16 B drift; the
Week 6 attribution remains the best available map and is not independently
re-attributed here.

## 7. Validation

### 7.1 Test suite

`nax test tests/tests.n` ran with all six switches and the canonical runtime
root (`NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`) on the patched
compiler. Result: **All 122 tests passed, 122/122, rc 0**. The log is
`raw/WEEK7-tests.log`.

The suite covers a used interface vtable: test `[19/122] paint through canvas
interface` creates `fake_canvas_t`, assigns it to `ui.canvas_t`, and paints
through the interface. It passes under global liveness. The event-probe also
exercises the four live interface vtables listed in Section 3.

### 7.2 Runtime smoke

| Check | Result |
|---|---|
| `event_linux_smoke.sh` on the combo binary | PASS, rc 0; GTK window 2097155 propagation PASS; X11 window 4194305 propagation PASS |
| `event_linux_smoke.sh` on the all-globals section control | PASS, rc 0; GTK 2097155 and X11 2097153 propagation PASS |
| `native_smoke.sh` on the rebuilt native counter | PASS, rc 0; 480x620 -> 560x360; non-empty expose framebuffer |
| desktop proxy under Xvfb | expected watchdog rc 124 after startup; stderr 0 B; GTK3 + GtkGLArea and monochrome color-emoji output |

No crash, missing symbol, or relocation failure was observed in the final
runs. The only linker warning was the pre-existing executable-stack warning
from `acosw.S.o`.

### 7.3 Default-output preservation

The canonical compiler and the patched compiler both built
`examples/event_probe/event_probe.n` with all six experimental switches
unset, the same sectioned native archive, and the same linker flags.

- both outputs are **19,908,472 B**;
- raw sha256 differs only because the embedded `/tmp/nax-build.XXXXXX` path
  differs;
- after normalizing that path, both sha256 are
  `693107d1889f2cf0276d88c3ac75982f3119b8d7d695ebe2602755ac7154b3f9`;
- the section-table diff is empty;
- the switch-unset build logs are identical.

This is a default-path preservation check, not a claim that fresh builds are
byte-identical across paths.

## 8. Blockers, confidence, and unmeasured items

- **9.5 MiB is not met** on the runtime-valid Linux x86_64 event-probe.
  Stripped 10,774,168 B leaves an 812,696 B gap.
- **Global pruning releases no closure text on this artifact**: all four
  interface vtables are live and all 1,206 globally reachable closures are
  code-reachable. The only gain is 10,855 B of dead global payload plus the
  induced symdef/name savings.
- **Per-global sections alone are insufficient**: the real all-globals control
  removed zero of 1,230 global sections because symdef relocations root every
  global. The liveness pass must remove the dead symdefs before the link.
- **`rt_caller_data` `st_size`** still reports 162,720 B; only the logical
  `rt_caller_count * 40` size is meaningful. This is pre-existing and
  unchanged.
- **Native external references** are a loud link-time boundary: the measured
  native archive has zero references to Nax-defined symbols, but an arbitrary
  native object naming a dropped mangled global would fail to link. This is
  not a silent runtime failure, but it is not a general whole-program
  analysis.
- **macOS, Windows, and other non-Linux targets were not measured.** The
  global liveness switch is Linux/ELF-only and falls back to the Week 5 rule
  elsewhere. No macOS number is claimed.
- **Markdown package split** is unmeasured and has an upper bound of about
  0.25 MB. It cannot close the gap alone.
- **Confidence:** high for the measured Linux link, section table, smoke and
  122/122 results; medium for the static inventory's module-hash-normalized
  global counts (module hashes vary between builds); low for general
  native/external consumers beyond the measured archive.

## 9. Reproduction and evidence index

| Artifact | Path |
|---|---|
| Cumulative compiler patch | `docs/evidence/binary-optimization-20261215/patches/nax-global-liveness.patch` |
| Patch sha256 | `1a1000de719ecc3193533a6c903bd928c866effaa50190f6ae1d593fbf8abdf9` |
| Reproduction commands | `docs/evidence/binary-optimization-20261215/raw/WEEK7-reproduction.txt` |
| Toolchain and switch status | `docs/evidence/binary-optimization-20261215/raw/WEEK7-toolchain.txt` |
| Global inventory | `docs/evidence/binary-optimization-20261215/raw/WEEK7-global-inventory-all.txt`, `WEEK7-globals.tsv` |
| Global consumers and boundaries | `docs/evidence/binary-optimization-20261215/raw/WEEK7-global-consumers.txt` |
| Fixed-point liveness rules | this report, Section 4.2 |
| Real combo link log | `docs/evidence/binary-optimization-20261215/raw/WEEK7-combo-link.out` |
| All-globals section control | `docs/evidence/binary-optimization-20261215/raw/WEEK7-allglobals-link.out`, `WEEK7-sections-allglobals.txt` |
| Size table | `docs/evidence/binary-optimization-20261215/raw/WEEK7-sizes.txt` |
| Final sections/metadata | `docs/evidence/binary-optimization-20261215/raw/WEEK7-sections-combo.txt`, `WEEK7-metadata.txt` |
| Synthetic per-global GC proof (link-only) | `docs/evidence/binary-optimization-20261215/raw/WEEK7-gc-proof.txt` |
| Test log and summary | `docs/evidence/binary-optimization-20261215/raw/WEEK7-tests.log`, `WEEK7-tests-summary.txt` |
| Smoke summary | `docs/evidence/binary-optimization-20261215/raw/WEEK7-smoke-summary.txt` |
| Default-output preservation | `docs/evidence/binary-optimization-20261215/raw/WEEK7-default-output.txt` |
| Remaining gap accounting | `docs/evidence/binary-optimization-20261215/raw/WEEK7-remaining-gap.txt` |
| Runtime archive identity check | `docs/evidence/binary-optimization-20261215/raw/WEEK7-runtime-identity.txt` |

The branch is `wzzc-dev/naxui-global-sections`, created from `32e1a6c`. The
evidence is committed on that branch and draft PR #158
(https://github.com/wzzc-dev/naxui/pull/158) is open against `main`.
PR #153, #154, and #157 are not merged.

