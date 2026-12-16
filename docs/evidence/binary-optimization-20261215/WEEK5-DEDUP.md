# NaxUI Week 5: productionized Nax string-table dedup

Measured on Linux x86_64 and a macOS x86_64 runner cross-targeting arm64 on
2026-12-16. The worktree is
`/home/chuang/orca/workspaces/NaxUI/strtable-dedup`, based on
`f652886` (`docs(evidence): measure compiler per-closure sections and GC blocker`).
The canonical compiler checkout at
`/home/chuang/Code/NaxUI/.toolchain/nax-src` was not modified. The patched
compiler was built by `scripts/bootstrap-nax.sh` into an isolated
`NAX_TOOLCHAIN_DIR`.

This week productionizes only the Week 4 metadata-string dedup lever. The
per-closure ELF-section experiment is not part of this patch. `strtable_put()`
now inserts every emitted string into `ct_startable_map`, keyed by a stable
heap copy, so identical metadata strings reuse the first table offset instead
of appending another copy.

## 1. Summary

- Patch: `scripts/patches/nax-strtable-dedup.patch`, changing only
  `utils/custom_links.h`. It is applied by both bootstrap scripts and included
  in `PATCH_SIGNATURE` and every `.toolchain` cache key.
- Dedup is the default. `NAX_STRTABLE_DEDUP=0` is a diagnostic A/B switch that
  preserves the old duplicate-appending behavior; it is not needed for normal
  builds.
- Linux `examples/event_probe`: `.nstrtable` shrank from 2,022,881 B to
  146,667 B. The stripped binary shrank from 18,899,888 B to 17,023,680 B
  (-1,876,208 B, -9.93%). The unstripped binary shrank from 19,908,224 B to
  18,032,008 B (-1,876,216 B).
- The 145,253 string instances collapse to 4,354 distinct strings, removing
  140,899 duplicate instances and 1,876,214 duplicate bytes. The first
  occurrence order is preserved, so every surviving string keeps the same
  content and NUL terminator.
- `nax test tests/tests.n` passed 122/122. `event_linux_smoke.sh`,
  `native_smoke.sh`, the desktop proxy, and the realloc stress test passed.
- The Linux stripped artifact is still 4,965,056 B above the 11.5 MiB
  (12,058,624 B) target. That Linux number is informational only; the owner's
  gate is the macOS arm64 same-suite benchmark artifact and is never
  substituted with Linux.
- The macOS arm64 gate now measures the complete 16-scenario
  `benchmarks/ui/ui.n` suite built by `benchmarks/ui/build-naxui-macos.sh`.
  With dedup, the linked artifact is 25,322,008 B and the `Apple strip -x`
  artifact is 25,200,504 B (24.033 MiB). The `NAX_STRTABLE_DEDUP=0`
  compatibility pair is 29,235,352 B linked / 29,113,856 B stripped, so dedup
  removes 3,913,352 B (-13.44%) from the stripped benchmark. The 11.5 MiB
  target is not met: the exact measured gap is 13,141,880 B (12.533 MiB).
- macOS arm64 `native_counter` is retained only as a clearly labeled optional
  metric: compatibility 27,062,544 B, dedup 23,479,424 B, a 3,583,120 B
  (-13.24%) reduction. It is not the owner's gate and its 11,420,800 B target
  gap is not used to claim or reject the benchmark target.

## 2. Patch and realloc safety

Patch path:

```text
scripts/patches/nax-strtable-dedup.patch
```

The patch changes only `utils/custom_links.h`. After the string is copied into
`ct_strtable_data` and `ct_strtable_len` is advanced, it inserts:

```c
char *dedup = getenv("NAX_STRTABLE_DEDUP");
if (!dedup || strcmp(dedup, "0") != 0) {
    char *stable_key = strdup(str);
    assertf(stable_key, "cannot allocate metadata string key");
    sc_map_put_s64(&ct_startable_map, stable_key, offset);
    assertf(!sc_map_oom(&ct_startable_map), "cannot grow metadata string map");
}
```

Week 4 initialized `ct_startable_map` and looked up `str`, but never inserted.
The map is content-keyed (`strcmp`), and `sc_map` stores the caller's pointer
rather than copying the key. A naive insertion of `str` or of
`ct_strtable_data + offset` would dangle after the table's `realloc`. The
`strdup` copy is therefore part of the fix, not an optimization detail.

