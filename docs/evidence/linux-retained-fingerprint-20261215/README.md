# Retained-root layout fingerprint memo evidence (2026-12-15)

Base: `main` / `5a4ddd830306b18de8ded882cb60544b5f58733c`.
Source commit under test:
`b5f9b888e1151ceed22e1ba42dc5424ce82a7ad9`
(`perf(core): memoize retained root layout fingerprints`).

Toolchain: pinned Nax `weekly.2026.50`,
commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`,
Linux amd64, tarball SHA-256
`ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`.
Compiler: `nax v0.7.4 - release build 2026-12-14`,
binary SHA-256
`6f7ec2c4410e6e1a756ff941fb9e1dde39c0260ad7bd2dc16787e7653b4dc433`.

Host: Ubuntu 24.04, Linux x86_64, kernel `6.8.0-147-generic`.

## Why

`layout_retained()` consumed a full subtree fingerprint on every retained
layout. Scroll-only frames, hover repaints, and other unchanged-tree work could
therefore rehash every node before reaching the existing root cache.

The new mounted-root memo reuses the fingerprint only while all of these still
match:

- the global view invalidation serial;
- the layout context revision (theme and inherited layout context);
- the text metrics revision.

An explicit `invalidate_retained_layout()` clears the node and every parent
mount in the retained chain. Non-reactive native roots now receive a retained
identity in `native/native.n::eval_window_view`, so the common native path uses
the same memo contract. `layout_cache_stats()` exposes
`retained_fingerprint_hits` and `retained_fingerprint_misses`.

The regression in `tests/layout_primitives/layout_primitives.n` asserts:

- the first retained layout is a miss;
- a scroll-only second layout is a hit;
- editing a mounted child and calling `invalidate_retained_layout()` forces the
  next layout back to a miss.

## Commands and results

```sh
cd /home/chuang/Code/NaxUI
bash -o pipefail -c \
  './scripts/test-nax.sh 2>&1 | tee /tmp/naxui-retained-memo-full.log; exit ${PIPESTATUS[0]}'

NAXUI_BUILD_SUPPORT_BINARIES=0 ./scripts/build-native.sh \
  examples/native_counter/native_counter.n build-linux/native_counter

NAXUI_SMOKE_BIN="$PWD/build-linux/native_counter" \
  ./tests/smoke/native_smoke.sh
```

Nax exits `0` even when an assertion fails, so the result below is taken from
the assertion summaries, not the process status alone.

- Full pinned Linux run: **25 suites, 423/423 tests passed**, exit `0`.
- `tests/tests.n`: **122/122 passed**.
- `tests/layout_primitives/layout_primitives.n`: **23/23 passed**, including
  the memo miss/hit/invalidation assertions.
- Fresh native link: exit `0`. The toolchain emitted only its existing
  `acosw.S.o` GNU-stack linker warnings.
- Real GTK3/GtkGLArea smoke under Xvfb: exit `0`; initial `480x620`, resized
  `560x360`, and expose framebuffer were all non-empty. Mesa reported
  `GL_VERSION=4.5 (Core Profile) Mesa 25.2.8`.

Raw logs:

- [`full.log`](full.log) - all 25 suites.
- [`tests.log`](tests.log) - focused `tests/tests.n` output.
- [`layout-primitives.log`](layout-primitives.log) - retained memo regression.
- [`native-build.log`](native-build.log) - fresh Linux native link.
- [`native-smoke.log`](native-smoke.log) - real GTK/Xvfb runtime smoke.
- [`toolchain.txt`](toolchain.txt) - exact host, pin, compiler and binary hashes.

## Scope

The 423-test result is pinned-toolchain Linux shared-core coverage. The native
smoke is a real Linux GTK3/GtkGLArea window with a real framebuffer under
Xvfb, not a static check or a GUI-less test. It does not claim physical-seat
Wayland, Orca, macOS, or Windows runtime coverage for this memo.
