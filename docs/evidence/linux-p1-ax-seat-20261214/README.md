# Linux P1 AT-SPI / Fcitx5 / physical-seat matrix

Date: 2026-12-14 (Asia/Shanghai). Baseline: NaxUI `main` at
`368416f89e5e8e884f585035a9a1a9c0c87200e6`, checked out in the fresh
`/tmp/naxui-linux-p1-ax-seat-20261214` worktree. Only this evidence directory
was added; no product code was changed and nothing was merged.

Host: Ubuntu 24.04.3 LTS, Linux 6.8.0-147-generic, x86_64, uid 1000.
The login session is `tty1`/`seat0`, `Active=no`; this shell has no
`DISPLAY` or `WAYLAND_DISPLAY`. `sudo -n true` exits `1` with
`sudo: a password is required`.

Toolchain: the pinned source tree is
`/home/chuang/Code/NaxUI/.toolchain/nax-src`; its `.nax-pin` says
`weekly.2026.50` / `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`, and
`build/nax --version` prints `nax v0.7.4 - release build 2026-12-14`.
`nax-src` is a nested source directory, not a git checkout: `git -C` resolves
the parent NaxUI repository, so the `.nax-pin` and compiler version are the
authoritative pins used here.

## Verdict

| Item | Result | Exact evidence |
| --- | --- | --- |
| System-level Fcitx5 instead of local prefix | **BLOCKED / UNVERIFIED** | `fcitx5` absent; `apt-get install -y fcitx5` exits `100` with the dpkg lock error in `fcitx5-system-install.stderr.log` |
| Local-prefix Fcitx5 GUI path | **PASS** | Real Fcitx5 5.1.7 + libpinyin GTK3 preedit/commit and AT-SPI value; exit `0` |
| Second AT-SPI consumer beyond Orca | **PASS** | Independent pyatspi GUI smoke: `atspi: PASS`, `atspi-write: PASS`, `atspi-selection: PASS`; exit `0` |
| Second GUI screen reader with speech | **BLOCKED / UNVERIFIED** | Accerciser/Fenrir/BRLTTY/Emacspeak not installed; `apt-get install -y accerciser` exits `100` at the dpkg lock |
| Physical-seat-equivalent Wayland input | **BLOCKED / UNVERIFIED** | `/dev/uinput` open = `EACCES`; ydotool exits `134`; wtype exits `1`; Weston DRM exits `1` |
| Nested Weston X11 seat as a fallback | **FAIL / not physical** | Weston and the Wayland client started, XTEST and X focus were present, but no keydown/keyup reached `keyboard_probe` |

The local-prefix Fcitx5 pass must not be described as a system-level install.
The pyatspi pass must not be described as a second screen reader with speech.
The nested Weston X11 result is not physical DRM/uinput evidence.

## (a) System-level Fcitx5

No system binary or package is present:

```text
$ command -v fcitx5
command -v fcitx5: MISSING
$ dpkg-query -W ... fcitx5
dpkg-query: no packages found matching fcitx5
```

The real install attempt is captured in
`fcitx5-system-install.stdout.log` / `.stderr.log` / `.exit-status`:

```text
E: Could not open lock file /var/lib/dpkg/lock-frontend - open (13: Permission denied)
E: Unable to acquire the dpkg frontend lock (/var/lib/dpkg/lock-frontend), are you root?
exit=100
```

`sudo -n true` also failed with `sudo: a password is required` (see
`environment.txt`). The package is available and installable in principle
(`fcitx5` candidate `5.1.7-1build3`, `fcitx5-frontend-gtk3` candidate
`5.1.1-1build2`, `fcitx5-chinese-addons` candidate `5.1.3-1build3`; see
`fcitx5-system-policy.txt`), but this uid cannot install it system-wide.

### Local-prefix control run

The existing smoke was run against the unpacked prefix
`/tmp/fcitx5-local/root` plus the patched libime libraries:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
PKG_CONFIG_PATH=/tmp/naxui-gtk-dev/root/usr/lib/x86_64-linux-gnu/pkgconfig \
NAXUI_FCITX5_PREFIX=/tmp/fcitx5-local/root \
NAXUI_FCITX5_PATCHED_LIB_DIR=/tmp/fcitx5-local/patched-libime:/tmp/fcitx5-local/patched \
NAXUI_FCITX5_ARTIFACT_DIR="$PWD/docs/evidence/linux-p1-ax-seat-20261214/fcitx5-local" \
NAXUI_FORCE_REBUILD=1 \
  ./tests/smoke/fcitx5_ime_smoke.sh
