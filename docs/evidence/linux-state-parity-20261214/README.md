# Linux interactive state parity — 2026-12-14

真实 GTK3 + GtkGLArea 窗口证据，验证 Astryx disabled token 统一与
键盘可见焦点环（focus-visible）语义。运行在 Linux x86_64 + Xvfb X11，
不是 headless canvas、共享 core 单测或静态检查。

## Identity

- Base: `3baca32b0edc56a76a202710e46a56a2addddf93` (`origin/main`)
- Validated code head: `637f8bb0d6fd729b77db31d6da5e3f1e9735a650`
- Toolchain: Nax `weekly.2026.50`
  - commit `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`
  - platform `linux-amd64`
  - tarball SHA-256 `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`
  - `nax v0.7.4 - release build 2026-12-14`
  - patches from `.nax-pin`: `nax-float-constant-key`, `nax-windows-int64-fold`,
    `nax-windows-rename-replace`
- Backend log: `native: GTK3 + GtkGLArea window backend (:364)`
- Display: Xvfb `800x600x24`, X11; window `420x360`, scale 1

## Commands

```sh
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src

NAXUI_BUILD_SUPPORT_BINARIES=0 ./scripts/build-native.sh \
  examples/state_parity_probe/state_parity_probe.n \
  build-linux/state-parity-probe

NAXUI_SMOKE_OUTDIR="$PWD/docs/evidence/linux-state-parity-20261214" \
  ./tests/smoke/state_parity_linux_smoke.sh
```

Exit status 0. The smoke builds `tests/smoke/x11_capture.c` and
`tests/smoke/png_region_probe.c` into `build-linux/smoke-tools/`, then runs the
probe under `xvfb-run` when `DISPLAY` is unset.

## Shared-core suites (pinned toolchain, same tree)

```sh
./scripts/test-nax.sh tests/tests.n tests/visuals/visuals.n \
  tests/controls_wave1/controls_wave1.n
```

- `tests/tests.n`: 110/110 passed
- `tests/visuals/visuals.n`: 19/19 passed (includes the four new disabled-token
  cases, including disabled select-arrow and tab-underline coverage)
- `tests/controls_wave1/controls_wave1.n`: 13/13 passed

## Runtime assertions

Colours are read from the running probe's token dump, not hard-coded:
`track=#525252`, `text_disabled=#525252`, `line=rgba(255,255,255,26)`,
`accent=#f1f1f1`, `root_bg=#12151c`.

| Assertion | Observed |
|---|---|
| Disabled checked checkbox fill uses `track` | 358 px exactly `#525252` in 20x20 box |
| Disabled checkbox label uses `text_disabled` | 227 px within tolerance 2 |
| Disabled input value uses `text_disabled` | 45 px within tolerance 2 |
| Disabled icon stroke uses `text_disabled` | 53 px within tolerance 2 |
| Disabled filled rating stars use `text_disabled` | 85 px per star within tolerance 2 |
| Disabled empty rating star keeps translucent `line` | expected blend `#2a2d33`, 17 px, closest distance 1 |
| Focus ring absent before keyboard focus | 0 accent px in ring band |
| Focus ring painted after `Tab` | 93 px exactly `#f1f1f1` |
| Pointer press clears the ring | 0 accent px after click; `click=1` callback fired |
| `Tab` restores the ring after a pointer press | 93 px again |
| Disabled button ignores hover | fill stays `#46505f` before/after pointer move |

Text and star glyphs use FreeType LCD subpixel antialiasing, so region checks
compare per-channel with a small explicit tolerance; solid fills and the 2 px
focus stroke are exact matches. `png_region_probe` reports the closest pixel
and distance for every assertion.

## Files

- `build.log` — pinned native build output
- `smoke.log` — full stdout of the build/run, including PASS/FAIL lines
- `app.out`, `app.err` — probe stdout/stderr
- `assertions.log` — machine-readable region results
- `idle.png`, `focused.png`, `pointer-focus.png`, `disabled-hover.png`,
  `tab-after-pointer.png` — full 420x360 X11 frames

`SHA256SUMS` covers the logs and frames with relative paths.