Runtime semantics are unchanged:

- `ct_strtable_data` remains a contiguous NUL-terminated string table.
- `strtable_put()` returns the first offset for identical contents.
- Every metadata consumer still reads a valid NUL-terminated view through the
  returned offset. Only offsets and `ct_strtable_len` change.

The initial table capacity is 1,024 B and doubles on growth
(`utils/custom_links.h`). The stress test below forces nine doublings while
emitting duplicate function names, field names, relpaths, and type names. A
stale key pointer would either crash or fail to find the first copy after a
move and would be caught by the zero-duplicate assertion.

## 3. Bootstrap and cache wiring

`scripts/bootstrap-nax.sh` adds:

```text
NAX_STRTABLE_DEDUP_PATCH="scripts/patches/nax-strtable-dedup.patch"
```

to the `PATCHES` array after the Windows arena patch, and adds the same path to
`PATCH_SIGNATURE`. Rerunning the bootstrap on the isolated toolchain reports
`Nax is already bootstrapped`, so a restored toolchain cannot silently skip
the patch when the pin file carries the new signature.

`scripts/bootstrap-nax.ps1` has the equivalent
`Repair-NaxStrtableDedup` function, called after
`Repair-NaxWindowsArenaCrossRegion`, so the Windows bootstrap path applies the
same source change. `pwsh` is not installed in this Linux environment, so the
PowerShell path was reviewed against the patch but not executed locally.

The `.toolchain` cache keys in all three workflows are now `v5` and include
`scripts/patches/nax-strtable-dedup.patch` in `hashFiles(...)`:

- `.github/workflows/linux.yml` (`linux-tests`, `linux-native`)
- `.github/workflows/macos.yml` (`macos-binary-size`, `macos-native-apps`)
- `.github/workflows/windows.yml` (all three `.toolchain` caches)

## 4. Linux measurements

Toolchain:

| Item | Value |
|---|---|
| Nax pin | `weekly.2026.50` |
| Nax commit | `f19737caacc3a7aa270a74ae79ff0cd67fe79bce` |
| Tarball SHA-256 | `ace4a973...` (cached at `/tmp/nax-week5.hHU3Aj/toolchain/nax-weekly.2026.50.tar.gz`) |
| Bootstrap tree | `/tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src` |
| Compiler | that tree's `build/nax`, built by `scripts/bootstrap-nax.sh` |

The two binaries were built from the same source tree and with the same
`scripts/build-native.sh` invocation. Only `NAX_STRTABLE_DEDUP` differed:

```sh
export NAX_ROOT=/tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src

NAXUI_FORCE_REBUILD=1 NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/event_probe/event_probe.n \
    build-linux/binary-size/event-probe

NAXUI_FORCE_REBUILD=1 NAXUI_BUILD_SUPPORT_BINARIES=0 \
  NAX_STRTABLE_DEDUP=0 \
  ./scripts/build-native.sh examples/event_probe/event_probe.n \
    build-linux/binary-size-compat/event-probe

cp build-linux/binary-size/event-probe \
  build-linux/binary-size/event-probe.stripped
cp build-linux/binary-size-compat/event-probe \
  build-linux/binary-size-compat/event-probe.stripped
strip --strip-all build-linux/binary-size/event-probe.stripped \
  build-linux/binary-size-compat/event-probe.stripped
objcopy --dump-section .nstrtable=build-linux/binary-size/nstrtable.bin \
  build-linux/binary-size/event-probe
objcopy --dump-section .nstrtable=build-linux/binary-size-compat/nstrtable.bin \
  build-linux/binary-size-compat/event-probe
```

### 4.1 Binary size

| Artifact | Compat (`NAX_STRTABLE_DEDUP=0`) | Dedup (default) | Delta |
|---|---:|---:|---:|
| event-probe, unstripped | 19,908,224 B | 18,032,008 B | -1,876,216 B (-9.42%) |
| event-probe, `strip --strip-all` | 18,899,888 B | 17,023,680 B | -1,876,208 B (-9.93%) |

### 4.2 `.nstrtable` contents

