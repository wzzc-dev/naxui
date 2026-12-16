# NaxUI Week 8: Nax code-size reconnaissance and one safe size peephole

Measured on Linux x86_64 on 2026-12-16. The worktree is
`/home/chuang/orca/workspaces/NaxUI/fndef-liveness`, branched from the Week 7
tip `6bd75cd` (`docs(evidence): record Week 7 PR and runtime archive identity`).
The compiler source was copied to `/tmp/nax-src-week8.cP4NEK`; the canonical
checkout at `/home/chuang/Code/NaxUI/.toolchain/nax-src` was never modified.

This is an experiment. The new `NAX_SIZE_PEEPHOLE=1` switch is default off and
is independent of the six earlier default-off switches. The cumulative patch is
archived at
`docs/evidence/binary-optimization-20261215/patches/nax-code-size.patch`; the
Week 8-only delta is
`docs/evidence/binary-optimization-20261215/patches/nax-size-peephole.patch`.

## 1. Summary

- A real, runtime-valid Linux x86_64 event-probe link with all seven switches,
  the sectioned C shims, and `ld -O1 --gc-sections` is **11,615,592 B
  unstripped / 10,749,592 B stripped**. That is `-24,576` / `-24,576` B from
  Week 7 (11,640,168 / 10,774,168 B) and `-8,285,920` / `-8,143,488` B from the
  Week 4 baseline (19,901,512 / 18,893,080 B).
- The 11.5 MiB target (12,058,624 B) remains met with **1,309,032 B** of
  stripped headroom and **443,032 B** of unstripped headroom.
- The 8-week **9.5 MiB target (9,961,472 B) is not met**. The stripped gap is
  **788,120 B**.
- `.text` is **9,752,841 B**. It is not 8.31% above the entire target; it is
  **208,631 B below** 9,961,472 B. The measured gap is 8.08% of `.text`, i.e.
  8.08% of `.text` would have to disappear to close the total artifact gap.
- The implemented peephole is one exact encoding change: a 64-bit register move
  of a non-negative value that fits `UINT32_MAX` is emitted as the equivalent
  32-bit move, which zero-extends. It saves **23,680 B of `.text`** and
  24,576 B of final artifact size.
- The remaining `.text` is dominated by stack traffic: base `mov` instructions
  with a memory operand are **8,963,202 B**, or 94.95% of live Nax archive text.
  Closing the remaining gap needs an **8.79% reduction in that traffic**, which
  is a register-allocation/codegen redesign, not a peephole.
- `nax test tests/tests.n` passed **122/122** with all seven switches,
  `event_linux_smoke.sh` passed, `native_smoke.sh` passed, and the Xvfb desktop
  proxy started successfully. Default compiler output is preserved.
- macOS and other non-Linux targets were not measured. No final <=9.5 MiB
  result is claimed.

This report gives a **NO-GO** for the 8-week 9.5 MiB target on this artifact.

## 2. Starting point and switches

Week 7 established the runtime-valid baseline used here:

| Variant (event-probe) | Unstripped | Stripped |
|---|---:|---:|
| Week 4 baseline | 19,901,512 | 18,893,080 |
| Week 5 fndef liveness | 16,565,360 | 15,653,128 |
| Week 5 + string dedup | 14,772,336 | 13,860,096 |
| Week 6 fndef + rtype + dedup | 11,740,496 | 10,828,128 |
| Week 7 all six switches | 11,640,168 | 10,774,168 |
| **Week 8 all seven switches** | **11,615,592** | **10,749,592** |

Week 8 keeps every earlier switch and adds:

| Switch | Default | Effect |
|---|---|---|
| `NAX_ELF_FUNCTION_SECTIONS=1` | off | one `.text.<linkident>` per closure (Week 4) |
| `NAX_ELF_METADATA_DEDUP=1` | off | `.nstrtable` string dedup (Week 4) |
| `NAX_FNDEF_LIVENESS=1` | off | drop dead fndef/caller records (Week 5) |
| `NAX_RTYPE_LIVENESS=1` | off | keep transient rtype reflection payloads out of `.ndata` (Week 6) |
| `NAX_GLOBAL_LIVENESS=1` | off | mutual closure/global fixed point (Week 7) |
| `NAX_ELF_GLOBAL_SECTIONS=1` | off | one `.data.global.*` section per global (Week 7) |
| **`NAX_SIZE_PEEPHOLE=1`** | **off** | **64-bit-to-32-bit immediate move narrowing** |

