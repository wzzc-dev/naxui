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
This is a real Linux native X11/GTK application run and paint path under
Xvfb, not a shared-core/static check. It is not hardware-GPU evidence and
does not claim macOS or Windows runtime coverage.
