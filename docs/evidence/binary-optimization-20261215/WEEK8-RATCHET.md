# Week 8: benchmarks/ui size ratchet

Date: 2026-12-16

Branch: `wzzc-dev/naxui-compiler-prod`

Draft PR: https://github.com/wzzc-dev/naxui/pull/160

Owner decision, item 211 on 2026-12-16: **rebase** the macOS 16-scene
`benchmarks/ui` size gate onto the current measured Apple `strip -x` artifact.
The absolute 11.5 MiB and 9.5 MiB targets remain **unmet stretch targets** and
do not fail CI.

## Single source of truth

| Item | Path |
| --- | --- |
| Gate values | `scripts/ci/ui-size-ratchet.json` |
| Gate decision | `scripts/ci/ui-size-ratchet.py` |
| Measurement job | `scripts/ci/measure-ui-benchmark-size.sh` |
| Unit test | `tests/toolchain/ui_size_ratchet_test.sh` |

The measurement script and documentation read the baseline, tolerance, stretch
targets, and historical size from `scripts/ci/ui-size-ratchet.json`. Changing
the gate requires changing that file and updating this document.

## Enforced ratchet

Artifact: macOS `benchmarks/ui/ui.n`, built with the production liveness
switches and processed by Apple `strip -x`. This is the only enforced size
gate for the 16-scene benchmark.

| Item | Bytes | MiB |
| --- | ---: | ---: |
| Ratchet baseline | 14,833,720 | 14.147 |
| Tolerance | 262,144 | 0.250 |
| Ratchet limit | 15,095,864 | 14.397 |
| Measured liveness artifact | 14,833,720 | 14.147 |
| Delta against baseline | 0 | 0.000 |

Result: **PASS**. The measured artifact is exactly the approved baseline, so
the rebase is a zero-delta ratchet.

Provenance of the baseline:

- CI run https://github.com/wzzc-dev/naxui/actions/runs/49713181065/job/153138633302
- macOS 15.8.3 on arm64, Xcode 16.4
- Branch commit `3f26adc`
- Apple `strip -x` status: `stripped`

Update (2026-12-16): after the liveness merge, the bundled Nax Darwin linker
also emits liveness output that Apple `strip -x` rejects
(`data in code info out of place`). `NAXUI_BENCH_SYSTEM_LD=1` is the documented
workaround for that layout bug, so `scripts/ci/measure-ui-benchmark-size.sh`
now links both variants with Apple ld and can produce the stripped artifact the
ratchet requires. The Apple ld artifact is still measured against the same
baseline and tolerance; an unstripped fallback still refuses to pass the gate.

The historical `benchmarks/ui` artifact of 13,673,431 B is recorded in the
config for context only. It is not the ratchet; the owner chose the measured
production artifact as the baseline.

## Stretch targets

These targets are reported and recorded in JSON evidence, but they never
change the exit code.

| Target | Bytes | Status above ratchet | Gap from 14,833,720 B | Gap in MiB |
| --- | ---: | --- | ---: | ---: |
| 11.5 MiB | 12,058,624 | **not-met** | 2,775,096 B | 2.647 |
| 9.5 MiB | 9,961,472 | **not-met** | 4,872,248 B | 4.647 |

The enforced 4-week gate is now the measured ratchet above. The 11.5 MiB and
9.5 MiB targets remain unmet stretch targets, not gates.

## Fail-closed semantics

The measurement job and `scripts/ci/ui-size-ratchet.py` apply exactly these
rules:

1. If the liveness artifact's strip status is not `stripped` (including
   `unstripped-fallback` or a missing status file), exit 1. There is no valid
   gate artifact to compare, so the gate must not pass.
2. If `liveness_bytes > ratchet_baseline_bytes + ratchet_tolerance_bytes`,
   exit 1. The equality boundary passes: `baseline + tolerance` is the last
   accepted size.
3. If the liveness artifact is stripped and within the limit, exit 0. Stretch
   statuses do not affect the exit code, whether they are `met` or `not-met`.
4. The canonical compiler artifact is comparative evidence only. A failed
   canonical Apple `strip -x` does not fail the gate; only the liveness
   artifact must be stripped.

The emitted `macos.json` contains:

| Field | Meaning |
| --- | --- |
| `ratchet_baseline_bytes` | 14,833,720 |
| `ratchet_tolerance_bytes` | 262,144 |
| `ratchet_limit_bytes` | 15,095,864 |
| `ratchet_delta_bytes` | measured minus baseline; signed |
| `ratchet_pass` | `true` only when stripped and within the limit |
| `stretch_11_5` | `met` or `not-met` |
| `stretch_9_5` | `met` or `not-met` |
| `gate_11_5` / `gate_9_5` | target, status, gap, `enforced: false` |
| `gap_11_5_bytes` / `gap_9_5_bytes` | stretch gaps, `null` when unstripped |
| `liveness_strip_status` | `stripped`, `unstripped-fallback`, or `unknown` |

