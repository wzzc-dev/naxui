# NaxUI Week 1 memory attribution — 2026-12-15

## Summary

The fixed startup cost in the Linux Cairo counter is dominated by eager layout
cache storage, not by the counter's view or paint content.

- The 131,072-entry tracked-layout path table is allocated on the first window
  layout. On this machine it adds about **23.0–23.3 MB** to
  `runtime.malloc_bytes()` and about **22.1 MiB** to the Nax GC arena RSS.
- The 32,768-entry measure and leaf caches add about **12.74 MB** at first
  layout. The counter has only 25 measure and 26 leaf live entries.
- Together, a `/tmp`-only lazy path table plus 256-entry measure/leaf caches
  reduce the Cairo counter's peak RSS from **72,684 KiB to 37,720 KiB**
  (about **34.1 MiB**, or **48%**), with no content, a11y, IME or Web changes.
- The same changes reduce the Nax live heap after two seconds of window idle
  from **39,550,936 bytes to 3,169,456 bytes** (about **34.7 MiB**).

This is a high-confidence Linux/Cairo attribution. It is consistent with, but
does not prove, the macOS fixed-gap hypothesis. No macOS measurement was made in
this task.

## Revision and environment

| Item | Value |
| --- | --- |
| Canonical repository | `/home/chuang/Code/NaxUI` |
| Diagnostics worktree | `/home/chuang/orca/workspaces/NaxUI/mem-attribution` |
| `origin/main` base commit | `06746d052027423d9f4b950d01398a91f50868a9` |
| Base subject | `feat(native): wire async image prefetch into paint (#143)` |
| Diagnostics branch | `wzzc-dev/naxui-memory-attribution` |
| OS | Ubuntu 24.04.3 LTS, kernel 6.8.0-147-generic, x86_64 |
| Compiler | Nax v0.7.4, weekly 2026.50 toolchain |
| Native C compiler | GCC 13.3.0 |
| Display | Xvfb screen 900x700x24 |
| Native backend | `NAXUI_NATIVE=cairo` |

The existing macOS benchmark in `benchmarks/ui` was used only as context:
NaxUI binary/idle/startup-peak was 13.04/34.17/84.53 MiB, and CPUI was
3.05/17.78/17.94 MiB. Those numbers were not re-measured here and are not
combined with the Linux numbers.

## Diagnostics path

`native/native.n` now has a private, opt-in trace activated only when
`NAXUI_MEMORY_TRACE` is exactly `1`. With the variable unset (or `0`), the trace
is inert and the default output is unchanged.

Stages emitted:

- `main-start`
- `after-view-build`
- `after-first-layout`
- `after-first-paint`
- `after-2s-idle` (window mode, after 2 seconds without animation or scheduled
  work)

Each line contains:

- `runtime.malloc_bytes()`
- layout root, measure, subtree and leaf entry counts/capacities
- paint slot count/capacity and retained command budget
- text cache count/capacity
- GL cache active state, text/image slot counts/capacities, cache slot bytes and
  vertex capacity bytes

The GL counters come from private accessors added to `native/gl.c`. No public
Nax API was added or changed. The trace helpers are private and do not run in
the default path. `native_now_ms()`/`uv_hrtime` is used so the 2-second stage is
not affected by a frozen application clock.

`runtime.malloc_bytes()` is the Nax allocator's live allocated-byte counter. It
counts Nax allocations, including backing arrays and unused preallocated
entries, but it does not count GTK, Cairo, fontconfig, font, or libc
allocations. It can fall after a GC, so process RSS and this counter must be
reported separately.

## Cairo/Xvfb measurements

### Default output check

Both commands produced zero `[memory]` lines:

```sh
NAXUI_NATIVE=cairo ./native_counter --snapshot /tmp/default.png
NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=0 ./native_counter --snapshot /tmp/zero.png
```

The untraced baseline binary was 20,293,576 bytes. The traced binary was
20,323,200 bytes, a 29,624-byte increase. The observed untraced-versus-traced
process peak difference was 432–688 KiB across runs; this is within the
run-to-run variation described below.

### Snapshot

The untraced Cairo snapshot peak was **46,020 KiB** RSS. The traced snapshot
peak was **46,336 KiB**. The snapshot trace showed:

```text
after-first-layout  malloc_bytes=15,882,584
after-first-paint   malloc_bytes=15,989,944
```

For a stable `smaps` capture, a temporary `/tmp`-only build held for five
seconds immediately after snapshot paint. It captured:

| Snapshot capture | Value |
| --- | ---: |
| Peak sampled RSS | 46,392 KiB |
| `/proc/PID/smaps_rollup` Rss | 46,192 KiB |
| Pss | 38,515 KiB |
| Private_Dirty | 23,124 KiB |
| Largest anonymous mapping | `c000000000-c004000000`, 65,536 KiB size |
| Largest mapping Rss/Pss/Private_Dirty | 15,496 / 15,496 / 15,496 KiB |

