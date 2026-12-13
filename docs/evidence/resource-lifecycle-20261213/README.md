# P1 Image/Resource Lifecycle Evidence (2026-12-13)

## Identity

- Repository: `wzzc-dev/naxui`
- Worktree branch: `wzzc-dev/naxui-image-cache-budget`
- Base commit: `0717373abcf816255201e999e17bb722267bbd49`
- Toolchain: pinned Nax `weekly.2026.50`, commit
  `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`, platform `linux-amd64`,
  tarball SHA-256 `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`,
  `nax v0.7.4 - release build 2026-12-12`
- Host: Linux x86_64, real shell; no GUI session was used for these checks.

## Implementation Under Test

- `native/image.c` / `native/image.h`: process-wide path-image cache is now a
  bounded LRU with 8 entries and a 64 MiB default RGBA byte budget.
- Images larger than the byte budget are returned as caller-owned transient
  pixels (`naxui_image_t.owned == 1`) instead of entering the global cache.
- `naxui_image_release()` frees transient pixels and is a no-op for
  cache-owned pixels.
- `naxui_image_cache_stats()`, `naxui_image_cache_set_limits()`, and
  `naxui_image_cache_clear()` expose deterministic diagnostics and test
  configuration.
- Native GL, Windows GDI, Linux Cairo shim, and GPU Cairo fallback consumers
  release decoded images on every return path.

## Commands and Results

### ASan/UBSan lifecycle and fuzz

```sh
./scripts/test-sanitizers.sh 20000
```

Exit status: `0`.

- Fuzz: `iterations=20000 decoded=245`
- `image-cache-smoke: all checks passed`
- diagnostics/crash-report/transform smokes passed
- Raw log: [`sanitizers.log`](sanitizers.log)

The focused cache smoke covers first decode/miss, cache hit, LRU ordering,
count-cap eviction, byte-budget eviction, over-budget transient decode,
disabled cache, failed decode without cache mutation, limit clamping, and
clear/stat reset. It runs with ASan leak detection.

### Pinned Nax shared-core suites

```sh
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
bash scripts/test-nax.sh \
  tests/tests.n \
  tests/visuals/visuals.n \
  tests/rtl_transform/rtl_transform.n \
  tests/overlays/overlays.n
```

Exit status: `0`.

- `tests/tests.n`: **76/76 passed**
- `tests/visuals/visuals.n`: **12/12 passed**
- `tests/rtl_transform/rtl_transform.n`: **13/13 passed**
- `tests/overlays/overlays.n`: **20/20 passed**
- Raw log: [`nax-tests.log`](nax-tests.log)

### Native Cairo image snapshot

```sh
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
NAXUI_BUILD_SUPPORT_BINARIES=0 \
  bash scripts/build-native.sh examples/visuals/visuals.n /tmp/naxui-visuals-final
/tmp/naxui-visuals-final \
  --snapshot /tmp/naxui-visuals-final.png \
  --theme dark --time 1350
```

Exit status: `0`.

- The snapshot is a real native Cairo render, including the PNG image consumer
  in `examples/visuals/assets/naxui-mark.png`.
- Output: `PNG image data, 720 x 840, 8-bit/color RGB, non-interlaced`,
  55,616 bytes.
- Raw output: [`native-cairo-visuals.log`](native-cairo-visuals.log).

This exercises the native C image consumer with a real Cairo surface. It is not
GUI, AT-SPI, Orca, macOS Aqua, or Windows interactive evidence.

## Boundary

These are Linux x86_64 native-C/shared-core and sanitizer checks. They do not
claim real Linux GUI, AT-SPI, Orca, macOS Aqua, or Windows interactive evidence.
The path-image cache change is intentionally single-threaded and process-wide;
asynchronous loading, cross-window reference counting, and an application-level
eviction policy beyond the exposed limits remain future work.
