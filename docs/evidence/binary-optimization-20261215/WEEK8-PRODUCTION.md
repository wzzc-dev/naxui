# Week 8: production compiler size/liveness stack

Date: 2026-12-16

Base: `dc52869` (`ci(macos): use macos-15 arm64 for size gate`)

Branch: `wzzc-dev/naxui-compiler-prod`

Draft PR: https://github.com/wzzc-dev/naxui/pull/160

This work productionizes the four runtime-valid compiler experiments from
Weeks 4-7 as one cumulative toolchain patch and enables that stack only in
NaxUI release build environments. The compiler source remains default-off. The
benchmarks/ui size gate is not claimed here without the macOS benchmark
artifact; the Linux numbers below are different artifacts and are reported
separately.

## Patch layout

| Item | Value |
| --- | --- |
| Production patch | `scripts/patches/nax-compiler-liveness.patch` |
| SHA-256 | `5c1155bd5902a8b56e7fb9b289d73b106694469e52e6b730fdbc58657c4e23ee` |
| Diffstat | 10 files, 663 insertions, 35 deletions |
| Source pin | Nax `weekly.2026.50`, commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce` |
| Prerequisite patches | `nax-float-constant-key`, `nax-windows-int64-fold`, `nax-windows-rename-replace`, `nax-windows-arena-cross-region` |
| Supersedes | `scripts/patches/nax-strtable-dedup.patch` (removed) |

The cumulative patch touches `utils/custom_links.h` once. It contains the
Week 4 per-closure sections and string-table dedup, Week 5 fndef/caller
liveness, Week 6 rtype/transient-ndata isolation, Week 7 per-global sections
and the closure/global mutual fixed point, and the optional Week 8 AMD64 code
size peephole.

Verification on a pristine `weekly.2026.50` source copy:

- `patch -p1` applies every hunk cleanly.
- `git apply -p1` also applies cleanly, including outside a Git checkout, which
  is the path used by `scripts/bootstrap-nax.ps1`.
- On Windows, `scripts/bootstrap-nax.ps1` normalizes the patch and its ten
  target files to LF before the strict `git apply --check` and apply. This
  keeps a CRLF checkout from failing on line endings; a genuine content
  mismatch still aborts the bootstrap.
- The patch still applies cleanly after the four existing Windows patches.

The cumulative patch starts from the Week 8 combination at `e0776f0` but does
not contain or depend on the in-flight benchmarks/ui artifact fix commits.

## Switches and build defaults

The compiler reads these switches at build initialization. Every liveness
switch is default-off in compiler source:

| Switch | Compiler default | NaxUI release default | Effect |
| --- | ---: | ---: | --- |
| `NAX_ELF_FUNCTION_SECTIONS` | 0 | 1 | One ELF text section per closure |
| `NAX_FNDEF_LIVENESS` | 0 | 1 | Reachable-closure pruning |
| `NAX_RTYPE_LIVENESS` | 0 | 1 | Keep transient reflection data out of final metadata |
| `NAX_GLOBAL_LIVENESS` | 0 | 1 | Reachable-global pruning plus the mutual fixed point |
| `NAX_ELF_GLOBAL_SECTIONS` | 0 | 1 | One ELF data section per live global |
| `NAX_SIZE_PEEPHOLE` | 0 | 1 | AMD64 zero-extending immediate move narrowing |

String-table dedup is no longer a switch in the production patch: it is
default-on because the pinned production compiler already carried that fix.
`NAX_STRTABLE_DEDUP=0` remains the diagnostic escape hatch for the unpinned
append-only behavior.

`naxui_configure_compiler_liveness()` in `scripts/lib.sh` owns the one opt-out:

- `NAXUI_COMPILER_LIVENESS=1` (default) exports all six switches as `1`;
- `NAXUI_COMPILER_LIVENESS=0` forces all six switches to `0`, so an inherited
  per-switch value cannot re-enable pruning;
- individual switches may still be overridden for experiments.

`scripts/build-native.sh`, `scripts/build-native-macos.sh`,
`scripts/build-native.ps1`, and `benchmarks/ui/build-naxui-macos.sh` all inherit
the shared defaults. `scripts/test-nax.sh`, `scripts/test-nax-macos.sh`, and
`scripts/test-nax.ps1` force `NAXUI_COMPILER_LIVENESS=0`; `nax test` and the
pinned compiler build never enable liveness.

## Native archive closure-root guard

`scripts/ci/check-native-closure-roots.py` runs before each liveness-enabled
native or benchmarks/ui link. It rebuilds the same Nax source with all six
switches off and dedup off, then intersects:

- undefined symbols in the native archive/object inputs; with
- symbols defined by the unpruned Nax control archive.

Any overlap aborts the build and prints the offending symbols. This is the
static safety check for a future native archive that references a closure or
global that fndef/global liveness can drop.

Pinned roots:

- `main` (the program entry);
- every `#linkid` closure, on every target, because native code can call that
  linker name directly;
