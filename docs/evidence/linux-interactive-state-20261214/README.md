# Linux interactive-state X11 evidence (2026-12-14)

Implementation branch: `wzzc-dev/naxui-interactive-state`
Validated implementation head: `146387432d1b2a43aca3d0c70d1c692e658c05d5`
Baseline: `origin/main` at `3baca32b0edc56a76a202710e46a56a2addddf93`

This is real GTK3/X11 runtime evidence for the descriptor-driven hover and
pressed washes. It is not a shared-core assertion or a compile-only check.

## Toolchain and host

- Pinned Nax: `weekly.2026.50`
- Commit: `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`
- Platform: `linux-amd64`
- Tarball SHA-256: `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`
- `nax --version`: `nax v0.7.4 - release build 2026-12-14`
- Host: Ubuntu 24.04.3 LTS, Linux 6.8.0-147-generic, x86_64
- Display: Xvfb `800x600x24`, `xdotool 3.20160805.1`
- The `.nax-pin` file used for this run reported the three pinned patches
  (`nax-float-constant-key`, `nax-windows-int64-fold`,
  `nax-windows-rename-replace`); `scripts/bootstrap-nax.sh` in the checkout
  also lists the newer arena patch, but it was not needed for this Linux build.

## Commands

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 ./scripts/build-native.sh \
  examples/interactive_probe/interactive_probe.n build-linux/interactive-probe

NAXUI_SMOKE_BIN="$PWD/build-linux/interactive-probe" \
NAXUI_SMOKE_OUTDIR="$PWD/docs/evidence/linux-interactive-state-20261214/gtk" \
./tests/smoke/interactive_state_linux_smoke.sh

NAXUI_NATIVE=x11 \
NAXUI_SMOKE_BIN="$PWD/build-linux/interactive-probe" \
NAXUI_SMOKE_OUTDIR="$PWD/docs/evidence/linux-interactive-state-20261214/x11" \
./tests/smoke/interactive_state_linux_smoke.sh
```

Both smoke invocations exited `0`. The harness re-execs itself under
`xvfb-run`, compiles `tests/smoke/x11_capture.c`, starts the native probe,
and drives real X11 pointer events with `xdotool`.

## Result

GTK3 + GtkGLArea (`gtk/app.err`):

```text
native: GTK3 + GtkGLArea window backend (:364)
native: color-emoji state=monochrome font="" file=""
```

X11 + EGL/GLES2 (`x11/app.err`):

```text
libEGL warning: DRI3 error: Could not get DRI3 device
libEGL warning: Ensure your X server supports DRI3 to get accelerated rendering
native: EGL/GLES2 window backend
native: color-emoji state=monochrome font="" file=""
```

The DRI3 warnings are expected under Xvfb and do not indicate an interaction
failure. Both backends produced the same assertions:

```text
PASS: hover wash visible: #46505f -> #4f5967
PASS: pressed wash visible: #4f5967 -> #59626f
PASS: released hover stable at #4f5967
PASS: rest state stable at #46505f
PASS: disabled ignores hover stable at #46505f
PASS: tone button click callback fired once
interactive-state-linux-smoke PASS
```

The test samples the dark fixture button at `(100,95)` and the disabled fixture
button at `(100,170)`. The 24px native viewport inset and the probe layout put
the buttons at `y=82` and `y=154`; these coordinates are inside the fills and
outside the centered labels.

`app.out` also shows the real click callback twice (`click=1`, `click=2`):
once for the press-hold-release sequence used to inspect pressed state, and
once for the final click assertion. The script asserts that `click=1` was
observed.

## Raw files

- `build.log`: pinned native build output.
- `gtk/app.out`, `gtk/app.err`, `gtk/smoke.log`: GTK backend raw output.
- `gtk/idle.png`, `gtk/hover.png`, `gtk/pressed.png`, `gtk/released.png`,
  `gtk/disabled-hover.png`: GTK frame captures.
- `x11/app.out`, `x11/app.err`, `x11/smoke.log`: X11/EGL backend raw output.
- `x11/idle.png`, `x11/hover.png`, `x11/pressed.png`, `x11/released.png`,
  `x11/disabled-hover.png`: X11 frame captures.
- `SHA256SUMS`: checksums for the committed artifacts.

## Scope and limits

This proves the Linux GTK3/GtkGLArea and X11/EGL paths under an Xvfb-simulated
X11 seat. It does not claim a physical desktop, Wayland seat, or macOS/Windows
GUI parity. The Cairo backend is not exercised by this particular smoke; it
shares the same core paint path.