```

Result: exit `0`, real engine `pinyin`, exact native log:

```text
naxui-ime: preedit active=1 text=n caret=0
naxui-ime: preedit active=1 text=ni caret=0
naxui-ime: preedit active=1 text=ni h caret=0
naxui-ime: preedit active=1 text=ni ha caret=0
naxui-ime: preedit active=1 text=ni hao caret=0
naxui-ime: commit text=你好 bytes=6
fcitx5-ime: engine=pinyin ... value=你好
```

The AT-SPI textbox snapshot has `value="你好"` and `focused=true`;
`fcitx5-selected-im.txt` is `pinyin`. The derived assertion file is
`fcitx5-local.assertions.txt`:

```text
PASS fcitx5-preedit-active text=ni hao
PASS fcitx5-commit-text=你好
PASS fcitx5-atspi-value=你好
PASS fcitx5-engine=pinyin
```

The process ran as a GTK3 window on Xvfb display `:365`; this is a real
Fcitx5/libpinyin engine and real GTK commit path, but not a system install,
physical seat, or physical keyboard. `fcitx5-local.stderr.log` contains only
the pinned Nax linker warning about `acosw.S.o` and the executable stack; it
does not contain an assertion failure. The preedit/commit screenshots are
non-empty (`fcitx5-preedit.png`, `fcitx5-preedit-screen.png`,
`fcitx5-commit.png`).

## (b) Second AT-SPI consumer and second screen reader

System Orca is present at `/usr/bin/orca` (package `orca 46.1-1ubuntu1`), and
the system speech stack is present (`speech-dispatcher 0.12.0~rc2-2build3`,
`espeak-ng 1.51+dfsg-12build1`). `orca` in `PATH` resolves first to the Orca
agent CLI, so the screen reader must be invoked as `/usr/bin/orca`.

The independent-consumer smoke used the local pyatspi prefix and a fresh
ATK build:

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
PKG_CONFIG_PATH=/tmp/naxui-gtk-dev/root/usr/lib/x86_64-linux-gnu/pkgconfig \
PYTHONPATH=/tmp/naxui-pyatspi/root/usr/lib/python3/dist-packages \
NAXUI_LINUX_NATIVE_DIR="$(mktemp -d /tmp/naxui-p1-atspi-native.XXXXXX)" \
NAXUI_FORCE_REBUILD=1 \
NAXUI_BUILD_SUPPORT_BINARIES=0 \
NAXUI_ATSPI_ARTIFACT_DIR=/tmp/naxui-p1-atspi-evidence/artifacts \
  ./tests/smoke/atspi_smoke.sh
```

The guest compiled `atspi.o`, `shim.o`, `gl.o`, `image.o`, `text.o`,
`platform.o`, `diagnostics.o` and linked `native_a11y_guest`; it ran under
Xvfb + `dbus-run-session` + `at-spi-bus-launcher`. Exit status `0`. Exact
PASS names:

```text
atspi: PASS
atspi-write: PASS
atspi-selection: PASS
```

The tree/action probe read `entry name='名字' value='你好 42'`, invoked the
`提交` push button, and observed the status change `你好 41 -> 你好 42`.
The text-write probe exercised caret, reverse selection, multi-selection,
overlap merge, indexed removal and empty-range rejection; the selection
probe exercised UTF-8/emoji offsets, clamping, inactive state and signals.
This is a second independent AT-SPI **consumer**, not a second screen
reader with speech.

`atspi-consumer/atspi-smoke.stderr.log` is non-empty: it contains
`-Wunused-parameter` warnings from `native/shim.c`/`native/platform.c` and
the pinned Nax linker `acosw.S.o` GNU-stack warning. Those are compiler/link
warnings, not runtime assertion failures; the smoke exit status is `0` and
all three PASS names above are present.

No second GUI screen reader is installed:

```text
accerciser: not installed (candidate 3.42.0-1ubuntu0.1)
fenrir:     not installed (candidate 1.9.8-1ubuntu0.1)
brltty:     not installed (candidate 6.6-4ubuntu5)
emacspeak:  not installed (candidate 53.0+dfsg-2)
python3-pyatspi: not installed system-wide
```

`apt-get install -y accerciser` exits `100` with the same dpkg lock error
as Fcitx5 (`accerciser-install.stderr.log`). Accerciser would be an AT-SPI
inspector, not a speech screen reader, even if installed. The only
system-level screen reader here remains Orca.

## (c) Physical-seat-equivalent Wayland input

### Device capability

`/dev/uinput` is `crw------- root:root` (0600); uid 1000 is not root and is
not in the `input` group. The real open attempts are in
`seat/device-permissions.txt`:

```text
OPEN_FAIL /dev/uinput errno=13 strerror='Permission denied'
OPEN_FAIL /dev/dri/card0 errno=13 strerror='Permission denied'
OPEN_FAIL /dev/input/event1 errno=13 strerror='Permission denied'
```

`loginctl` reports the only session as `tty1`, `Active=no`; `/run/seatd.sock`
does not exist. `/dev/dri/card0` is root:video 0660 and `/dev/input/event1`
is root:input 0660; this uid is in neither group and has no ACL grant.

### uinput / ydotool

`ydotool 0.1.8-3build1` and `wtype 0.4-3` were downloaded with
`apt-get download` and unpacked under
`/tmp/naxui-p1-seat-evidence/input-root`; no system install was attempted.
`ydotool type hello` exits `134`:

```text
ydotool: notice: ydotoold backend unavailable (may have latency+delay issues)
terminate called after throwing an instance of 'std::runtime_error'
  what():  failed to open uinput device
```

This is the expected consequence of the `/dev/uinput` EACCES above.

