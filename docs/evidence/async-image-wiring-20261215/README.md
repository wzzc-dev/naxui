# Async image wiring: Linux X11/GTK runtime snapshot

Date: 2026-12-15

Code head under test (after rebasing onto `main` at `52e7266`):

```text
eacb83c
fix(native): harden async image concurrency and retries
```

This head includes the wiring commit, the main-queue wake fix, the
callback-quiescence fix, serialized worker initialization, bounded retry
policy, and the native-platform hook-latch fix. It closes the reviewed
READY-slot saturation and callback-unregister races, and hands off the macOS
completion wake to the main queue instead of calling AppKit from the image
worker. The final rebase base is `52e7266`; the evidence below was rerun on the
rebased code, not copied from the earlier base.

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
  ./build-linux/visuals_async --snapshot /tmp/naxui-wiring-visuals-postfix.png --theme light
```

Result:

```text
build exit status: 0
run exit status: 0
[NaxUI] wrote /tmp/naxui-wiring-visuals-postfix.png at 1350ms
PNG image data, 720 x 840, 8-bit/color RGB, non-interlaced
SHA-256 c47b41f2fb3a20f2fe3983430e410c9f6aac2257c47a30a6dd70728bf5d58a50
```

The same snapshot was rerun after the main-queue wake fix with identical
output and SHA-256; the exact run log is in `postfix-rerun.txt`.

`visuals-async.png` is the exact snapshot produced by the command above.

An additional live-window run uses the same binary without `--snapshot`:

```sh
xvfb-run -a -s '-screen 0 1200x1000x24' bash
./build-linux/visuals_async --theme light
# wait for the GTK window, then:
import -window "$(xdotool search --name 'NaxUI Visuals' | head -1)" \
  /tmp/naxui-wiring-live-postfix2.png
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