`NAX_GLOBAL_LIVENESS` forces the fndef machinery on because its fixed point
replaces the Week 5 all-global-roots closure rule. Every other switch is
independent. Unsetting `NAX_SIZE_PEEPHOLE` preserves the Week 7 output.

## 3. `.text` characterization

The 9,776,521 B Week 7 `.text` splits into **9,440,180 B of Nax closure
sections** (96.56%) and **336,341 B of C shim, runtime, linker and alignment
remainder** (3.44%). The Week 8 archive has 1,208 live closure sections and
9,416,438 B of Nax text; against the Week 8 final `.text` of 9,752,841 B, the
remainder is 336,403 B (3.45%). The 23,742 B archive text reduction is
consistent with the 23,680 B final `.text` reduction.

### 3.1 Per-closure size distribution

The Week 7 liveness archive has 1,208 `.text.*` sections:

| Statistic | Value |
|---|---:|
| Minimum | 10 B |
| Median | 473.5 B |
| Mean | 7,814.7 B |
| p75 | 4,786.0 B |
| p90 | 17,913.6 B |
| p95 | 34,958.0 B |
| p99 | 96,211.2 B |
| p99.9 | 419,305.4 B |
| Maximum | 722,548 B |

The top 30 closures total **4,070,199 B = 43.12%** of Nax archive text:

| Rank | Closure | Bytes | Share |
|---:|---|---:|---:|
| 1 | `native.handle_window_key` | 722,548 | 7.65% |
| 2 | `core.paint_alpha_body` | 419,536 | 4.44% |
| 3 | `native.handle_window_event` | 418,422 | 4.43% |
| 4 | `native.handle_window_pointer_press` | 301,409 | 3.19% |
| 5 | `native.draw_state_ui` | 168,221 | 1.78% |
| 6 | `examples.event_probe.lambda_3_closure_201` | 155,295 | 1.65% |
| 7 | `core.node_t.collect_hits_at` | 143,172 | 1.52% |
| 8 | `core.layout_fingerprint_result` | 128,748 | 1.36% |
| 9 | `native.run_open_windows` | 120,539 | 1.28% |
| 10 | `native.apply_binding_updates` | 111,038 | 1.18% |
| 11 | `core.node_t.measure_text_content_at` | 104,959 | 1.11% |
| 12 | `core.node_t.measure_table_content_at` | 103,059 | 1.09% |
| 13 | `native.update_bound_node` | 96,598 | 1.02% |
| 14 | `core.scroll_steps_for_key` | 91,072 | 0.96% |
| 15 | `core.node_t.collect_floating_hits_at` | 81,644 | 0.86% |
| 16 | `core.take_virtual_scroll_frame` | 80,957 | 0.86% |
| 17 | `core.node_t.arrange_row_wrap` | 77,974 | 0.83% |
| 18 | `native.paint_select_popup` | 69,979 | 0.74% |
| 19 | `core.paint_tree_item` | 64,228 | 0.68% |
| 20 | `core.layout_cache_prepare_incremental` | 63,774 | 0.68% |
| 21 | `core.node_t.with_scroll_y_at` | 62,246 | 0.66% |
| 22 | `core.dispatch_pointer` | 59,089 | 0.63% |
| 23 | `core.node_t.measure_flow_stack_content_at` | 58,018 | 0.61% |
| 24 | `core.a11y_json_with_bounds_focused_popup` | 57,689 | 0.61% |
| 25 | `core.node_t.measure_flow_column_content_at` | 55,435 | 0.59% |
| 26 | `native.caret_position` | 52,475 | 0.56% |
| 27 | `core.node_t.write_a11y_bounds` | 52,063 | 0.55% |
| 28 | `core.node_t.visit_a11y_at` | 51,875 | 0.55% |
| 29 | `native.window_decimal_grid` | 49,699 | 0.53% |
| 30 | `core.paint_list_chunk` | 48,438 | 0.51% |

Object attribution of the live Nax archive text:

| Object | Sections | Bytes | Share |
|---|---:|---:|---:|
| `core.n.o` | 821 | 5,883,381 | 62.32% |
| `native.n.o` | 137 | 3,298,175 | 34.94% |
| `examples.event_probe.n.o` | 6 | 160,194 | 1.70% |
| `utils.n.o` | 30 | 31,332 | 0.33% |
| remaining members | 214 | 67,098 | 0.71% |

### 3.2 Instruction and opcode histogram

