# OpenUI Lang → NaxUI native renderer

This directory is a self-contained OpenUI Lang front end and native renderer
for NaxUI. It does not wrap a browser and does not depend on React, Vue,
Svelte, WebView, or a hardcoded screen:

```text
OpenUI Lang text
  → openui/lang: tokenizer, parser, AST, evaluator
  → openui/library: component schemas, prop validation, diagnostics
  → openui/render: stateful native ui.node_t tree
  → NaxUI measure / arrange / native paint
```

The renderer reparses the cumulative source after each streamed chunk. A later
chunk can complete an unfinished expression or resolve a forward reference. A
transient incomplete tail keeps the last coherent native tree visible instead
of blanking the pane or dropping form state.

The demo can consume a real OpenAI-compatible chat-completions SSE stream. The
model is asked for OpenUI Lang, and its deltas go through the same parser,
schema registry, renderer, and native click paths as the offline fixture. No
model response is replayed as a prebuilt UI.

Submission write-up and evidence:
[`../docs/openui-renderer.md`](../docs/openui-renderer.md).

## Modules

| Module | Responsibility |
| --- | --- |
| `openui/lang` | Line parser, expression AST, evaluator, built-ins, forward references, streaming partials, diagnostics. |
| `openui/library` | Default component subset: positional order, required/optional props, types, defaults, child kinds. |
| `openui/render` | Evaluated tree → native nodes; variables, form state, tab state, actions, event log. |
| `openui/stream` | OpenAI-compatible request, SSE delta extraction, fenced code/root repair, bounded transient retry. |

The parser has no component-specific branches. Component knowledge lives in
`openui/library`; native construction lives in `openui/render`.

## Public API

```nax
import naxui.openui.lang as lang
import naxui.openui.render as render

var state = render.new_state('root = TextContent("Hello")\n')
var result = render.render(state)
var tree = render.root_node(result)

println(result.meta.status)
println(render.diagnostics_text(result.meta.diagnostics))
```

Streaming is cumulative at the source level:

```nax
var parsed = lang.parse_chunk(state.source, 'title = TextContent("Loaded later")\n')
render.set_source(state, state.source + 'title = TextContent("Loaded later")\n')
var next = render.render(state)
```

Actions can be observed through the renderer callback:

```nax
render.set_action_callback(fn(render.action_event_t event) {
    println(event.kind + ': ' + event.name + ' ' + event.detail)
})
```

`kind` is one of `assistant`, `open_url`, `state`, or `unsupported`.

## Supported language subset

| Feature | Status |
| --- | --- |
| `name = Expression`, `root`, forward references, duplicate identifier override | supported |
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
| OpenUI 1.0 stored-message markers and context sections | not implemented |
| Custom functions/actions, host bindings, Query, Mutation, MCP/tools | not implemented |

Invalid statements produce diagnostics and are skipped; valid siblings still
evaluate and render. `parse-failed`, `unknown-component`, `missing-required`,
`null-required`, `type-mismatch`, `excess-args`, `unknown-prop`,
`inline-reserved`, `unknown-function`, `no-root`, `unknown-reference`,
`runtime-error`, and `render-error` are represented in the test suite.

## Component matrix

| Component | Native mapping | Notes |
| --- | --- | --- |
| `Stack` | `COLUMN` / `ROW` | direction, gap, align, wrap |
| `Card` | `CARD` | variant, layout props, nested children |
| `TextContent` | `TEXT` | size, numeric/large text, bold rules |
| `Button` / `Buttons` | native button variants | label, variant, click dispatch, actions |
| `Tabs` / `TabItem` | native `TABS` | selected-tab state, native on-select dispatch |
| `Input` | `INPUT` | value binding, on-input, field state preserved |
| `Select` | `SELECT` | options, selected index, on-select, field state |
| `Form` | `COLUMN` | form name, fields, action row |
| `FormControl` | label + input + hint | native column composition |
| `Table` / `Col` | `TABLE` | columns, rows, real cells |
| `Divider` | `DIVIDER` | vertical maps to a thin native rule |
| `Image` | `IMAGE` | src, alt, optional width/height |
| `BarChart` | native row/column bars | simple MVP chart; no axes or tooltips |

Unknown components render a visible native diagnostic card and do not crash the
document.

## Actions and state

- `@Set($name, value)` updates the variable override and matching form field.
- `@Reset($name, ...)` removes variable and field overrides so defaults apply.
- `@ToAssistant(message, context?)` emits an observable assistant event.
  There is no assistant conversation round trip in this MVP.
- `@OpenUrl(url)` emits an observable `open_url` event. This MVP does not open
  the system browser; the callback is the safe fallback and the limitation is
  explicit.
- `@Run`, Query, and Mutation are intentionally unsupported. They produce a
  visible event and a persistent `runtime-error` diagnostic instead of
  pretending to execute.
- Native button clicks invalidate the view. Native tab selection is retained in
  renderer state and is visible in the event log.

`render.render_source(source)` is the deterministic entry point used by tests
and `--dump-tree`; `render.render(state)` retains variables, fields, and tab
selection across frames.

## Streaming contract

`openui/stream` posts `{messages, model, stream: true}` to
`OPENUI_BASE_URL/chat/completions` with a bearer key. It reads
`choices[0].delta.content`, ignores `reasoning_content`, accepts `[DONE]`, and
handles a transport close with content as a complete stream even if the gateway
omits the sentinel.