The 64 MiB mapping is the Nax GC arena. In snapshot mode it is only lightly
touched. The held process is a measurement aid only; the hold code is not in the
diagnostics worktree.

### Window and idle

The maximum-RSS command was:

```sh
xvfb-run -a -s '-screen 0 900x700x24' \
  /usr/bin/time -v timeout -s TERM 3s \
  env NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 ./native_counter
```

`timeout` exits with status 124 after the 3-second run; the trace reaches its
2-second idle point at about 2.1 seconds. A separate 5-second sampler read
`/proc/PID/smaps_rollup` and `/proc/PID/smaps` at about 2.5 seconds. Maximum RSS
and the idle `smaps` capture therefore come from separate runs and can differ
by about 0.7 MiB.

Original diagnostics build, window mode:

```text
after-view-build    malloc_bytes=16,127,040
after-first-layout  malloc_bytes=39,488,656
after-first-paint   malloc_bytes=39,647,792
after-2s-idle       malloc_bytes=39,550,936
```

The first window layout adds 23,361,616 bytes over the preceding window view
build. This is the eager 131,072-entry path table. The counter only occupies 26
path entries.

| Window capture | Value |
| --- | ---: |
| `/usr/bin/time -v` maximum RSS | 72,684 KiB |
| Earlier repeated maximum | 72,940 KiB |
| Untraced baseline maximum | 72,252 KiB |
| Idle Rss | 73,040 KiB |
| Idle Pss | 64,735 KiB |
| Idle Private_Dirty | 46,232 KiB |
| 64 MiB arena Rss at idle | 38,672 KiB |

The untraced and traced maxima differ by less than 0.7 MiB, which is the
observed run noise.

## `/tmp` capacity experiment

All experiment edits were made under
`/tmp/naxui-mem-exp-current`; the git worktree was not used for these changes.
The experiment copied the diagnostics worktree and changed `core/layout.n`
only.

The path table used a bounded lazy-growth implementation:

- initial capacity: 256 entries
- capacity doubles at 50% load, up to the existing 131,072 maximum
- valid entries are rehashed into the new table
- measure/leaf variants changed their initial capacities to 256, 1024, or 4096

The lazy path table was built as a control with the original 32,768-entry
measure and leaf capacities, then the three requested measure/leaf variants
were built with the same lazy path table.

Build command per variant:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
./scripts/build-native.sh \
  examples/native_counter/native_counter.n \
  variants/<name>/native_counter
