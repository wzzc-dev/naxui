# Linux system Orca overlay/widgets AT-SPI evidence (2026-12-15)

Tested tree: `main` / `5d2dc3f5d67c9097d31d79f86f27c4cd857e7f3d`.
`b5f9b888e1151ceed22e1ba42dc5424ce82a7ad9` is the retained-layout
fingerprint source commit; `5d2dc3f` adds only its evidence directory and the
production-readiness documentation. This run therefore exercised the same
native source as `b5f9b88`.

Runtime:

- Ubuntu 24.04, Linux x86_64, kernel `6.8.0-147-generic`.
- Distribution GNOME Orca `/usr/bin/orca` **46.1** (`orca 46.1-1ubuntu1`).
- `speech-dispatcher 0.12.0~rc2-2build3`, `at-spi2-core 2.52.0-1build1`.
- Xvfb + openbox + a private D-Bus session; GTK3/GtkGLArea native windows.
- Pinned Nax `weekly.2026.50`
  (`f19737caacc3a7aa270a74ae79ff0cd67fe79bce`), Linux amd64,
  `nax v0.7.4 - release build 2026-12-14`.

The host has the runtime GTK3/ATK libraries but not the `libgtk-3-dev`
pkg-config metadata. The audit used the already extracted Ubuntu package
sysroot at `/tmp/naxui-orca-rt/root` for build headers/pkg-config; the Orca
and speech-dispatcher executables came from the system prefix (`/`).

## Command

```sh
cd /home/chuang/Code/NaxUI
NAXUI_LINUX_NATIVE_DIR=/tmp/naxui-orca-native-system-20261215 \
NAXUI_ORCA_PREFIX=/ \
NAXUI_ORCA_SYSROOT=/tmp/naxui-orca-rt/root \
NAXUI_ORCA_SCENARIOS=overlay,widgets \
NAXUI_ORCA_ARTIFACT_DIR="$PWD/docs/evidence/linux-orca-system-20261215" \
  bash scripts/audit-linux-orca-a11y.sh
```

Exit code `0`. Both scenarios ended with:

```text
orca-a11y: status=pass scenario=overlay
orca-a11y: status=pass scenario=widgets
```

## Results

`overlay/results.txt`: **50 PASS, 0 FAIL**. This covers:

- closed modal is absent from the AT-SPI tree;
- closed toast is absent from the AT-SPI tree;
- popover is exposed as a dialog and its menu item has a real button role;
- opening the modal moves AT-SPI focus into the dialog, Tab stays in the focus
  scope, and Escape restores focus to the opener;
- toast is exposed as `status` with `liveRegion=true`, is dismissed through the
  AT-SPI `click` action, and disappears from the tree after dismissal;
- Orca speech includes `Open dialog push button.`,
  `Cancel dialog push button.`, and `Draft saved`;
- `Draft saved` occurs **exactly once** in Orca speech for the toast scenario;
- captured speech-dispatcher audio is non-silent
  (`nonzero=4267520` samples).

`widgets/results.txt`: **8 PASS, 0 FAIL**. This covers:

- the full AT-SPI tree and frame are present;
- Tab moves AT-SPI focus to the expected control;
- tablist/table/list/row/cell roles are semantic, not `ATK_ROLE_UNKNOWN`;
- Orca speaks `NaxUI Widgets frame.`;
- captured speech audio is non-silent (`nonzero=939924` samples).

## Files

- `overlay/results.txt`, `widgets/results.txt`: exact PASS/FAIL matrices.
- `overlay/failures.txt`, `widgets/failures.txt`: both empty.
- `overlay/orca-speech.log`, `widgets/orca-speech.log`: exact
  `SPEECH OUTPUT` lines from the real Orca process.
- `overlay/orca-events.log`, `widgets/orca-events.log`: ATK/AT-SPI event
  trace.
- `overlay/orca-debug.log`, `widgets/orca-debug.log`: Orca debug logs.
- `overlay/a11y-*.json` and `overlay/a11y-*.txt`: tree/state snapshots for
  dialog, popover, toast-open, and toast-closed.
- `overlay/audio-stats.txt`, `widgets/audio-stats.txt` and
  `*/speechd-audio.log`: proof that speech reached the audio sink; raw PCM/WAV
  files were intentionally not committed to avoid a multi-megabyte binary
  artifact.
- `overlay/screenshot.png`, `widgets/screenshot.png`: captured runtime windows.

## Scope

This is real Linux GTK3/AT-SPI runtime evidence with the distribution Orca
screen reader, not a static ARIA check or a shared-core-only test. It does not
claim physical-seat Wayland, system-level Fcitx5, or screen readers other than
Orca.