The archive disassembly contains 1,438,431 parsed instructions across
9,440,180 B. The leading opcodes are:

| Opcode | Instructions | Bytes |
|---|---:|---:|
| `mov` | 1,371,718 | 9,109,261 |
| `lea` | 16,726 | 107,021 |
| `call` | 10,162 | 50,158 |
| `cmp` | 7,485 | 27,417 |
| `jmp` | 6,092 | 28,345 |
| `add` | 3,960 | 20,375 |
| `je` | 3,772 | 22,632 |
| `pop` | 2,497 | 2,497 |
| `ret` | 2,497 | 2,497 |
| `jne` | 1,700 | 10,200 |
| `sub` | 1,553 | 8,517 |
| `imul` | 1,311 | 8,085 |
| `push` | 1,208 | 1,208 |
| `cmpq` | 1,100 | 5,500 |
| `movabs` | 884 | 8,840 |

The whole `mov` family (including `movq`, `movb`, `movabs`, `movsd`, and the
extension forms) is 1,373,636 instructions / 9,125,862 B, or **96.67%** of Nax
archive text. The base `mov` forms classify as:

| MOV form | Instructions | Bytes | Share of base `mov` |
|---|---:|---:|---:|
| Memory to register | 669,694 | 4,491,317 | 49.31% |
| Register to memory | 667,867 | 4,471,885 | 49.10% |
| Register to register | 18,437 | 55,286 | 0.61% |
| Immediate to register | 15,720 | 90,773 | 1.00% |

The two memory forms total **8,963,202 B = 94.95% of Nax archive text and 91.90%
of final `.text`**. This is the dominant code-size pool and the reason the
artifact cannot be reduced to 9.5 MiB with encoding peepholes alone.

### 3.3 Common sequences and frame overhead

The most common adjacent instruction pairs are:

| Pair | Count |
|---|---:|
| `mov, mov` | 1,339,770 |
| `lea, mov` | 12,241 |
| `mov, call` | 8,891 |
| `mov, lea` | 8,889 |
| `call, mov` | 6,345 |
| `mov, cmp` | 5,221 |
| `cmp, je` | 3,770 |
| `lea, lea` | 3,566 |
| `jmp, mov` | 2,679 |
| `pop, ret` | 2,497 |

Frame overhead is uniform: all 1,208 closures begin with `push %rbp` followed
by `mov %rsp,%rbp`; 1,032 also execute a `sub $...,%rsp`. The setup cost is
4,832 B for the push/move plus 4,128 B for the frame sub, **8,960 B total**.
The matching teardown is up to 5,160 B if every frame is fully unwound. Removing
these is behavior-visible because the frame pointer is part of Nax's stack
walking/backtrace contract; it was not attempted.

At the current object-section alignment of 8, the modeled per-closure padding
is 4,268 B. Forcing 16-byte alignment would add 8,828 B of padding; forcing
32-byte alignment would add 18,700 B. These are hypothetical alignment costs,
not savings.

### 3.4 Duplicate and near-duplicate bytes (report only)

The Week 7 live archive contains 49 groups of byte-identical whole closures,
representing **64,487 B** of redundant copies. Examples:

| Group | Bytes | Copies |
|---|---:|---:|
| `core.with_scroll_x` / `with_scroll_y` | 23,501 | 2 |
| `native.window_pointer_down` / `window_pointer_up` | 8,476 | 2 |
| `core.radio_group_step_index` / `tab_group_step_index` | 8,203 | 2 |
| `core.radio_group_edge_index` / `tab_group_edge_index` | 8,059 | 2 |
| `vec.grow` specializations | 304 | 7 |
| `utils.itos` specializations | 246 | 8 |

After normalizing immediates, addresses and branch targets, 101 closure groups
remain, representing **276,622 B** of near-duplicate text. The largest groups
are `scroll_limit_at` / `scroll_limit_x_at` / `scroll_viewport_at` (31,379 B x
3), `scrollbar_geometry_at` / `scrollbar_x_geometry_at` (31,764 B x 2), and
`with_scroll_x` / `with_scroll_y` (23,501 B x 2).

This is **report-only**. Unsafe ICF is prohibited: every live closure address is
present in `rt_fndef_data`, caller records store fndef indices, and folding two
closures would change function-pointer identity and caller/backtrace mapping.
The repeated 8-instruction window table is also report-only; its overlapping
gross count is not a foldable savings estimate.

## 4. Codegen opportunities and implementation

### 4.1 Candidate table

