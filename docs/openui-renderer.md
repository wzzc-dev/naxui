# OpenUI Lang → NaxUI native renderer

## What this is

NaxUI OpenUI Renderer is a native, from-specification OpenUI Lang renderer for
the NaxUI toolkit. It reads cumulative OpenUI Lang text, evaluates references
and expressions, validates components against a repository-owned schema
registry, and builds a real NaxUI `ui.node_t` tree. The render path does not use
React, Vue, Svelte, a WebView, a browser, or a prebuilt screen.

The demo is a two-pane product flow:

- **Left:** a real prompt editor, native Send/Clear controls, stream/model/
  attempt status, the assistant callback result, the native action log, and a
  collapsible OpenUI Lang source tail.
- **Right:** the live native renderer. Each SSE content delta is reparsed and
  evaluated, then the native tree is repainted. This is the actual streamed
  output, not a fixture image or a mock.

The checked-in fixture remains the deterministic test path. Live mode uses an
OpenAI-compatible chat-completions SSE endpoint. The recording was captured
against the local gateway on this Mac; the hosted Thesys Gateway was not
exercised because no hosted credential was available.

## Evidence

Submission evidence is in
[`docs/evidence/openui-renderer-2026-12-15/`](evidence/openui-renderer-2026-12-15/):

- `openui-renderer-macos-demo.mp4` — real macOS screen capture of the native
  two-pane app, live stream, Tabs, Form, Table, Chart, and action callbacks.
  56.5 seconds, H.264, 1440×960, silent. This is an untracked submission asset
  and is not committed to the PR.
- `openui-renderer-macos-demo-poster.jpg` — poster frame extracted from the
  recording.
- `openui-stream.png` — offscreen native render of the complete fixture.
- `openui-stream-dump.txt` — statement/component counts, diagnostics, and the
  inspected native tree.
- `openui-stream-live.png` and `openui-stream-live-dump.txt` — live-gateway
  render evidence and inspected tree.
- `tests.log`, `build.log`, `layout-check.log`, and `README.md` — exact run
  output and reproduction notes.

The evidence README records the exact recording command, window-crop values,
ffprobe result, and any run-specific caveats.

## Install and run

Prerequisites for the recorded target:

- macOS arm64 with Xcode command-line tools and CMake.
- The pinned Nax toolchain installed by the repository bootstrap script.
- `ffmpeg`/`ffprobe` only if reproducing the recording pipeline.

From a clean checkout of this branch:

```bash
./scripts/bootstrap-nax.sh

NAXUI_BUILD_SUPPORT_BINARIES=0 NAXUI_BUILD_SHARED_BINARIES=0 \
  ./scripts/build-native-macos.sh \
  examples/openui_stream/openui_stream.n \
  build-macos/openui_stream
```

Run the deterministic two-pane fixture demo:

```bash
./build-macos/openui_stream \
  --file examples/openui_stream/fixtures/order_form.openui
```

Or let the wrapper build and launch it:

```bash
./scripts/openui-demo.sh --fixture
```

Live model streaming:

```bash
OPENUI_API_KEY=local \
OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
OPENUI_MODEL=group/deepseek-v4.1-flash-1017-local \
OPENUI_MAX_TOKENS=700 \
OPENUI_STREAM_PACE_MS=8 \
./build-macos/openui_stream --live
```

No key is committed. For a hosted OpenAI-compatible provider, set
`OPENUI_API_KEY` (or `THESYS_API_KEY`), `OPENUI_BASE_URL`, and `OPENUI_MODEL`
through the environment. Never put the key in the source, evidence files, or
recording.

Deterministic recording mode uses the same native controls as a person would:
it progressively fills the prompt, taps the native **Send prompt** button,
switches the native Summary/Order tabs, clicks **Use demo name**, **Reset**, and
**Send to assistant**, then opens the source evidence panel.

```bash
OPENUI_API_KEY=local \
OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
OPENUI_MODEL=group/deepseek-v4.1-flash-1017-local \
OPENUI_MAX_TOKENS=700 \
OPENUI_STREAM_PACE_MS=8 \
./build-macos/openui_stream --live --record-demo
```

For an offline recording, replace `--live` with `--fixture` (or omit the key).
The recording mode does not synthesize a screen; it invokes the real text
input, `ui.tap` button closures, and tab selection paths.

Headless checks:

```bash
./scripts/openui-test.sh

./build-macos/openui_stream --fixture \
  --snapshot /tmp/openui-stream.png --dump-tree

./build-macos/openui_stream --fixture --layout-check
```

The demo window is 1440×960 and the layout guard checks 1160, 1280, and 1440 px
widths at 960 px height.

