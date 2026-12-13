# Linux GTK scroll interaction — Xvfb evidence

Date: 2026-12-13

Baseline: `origin/main` at `0717373abcf816255201e999e17bb722267bbd49`

Branch: `wzzc-dev/naxui-linux-gtk-scroll-mask`

## Toolchain

- Pinned Nax: `weekly.2026.50`
- Commit: `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`
- Platform: `linux-amd64`
- Tarball SHA-256: `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`
- `nax --version`: `nax v0.7.4 - release build 2026-12-12`
- Host: Ubuntu 24.04.3 LTS, x86_64

## Defect and fix

The GTK backend registered button-press, key, pointer-motion, enter and leave
masks, but not `GDK_SCROLL_MASK` or `GDK_BUTTON_RELEASE_MASK`. Wheel events and
button releases therefore never reached the GTK callbacks. In addition,
`gtk_motion_cb` discarded the event modifier state and always emitted
`NU_EVENT_POINTER_MOVE`, so dragging could not become `NU_EVENT_POINTER_DRAG`.

`native/shim.c` now registers both missing masks and maps a held button-1 motion
to event `13` with the real Shift/Ctrl/Alt/Meta state; ordinary hover still
emits `NU_EVENT_POINTER_MOVE`.

## Command

```sh
NAXUI_BUILD_SUPPORT_BINARIES=0 ./scripts/build-native.sh \
  examples/scroll_interaction/scroll_interaction.n build-linux/scroll-interaction

NAXUI_SMOKE_BIN="$PWD/build-linux/scroll-interaction" \
NAXUI_SMOKE_OUTDIR="$PWD/test-results/linux-runtime/scroll-interaction" \
NAX_ROOT="$PWD/.toolchain/nax-src" \
./tests/smoke/scroll_interaction_linux_smoke.sh
```

The script re-execs itself under `xvfb-run` and starts Openbox when available.
It uses real X11 capture and `xdotool` input against a GTK3/GtkGLArea window.

## Result

`smoke.log` contains 48 `PASS` lines and no `FAIL`; the script exited `0`.
Covered behavior:

- GTK3 + GtkGLArea window creation and `860x675` screenshots;
- wheel inner→outer propagation at `0/0`, `0/40`, `0/80`, back to `0/0`;
- scrollbar idle track/thumb colors `797979`/`525252`, hover `6d9cfe`/`ffffff`
  and no hover bleed outside the strip;
- thumb drag to the outer limit (`outer=168`), release, and pixel movement from
  the top to the bottom of the track;
- scrollbar click over tree content is consumed and does not steal focus;
- nested keyboard chain: inner `40`, `80`, `90`, then parent `30`; PageUp,
  End, Home and PageDown use actual remaining deltas with no duplicates;
- root fallback from `y=538` to a smaller y on End and back to `538` on Home;
- input, tree and select keep their own keyboard behavior and focus;
- final PNG hash differs from the initial frame.

`app.log` reports `native: GTK3 + GtkGLArea window backend`; this is a real GTK
window under Xvfb, not a compile-only or shared-core assertion.

Regression runs on the same modified `native/shim.c`:

- `event_linux_smoke.sh`: GTK and X11 both report
  `event-propagation=PASS`, exit `0` (`regression-event.log`);
- `keyboard_linux_smoke.sh`: GTK and X11 both report
  `key-bridge=PASS`, exit `0` (`regression-keyboard.log`).

## Raw files

- [`smoke.log`](smoke.log)
- [`app.log`](app.log)
- [`openbox.log`](openbox.log)
- [`regression-event.log`](regression-event.log),
  [`regression-keyboard.log`](regression-keyboard.log)
- [`initial.png`](initial.png), [`hover.png`](hover.png),
  [`after-drag.png`](after-drag.png), [`final.png`](final.png)
- [`SHA256SUMS`](SHA256SUMS)

## Scope and limits

This proves the Linux GTK3/GtkGLArea path on a simulated X11 seat. It does not
claim a physical desktop, Wayland seat, trackpad precise deltas, OS-native
scrollbar theming, inertia/bounce, or Windows GUI parity. The X11/EGL and Cairo
backends share the native core but are not exercised by this specific smoke.
