# Burn The Chat · OpenUI Buildathon submission

## Entry fields

**Project name:** NaxUI OpenUI Renderer

**One-line description:** A native OpenUI Lang renderer that turns streamed
model output into real macOS UI without React, a WebView, or a browser.

**Track:** Renderer

**Repository:** <https://github.com/wzzc-dev/NaxUI>

**Example path:** `examples/openui_stream`

**Video name:** `openui-renderer-macos-demo.mp4`

**Video location:**
`docs/evidence/openui-renderer-2026-12-15/openui-renderer-macos-demo.mp4`

**Video specs:** 56.5 seconds, H.264 MP4, 1440×960, 30 fps, silent, with
burned-in captions.

The video is an untracked submission asset. The repository carries its poster,
logs, screenshots, and reproduction notes. Add the final PR URL here once the
focused PR is open.

## What it is

OpenUI Lang is a generative-UI language. This entry makes it render in a place
where the public React renderer does not run: NaxUI's native layout and paint
stack. The app reads an OpenAI-compatible SSE stream, reparses the cumulative
OpenUI document on every content delta, and constructs a native
`ui.node_t` tree. The right-hand pane in the demo is that tree, live.

The implementation is from the public OpenUI specification. It does not vendor
or copy the React renderer. The parser, evaluator, schema registry, action
model, SSE client, and native mapping live in `openui/`.

## Install and run

Prerequisites: macOS arm64, Xcode command-line tools, CMake, and the pinned Nax
toolchain installed by the repository bootstrap script. The code also supports
the repository's Linux x86_64 target; the submitted recording is macOS arm64.

```bash
git clone https://github.com/wzzc-dev/NaxUI.git
cd NaxUI
./scripts/bootstrap-nax.sh

NAXUI_BUILD_SUPPORT_BINARIES=0 NAXUI_BUILD_SHARED_BINARIES=0 \
  ./scripts/build-native-macos.sh \
  examples/openui_stream/openui_stream.n \
  build-macos/openui_stream
```

Run the deterministic fixture demo:

```bash
./build-macos/openui_stream \
  --file examples/openui_stream/fixtures/order_form.openui
```

Or the scripted wrapper:

```bash
./scripts/openui-demo.sh --fixture
```

Live model mode uses an OpenAI-compatible chat-completions endpoint:

```bash
OPENUI_API_KEY=local \
OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
OPENUI_MODEL=group/deepseek-v4.1-flash-1017-local \
OPENUI_MAX_TOKENS=700 \
OPENUI_STREAM_PACE_MS=8 \
./build-macos/openui_stream --live
```

`OPENUI_API_KEY` / `THESYS_API_KEY` are environment-only and are never committed
or printed by the app. A hosted key can replace the local values.

Headless checks:

```bash
./scripts/openui-test.sh
./build-macos/openui_stream --fixture --layout-check
./build-macos/openui_stream --fixture \
  --snapshot /tmp/openui-stream.png --dump-tree
```

## 60-second demo outline

| Time | Shot / action |
| --- | --- |
| 0–4.5s | Title card: “OpenUI Lang → native NaxUI,” Renderer track, no React/WebView. |
| 4.5–7s | Two-pane app appears. The prompt is progressively typed into the real chat input; native Send starts the live SSE request. |
| 7–22s | Model deltas build the right-hand native tree; the status panel reports model, attempts, chunks, bytes, and diagnostics. |
| 22–25s | Native **Summary** tab is selected; the Table and BarChart become visible. |
| 25–27s | Native **Order** tab returns to the form. |
| 27–30s | **Use demo name** writes Grace into the native Customer field via `@Set`. |
| 30–35s | **Reset** restores `$name` and `$plan` to their document defaults via `@Reset`. |
| 35–38s | **Send to assistant** invokes `@ToAssistant`; the callback appears in the chat pane. |
| 38–40s | **Inspect OpenUI Lang** opens the source tail as secondary evidence. |
| 40–52.5s | Final native UI hold with the live action trail visible. |
| 52.5–56.5s | End card: native node tree, streamed, installable. |