`prepare_source()` implements the practical extraction used by the demo:

- fenced `openui` blocks win over surrounding prose; `openui-js` blocks are
  ignored;
- a first code line starting with `Stack(...)` gets a missing `root =` prefix;
- the parser itself omits incomplete final tokens, so an arbitrary prefix does
  not crash the renderer.

Malformed SSE events are counted and shown as warnings; an HTTP/transport
failure remains a visible error. Transient transport failures and HTTP `408`,
`425`, `429`, and `5xx` responses retry with exponential backoff. Defaults:
`OPENUI_MAX_RETRIES=2`, `OPENUI_RETRY_BASE_MS=500`, capped at four seconds.
Authentication and ordinary client errors are not retried.

## Install and run

The supported native targets are Linux x86_64 and macOS arm64. The submission
recording is macOS arm64.

```bash
./scripts/bootstrap-nax.sh

NAXUI_BUILD_SUPPORT_BINARIES=0 NAXUI_BUILD_SHARED_BINARIES=0 \
  ./scripts/build-native-macos.sh \
  examples/openui_stream/openui_stream.n \
  build-macos/openui_stream

# deterministic fixture, two-pane demo
./build-macos/openui_stream \
  --file examples/openui_stream/fixtures/order_form.openui
```

Optional wrapper:

```bash
./scripts/openui-demo.sh --fixture
```

Live local-gateway example:

```bash
OPENUI_API_KEY=local \
OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
OPENUI_MODEL=group/deepseek-v4.1-flash-1017-local \
OPENUI_MAX_TOKENS=700 \
OPENUI_STREAM_PACE_MS=8 \
./build-macos/openui_stream --live
```

For a hosted OpenAI-compatible provider, set the key/base/model through the
environment. Keys are environment-only and are never committed, printed by the
app, or placed in source/evidence.

Configuration variables: `OPENUI_API_KEY` / `THESYS_API_KEY`,
`OPENUI_BASE_URL`, `OPENUI_MODEL`, `OPENUI_PROMPT`, `OPENUI_CHAT_PROMPT`,
`OPENUI_SYSTEM_PROMPT`, `OPENUI_MAX_TOKENS`, `OPENUI_TIMEOUT_MS`,
`OPENUI_LIVE`, `OPENUI_STREAM_PACE_MS`, `OPENUI_MAX_RETRIES`, and
`OPENUI_RETRY_BASE_MS`.

### Recording mode

`--record-demo` (or `OPENUI_RECORD_DEMO=1`) progressively fills the prompt and
presses native controls with `ui.tap`: Send prompt, Summary/Order tabs, Use demo
name, Reset, Send to assistant, and Inspect OpenUI Lang. It exercises the real
input/callback paths and does not synthesize a fake screen. Normal interactive
mode is unchanged.

```bash
OPENUI_API_KEY=local \
OPENUI_BASE_URL=http://127.0.0.1:3425/v1 \
OPENUI_MODEL=group/deepseek-v4.1-flash-1017-local \
OPENUI_MAX_TOKENS=700 \
OPENUI_STREAM_PACE_MS=8 \
./build-macos/openui_stream --live --record-demo
```

## Headless checks

```bash
./scripts/openui-test.sh

./build-macos/openui_stream --fixture \
  --snapshot /tmp/openui-stream.png --dump-tree

./build-macos/openui_stream --fixture --layout-check
```

The demo window is 1440×960. The layout guard currently checks 1160, 1280, and
1440 px widths at 960 px height.

## Tests

```bash
./scripts/openui-test.sh
```

Result after the final patch: **20/20 renderer tests + 5/5 stream tests
passing**. Coverage includes literals/operators, escapes, forward references,
duplicate identifiers, member access/pluck, actions, diagnostics, incomplete
streams, later completion, tree replacement, unknown components/references,
missing props, type mismatch, form/table/chart rendering, Tabs selection, input
state preservation, `@Set`/`@Reset`, action callbacks, unsupported `@Run`, the
checked-in fixture, SSE delta/reasoning/fence/root handling, and retry
classification/backoff.

## Limitations

- Not the complete OpenUI default library. Accordion, checkbox, slider,
  progress, date controls, and other components are follow-ups.
- Form validation rules are parsed and retained but not evaluated.
- `@OpenUrl` is an observable event, not an OS URL open.
- No assistant round trip after `@ToAssistant`; no Query, Mutation, MCP, custom
  function/action execution, stored-message protocol, or full OpenUI 1.0
  semantics.
- The chart is a simple native bar visualization.
- The live path was verified against the local OpenAI-compatible gateway. The
  hosted Thesys Gateway was not verified here without a hosted key.
- Linux is a supported build target in repository scripts, but the submission
  recording and GUI smoke evidence are macOS arm64.
- Source display is native text without syntax highlighting.
- The pinned Nax compiler has known codegen limits around very large result
  structs, so native trees and metadata are kept in two heap boxes.

## Attribution

OpenUI Lang syntax and component signatures follow the public OpenUI
documentation and repository, MIT-licensed:

- <https://www.openui.com/docs/openui-lang/specification>
- <https://www.openui.com/docs/openui-lang/syntax>
- <https://www.openui.com/docs/openui-lang/renderer>
- <https://github.com/thesysdev/openui>

The parser, evaluator, schema registry, streaming client, and native renderer
are implemented from the specification; no OpenUI React renderer code is
vendored or copied.