| Candidate | Code path | Estimate | Risk | Status |
|---|---|---:|---|---|
| 64-bit to 32-bit immediate move | `src/native/amd64.c`, `asm_mov()` -> `amd64_narrow_imm_move()` | 23,680 B `.text` measured | Low: exact zero-extension for non-negative <= `UINT32_MAX` | **Implemented** |
| LIR move elimination / coalescing fold | `src/lir.c`, AMD64 fold modeled on `src/native/arm64.c` | +16 B probe regression measured | Medium: disturbs existing linear-scan live ranges | Rejected, reverted |
| Branch relaxation to short forms | branch emission and fixups in `src/native/amd64.c` | 11,669 B theoretical ceiling (2,504 conditional and 551 `jmp` rel8-fit candidates) | Medium/high: label relaxation and relocation fixups | Not implemented |
| Frame-pointer/prologue removal | `amd64_native_fn_begin` / `amd64_native_fn_end` | 8,960 B setup + 5,160 B teardown ceiling | High: backtrace/stack-walk/ABI visible | Not implemented |
| Per-closure alignment change | section emission in `src/binary/arch/amd64.h` | 8,828 B / 18,700 B hypothetical padding at 16/32 B | Low risk but negative savings at current 8 B | Not implemented |
| Redundant load/store elimination | LIR lowering and register allocation | 788,120 B needed; 8.79% of 8,963,202 B stack traffic | High: codegen/register-allocation redesign | Not implemented |
| Constant/string duplication | Week 4 dedup; `.rodata` and `.nstrtable` | `.rodata` 31,668 B, `.nstrtable` 93,464 B after dedup | Low, but already harvested and bounded | Already active |
| Behavior-visible release mode | panic/backtrace/unwind metadata emission | `.eh_frame` only 52,268 B | High: removes user-visible diagnostics | Not measured |

### 4.2 The implemented peephole

The Week 8 change is in `src/native/amd64.c` only:

1. `size_peephole_active()` reads `NAX_SIZE_PEEPHOLE=1` once.
2. `amd64_narrow_imm_move()` accepts only an `LIR_OPCODE_MOVE` into a 64-bit
   register with an immediate that is either `UINT32 <= INT32_MAX` or
   `UINT64 <= UINT32_MAX`.
3. It selects the matching 32-bit register and rewrites the move as a 32-bit
   move. A 32-bit move zero-extends in x86-64, so for non-negative values the
   64-bit register contents are bit-identical. Negative values and values above
   `UINT32_MAX` are excluded because their 64-bit form is sign-extended or
   requires a full 64-bit immediate.
4. `asm_mov()` performs the substitution before emitting the move. The default
   path, with the switch unset, is unchanged.

Relaxing the opcode guard to every `asm_mov()` caller produced an
**identical Nax text total (9,416,438 B)** and archive size; the additional
`movabs` instructions are not emitted through an eligible `asm_mov()` path. The
more conservative `LIR_OPCODE_MOVE` guard was restored.

The move-elimination experiment was measured and rejected. On the small probe
program it grew the archive from 175,982 B to 175,998 B (+16 B) and
`buffer.len` from `0x11a` to `0x125` (+11 B), because linear-scan coalescing
already handles the ternary temporaries and the pre-fold disturbed live ranges.
It is not part of the shipped patch.

`clang-format` is not installed on this host. The edited file follows the
repository's `.clang-format` style manually (LLVM base, 4-space indent, zero
column limit); no formatting-only rewrite was made.

## 5. Measurements

### 5.1 Archive and final sizes

| Artifact | Week 7 | Week 8 | Delta |
|---|---:|---:|---:|
| `libmain.a` | 12,208,020 | 12,183,860 | -24,160 |
| Nax `.text.*` sections (1,208) | 9,440,180 | 9,416,438 | -23,742 |
| Final `.text` | 9,776,521 | 9,752,841 | -23,680 |
| Unstripped event-probe | 11,640,168 | 11,615,592 | -24,576 |
| Stripped event-probe | 10,774,168 | 10,749,592 | -24,576 |

The runtime archives used by both links are byte-identical (2,604,296 B,
sha256 `fa0ab406...`), so the delta is not confounded by a runtime rebuild.

### 5.2 Final section table