| Metric | Compat | Dedup |
|---|---:|---:|
| Section bytes | 2,022,881 | 146,667 |
| String instances | 145,253 | 4,354 |
| Distinct strings | 4,354 | 4,354 |
| Duplicate instances | 140,899 | 0 |
| Duplicate bytes | 1,876,214 | 0 |

`len(compat) - len(dedup) = 1,876,214`, exactly the duplicate-byte total.
The dedup table's instance list equals the first-occurrence list of the compat
table, so the compression is order-preserving and content-preserving.

### 4.3 Section granularity

Archive A/B used the same bootstrap compiler and current repo root:

```sh
NAX_ROOT=/tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src \
  /tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src/build/nax build --archive \
    examples/event_probe/event_probe.n \
    -o /tmp/nax-week5.hHU3Aj/final-archives/compat/libmain.a

NAX_ROOT=/tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src \
  NAX_STRTABLE_DEDUP=0 \
  /tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src/build/nax build --archive \
    examples/event_probe/event_probe.n \
    -o /tmp/nax-week5.hHU3Aj/final-archives/dedup/libmain.a
```

Archive sizes were 20,553,868 B (compat) and 18,677,644 B (dedup), a
1,876,224 B reduction. Both archives have the same 45 member names in the same
order. Only `custom_links.n.o` carries `.ndata` and `.nstrtable`; every other
member has only `.text`/`.data`. All 45 members' `.text` and `.data` sections
are byte-identical between the pair (0 differences).

`custom_links.n.o` sections:

| Section | Compat size | Dedup size | Compat SHA-256 | Dedup SHA-256 | Identical |
|---|---:|---:|---|---|---|
| `.text` | 0 | 0 | `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855` | same | yes |
| `.data` | 61 | 61 | `aab1e6c0a28deb8a3b098abf4b1f55a64233474e15edcb56a4fb772b02909733` | same | yes |
| `.ndata` | 3,207,112 | 3,207,112 | `2540c64132094cf653f71be1817e9b86c82b1db4d8cc56db46310ac1a2bf92f2` | `decd2f5d5510a9bb9ef8b3f3eadbd04e77069e6fba8ea3f0343719362df8887d` | offset-only |
| `.nstrtable` | 2,022,881 | 146,667 | `a8d5baea666efdd08e1544074d51ccee0f80f397762b7a4bd056cfb61ad6323d` | `ed1acb7fe9410adfaf0267fe7e6cee37732a2b49ad0424169168dbd2727a0cbc` | changed by dedup |

`.ndata` is not byte-identical, and cannot be: it holds 64-bit string offsets
into the table, and removing duplicate bytes shifts those offsets. The
measured difference is exactly offset-only:

- 358,649 differing bytes, exactly 121,426 aligned 8-byte words (no partial
  word or unrelated byte changed).
- Every old value is a string offset in the compat table and every new value
  is a string offset in the dedup table.
- For all 121,426 changed words, the new value equals the order-preserving
  compression map of the old value (`old offset -> first-occurrence offset`),
  with 0 mismatches.

At the final linked-binary level, `.text` and `.data` hashes also shift because
the linker lays out later sections at different addresses after `.nstrtable`
shrinks; the object-level comparison above is the codegen-preservation check.
No instruction, data, or metadata value changed except string offsets.

## 5. Tests and runtime smoke

Realloc/duplicate stress test:

```sh
NAX_ROOT=/tmp/nax-week5.hHU3Aj/bootstrap-test/nax-src \
  ./tests/toolchain/strtable_dedup_test.sh
```

Result (rerun on 2026-12-16 against the same isolated patched compiler):

```text
strtable-dedup-test: reallocs=9 dedup_bytes=342784 dedup_instances=2174 dedup_distinct=2174 compat_bytes=809864 compat_instances=7946 compat_distinct=2174 compat_duplicates=5772
strtable-dedup-test PASS (functions=1500 total=1125750)
```

The test builds the same generated program with dedup and with
`NAX_STRTABLE_DEDUP=0`, requires identical stdout, verifies the reflected
140-character field name and generated total 1,125,750, requires zero
duplicates in the dedup table, requires duplicates in the compat table, and
requires at least eight table reallocs.

