# Linux native typography verification

Date: 2026-12-15

Branch: `wzzc-dev/naxui-typography-native-linux-20261215`

Base: `d10e91d` (`test(web): assert pressed overlay state and disabled reset (#132)`)

## Scope

- The Linux native backend now passes `font_family` and `letter_spacing_milli`
  through the core styled text hooks into Pango.
- Letter spacing uses `pango_attr_letter_spacing_new` and is converted from
  thousandths of a pixel to Pango units.
- The GL text texture cache keys both family and spacing.
- Styled hooks are installed only for `linux-*` backends; macOS, Windows, and
  portable builds keep their legacy text behavior through link-compatible
  stubs.
- Baseline ascent/descent comes from the first Pango line extent, whose
  `logical.y` is baseline-relative. Layout extents remain the fallback.

Changed implementation files:

- `native/text.c`
- `native/gl.c`
- `native/shim.c`
- `native/native.n`
- `native/platform.c`
- `examples/typography_native/typography_native.n`

## Results

### Direct Pango probe

Command:

```sh
./docs/evidence/linux-typography-20261215/run-probe.sh
```

Result: `PROBE PASS`; see `probe_text.log`.

The probe measured the same sample with the default family, `DejaVu Sans Mono`,
2500 milli-pixel tracking, and mono plus tracking. Widths were distinct
(`294`, `357`, `344`, and `407`), ascent/descent were nonzero (`26`/`7`), and
both Pango rendering and direct Cairo drawing produced ink. Tracked rendering
increased the generated texture width from `298` to `348` pixels.

### Native GUI

The native example was built with:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
./scripts/build-native.sh \
  examples/typography_native/typography_native.n \
  /tmp/naxui-typography-native
```

It ran on Xvfb with the GTK3 + GtkGLArea backend. `xdotool` reported a real
`720x560` X11 window. Runtime output was:

```text
native: color-emoji state=monochrome font="" file=""
[typography] default_w=272 mono_w=336 tracked_w=322
native: GTK3 + GtkGLArea window backend (:97)
```

`gui.png` is the captured screen and `gui-ocr.txt` contains OCR from that
capture. The capture includes the heading and all four rendered rows: default
family, DejaVu Sans Mono, 2.5 px letter spacing, and mono plus tracking.

### Shared tests

Command:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
./scripts/test-nax.sh tests/tests.n tests/rich_text/rich_text.n \
  tests/rich_editor/rich_editor.n
```

The complete log is `shared-tests.log`:

- `tests/tests.n`: 121/121 passed
- `tests/rich_text/rich_text.n`: 18/18 passed
- `tests/rich_editor/rich_editor.n`: 19/19 passed

The same tree also passed the adjacent regression suites:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
./scripts/test-nax.sh tests/tests.n tests/rich_text/rich_text.n \
  tests/rich_editor/rich_editor.n tests/alignment/alignment.n \
  tests/visuals/visuals.n tests/overlays/overlays.n \
  tests/controls_wave1/controls_wave1.n \
  tests/layout_primitives/layout_primitives.n \
  tests/web_layout_primitives/serializer/serializer.n
```

- `tests/alignment/alignment.n`: 13/13 passed
- `tests/visuals/visuals.n`: 21/21 passed
- `tests/overlays/overlays.n`: 20/20 passed
- `tests/controls_wave1/controls_wave1.n`: 13/13 passed
- `tests/layout_primitives/layout_primitives.n`: 23/23 passed
- `tests/web_layout_primitives/serializer/serializer.n`: 5/5 passed

### C warning check

`c-warnings.log` records individual `-Wall -Wextra` compiles of `text.c`,
`gl.c`, `shim.c`, and `platform.c`. The changed files compile cleanly. The log
contains only pre-existing warnings in `shim.c` (`gtk_commit_cb`) and the
portable stubs in `platform.c`.
