# Settled motion horizon memo evidence (2026-12-15)

> Follow-up (2026-12-16): this memo path was reverted in PR #152 after the
> pinned Nax compiler reached roughly 15.6 GiB while compiling `tests/tests.n`
> on Linux CI. The current tree uses the stateless recursive activity walk;
> this directory records the original experiment only.

Base: `main` / `b2482db923cfd381cdd52553085fc46eae9c504a`.
Source commit under test:
`a90de397acfdbb65d349558c2932f6e9ec78e1c1`
(`perf(core): settle inactive animation horizons per mount`).

Toolchain: pinned Nax `weekly.2026.50`,
commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`,
Linux amd64, tarball SHA-256
`ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`.
Compiler: `nax v0.7.4 - release build 2026-12-14`,
binary SHA-256
`6f7ec2c4410e6e1a756ff941fb9e1dde39c0260ad7bd2dc16787e7653b4dc433`.

Host: Ubuntu 24.04, Linux x86_64, kernel `6.8.0-147-generic`.

## Why

`paint_display_list()` called `node_t.animations_active_at()` before every
retained display-list cache lookup. That walk visited the whole tree on each
frame, even when every transition had already finished, so the cache hit path
still paid an O(nodes) scan before replaying commands.

## What

Each mounted `retained_node_t` now stores a time-independent motion horizon:
whether the subtree contains any animation definition (or a skeleton), and the
last timestamp at which any of those animations could still be active.
`node_t.motion_horizon_at()` computes it bottom-up once and reuses it while
these still match:

- the global view invalidation serial;
- the layout context revision.

`invalidate_retained_fingerprint()` clears `motion_valid` on the node and every
parent mount, so `invalidate_retained_layout()` also invalidates the horizon.

`animations_active_at()` then:

- returns `false` immediately when reduced motion is enabled, matching the
  existing `active()` contract;
- answers `false` in constant time when `at_ms` is at or beyond the horizon;
- walks only when a live horizon remains, using child horizons to prune.

Skeletons keep an unbounded horizon. Paused animations are counted in the
horizon conservatively; the walk still decides they are inactive.
`motion_memo_hits()` and `motion_memo_misses()` expose the counters, and
`reset_motion_memo()` clears them for tests.

The regression in `tests/visuals/visuals.n` asserts:

- a settled subtree misses once per mounted node and then hits without walking;
- a new view serial forces recomputation instead of trusting the memo;
- a live animation before the horizon still reports activity, including after
  repeated memo hits;
- reduced motion suppresses activity even with live horizons.

## Commands and results

```sh
cd /home/chuang/Code/NaxUI
./scripts/test-nax.sh tests/tests.n
./scripts/test-nax.sh tests/visuals/visuals.n \
  tests/layout_primitives/layout_primitives.n tests/overlays/overlays.n
./scripts/build-native.sh
./tests/smoke/native_smoke.sh
```

Nax exits `0` even when an assertion fails, so the results below are taken from
the assertion summaries, not the process status alone.

- `tests/tests.n`: **122/122 passed**.
- `tests/visuals/visuals.n`: **23/23 passed**, including the two motion-horizon
  regressions.
- `tests/layout_primitives/layout_primitives.n`: **23/23 passed**.
- `tests/overlays/overlays.n`: **20/20 passed**, covering modal, popover and
  toast paint ordering with the new activity check.
- Fresh native link: exit `0`; only the existing `acosw.S.o` GNU-stack linker
  warnings.
- Real GTK3/GtkGLArea smoke under Xvfb: exit `0`; initial `480x620`, resized
  `560x360`, and expose framebuffer were all non-empty. Mesa reported
  `GL_VERSION=4.5 (Core Profile) Mesa 25.2.8`.

Raw logs:

- [`tests.log`](tests.log) - `tests/tests.n` output.
- [`visuals.log`](visuals.log) - motion-horizon regressions.
- [`layout-primitives.log`](layout-primitives.log) - retained layout coverage.
- [`overlays.log`](overlays.log) - overlay paint ordering.
- [`native-build.log`](native-build.log) - fresh Linux native link.
- [`native-smoke.log`](native-smoke.log) - real GTK/Xvfb runtime smoke.
- [`toolchain.txt`](toolchain.txt) - exact host, pin, compiler and binary hashes.

## CI note

Linux run `49522504136` for `b2482db` was not a test failure: the runner sent
SIGTERM to shard a while `tests/tests.n` was still running (`process completed
with exit code 143`), then the job lingered until its 45-minute job timeout.
The same suites pass locally on the pinned toolchain; the next push re-runs the
full CI matrix.

## Scope

The 188-test result is pinned-toolchain Linux shared-core coverage across the
affected suites. The native smoke is a real Linux GTK3/GtkGLArea window with a
real framebuffer under Xvfb, not a static check. It does not claim physical-seat
Wayland, Orca, macOS, or Windows runtime coverage for this memo.
