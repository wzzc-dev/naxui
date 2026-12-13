# OpenUI renderer evidence — 2026-12-14

Environment: Linux x86_64, pinned Nax toolchain (`weekly.2026.50`), offscreen
Native snapshot path.

## Artifacts

| File | What it proves |
| --- | --- |
| [`openui-stream.png`](openui-stream.png) | The checked-in OpenUI fixture renders to a 1160×860 native PNG. |
| [`openui-stream-dump.txt`](openui-stream-dump.txt) | Full fixture: 19 statements, 26 components, no diagnostics, inspected `node_t` tree. |
| [`layout-check.log`](layout-check.log) | Native layout check passed at 960, 1160, and 1280 px. |
| [`tests.log`](tests.log) | `tests/openui_renderer/openui_renderer.n`: 17/17 passing. |
| [`build.log`](build.log) | Native demo build/link succeeded. |

## Commands

```bash
./scripts/openui-test.sh

./scripts/openui-demo.sh \
  --snapshot docs/evidence/openui-renderer-2026-12-14/openui-stream.png \
  --dump-tree \
  > docs/evidence/openui-renderer-2026-12-14/openui-stream-dump.txt 2>&1

./build-linux/openui_stream --layout-check \
  > docs/evidence/openui-renderer-2026-12-14/layout-check.log 2>&1

NAXUI_BUILD_SUPPORT_BINARIES=0 \
  ./scripts/build-native.sh examples/openui_stream/openui_stream.n \
  build-linux/openui_stream \
  > docs/evidence/openui-renderer-2026-12-14/build.log 2>&1
```

The snapshot mode sets the cumulative source to the complete fixture before
rendering, so reviewers without a GUI see the same final tree the streaming
window converges to. The interactive mode emits one line every 190 ms and
invalidates the native view after each chunk.

## Notes

- The PNG is produced by NaxUI's native offscreen renderer, not by a browser or
  WebView.
- `select 1%` and `table-row 1%` in the inspected dump are NaxUI's compact
  inspect annotations for selected index/row position, not parse errors.
- No API keys, network calls, or external services are used.