```

### Raw comparison

`snapshot malloc` is after first layout; `window malloc` is after first paint;
`idle malloc` is after two seconds of window idle. All `malloc` values are bytes.
All RSS values are KiB.

| Variant | Measure/leaf capacity | Path table | Snapshot malloc | Window first-paint malloc | Window idle malloc | Snapshot max RSS | Window max RSS |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| Original traced | 32768 / 32768 | 131,072 eager | 15,882,584 | 39,647,792 | 39,550,936 | 46,336 | 72,684 |
| Lazy path only | 32768 / 32768 | 256 → grow | 15,882,680 | 16,628,368 | 16,292,600 | 46,072 | 50,156 |
| Lazy + 256 | 256 / 256 | 256 → grow | 3,141,944 | 3,887,216 | 3,169,456 | 33,792 | 37,720 |
| Lazy + 1024 | 1024 / 1024 | 256 → grow | 3,438,968 | 4,184,368 | 3,580,352 | 34,304 | 38,008 |
| Lazy + 4096 | 4096 / 4096 | 256 → grow | 4,643,192 | 5,388,640 | 5,382,768 | 35,328 | 38,920 |

The 1024/4096 idle heap values fluctuate as GC runs. A repeated 4096 run
reported 4,784,576 bytes idle; the corresponding process peak was 38,920 KiB.
The direction and capacity scaling are consistent across runs.

### Idle `smaps_rollup` and arena

| Variant | Rss KiB | Pss KiB | Private_Dirty KiB | 64 MiB arena Rss KiB |
| --- | ---: | ---: | ---: | ---: |
| Original traced | 73,040 | 64,735 | 46,232 | 38,672 |
| Lazy path only | 50,272 | 42,120 | 23,624 | 16,048 |
| Lazy + 256 | 37,612 | 29,399 | 10,908 | 3,336 |
| Lazy + 1024 | 37,940 | 29,761 | 11,272 | 3,704 |
| Lazy + 4096 | 39,596 | 31,411 | 12,904 | 5,336 |

The arena RSS tracks the measured heap changes:

- original → lazy path only: **22,624 KiB** lower arena RSS, matching the
  **23,258,336-byte** idle heap reduction.
- lazy path only → 256 measure/leaf: **12,712 KiB** lower arena RSS, matching
  the **12,741,152-byte** first-paint reduction.
- original → 256 measure/leaf with lazy path: **35,336 KiB** lower arena RSS,
  and **34,964 KiB** lower process maximum RSS.

### Capacity cost inference

From the 256/1024/4096 first-layout snapshots:

- 256 → 1024: 297,024 bytes for 768 additional measure/leaf capacity units
  (about 387 B per unit).
- 1024 → 4096: 1,204,224 bytes for 3,072 additional units (about 392 B per
  unit).
- 32,768 → 256: 12,740,640 bytes for 32,512 units (about 392 B per unit).

This is consistent with approximately **392 bytes per additional
measure+leaf capacity entry** on this build. The 32,768-entry tables therefore
cost about **12.7 MB** for the counter.

The path table difference is about **176–178 bytes per entry**:
23.0–23.3 MB divided by the 130,816 entries removed by starting at 256 instead
of 131,072.

## Attribution

For the Cairo counter on this machine:

| Component | Allocation effect | Effect on process peak |
| --- | ---: | ---: |
| Eager path table | ~23.0–23.3 MB | ~22.1 MiB |
| 32,768 measure/leaf caches | ~12.74 MB | ~12.1–12.3 MiB |
| Combined | ~36 MB | ~34.1 MiB |

The original peak is 72,684 KiB. With both fixes it is 37,720 KiB. About 48% of
the original peak is therefore explained by layout preallocation for a 26-node
counter whose largest live count is 26 entries. The remaining 37,720 KiB is
not explained by these two layout caches; it includes libc/binary mappings,
fonts, Cairo surfaces, the paint/text caches and other runtime allocations.

This finding is separate from the existing macOS fixed-gap comparison. The
macOS gap of about +66.6 MiB startup peak remains unmeasured in this task.

## Confidence

- **High** for the Linux/Cairo attribution: `runtime.malloc_bytes()`, process
  max RSS, `smaps_rollup` and the 64 MiB arena RSS all move in the same
  direction and by matching magnitudes across controlled variants.
- **Medium** for the lazy path table's large-tree behavior: the experiment
  exercised a 26-entry counter, not the 20,000-node stress tree. The dynamic
  rehash path is not part of the committed diagnostics branch.
- **Low** for extrapolating the exact byte counts to macOS, GTK+GL, Wayland or
  Web. Those allocators and backends were not measured here.

## What could not be measured

- macOS startup/idle footprint and allocation layout; the existing macOS
  benchmark was used only as context.
- GTK+GL and llvmpipe memory; the native smoke test exercised GTK+GL, but no
  RSS/smaps comparison was made for it.
- Idle CPU and frame latency; the trace reports elapsed milliseconds only for
  its own stages.
- A large-tree lazy-rehash performance regression test in the `/tmp` variant.
- Whether the macOS fixed gap is caused by the same capacity constants. The
  Linux result is a strong lead, not a macOS proof.

## Recommended next change

Land the diagnostics work first, then make the tracked-layout path table grow on
demand with the same 131,072 bound. It is the largest single win on the counter:
about 22 MiB at idle in Cairo, and it removes a fixed allocation for every
window before content is known. The counter only uses 26 path entries.

After that, make the measure/leaf capacities proportional to the live tree
size, starting small and growing toward the current 32,768 caps. Do not simply
lower the global constants without a large-tree benchmark, because the existing
20,000-node layout tests intentionally rely on those capacities for cache
retention.

## Reproduction

Diagnostics build:

```sh
cd /home/chuang/orca/workspaces/NaxUI/mem-attribution
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
./scripts/build-native.sh \
  examples/native_counter/native_counter.n ./native_counter
```

Trace a window:

```sh
NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 \
timeout -s TERM 4s \
xvfb-run -a -s '-screen 0 900x700x24' ./native_counter
```

Trace a snapshot:

```sh
NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 \
./native_counter --snapshot /tmp/naxui-counter.png
```

Maximum RSS:

```sh
xvfb-run -a -s '-screen 0 900x700x24' \
  /usr/bin/time -v timeout -s TERM 3s \
  env NAXUI_NATIVE=cairo NAXUI_MEMORY_TRACE=1 ./native_counter
```

Idle `smaps` sampling used `/proc/PID/smaps_rollup` and `/proc/PID/smaps` at
about 2.5 seconds after launch, with the process alive under Xvfb. The raw
captures used in this report were produced by the temporary sampler
`/tmp/naxui-mem-sample.sh` and are not part of the committed tree.

## Validation

| Check | Result |
| --- | --- |
| `git diff --check` | pass |
| `tests/tests.n` | **122/122 passed** |
| `tests/smoke/native_smoke.sh` | pass, including default-output and opt-in trace checks |
| Default output with trace unset | 0 `[memory]` lines |
| Default output with `NAXUI_MEMORY_TRACE=0` | 0 `[memory]` lines |
| Trace snapshot stages | `main-start`, `after-view-build`, `after-first-layout`, `after-first-paint` emitted |
| Trace window stages | first paint and 2-second idle emitted |