| Check | Result |
|---|---|
| `nax test tests/tests.n` | 122/122 passed |
| `strtable_dedup_test.sh` | PASS |
| `event_linux_smoke.sh` | GTK window 2097155 PASS; X11 window 4194305 PASS; overall PASS |
| `native_smoke.sh` | GTK3/GtkGLArea, GL 4.5 core, 480x620 -> 560x360 resize, non-empty expose; PASS |
| Desktop proxy (`examples/desktop/desktop.n`) | GTK3 initialized, stayed up 8 s under Xvfb, no crash markers; PASS |
| `bash -n` on changed shell scripts | PASS |
| Patch `patch -p1 --dry-run` on the pristine pin tarball | PASS, no offsets |

Desktop proxy log:

```text
native: GTK3 + GtkGLArea window backend (:114)
native: color-emoji state=monochrome font="" file=""
```

The proxy was launched under Xvfb and intentionally terminated by an 8-second
timeout (exit 124); it produced no segfault, assertion, or GTK error.

## 6. Binary-size gate and the 11.5 MiB target

### 6.1 Linux gate

`scripts/ci/check-binary-size.sh linux` builds the patched toolchain's
event-probe, strips a copy, dumps `.nstrtable`, requires zero duplicates,
requires the table to be below 192 KiB, writes
`test-results/binary-size/linux.json`, and ratchets against
`scripts/ci/binary-size-baseline.json`.

Recorded Linux baseline:

| Metric | Baseline | Tolerance |
|---|---:|---:|
| unstripped bytes | 18,032,008 | 262,144 |
| stripped bytes | 17,023,680 | 262,144 |
| `.nstrtable` bytes | 146,667 | 262,144 |

Local gate result:

```text
linux event-probe stripped ratchet PASS (delta=0 bytes)
linux .nstrtable ratchet PASS (delta=0 bytes)
linux event-probe unstripped ratchet PASS (delta=0 bytes)
linux size gate PASS
```

CI placement: `.github/workflows/linux.yml`, job `linux-native`, steps
`String-table dedup realloc test`, `Binary-size dedup gate`, and
`Upload binary-size evidence` (artifact `linux-binary-size-evidence`).

### 6.2 macOS gate

`.github/workflows/macos.yml`, job `macos-binary-size`, step
`Build benchmark suite and native counter with and without dedup`, followed by
`Enforce macOS benchmark binary-size gate`, runs on `macos-15-intel`.
`scripts/ci/build-macos-arm64-size.sh` cross-compiles the Cocoa support
objects with `xcrun clang -arch arm64`, then builds two complete
`benchmarks/ui/ui.n` artifacts with `benchmarks/ui/build-naxui-macos.sh`:
default dedup and `NAX_STRTABLE_DEDUP=0`. It also builds the optional
`native_counter` pair. Every output is checked with `file` for
`Mach-O 64-bit executable arm64`.

The size gate requires `NAXUI_BENCH_REQUIRE_STRIP=1`, so a build is never
silently measured as the linked executable when Apple `strip -x` fails. The
pinned `weekly.2026.50` bundled Darwin linker emits a Mach-O layout that Apple
`strip -x` rejects (`benchmarks/ui/issues/nax-weekly-2026-50-darwin-strip.md`),
so the size evidence sets `NAXUI_BENCH_SYSTEM_LD=1`. That option links the
unchanged Nax compiler output with Apple's `ld`, the same workaround documented
in the issue, and does not change compiler code or features. The normal
benchmark path remains on the bundled linker.

`scripts/ci/check-binary-size.sh macos` measures `macos_ui_benchmark`, not
`native_counter`. It uses `otool -l` plus `scripts/ci/macho_size_evidence.py`
to record the linked and stripped bytes, SHA-256, section sizes, and
`.nstrtable` instance metrics, then writes
`test-results/binary-size/macos.json` and raw `macho/` evidence for the
following `Upload binary-size evidence` step.

The absolute 11.5 MiB gate is enforced only when the recorded baseline has
`target_met: true`; otherwise the job fails closed on any ratchet regression
and prints the exact gap without claiming the target. The baseline now records
the measured benchmark artifact:

