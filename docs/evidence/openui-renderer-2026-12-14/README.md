# OpenUI renderer evidence — 2026-12-14

Environment: Linux x86_64, pinned Nax toolchain (`weekly.2026.50`), offscreen
Native snapshot path.

## Artifacts

| File | What it proves |
| --- | --- |
| [`openui-stream.png`](openui-stream.png) | The checked-in OpenUI fixture renders to a 1160×860 native PNG. |
| [`openui-stream-dump.txt`](openui-stream-dump.txt) | Full fixture: 19 statements, 26 components, no diagnostics, inspected `node_t` tree. |
| [`openui-stream-live.png`](openui-stream-live.png) | A live local-model SSE response renders to a 1160×860 native PNG. |
| [`openui-stream-live-dump.txt`](openui-stream-live-dump.txt) | Live source marker, 14 statements, 16 components, no diagnostics, inspected `node_t` tree. |
| [`layout-check.log`](layout-check.log) | Native layout check passed at 960, 1160, and 1280 px. |
| [`tests.log`](tests.log) | `openui_renderer` 17/17 and `openui_stream` 4/4 passing. |
| [`build.log`](build.log) | Native demo build/link succeeded. |
| [`openui-native-demo-live.mp4`](openui-native-demo-live.mp4) | 60s live X11 recording: title card, real model SSE, native form/table/chart, `@Set`, `@Reset`, `@ToAssistant`. Untracked submission asset. |
| [`openui-native-demo-live-poster.jpg`](openui-native-demo-live-poster.jpg) | Poster frame from the live recording. Untracked submission asset. |

## Commands

```bash
./scripts/openui-test.sh

./scripts/openui-demo.sh \
  --snapshot docs/evidence/openui-renderer-2026-12-14/openui-stream.png \
  --dump-tree \
  > docs/evidence/openui-renderer-2026-12-14/openui-stream-dump.txt 2>&1

OPENUI_API_KEY=... OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
  OPENUI_MODEL=group/ds-v4.1-flash-local OPENUI_MAX_TOKENS=800 \
  ./scripts/openui-demo.sh --live \
  --snapshot docs/evidence/openui-renderer-2026-12-14/openui-stream-live.png \
  --dump-tree \
  > docs/evidence/openui-renderer-2026-12-14/openui-stream-live-dump.txt 2>&1

./build-linux/openui_stream --layout-check \
  > docs/evidence/openui-renderer-2026-12-14/layout-check.log 2>&1

NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/openui_stream/openui_stream.n \
  build-linux/openui_stream \
  > docs/evidence/openui-renderer-2026-12-14/build.log 2>&1
```

The snapshot mode sets the cumulative source to the complete fixture before
rendering, so reviewers without a GUI see the same final tree the streaming
window converges to. Live snapshot mode waits for the model SSE stream and then
renders the same cumulative tree headlessly. The interactive fixture mode emits
one line every 190 ms and invalidates the native view after each chunk; live
interactive mode invalidates after each model content delta.

## Notes

- The PNG is produced by NaxUI's native offscreen renderer, not by a browser or
  WebView.
- `select 1%` and `table-row 1%` in the inspected dump are NaxUI's compact
  inspect annotations for selected index/row position, not parse errors.
- The fixture evidence uses no API keys or external services. The live-model
  evidence uses an OpenAI-compatible local gateway; the hosted Thesys Gateway
  was not verified without a `THESYS_API_KEY`.
- No API key is stored in this directory, in the recording, or in the
  repository. The recording is a genuine X11 capture of the native process;
  the first 5 seconds are a separate title card, not synthesized UI.