## Architecture

```text
OpenAI-compatible SSE / fixture text
                │
                ▼
openui/stream/stream.n
  request construction · SSE deltas · fenced extraction · bounded retry
                │ cumulative OpenUI Lang
                ▼
openui/lang/lang.n
  tokenizer → line parser → expression AST → evaluator
  forward references · variables · built-ins · partial statements
                │ evaluated component tree
                ▼
openui/library/library.n
  component schemas · positional order · required/optional props
                │ normalized arguments + diagnostics
                ▼
openui/render/render.n
  stateful variables/fields/tabs · actions · native ui.node_t constructors
                │
                ▼
NaxUI measure → arrange → native paint (Cocoa/Metal on macOS)
```

The language layer knows nothing about NaxUI components. The schema layer knows
nothing about paint. The renderer is the only layer that constructs native
nodes.

## OpenUI Lang coverage

The parser implements the core line-oriented language subset needed by this
renderer. It is not a claim of complete OpenUI Lang 1.0 conformance.

| Feature | Status |
| --- | --- |
| `name = Expression`, `root` entry, forward references, duplicate identifier override | supported |
| Positional and named call arguments | supported |
| Strings/escapes, numbers, booleans, `null`, arrays, objects | supported |
| Identifier and `$variable` references | supported |
| Member access, array pluck, numeric index | supported |
| Ternary, arithmetic, comparison, logical, unary operators | supported |
| Built-ins `Count`, `Sum`, `Avg`, `Min`, `Max`, `First`, `Last`, `Round`, `Abs`, `Floor`, `Ceil` | supported |
| `@Set`, `@Reset`, `@ToAssistant`, `@OpenUrl`, `Action([...])` | supported as modeled below |
| Multi-line calls and arrays | supported |
| Cumulative streaming, incomplete final statement omitted, later completion | supported |
| Diagnostics/recovery for parse, unknown component/reference/function, type, required, reserved inline calls | supported |
| OpenUI 1.0 stored-message markers (`]]>openui:content`, context, end) | not implemented |
| Custom function/action declarations, host bindings, Query, Mutation, MCP/tools | not implemented |
| Full default component library and all prop validation/validation rules | subset only |

The client extracts fenced `openui` blocks and ignores `openui-js`; a response
whose first code line starts with `Stack(...)` gets the missing `root =`
assignment repaired for evaluation. The repair changes assignment syntax only;
the tree still comes from model text.

## Streaming behavior

- Every content delta appends to a cumulative source buffer and rebuilds the
  native tree. A later delta can close an unfinished expression or resolve a
  forward reference.
- A transient incomplete tail keeps the last coherent native tree visible,
  rather than blanking the render pane or replacing it with a fake screen.
- `reasoning_content` deltas are counted but not rendered. `[DONE]` is accepted.
  A closed transport response with content is treated as complete even when a
  gateway omits the optional sentinel.
- Malformed SSE events are counted and surfaced in the window warning. An error
  remains visible in the stream state; it is never silently converted into a
  successful fixture render.
- The client retries transient transport failures and HTTP `408`, `425`, `429`,
  and `5xx` responses with bounded exponential backoff. Defaults are
  `OPENUI_MAX_RETRIES=2` and `OPENUI_RETRY_BASE_MS=500`; delays are capped at
  four seconds. Authentication and ordinary client errors are not retried.
- The status panel reports live/fixture mode, model, attempt count, chunk/byte
  progress, native parse status, and the last native action.

## Native component matrix

| OpenUI component | Native mapping | Notes |
| --- | --- | --- |
| `Stack` | `COLUMN` / `ROW` | direction, gap, align, wrap |
| `Card` | `CARD` | variant, layout, nested children |
| `TextContent` | `TEXT` | size, numeric/large text, bold rules |
| `Button` / `Buttons` | native button variants and grouping | click closures, `@Set`, `@Reset`, `@ToAssistant`, `@OpenUrl` |
| `Tabs` / `TabItem` | native `TABS` with native tab children | selected-tab state survives re-render; click dispatch is observable |
| `Input` | `INPUT` | controlled field state preserved across reparses |
| `Select` | `SELECT` | option labels, selected index, field state |
| `Form` | native form column | fields and action row |
| `FormControl` | label/input/hint composition | validation rules retained but not evaluated |
| `Table` / `Col` | native `TABLE` | real columns and cells |
| `Divider` | native divider/thin rule | horizontal and vertical fallback |
| `Image` | native `IMAGE` | src, alt, optional width/height |
| `BarChart` | native row/column bars | simple MVP chart, no axes/tooltips/stacking |