| `macos_ui_benchmark` field | Value |
|---|---:|
| linked bytes | 25,322,008 |
| `Apple strip -x` bytes | 25,200,504 |
| `.nstrtable` bytes | 151,315 |
| tolerance | 131,072 |
| historical bytes | 13,673,431 |
| target bytes | 12,058,624 |
| `target_met` | false |

### 6.3 macOS measurement

The measurement used `macos.yml` run
[`49691061844`](https://github.com/wzzc-dev/naxui/actions/runs/49691061844),
job `153064772682` (`macos-15-intel`), artifact `16951607661`
(`macos-binary-size-evidence`). The checkout was the PR merge commit
`7282a99cb26cf65d4e4f31abe8382d063fed5edd`; the compiler was the checksum-pinned
`weekly.2026.50` source build with all five bootstrap patches, and the runner
cross-targeted arm64 from macOS x86_64. `file` and `otool -l` confirmed all
four benchmark outputs are `Mach-O 64-bit executable arm64`.

Exact build commands (the artifact's `build-commands.txt` records the expanded
runner paths):

```sh
NAXUI_BENCH_SYSTEM_LD=1 \
NAXUI_BENCH_LINKED_OUTPUT=build-macos/binary-size/ui-benchmark.linked \
NAXUI_BENCH_REQUIRE_STRIP=1 \
./benchmarks/ui/build-naxui-macos.sh build-macos/binary-size/ui-benchmark

NAX_STRTABLE_DEDUP=0 \
NAXUI_BENCH_SYSTEM_LD=1 \
NAXUI_BENCH_LINKED_OUTPUT=build-macos/binary-size/ui-benchmark-nodedup.linked \
NAXUI_BENCH_REQUIRE_STRIP=1 \
./benchmarks/ui/build-naxui-macos.sh build-macos/binary-size/ui-benchmark-nodedup
```

Artifact: complete 16-scenario `benchmarks/ui/ui.n` suite; build script
`benchmarks/ui/build-naxui-macos.sh`; stripped state is Apple `strip -x`.

| Artifact | Compat (`NAX_STRTABLE_DEDUP=0`) | Dedup (default) | Delta |
|---|---:|---:|---:|
| benchmark suite, linked | 29,235,352 B (27.881 MiB) | 25,322,008 B (24.149 MiB) | -3,913,344 B (-13.39%) |
| benchmark suite, `strip -x` | 29,113,856 B (27.765 MiB) | 25,200,504 B (24.033 MiB) | -3,913,352 B (-13.44%) |

The stripped artifact's SHA-256 values are
`c544520ebb20d155db3cac0e2ac322d83c8062a85e92a11dc74dc4ad97006acc`
for dedup and
`41d949d918060a0b358baa6b843254661da03de966700dd20f1d1ee7df5e4a4b`
for compat. The linked SHA-256 values are
`74b29524180571a60a05dde447e39487213798ab084518668a713b3c17c5291a`
and
`b1a6e3f25a42ede4b5afad6d42fd803230b3abf236c27bc2671e8aaeebf24f93`,
respectively.

The final gate output was:

```text
macOS benchmark linked ratchet PASS (delta=0 bytes)
macOS benchmark stripped ratchet PASS (delta=0 bytes)
macOS benchmark .nstrtable ratchet PASS (delta=0 bytes)
macOS absolute 11.5 MiB gate not enforced by baseline; exact gap printed above
macOS benchmark size gate PASS
```

An earlier recording run, `49686247006`, reproduced the same bytes and
section metrics; its only failure was the expected fail-closed check while
`macos_ui_benchmark` still had zero baseline fields.

Section sizes from `otool -l`:

| Section | Dedup | Compat | Observation |
|---|---:|---:|---|
| `.text` | 16,191,584 | 16,191,584 | same size; SHA differs because offsets are embedded in generated code |
| `.data` | 65,493 | 65,493 | same size and SHA |
| `.ndata` | 7,329,840 | 7,329,840 | same size; SHA differs because string offsets change |
| `.nstrtable` | 151,315 | 4,037,622 | dedup removes 3,886,307 B |

`.nstrtable` contents:

| Metric | Compat | Dedup |
|---|---:|---:|
| Section bytes | 4,037,622 | 151,315 |
| String instances | 314,052 | 4,470 |
| Distinct strings | 4,470 | 4,470 |
| Duplicate instances | 309,582 | 0 |
| Duplicate bytes | 3,886,307 | 0 |

The size difference from the historical baseline was:

| Metric | Value |
|---|---:|
| Historical 13.04 MiB baseline | 13,673,431 B |
| Measured stripped benchmark | 25,200,504 B |
| Measured minus historical | +11,527,073 B (+84.30%, +10.993 MiB) |
| 11.5 MiB target | 12,058,624 B |
| Measured target gap | 13,141,880 B (12.533 MiB) |
| `target_met` | false |

The archived 2026-12-13 run log records 13,672,688 B for its artifact; the
owner's exact 13.04 MiB conversion is 13,673,431 B. The 743 B difference is
the report's MiB rounding and the gate uses the owner's exact value.

The historical number came from `e0516db` plus local performance patches,
Nax `weekly.2026.51`, and a Mac mini. The current measurement is the PR merge
of this branch into current `main`, the pinned patched `weekly.2026.50` source
build, and a cross-targeting Intel runner. That means the 11,527,073 B
historical delta includes source and toolchain drift; only the dedup/compat
pair isolates this patch. The gate baseline is the measured current artifact,
so a future size regression fails the ratchet even though the absolute 11.5
MiB target remains unmet and is reported, not passed.

The optional `native_counter` metric was also measured and remains
non-gating:

| Artifact | Compat (`NAX_STRTABLE_DEDUP=0`) | Dedup (default) | Delta |
|---|---:|---:|---:|
| `native_counter`, arm64, linked | 27,062,544 B (25.809 MiB) | 23,479,424 B (22.392 MiB) | -3,583,120 B (-13.24%) |

The native_counter dedup size exactly matched the native arm64 CI build in run
`49670037626`, job `152991401327`, validating the cross-host size comparison.
Its 11,420,800 B gap to 12,058,624 B is optional evidence only.

Linux versus the macOS target, for bookkeeping only:

| Metric | Value |
|---|---:|
| Linux stripped event-probe | 17,023,680 B |
| 11.5 MiB target | 12,058,624 B |
| Linux gap | 4,965,056 B (4.735 MiB) |

## 7. CI jobs and artifacts

| Platform | Workflow/job | Step | Artifact | Enforcement |
|---|---|---|---|---|
| Linux | `linux.yml` / `linux-native` | `String-table dedup realloc test` | - | test failure |
| Linux | `linux.yml` / `linux-native` | `Binary-size dedup gate` | `linux-binary-size-evidence` | event-probe duplicate/zero checks plus ratchet; explicitly not the macOS gate |
| macOS | `macos.yml` / `macos-binary-size` | `Build benchmark suite and native counter with and without dedup` | `macos-binary-size-evidence` | benchmark artifact, arm64 identity, strip-required, dedup-must-shrink, size ratchet; absolute target only when recorded as met |
| macOS | `macos.yml` / `macos-binary-size` | `Enforce macOS benchmark binary-size gate` | `macos-binary-size-evidence` | measures `macos_ui_benchmark`, not `native_counter`; prints exact 13,673,431 B and 12,058,624 B deltas |
| Windows | `windows.yml` | bootstrap | - | patch and v5 cache key |

The Linux, macOS, and Windows workflows rebuild the patched compiler on a cache
miss.
The cache key includes the patch bytes, and the bootstrap pin file includes
`PATCH_SIGNATURE`, so a restored `.toolchain` from the four-patch compiler is
not accepted.

## 8. Remaining unmeasured work

- Optional macOS arm64 `event-probe` before/after. It was not built in this
  measurement and is not used for the benchmark gate.
- Reducing the measured complete-suite benchmark by 13,141,880 B to meet the
  11.5 MiB target. The current gate reports that gap but cannot enforce a
  target the artifact does not meet.
- Rebuilding the historical `e0516db` artifact on the current pinned compiler
  to isolate source/toolchain drift from the dedup A/B. The historical
  13.04 MiB value was not re-measured here.
- Windows bootstrap execution. The PowerShell repair was reviewed but not
  run because `pwsh` is unavailable; the Linux bootstrap path, which shares
  the same patch file and signature, was executed.