| Section | Week 7 | Week 8 | Delta |
|---|---:|---:|---:|
| `.text` | 9,776,521 | 9,752,841 | -23,680 |
| `.rodata` | 31,668 | 31,668 | 0 |
| `.eh_frame` | 52,268 | 52,268 | 0 |
| `.data.rel.ro` | 656 | 656 | 0 |
| `.data` | 621,672 | 621,672 | 0 |
| `.ndata` | 154,232 | 154,232 | 0 |
| `.nstrtable` | 93,464 | 93,464 | 0 |

Week 8 metadata values are unchanged from Week 7: `rt_fndef_count` 1,208,
`rt_caller_count` 7,814, `rt_rtype_count` 2,034, `rt_symdef_count` 446,
`rt_errset_count` 18, `rt_rtype_data` 162,720 B, `rt_symdef_data` 14,272 B and
`rt_fndef_data` 77,312 B. `rt_caller_data` still reports a pre-existing
162,720 B `st_size`; the logical size is 7,814 x 40 = 312,560 B.

### 5.3 Linker GC behavior

The final link reports 171 removed sections. All are native/C shim, runtime,
`.bss` or `.rodata` sections; **zero `libmain.a` sections were removed by
`ld --gc-sections`**. As in Week 7, the Nax closure/global liveness passes have
already omitted dead records before the link; the linker's job is to drop
unused native shims.

No Nax closure or global section was retained because of the new peephole. The
only linker warning is the pre-existing `acosw.S.o` missing `.note.GNU-stack`
warning.

### 5.4 Gap arithmetic

| Quantity | Bytes |
|---|---:|
| 9.5 MiB target | 9,961,472 |
| Week 8 stripped | 10,749,592 |
| **Remaining gap** | **788,120** |
| Week 7 gap | 812,696 |
| Closed by this slice | 24,576 (3.12% of the remaining gap) |
| 11.5 MiB stripped headroom | 1,309,032 |
| 11.5 MiB unstripped headroom | 443,032 |

## 6. Validation

### 6.1 Test suite

`nax test tests/tests.n` ran with all seven switches and
`NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`. Result:
**All 122 tests passed, 122/122, rc 0**. The log is
`raw/WEEK8-tests.log`.

### 6.2 Runtime smoke

| Check | Result |
|---|---|
| `event_linux_smoke.sh` on the final link | PASS, rc 0; GTK window 2097155 and X11 window 4194305 propagation PASS |
| `native_smoke.sh` on the rebuilt native counter | PASS, rc 0; 480x620 -> 560x360; non-empty expose framebuffer |
| desktop proxy under Xvfb | expected watchdog rc 124 after startup; stderr 0 B; GTK3 + GtkGLArea and monochrome color-emoji output |

No crash, missing symbol, or relocation failure was observed. The only linker
warning is the pre-existing executable-stack warning from `acosw.S.o`.

### 6.3 Default-output preservation

The Week 7 compiler and the Week 8 compiler both built
`examples/event_probe/event_probe.n` with every experimental switch unset, the
same `NAX_ROOT`, the same sectioned native archive and the same linker flags.
Both archives are **20,552,808 B**. All 186 PROGBITS/NOBITS section payloads
across 45 object members are byte-identical. Of 396 ELF sections, 351 are
byte-identical and the only 45 differences are each object's `.strtab`, whose
only change is the embedded STT_FILE temporary build path
(`/tmp/nax-build.XXXXXX/...`), not generated code or data.

## 7. Go/no-go for the 8-week 9.5 MiB target

**NO-GO.** The measured stripped artifact is 10,749,592 B, 788,120 B above
9,961,472 B. The Week 8 peephole closes 24,576 B, about 3.1% of the remaining
gap. The other safe encoding opportunities are small:

- branch relaxation ceiling: 11,669 B;
- frame setup/teardown ceiling: 14,120 B, but behavior-visible;
- alignment changes: negative at 16/32-byte layouts;
- constant/string duplication: already harvested by dedup.

The remaining gap is in code, not metadata. Week 8 `.text` alone is 9,752,841 B;
even removing every byte of `.ndata` (154,232 B), `.nstrtable` (93,464 B),
`.rodata` (31,668 B) and `.eh_frame` (52,268 B) would remove only 331,632 B and
still leave 456,488 B, and those removals are not sound or behavior-preserving.

Stack traffic is the real lever: 8,963,202 B of memory/register `mov` traffic
must shrink by **8.79%** to close the gap. That requires a codegen/register
allocation redesign, not another peephole. A behavior-visible release mode that
drops panic/backtrace/unwind metadata can remove at most 52,268 B of measured
`.eh_frame` and does not close the gap by itself. A Markdown package split has
an unmeasured ~0.25 MB upper bound (262,144 B); even at the full bound it leaves
at least 525,976 B.