### wtype

With a real Weston 13 headless compositor (pixman, kiosk shell) and its
Wayland socket, `wtype -M ctrl -k a -m ctrl` exits `1`:

```text
Compositor does not support the virtual keyboard protocol
```

Weston 13 does not expose `zwp_virtual_keyboard_manager_v1`; no other
compositor supporting that protocol is installed. wtype therefore cannot be
used as a fallback here, and even a working wtype path would be a virtual
keyboard protocol, not a physical/uinput seat.

### Weston DRM backend

`XDG_RUNTIME_DIR=<isolated> timeout 10s weston --backend=drm --idle-time=0`
exits `1`. The complete log is `seat/weston-drm.log`; the exact blockers are:

```text
[libseat/backend/seatd.c:64] Could not connect to socket /run/seatd.sock: No such file or directory
[libseat/libseat.c:76] Backend 'seatd' failed to open seat, skipping
[libseat/libseat.c:76] Backend 'logind' failed to open seat, skipping
[common/terminal.c:162] Could not open target tty: Permission denied
[seatd/seat.c:222] Could not open device: client is not active
[seatd/client.c:238] Could not open device: Operation not permitted
no drm device found
fatal: failed to create compositor backend
```

There is no active logind DRM/seat handoff and no video/input/root access.

### Nested Weston X11 fallback

An optional fallback used the root-owned but accessible Xorg `:1`
(`1024x768`, `-ac`). Weston 13 with `--backend=x11 --renderer=pixman
--shell=kiosk` started and created its socket; `keyboard_probe` reported
`GTK3 + GtkGLArea window backend (p1-nested2)`. `xdotool` set X input focus
to the Weston window (`getwindowfocus_after=2097157`), and `XTEST version
2.2` was available. Nevertheless, XTest key injection produced no
`keyboard-probe event=down` or `event=up` in `seat/keyboard-nested2.log`.
This nested-X11 path is therefore **not proven** and is not physical-seat
evidence. The full diagnostic is `seat/nested-injection-diagnostics.txt`.

## Reproduce

Canonical command index: `commands.txt`. The commands require the existing
local GTK/pyatspi/Fcitx prefixes at `/tmp/naxui-gtk-dev/root`,
`/tmp/naxui-pyatspi/root`, and `/tmp/fcitx5-local`; those directories were
present on this host and are not part of the repository.

The most important distinction is:

- system Fcitx5: `apt-get install` / `/usr/bin/fcitx5` — blocked by uid 1000;
- local Fcitx5: unpacked `/tmp/fcitx5-local/root` — real engine PASS;
- AT-SPI consumer: independent pyatspi — real GUI PASS;
- AT-SPI screen reader: only system Orca is installed; no second speech reader;
- Wayland input: no uinput/DRM/seat access; Weston headless wtype FAIL; nested X11 not proven.

## Evidence map

- `environment.txt` — host, pin, permissions, session/seat, system Fcitx5 state.
- `fcitx5-local-version.txt` — local Fcitx5 engine version (`5.1.7`).
- `fcitx5-system-policy.txt`, `fcitx5-system-install.*` — system install availability and exact failure.
- `fcitx5-local.*`, `fcitx5-local/` — local-prefix IME run, assertions, screenshots, AT-SPI snapshot.
- `second-consumer-availability.txt`, `second-reader-policy.txt`, `accerciser-install.*` — second-reader availability/blockers.
- `atspi-consumer/` — full pyatspi smoke stdout/stderr/exit, tree, action, text-write and selection logs.
- `seat/device-permissions.txt` — uinput/DRM/input node metadata and open errors.
- `seat/ydotool-type.*`, `seat/wtype.*`, `seat/weston-drm.*` — input-injection failures.
- `seat/weston-headless.log` — headless Weston used by the wtype test.
- `seat/keyboard-nested*.log`, `seat/nested-injection-diagnostics.txt`, `seat/weston-x11*.log` — optional nested Weston X11 fallback, no key events.

`environment.txt` records `git_status=1 dirty_paths` because it was captured
while this evidence directory was still untracked; the only dirty path was
this directory. No product file was modified.

## Next actionable step

1. **System Fcitx5:** run the same smoke in a root/apt-capable CI image with
   `fcitx5 fcitx5-frontend-gtk3 fcitx5-chinese-addons` installed system-wide;
   omit `NAXUI_FCITX5_PREFIX`, verify `/usr/bin/fcitx5`,
   `fcitx5-remote -n` = `pinyin`, and rerun the preedit/commit/AT-SPI
   assertions.
2. **Second screen reader:** install a real second GUI screen reader (the
   system Orca 46.1 already exists; Accerciser is only an inspector), or run
   the existing Orca audit under a separate user/session if concurrent Orca
   instances are needed. If “second consumer” is sufficient, the pyatspi
   PASS above closes that narrower item.
3. **Physical seat:** provide an active logind seat with `video`/`input`
   access (or root/seatd plus a udev ACL for `/dev/uinput`), then rerun
   ydotool/wtype and Weston `--backend=drm`. Do not substitute the nested
   Weston X11 result for physical-seat evidence.