Unknown components render a visible native error card and keep valid siblings.

## State and actions

- `@Set($name, value)` updates both the variable override and a matching form
  field, including the selected `Select` value.
- `@Reset($name, ...)` removes variable and field overrides so document
  defaults apply again.
- `@ToAssistant(message, context?)` emits an `assistant` action event to the
  demo callback; the demo displays the returned message in the chat pane. There
  is no assistant conversation round trip.
- `@OpenUrl(url)` emits an `open_url` event and is visible in the action log.
  This MVP does not perform an OS URL handoff. A portable native opener was not
  implemented in the time-box; the callback is the safe, testable fallback.
- `@Run`, Query, and Mutation produce a visible unsupported event and a
  persistent `runtime-error` diagnostic. They are not silently treated as
  successful.
- Tabs use a native `on_select` path. The selected index is retained by the
  renderer and reported in the event log.

## Demo behavior

The checked-in fixture exercises `root`, forward references, Stack/Card/
TextContent, Tabs/TabItem, Form/Input/Select/Button, `@Set`, `@Reset`,
`@ToAssistant`, Table/Col, Divider, and BarChart. The prompt shown in the demo
asks for the same order-review shape; the model's actual output is streamed
through the same parser and renderer.

The source tail is a secondary, collapsible evidence panel inside the left
chat pane. The main visual story is the prompt on the left and the native tree
building on the right.

## Audit: worth fixing now vs. document only

Ranked by Renderer-track and video impact:

**Worth fixing now (implemented in this branch)**

1. Two-pane chat/native renderer demo with a real prompt and native controls.
2. `Tabs`/`TabItem` native rendering and selected-tab interaction.
3. Transient gateway retries with visible attempt/status reporting.
4. Deterministic recording mode that drives real native controls.
5. Layout-check handling for the active tab panel, so the representative demo
   is checked at multiple widths instead of reporting a false positive.
6. Clear live/fixture status, source evidence, and retry/malformed-SSE status.

**Document only (follow-ups, not claimed)**

1. Accordion, checkbox, slider, progress, date controls, and the rest of the
   OpenUI default library.
2. OS-level `@OpenUrl` handoff; the event callback is implemented, the opener is
   not.
3. Stored-message marker protocol, custom functions/actions, host bindings,
   Query/Mutation/MCP, and full OpenUI 1.0 semantics.
4. A real assistant round trip after `@ToAssistant`.
5. Rich charting (axes, tooltips, stacking) and syntax highlighting.
6. Hosted Thesys Gateway validation and Linux screen recording. The local
   OpenAI-compatible gateway and macOS arm64 capture are what this evidence
   actually verifies.

## Tests and validation

The focused suite is:

```bash
./scripts/openui-test.sh
```

Recorded result after the final patch: **20/20 renderer tests + 5/5 stream tests
passing**. The suites cover parser/evaluator semantics, streaming partials,
later completion, recovery diagnostics, Tabs selection, form/table/chart
rendering, field state, `@Set`/`@Reset`, callbacks, unsupported `@Run`, fixture
rendering, SSE delta/fence/repair behavior, and bounded retry classification.

The macOS build and `--layout-check` completed at 1160, 1280, and 1440 px
widths. `--snapshot` produced a 1440×960 native render with 19 statements,
28 components, and no diagnostics. The live local gateway run produced a
comparable native tree; exact counts are in the evidence dump.

## Honest limitations

- The component library is a deliberate subset, not the complete OpenUI
  default library. Unsupported components are visible diagnostics, not
  implemented by implication.
- `@OpenUrl` is observable but does not open the system browser.
- There is no assistant conversation round trip, Query, Mutation, MCP, custom
  function, stored-message protocol, or hosted-tool execution.
- Form validation rules are parsed/retained but not evaluated.
- The chart is a simple native bar visualization.
- The local OpenAI-compatible gateway was tested; the hosted Thesys Gateway was
  not tested here because no hosted key was available.
- Linux x86_64 is a supported build target in the repository scripts, but this
  submission's recording and GUI smoke evidence are macOS arm64.

## Attribution

OpenUI Lang syntax and default component signatures follow the public OpenUI
documentation and repository, MIT-licensed:

- <https://www.openui.com/docs/openui-lang/specification>
- <https://www.openui.com/docs/openui-lang/syntax>
- <https://www.openui.com/docs/openui-lang/renderer>
- <https://github.com/thesysdev/openui>

The parser, evaluator, schema registry, streaming client, and native renderer
are implemented here from the specification. No OpenUI React renderer code is
copied or vendored.
