# OpenUI Renderer Evidence — 2026-12-15

This directory contains the macOS arm64 evidence for the Burn The Chat ·
OpenUI Buildathon Renderer submission.

## Submission assets

| File | Contents |
| --- | --- |
| `openui-renderer-macos-demo.mp4` | 56.5-second real screen capture, H.264, 1440×960, 30 fps, silent, burned-in captions. Untracked; do not commit the MP4. |
| `openui-renderer-macos-demo-poster.jpg` | 1440×960 poster frame extracted from the final video. |
| `openui-stream.png` | Offscreen native render of the checked-in fixture. |
| `openui-stream-dump.txt` | Fixture statement/component counts, diagnostics, and native tree inspection. |
| `openui-stream-live.png` | Offscreen native render from the local live gateway. |
| `openui-stream-live-dump.txt` | Live statement/component counts, diagnostics, and native tree inspection. |
| `build.log` | Final macOS arm64 build output. |
| `tests.log` | Final focused test output (20/20 renderer, 5/5 stream). |
| `layout-check.log` | Final layout guard output at 1160, 1280, and 1440 px widths. |

## Recording environment

- macOS arm64, Xcode/CMake toolchain, NaxUI native Cocoa/Metal backend.
- Display: 3840×2160 Retina; UI looks like 1920×1080.
- App window bounds reported by macOS: `240,30 1440×986` including the title
  bar. The captured app region was `240,37,1440×960`; it contains only the app
  window and no terminal or desktop.
- Live gateway: `http://127.0.0.1:3425/v1`, model
  `group/deepseek-v4.1-flash-1017-local`, environment key `OPENUI_API_KEY=local`.
  The gateway `/v1/models` endpoint was checked before the take. No hosted
  Thesys credential was available, so the hosted gateway was not exercised.
- The recording mode types into the real prompt and invokes the real native
  `ui.tap` paths; it does not synthesize a screen or replay a screenshot.

## Live capture command

The raw capture was recorded in one shell so launch, focus, and recording use
the same app instance:

```bash
pkill -f '/build-macos/openui_stream' 2>/dev/null || true
OPENUI_API_KEY=local \
OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
OPENUI_MODEL=group/deepseek-v4.1-flash-1017-local \
OPENUI_MAX_TOKENS=700 OPENUI_STREAM_PACE_MS=30 \
OPENUI_MAX_RETRIES=2 OPENUI_RETRY_BASE_MS=500 \
./build-macos/openui_stream --live --record-demo \
  > /tmp/openui-main-final.log 2>&1 &

sleep 0.8
osascript -e 'tell application "System Events" to set frontmost of process "openui_stream" to true'
sleep 0.25
screencapture -v -V 58 -x -R 240,37,1440,960 /tmp/openui-main-final.mov
```

The raw take was 58.001667 seconds at 2880×1920 (Retina capture of the
1440×960 region). The final edit trims the main footage to 48 seconds, adds a
4.5-second title card and a 4-second end card, and burns in captions using
ASS/libass.

## Final edit

Title card: 1920×1280 H.264, 4.5 seconds. End card: 1920×1280 H.264,
4 seconds. Both are scaled to 1440×960 and concatenated with the 48-second
main clip. The final encode is H.264/libx264, CRF 19, `yuv420p`, 30 fps, no
audio, with captions burned in.

Final ffprobe:

```text
codec_name=h264
width=1440
height=960
r_frame_rate=30/1
pix_fmt=yuv420p
duration=56.500000
size=903762
format_name=mov,mp4,m4a,3gp,3g2,mj2
```

Poster: `openui-renderer-macos-demo-poster.jpg`, 1440×960 MJPEG, 116 KB.

## Observed native action trail

The live take reported these callbacks from real native controls:

```text
[openui-action] state name Grace
[openui-action] state name reset
[openui-action] state plan reset
[openui-action] assistant ToAssistant Review Ada on Pro
[openui] recording walkthrough complete
```

The stream status showed `300 content chunks · 970 bytes`, attempts `1`,
`16 statement(s) · 18 component(s)`, and zero diagnostics. The action log in
the UI shows Summary/Order tab selections, `@Set $name = Grace`,
`@Reset $name`, `@Reset $plan`, and the `@ToAssistant` callback.

## Validation

```text
./scripts/openui-test.sh
All 20 tests passed.
All 5 tests passed.
```

The macOS build completed successfully, producing a 35,468,368-byte arm64
`build-macos/openui_stream` binary. `--layout-check` passed at 1160, 1280, and
1440 px widths. The fixture snapshot was 1440×960 with 19 statements,
28 components, and no diagnostics. The local live snapshot was 1440×960 with
16 statements, 18 components, and no diagnostics.

## Limitations and provenance

- The video is a real macOS screen capture of the app and local live gateway;
  it is not a slideshow or mocked UI.
- The component set is a tested subset of the OpenUI default library. The
  unsupported matrix is documented in `docs/openui-renderer.md` and
  `docs/openui-submission.md`.
- `@OpenUrl` is an observable native event in this MVP, not an OS browser
  handoff.
- The hosted Thesys Gateway was not tested; the local OpenAI-compatible
  gateway and the checked-in deterministic fixture were tested.
- No API key, secret, terminal, notification, desktop, or unrelated window is
  present in the final MP4 or poster. The environment-only `OPENUI_API_KEY=local`
  value is not a hosted credential.
