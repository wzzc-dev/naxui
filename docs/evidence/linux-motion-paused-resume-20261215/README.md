# Paused/resume motion memo invalidation evidence (2026-12-15)

> Follow-up (2026-12-16): the motion memo was reverted in PR #152 because the
> pinned Nax compiler OOMed Linux CI while compiling `tests/tests.n`. The
> pause/resume behavior remains covered by the stateless timeline tests; this
> directory records the original memo experiment only.

Source commit under test:
`e6695d51c43f42e47f268c94c6bbb55a7483050d`
(`fix(core): invalidate motion memo on animation style edits`).

Base before this change:
`2aceba823f9bfa2b68664edfc82a20b5f8c1a77f`.

Toolchain: pinned Nax `weekly.2026.50`,
commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`,
Linux amd64; compiler reported
`nax v0.7.4 - release build 2026-12-14`.
The tarball SHA-256 is recorded in [`toolchain.txt`](toolchain.txt).

Host: Ubuntu 24.04, Linux x86_64, kernel `6.8.0-147-generic`.

## Why

The retained motion-horizon memo is keyed by the view invalidation serial and
layout context revision. Pausing and resuming an animation changes the
animation's settled end time, but a value-semantic caller may replace the
style on the same retained node without changing either key. The old finite
horizon could then make a resumed animation look permanently settled.

## What

`core/layout_cache.n` now exposes `invalidate_retained_motion()`. It clears
only `motion_valid` on the edited node and its parent mount chain; layout
fingerprints remain reusable because opacity and transform animations do not
change measure or arrange.

Every explicit animation-style setter in `core/core.n`
(`animate_opacity`, `animate_offset_x/y`, `animate_bg/fg/border`) calls this
invalidation. Pause/resume therefore cannot leave a stale finite horizon even
without a view serial change. The new regression in `tests/visuals/visuals.n`
asserts a paused tree settles, then a resumed style on the same retained states
becomes active again and increases `motion_memo_misses()` without changing the
view serial.

## Commands and results

```sh
cd /home/chuang/Code/NaxUI
./scripts/test-nax.sh tests/tests.n
./scripts/test-nax.sh tests/visuals/visuals.n
./scripts/test-nax.sh
```

Nax exits `0` even on assertion failure, so the results below come from the
assertion summaries, not the process status alone.

- `tests/tests.n`: **122/122 passed**, exit `0`.
- `tests/visuals/visuals.n`: **24/24 passed**, including
  `motion memo invalidates paused animation on resume without a view serial change`;
  exit `0`.
- Full 25-suite run: **426/426 passed**, `full_current_exit=0`.

Raw logs:

- [`tests.log`](tests.log) - `tests/tests.n` after the fix.
- [`visuals.log`](visuals.log) - `tests/visuals/visuals.n` after the fix.
- [`full.log`](full.log) - fresh full 25-suite run.
