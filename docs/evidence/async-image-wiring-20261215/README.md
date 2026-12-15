# Async image wiring: Linux X11/GTK runtime snapshot

Date: 2026-12-15

Head under test:

```text
40bc0b14cd1694cf653e58cc08a978465ba708a5
feat(native): wire async image acquire into paint
```

Toolchain:

```text
nax v0.7.4 - release build 2026-12-14
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
```

Commands:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/visuals/visuals.n build-linux/visuals_async

xvfb-run -a -s '-screen 0 1200x1000x24' timeout 60s \
  ./build-linux/visuals_async --snapshot /tmp/naxui-wiring-visuals.png --theme light
```

Result:

```text
build exit status: 0
run exit status: 0
[NaxUI] wrote /tmp/naxui-wiring-visuals.png at 1350ms
PNG image data, 720 x 840, 8-bit/color RGB, non-interlaced
SHA-256 c47b41f2fb3a20f2fe3983430e410c9f6aac2257c47a30a6dd70728bf5d58a50
```

`visuals-async.png` is the exact snapshot produced by the command above.

An additional live-window run uses the same binary without `--snapshot`:

```sh
xvfb-run -a -s '-screen 0 1200x1000x24' bash
./build-linux/visuals_async --theme light
# wait for the GTK window, then:
import -window "$(xdotool search --name 'NaxUI Visuals' | head -1)" \
  /tmp/naxui-wiring-live.png
```

The run log is `live-window.txt` and the captured window is
`visuals-live-window.png`. It reports
`native: GTK3 + GtkGLArea window backend (:99)` and a valid 720 x 840 PNG.
This is a real Linux native X11/GTK application window and paint path under
Xvfb, not a shared-core/static check. It is not hardware-GPU evidence and does
not claim macOS or Windows runtime coverage.

Additional checks on this head:

- `build.txt`: native link exit 0.
- `sanitizers.txt`: `sanitizer checks passed` (the crash-report smoke's
  expected signal 139 is the harness's intentional crash path).
- `visuals-tests.txt`: `All 21 tests passed`, including image layout and
  missing-image fallback.