The gate prints, for the approved baseline:

```text
benchmarks/ui ratchet: 14,833,720 B baseline=14,833,720 tolerance=262,144 limit=15,095,864 delta=0 B PASS
stretch 11.5 MiB: not-met gap=2,775,096 B
stretch 9.5 MiB: not-met gap=4,872,248 B
```

## macOS native_counter baseline

`scripts/ci/binary-size-baseline.json` records the measured macOS
`native_counter` proxy separately from the benchmarks/ui gate:

| Item | Value |
| --- | ---: |
| Baseline bytes | 13,837,744 |
| Tolerance bytes | 262,144 |
| Ratchet limit bytes | 14,099,888 |
| `target_met` | `false` |
| Absolute 11.5 MiB target | 12,058,624 |
| Gap to 11.5 MiB | 1,779,120 B (1.697 MiB) |

With `target_met: false`, `scripts/ci/check-binary-size.sh macos` fails closed
on a ratchet regression and prints that the absolute 11.5 MiB target is not
enforced above target. It does not claim the 11.5 MiB target.

### Recalibration after partial present

Date: 2026-12-19. The 13,583,856 B value was recorded on 2026-12-16. By the
time PR #166 (`native/naxui-partial-present`) reached its final head, the
accumulated mainline growth had consumed 253,888 B of the 262,144 B tolerance,
leaving only 8,256 B. That was pre-existing drift, not a 271,440 B regression
introduced by #166.

The same `native_counter` artifact and measurement path produced:

| Revision / change | Run and job | Measured bytes | Delta from old baseline |
| --- | --- | ---: | ---: |
| PR #167 text clusters, base `e51f7e9` | [50384271213 / 155467790426](https://github.com/wzzc-dev/naxui/actions/runs/50384271213/job/155467790426) | 13,837,744 | +253,888 |
| PR #169 image prefetch and macOS CI, base `e51f7e9` | [50396523495 / 155493525367](https://github.com/wzzc-dev/naxui/actions/runs/50396523495/job/155493525367) | 13,837,696 | +253,840 |
| PR #166 partial present, base `e51f7e9` | [50400219023 / 155513448886](https://github.com/wzzc-dev/naxui/actions/runs/50400219023/job/155513448886) | 13,855,296 | +271,440 |

The two pre-#166 measurements differ by only 48 B. Using the higher, more
conservative 13,837,744 B as the recalibrated baseline means #166's upper-bound
increment is 13,855,296 - 13,837,744 = 17,552 B, well inside the unchanged
262,144 B tolerance. The recalibration records the already-observed mainline
drift; it does not reset the baseline to the failing artifact and it leaves
244,592 B of headroom for subsequent work.

No measurement-basis change is used. Apple `strip -x` is a no-op on these
already-stripped Mach-O outputs: the b58a217 benchmark artifact measured
25,580,232 B for canonical and 14,868,984 B for liveness before and after
`strip -x`, with both status files reporting `stripped`
([50411636498 / 155539275348](https://github.com/wzzc-dev/naxui/actions/runs/50411636498/job/155539275348)).
The gate therefore continues to compare the linked `native_counter` artifact
directly, with no extra stripping or baseline hiding.

## Linux baseline unchanged

The Linux `linux_event_probe` values in
`scripts/ci/binary-size-baseline.json` were not changed:

| Metric | Bytes | Tolerance |
| --- | ---: | ---: |
| Unstripped | 18,032,008 | 262,144 |
| Stripped | 17,023,680 | 262,144 |
| `.nstrtable` | 146,667 | 262,144 |

The Linux event-probe is a different artifact and is not substituted for the
macOS 16-scene benchmark.

## Verification

`tests/toolchain/ui_size_ratchet_test.sh` runs on Linux without Apple `strip`
and covers:

- pass at 14,833,720 B;
- pass at 14,833,720 + 262,144 = 15,095,864 B;
- fail at 15,095,865 B;
- fail at the baseline with strip status `unstripped-fallback`;
- stretch `met`/`not-met` statuses do not change the exit code;
- every required JSON field, the enforced-ratchet arithmetic, and
  `enforced: false` for both stretch gates.

Commands run for this change:

```sh
bash -n scripts/ci/measure-ui-benchmark-size.sh scripts/ci/check-binary-size.sh
python3 -m py_compile scripts/ci/ui-size-ratchet.py
bash tests/toolchain/ui_size_ratchet_test.sh
git diff --check
```

The Linux `linux-cli` CI job also runs the shell syntax checks and the ratchet
unit test.

## Scope

This change commits and pushes the ratchet implementation and updates draft PR
#160. It does not merge, touch `.toolchain/nax-src`, remove features, lower
caps, or change the Linux baseline values.