- runtime-retained globals and ordinary reachable closure/global references
  discovered by the fixed point.

Dynamic-lookup boundary: native code may load system/native libraries
dynamically, but it may not look up a Nax closure name with `dlsym`/`dlopen`.
Those lookups are not visible to static undefined-symbol analysis and are
unsupported for the liveness stack. The guard's control archive is cached by
compiler hash, source-tree contents, and target.

The guard is wired into the Linux, macOS, and Windows native build scripts and
benchmarks/ui. A Linux CI step runs
`tests/toolchain/native_closure_guard_test.sh`, which covers
both directions: a native reference to a Nax definition exits 1 and names the
symbol; a reference to libc `strlen` exits 0.

## Linux measurements

Host/toolchain:

| Item | Value |
| --- | --- |
| Host | Linux x86_64 |
| Patched compiler SHA-256 | `5a9a72c659c6650b2fc3b7e655f1a782dd9d5875346e2d778f0cf8168ad99409` |
| Patched runtime SHA-256 | `e9ae985d275c29fd6b16bcb76fc4006a1b207dbfaaa2ddfd7b8ef4086491cc81` |
| Patched runtime size | 2,445,188 B |
| Canonical-equivalent compiler SHA-256 | `c415920e571b824c378fc864c0a13ab5e522000d537825cc8640b9fcf48fa9b5` |

Archives built with all six switches off from the cumulative patch and from a
canonical compiler were identical at section granularity: 45/45 archive
members, 171/171 section payloads identical. Full archive hashes differ only
because compiler and temporary paths are embedded in the archive.

### File size

These are file bytes, not virtual mappings or RSS.

| Artifact | Variant | Unstripped | Stripped | Stripped delta |
| --- | --- | ---: | ---: | ---: |
| `examples/native_counter` | liveness | 12,132,152 B (11.570 MiB) | 11,248,000 B (10.727 MiB) | -6,117,464 B (-35.22%) |
| `examples/native_counter` | canonical | 18,377,368 B (17.526 MiB) | 17,365,464 B (16.561 MiB) | baseline |
| Week 7 idle release counter | liveness | 12,215,480 B (11.649 MiB) | 11,321,592 B (10.797 MiB) | -6,127,704 B (-35.12%) |
| Week 7 idle release counter | canonical | 18,470,688 B (17.615 MiB) | 17,449,296 B (16.642 MiB) | baseline |
| `examples/event_probe` proxy | liveness | 11,649,888 B (11.110 MiB) | 10,774,176 B (10.275 MiB) | -6,249,448 B (-36.71%) |
| `examples/event_probe` proxy | canonical | 18,032,160 B (17.197 MiB) | 17,023,624 B (16.234 MiB) | baseline |

`size -A` attribution for the native counter:

| Section | Liveness | Canonical |
| --- | ---: | ---: |
| `.text` | 10,225,228 B | 13,005,132 B |
| `.ndata` | 159,192 B | 3,278,352 B |
| `.nstrtable` | 96,540 B | 148,029 B |

### Loaded image and resident memory

Week 7 idle release counter, run 1. Virtual bytes are mapping extents; resident
bytes are the `Rss:` values for the executable's image mappings.

| Mapping | Liveness virtual | Canonical virtual | Liveness resident | Canonical resident |
| --- | ---: | ---: | ---: | ---: |
| image `r-xp` | 10,044 KiB | 12,760 KiB | 5,692 KiB | 6,552 KiB |
| image `rw-p` | 896 KiB | 4,164 KiB | 784 KiB | 1,076 KiB |

The executable mapping delta is -860 KiB resident `r-xp` and -292 KiB resident
`rw-p`. The large virtual `bss` reservation is `NOBITS` and is not counted as
file bytes.

### Idle RSS, three runs

Same Week 7 idle release counter, idle after startup. The 29,696 KiB
(29 MiB) gate is shown for visibility and is not a release gate in this
experiment.