The recording is a real screen capture of the local app. Recording mode uses
native text input and `ui.tap` on the actual controls; it does not synthesize a
mock screen or replay a screenshot.

Exact duration, resolution, codec, file size, crop, and reproduction command
are recorded in the evidence README.

## Feature matrix

| Capability | Demonstrated status |
| --- | --- |
| Real OpenUI Lang parser/evaluator | supported, repository-owned |
| Native NaxUI `ui.node_t` output | supported; no WebView/browser in render path |
| Cumulative streaming render | supported; the right pane rebuilds on content deltas |
| Transient incomplete tail | prior coherent native tree stays visible |
| SSE fence/prose extraction, missing-root repair | supported |
| Bounded retry for transport, 408/425/429/5xx | supported; visible attempt count |
| `Stack`, `Card`, `TextContent`, `Button(s)` | supported |
| `Tabs` / `TabItem` with native selection | supported |
| `Input`, `Select`, `Form`, `FormControl` | supported |
| `Table` / `Col`, `Divider`, `Image`, `BarChart` | supported, with limits noted below |
| `@Set`, `@Reset`, `@ToAssistant` | supported as native callbacks |
| `@OpenUrl` | observable event only; no OS handoff |
| `@Run`, Query, Mutation, MCP | not implemented; visible diagnostic |

## Honest limitations

- The component library is a subset, not the complete OpenUI default library.
  Accordion, checkbox, slider, progress, date controls, and other components
  are follow-ups and are not claimed by the demo.
- The implementation does not support the OpenUI 1.0 stored-message marker
  protocol, custom functions/actions, host bindings, Query/Mutation/MCP, or a
  full assistant conversation round trip.
- Form validation rules are retained but not evaluated.
- `@OpenUrl` does not open the system browser in this MVP.
- The chart is a simple native bar visualization without axes, tooltips, or
  stacking.
- Live mode was verified against the local OpenAI-compatible gateway. The
  hosted Thesys Gateway was not exercised because no hosted key was available.
- The submission recording and GUI smoke evidence are macOS arm64. Linux
  x86_64 is present in the repository scripts but was not the recorded target.

## Draft social copy

### X

OpenUI Lang now renders natively on macOS. 🧩

For the OpenUI Buildathon Renderer track, I built a from-spec parser →
evaluator → schema registry → native NaxUI node tree. Prompt on the left, live
SSE response on the right, no React and no WebView.

Streaming Tabs, Form, Table, Chart, @Set/@Reset and @ToAssistant actions are
all running on real native controls.

@openuidev

Repo: https://github.com/wzzc-dev/NaxUI

### LinkedIn

OpenUI Lang is designed to generate UI from a model response. For the Burn The
Chat · OpenUI Buildathon Renderer track, I wanted to see it run somewhere the
React renderer does not: a native NaxUI app.

The demo parses and evaluates streamed OpenUI Lang, then builds a real native
node tree in a two-pane chat UI. The left side shows the prompt and stream
status; the right side builds Tabs, forms, tables, charts, and native action
callbacks as the answer arrives. There is no WebView and no React in the render
path.

The repo includes install steps, fixture/live commands, a 25-test focused
suite, and evidence showing the native snapshot and live gateway run.

@openuidev

Repo: https://github.com/wzzc-dev/NaxUI

## Submission fields

**Name:** NaxUI OpenUI Renderer

**One-liner:** Native OpenUI Lang rendering for NaxUI: stream model output into
real macOS UI without React, a WebView, or a browser.

**Track:** Renderer

**Repo/package link:** <https://github.com/wzzc-dev/NaxUI>

**Video name:** `openui-renderer-macos-demo.mp4`

**Install steps:** use the “Install and run” section above.