The 11.5 MiB target is met on this Linux x86_64 artifact. No <=9.5 MiB result is
claimed, and no macOS measurement was made.

## 8. Blockers, confidence and unmeasured items

- **9.5 MiB is not met** on the runtime-valid Linux x86_64 event-probe.
- **The remaining gap is code-size bound.** `.text` is 90.73% of the stripped
  artifact; stack `mov` traffic alone is 91.90% of final `.text`.
- **The duplicate analysis is report-only.** Exact duplicates (64,487 B) and
  normalized near-duplicates (276,622 B) cannot be folded without violating
  function-pointer identity and fndef/caller indices.
- **`rt_caller_data` `st_size`** remains 162,720 B; only the logical
  `rt_caller_count * 40` size is meaningful. This is pre-existing and unchanged.
- **macOS, Windows and other non-Linux targets were not measured.** No number
  from those targets is claimed.
- **No unsafe ICF, feature removal or lowering cap was used.**
- **Confidence:** high for the link, section table, 122/122 tests and smoke
  results; medium for the static opcode/duplicate attribution (Week 7 archive
  disassembly); low for the codegen redesign estimate beyond the measured stack
  traffic ratio.

## 9. Reproduction and evidence index

| Artifact | Path |
|---|---|
| Cumulative compiler patch | `docs/evidence/binary-optimization-20261215/patches/nax-code-size.patch` |
| Cumulative patch sha256 | `81e967764741c6194ef360d09a76819823f91ed8c21d537628bfa9ad1ecba00b` |
| Week 8-only peephole patch | `docs/evidence/binary-optimization-20261215/patches/nax-size-peephole.patch` |
| Peephole patch sha256 | `1df5b66a2276ce9ae273215cab5fe72757c60a98932e04d72b93a1a5a98db960` |
| Reproduction commands | `docs/evidence/binary-optimization-20261215/raw/WEEK8-reproduction.txt` |
| Toolchain and switches | `docs/evidence/binary-optimization-20261215/raw/WEEK8-toolchain.txt` |
| Patch verification | `docs/evidence/binary-optimization-20261215/raw/WEEK8-patch-verify.txt` |
| Size and section table | `docs/evidence/binary-optimization-20261215/raw/WEEK8-sizes.txt` |
| Final section dump | `docs/evidence/binary-optimization-20261215/raw/WEEK8-final-sections.txt` |
| Link log and GC sections | `docs/evidence/binary-optimization-20261215/raw/WEEK8-link.log` |
| Per-closure table | `docs/evidence/binary-optimization-20261215/raw/WEEK8-closures.tsv` |
| Top 30 closures | `docs/evidence/binary-optimization-20261215/raw/WEEK8-top30.tsv` |
| Opcode histogram | `docs/evidence/binary-optimization-20261215/raw/WEEK8-opcodes.tsv` |
| MOV forms | `docs/evidence/binary-optimization-20261215/raw/WEEK8-mov-forms.tsv` |
| Common pairs | `docs/evidence/binary-optimization-20261215/raw/WEEK8-pairs.tsv` |
| Encoding candidates | `docs/evidence/binary-optimization-20261215/raw/WEEK8-encodings.txt` |
| Duplicate groups | `docs/evidence/binary-optimization-20261215/raw/WEEK8-duplicates.tsv` |
| Analysis scripts | `docs/evidence/binary-optimization-20261215/raw/WEEK8-text-analysis.py`, `WEEK8-encoding-analysis.py` |
| Test log and summary | `docs/evidence/binary-optimization-20261215/raw/WEEK8-tests.log`, `WEEK8-tests-summary.txt` |
| Smoke summary | `docs/evidence/binary-optimization-20261215/raw/WEEK8-smoke-summary.txt` |
| Default-output preservation | `docs/evidence/binary-optimization-20261215/raw/WEEK8-default-output.txt` |
| Runtime archive identity | `docs/evidence/binary-optimization-20261215/raw/WEEK8-runtime-identity.txt` |
| Remaining gap / go-no-go | `docs/evidence/binary-optimization-20261215/raw/WEEK8-remaining-gap.txt` |

The branch is `wzzc-dev/naxui-code-size`, created from `6bd75cd`. The evidence
is committed on that branch and draft PR #159
(https://github.com/wzzc-dev/naxui/pull/159) is open against `main`. PR #153,
#154, #157 and #158 were not merged.