| Variant | Run 1 | Run 2 | Run 3 | Mean | Median | Worst | Gap to 29,696 KiB (mean/worst) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| liveness | 30,196 KiB | 30,332 KiB | 30,364 KiB | 30,297.3 KiB | 30,332 KiB | 30,364 KiB | 601.3 / 668.0 KiB |
| canonical | 31,588 KiB | 31,356 KiB | 31,464 KiB | 31,469.3 KiB | 31,464 KiB | 31,588 KiB | 1,773.3 / 1,892.0 KiB |

Liveness lowers mean idle Rss by 1,172.0 KiB (3.72%) versus the canonical
compiler and remains 1,170.0 KiB below the Week 7 candidate baseline
(31,467.3 KiB). It does not meet the separate 29,696 KiB visibility target.

The Linux event-probe is a proxy only. It is not the owner's benchmarks/ui
gate and none of these Linux numbers are substituted for that gate.

## Validation

- Nax suites: **25/25 suites passed, 426/426 tests passed** with the patched
  compiler and liveness forced off. Shards: A 161, B 123, C 142 tests.
  `dc52869` and `docs/capabilities.md` contain 426 tests, not the 431 tests
  named in the task; 431 is not present at this base and no test was skipped or
  invented.
- String-table dedup regression: PASS. `reallocs=9`, dedup 342,784 B / 2,174
  instances / 2,174 distinct; compat 808,365 B / 7,946 instances / 5,772
  duplicates.
- Switch-unset section identity: PASS, 45/45 members and 171/171 section
  payloads identical to the canonical compiler.
- Native closure-root guard test: PASS. Negative case overlap 0; positive case
  exited 1 and named `native_guard_probe`.
- Existing native archive check: native undefined 150/152, Nax defined
  5,101/5,143, overlap 0.
- Native smoke: PASS on GTK3 + GtkGLArea, GL 4.5, non-empty framebuffer before
  and after resize.
- Event smoke: PASS for GTK and X11 event propagation.
- GPU capacity smoke: PASS; overflow is counted, diagnosed once, and summarized.
- IME/a11y smoke: PASS; GTK preedit/commit and X11 `_NAXUI_A11Y` verified,
  including status/textbox/button roles. Real input-method injection was not
  exercised.
- PNG identity: PASS. Liveness and canonical counter snapshots are
  byte-identical, SHA-256
  `8b28b757af6395544620e0b6a69d0dd8e3d646bd3a3ec03b13c7387df55003cb`.
- Linux binary-size gate (`scripts/ci/check-binary-size.sh linux`): PASS.
  Event-probe stripped 10,774,176 B; `.nstrtable` 93,437 B, 2,951 instances,
  2,951 distinct, 0 duplicates.
- Windows CI: bootstrap and `tests and CLI` passed in run 49718142225 after
  the CRLF fix. `tests and CLI` includes the developer CLI `--build-only
  counter` path that previously failed with the StrictMode error
  `The property 'ExitCode' cannot be found on this object.` Commit `a66f18f`
  keeps the guard's stdout on the host and captures the guard exit explicitly;
  a local `pwsh` 7.4.6 parse plus strict-mode pipeline test passed. The Windows
  native build job was cancelled before completion in that run, so Windows size
  and RSS remain unmeasured and no Windows native-build pass is claimed.
- Linux CI shard A was killed externally three times: exit 137 in run
  49713180847, then exit 143 with `The runner has received a shutdown signal`
  in both attempts of run 49718142224. None was a test assertion failure. The
  failing `tests/tests.n` suite passed locally 122/122 with the patched compiler
  and liveness forced off; all other Linux jobs in run 49718142224 passed.

## benchmarks/ui gate status

The gate is the macOS `benchmarks/ui/ui.n` artifact measured by the
`macos-ui-benchmark-size` job, built with the production switches and processed
with Apple `strip -x`. It is not the Linux event-probe or native_counter
artifact.

CI run:
https://github.com/wzzc-dev/naxui/actions/runs/49713181065/job/153138633302

Host: macOS 15.8.3 on arm64, Xcode 16.4. Branch commit `3f26adc`.

| Variant | Bytes | MiB | Strip status |
| --- | ---: | ---: | --- |
| production liveness switches | 14,833,720 | 14.147 | Apple `strip -x` succeeded |
| canonical compiler behavior | 25,608,768 | 24.422 | Apple `strip -x` failed; value is the linked artifact |

The liveness artifact is **10,775,048 B (10.276 MiB, 42.08%) smaller** than the
canonical linked artifact. The canonical number is not a stripped-to-stripped
baseline:
Apple strip rejected it with
`fatal error: file not in an order that can be processed (data in code info out of place)`.
That is a Mach-O linkedit ordering failure when local symbols are present; it
reproduces with every liveness switch off, so it is independent of the liveness
switch values and is not a liveness runtime failure. No crash or relocation
error occurred in the successful run.

Canonical-strip caveat for the ratchet: the liveness artifact is stripped,
while the canonical side is the linked artifact. A stripped-only comparison
against the older canonical baseline figure of 25,200,504 B therefore does not
use a consistent strip path. The baseline must be produced by the same Apple
`strip -x` flow, or both sides must be left unstripped, before that comparison
can drive a size ratchet. The liveness artifact's 14,833,720 B is still a valid
measured stripped size.

Historical benchmarks/ui artifact: 13,673,431 B = 13.04 MiB. The liveness
artifact is **1,160,289 B (1.107 MiB, 8.49%) larger** than that historical
stripped artifact, so the production stack does not beat the historical
baseline on macOS.

| Gate | Bytes | Status |
| --- | ---: | --- |
| 11.5 MiB | 12,058,624 | **not met**; 14,833,720 B, gap 2,775,096 B (2.647 MiB) |
| 9.5 MiB | 9,961,472 | **not met**; 14,833,720 B, gap 4,872,248 B (4.647 MiB) |

Both gates fail on the actual benchmark artifact. Neither gate is claimed.

The gate is measured by the `macos-ui-benchmark-size` CI job, which builds
`benchmarks/ui/ui.n` with the switches, applies Apple `strip -x`, uploads
`test-results/ui-benchmark-size/macos.json`, and records the canonical build
for comparison. No local macOS runner is available here, so no local macOS
size is claimed. The next lever is Mach-O per-function/per-global sections
plus `-dead_strip` or native archive dead stripping. The current liveness
switches prune reachable closures, globals, and transient metadata, but the
ELF-only section switches do not give the Mach-O linker one section per
function/global, so unreachable machine code and read-only data remain. The
Week 8 AMD64 peephole and ELF global-section work must not be credited as a
macOS result.

## Unmeasured and blockers

- Windows was not measured locally; no PowerShell runner is available in this
  environment. The Windows build script has the same opt-out and guard wiring,
  but this branch does not claim Windows size or RSS. The Windows bootstrap
  now applies the cumulative patch line-ending-safely; the bootstrap step
  passed in CI after the CRLF fix.
- The macOS benchmarks/ui artifact still misses both size gates. The remaining
  gap is 2,775,096 B to 11.5 MiB and 4,872,248 B to 9.5 MiB.
- The first macOS size attempt aborted with exit 134 because
  `benchmarks/ui/build-naxui-macos.sh` omitted `native/image.c`, leaving
  `_naxui_image_acquire` undefined. Commit `c45bb5f` links `image.o` and adds
  it to the guard inputs; the successful rerun produced both benchmark
  artifacts and showed no liveness crash or relocation failure.
- The macOS `native apps` job failed at its separate native_counter dedup gate
  because `scripts/ci/binary-size-baseline.json` has no macOS
  native_counter baseline: `macOS native_counter baseline is not recorded;
  refusing to pass an unmeasured gate`. That baseline file is owned by the
  in-flight benchmark-artifact fix and was not edited here. The measured
  macOS native_counter was 13,583,856 B (12.955 MiB), 1,525,232 B above 11.5
  MiB. This is a native_counter proxy failure, not the benchmarks/ui gate.

## Owner decisions left

- Decide whether to fund the Mach-O per-function/per-global section and
  `-dead_strip` follow-up or accept the current macOS size result. The current
  production stack does not meet either 11.5 MiB or 9.5 MiB.
- Decide whether the release ratchet should use the 13.04 MiB historical
  artifact or the 11.5/9.5 targets; the liveness artifact is 8.49% larger than
  the historical stripped artifact.
- Establish a consistent canonical strip path before using the 25,200,504 B
  baseline as a ratchet; the measured canonical side is currently unstripped
  because Apple `strip -x` rejects it.
- Decide whether Windows size and RSS should become a gate. They remain
  unmeasured, and the Windows native build job did not complete in this run.
