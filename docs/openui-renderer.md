# OpenUI Lang → NaxUI native renderer MVP

## What this is

A genuine OpenUI Lang renderer that produces native NaxUI `node_t` trees. The
repository-owned parser reads cumulative OpenUI text, the evaluator resolves
references and expressions, the schema layer validates component arguments, and
the renderer maps the evaluated tree onto NaxUI primitives.

There is no React, Vue, Svelte, WebView, browser, or hardcoded screen in the
render path. The demo has two sources:

- an offline fixture (`examples/openui_stream/fixtures/order_form.openui`),
  used for deterministic tests and the committed snapshot evidence;
- a live OpenAI-compatible chat-completions SSE stream, used for the model-driven
  demo and the recording. The 2026-12-14 live run was verified against a local
  gateway (`group/ds-v4.1-flash-local`); the hosted Thesys Gateway was not
  exercised because no `THESYS_API_KEY` was available in this worktree.

## Submission evidence

Evidence lives in [`docs/evidence/openui-renderer-2026-12-14/`](evidence/openui-renderer-2026-12-14/):

- `openui-stream.png` — offscreen native render of the fully streamed fixture.
- `openui-stream-dump.txt` — headless statement/component counts, diagnostics,
  and the inspected native node tree.
- `openui-stream-live.png` — offscreen native render after a real model SSE
  stream; generated from model output, not a fixture replay.
- `openui-stream-live-dump.txt` — live-model source marker, counts, diagnostics,
  and inspected native node tree.
- `openui-native-demo-live.mp4` — 60s native X11 recording with a title card,
  live model streaming, form interaction, and captions. Untracked submission
  asset, not committed to the PR.
- `openui-native-demo-live-poster.jpg` — poster frame from the recording.
  Untracked submission asset.
- `tests.log` — the 17-test renderer suite and 4-test stream suite.
- `build.log` — native build output for the demo.

![OpenUI Lang fixture rendered as a native NaxUI tree](evidence/openui-renderer-2026-12-14/openui-stream.png)

![Live model OpenUI Lang rendered as a native NaxUI tree](evidence/openui-renderer-2026-12-14/openui-stream-live.png)

Reproduce:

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
```

## Architecture

```text
OpenUI Lang source
      │
      ▼
openui/lang/lang.n
  tokenizer → line parser → expression AST → evaluator
  forward references, variables, built-ins, streaming, diagnostics
      │ evaluated component tree
      ▼
openui/library/library.n
  component schemas: positional order, required/optional props,
  expected types, defaults, child kinds, visible fallback
      │ normalized arguments
      ▼
openui/render/render.n
  stateful variable/field store + native ui.node_t constructors
      │
      ▼
NaxUI measure → arrange → native paint
```

The language layer knows nothing about NaxUI components. The schema layer knows
nothing about paint. The renderer knows nothing about tokenization.

### Parser and evaluator

- Statements are `identifier = Expression`; `root` is the entry point.
- Resolution happens after the whole document is known, so forward references
  work naturally.
- Later statements with the same identifier override earlier ones.
- Expressions cover calls with positional/named args, strings and escapes,
  numbers, booleans, `null`, arrays, objects, references, `$variables`,
  member access, array pluck, numeric indexing, ternary, arithmetic,
  comparison, logical/unary operators, and `@` actions.
- The streaming entry point is `lang.parse_chunk(cumulative, chunk)`. Incomplete
  final statements are omitted and tracked by token position instead of failing
  the document. A later chunk can complete the expression.
- Diagnostics carry a code, source line/column, message, statement, and warning
  flag. Invalid statements do not block valid siblings.

### Streaming renderer

`render.render(state)` reparses and reevaluates the cumulative source on each
call. Variables and field values live in `state_t`, not in the AST, so reparsing
does not clear user input. Native input focus paths remain stable when component
order is stable.

When a root cannot be built yet, the renderer shows a native placeholder. When a
previously coherent tree exists, a transient incomplete tail keeps that tree
visible instead of blanking the app. The status line reports incomplete tokens,
statement/component counts, diagnostics, and the last action.

### State and actions

- `@Set($field, value)` updates both the variable override and matching field.
- `@Reset($field, ...)` removes overrides so document defaults apply.
- `@ToAssistant` and `@OpenUrl` emit typed `action_event_t` values through
  `render.set_action_callback`.
- `@Run`, Query, and Mutation report `runtime-error` diagnostics and a visible
  unsupported action; they are never silently treated as successful.

## Native component coverage

| OpenUI component | NaxUI mapping |
| --- | --- |
| `Stack` | `COLUMN` / `ROW` with gap, align, wrap |
| `Card` | native `CARD` with variant/layout |
| `TextContent` | native `TEXT` with size/bold rules |
| `Button` / `Buttons` | native button variants and row/column grouping |
| `Input` | native `INPUT`, controlled by field state |
| `Select` | native `SELECT`, controlled by field state |
| `Form` | native column with fields and action row |
| `FormControl` | native label/input/hint composition |
| `Table` / `Col` | native `TABLE` with real columns and cells |
| `Divider` | native divider or thin rule |
| `Image` | native image with alt/size |
| `BarChart` | native bars built from row/column/text primitives |

Unknown components render a native error card with the component name and keep
valid siblings visible.

## Demo behavior

`examples/openui_stream/openui_stream.n`:

1. Chooses live model mode when a key is present (or `--live` is passed),
   otherwise loads `order_form.openui` (or `--file <path>`).
2. In live mode, POSTs to an OpenAI-compatible gateway and parses SSE content
   deltas in a Nax coroutine; in fixture mode, splits the document into line
   chunks and emits one every 190 ms.
3. Calls the same cumulative `render.set_source()` path after every chunk and
   invalidates the native view.
4. Shows the cumulative source, stream/model status, parse/render status, the
   native tree, diagnostics, and action log.

The fixture exercises `root`, forward references, Stack/Card/TextContent,
Form/Input/Select/Button with `@Set`, `@ToAssistant`, `@Reset`, Table/Col,
Divider, and BarChart.

## Run

```bash
./scripts/openui-demo.sh

# live model run (requires OPENUI_API_KEY or THESYS_API_KEY)
OPENUI_API_KEY=... ./scripts/openui-demo.sh --live

# deterministic offline run even if a key is exported
./scripts/openui-demo.sh --fixture
```

Headless:

```bash
./scripts/openui-demo.sh --snapshot /tmp/openui-stream.png --dump-tree
OPENUI_API_KEY=... ./scripts/openui-demo.sh --live --snapshot /tmp/openui-live.png --dump-tree
./scripts/openui-demo.sh --layout-check
```

The script bootstraps the pinned toolchain if missing, builds the native demo,
and runs it. Linux x86_64 and macOS arm64 follow NaxUI's native targets. Without
credentials the demo is fully offline; live mode is opt-in by environment or
`--live`.

## Tests

```bash
./scripts/openui-test.sh
```

Result: **17/17 + 4/4 passing**. The suites cover parser/evaluator semantics,
forward-reference resolution, duplicate overrides, streaming partials, later
completion, diagnostics, representative form/table/chart rendering, field-state
preservation, `@Set`/`@Reset`, callbacks, unsupported `@Run`, and the demo
fixture, plus SSE delta extraction, reasoning filtering, fence/root repair, and
the native render of a repaired streamed model document.

## Limitations and next steps

Not implemented in this MVP:

- Live OpenAI-compatible SSE is implemented; the hosted Thesys Gateway path was
  not verified here because no `THESYS_API_KEY` was available.
- No assistant round trip after `@ToAssistant`, and no Query, Mutation, MCP, or
  tool execution. `@Run` reports `runtime-error`.
- The full OpenUI default component library (tabs, accordions, date controls,
  richer form validation, etc.).
- Native open-URL handoff; `@OpenUrl` is an observable event only.
- Full charting, syntax highlighting, and cross-platform GUI parity claims.

Smallest submission follow-ups:

1. Record a short video of `./scripts/openui-demo.sh --live` showing model SSE
   progressively building the native UI, `@Set`, `@Reset`, and the assistant
   action callback.
2. Publish the evidence directory and PR link with the OpenUI Buildathon post.
3. Keep the supported matrix honest; add components only after their tests pass.

## Attribution

OpenUI Lang syntax and default component signatures follow the public OpenUI
documentation and repository, MIT-licensed:

- <https://www.openui.com/docs/openui-lang/specification>
- <https://www.openui.com/docs/openui-lang/syntax>
- <https://www.openui.com/docs/openui-lang/renderer>
- <https://github.com/thesysdev/openui>

The parser, evaluator, schema layer, and native renderer are implemented here
from the specification; no OpenUI React renderer code is copied.

## Live model streaming

`openui/stream` is a small OpenAI-compatible client built on Nax's standard
HTTP/JSON modules. It sends:

```text
POST {OPENUI_BASE_URL}/chat/completions
Authorization: Bearer {OPENUI_API_KEY | THESYS_API_KEY}
{"model": ..., "messages": [system, user], "stream": true, ...}
```

The demo consumes `choices[0].delta.content` from each SSE event, ignores
`reasoning_content`, and appends the text to a cumulative buffer. Every content
delta calls `openui/stream.prepare_source()` and then
`openui/render.set_source()`, so the native tree is rebuilt from the partial
OpenUI document. A later delta can complete an unfinished expression or resolve
a forward reference. Malformed SSE events are counted and reported; an HTTP or
gateway error is surfaced in the window instead of being hidden.

`prepare_source()` implements the practical parts of the OpenUI streaming
contract:

- fenced `openui` blocks win over surrounding prose; `openui-js` blocks are
  ignored;
- a response whose first code line is `Stack(...)` is repaired to
  `root = Stack(...)` so it can be evaluated (syntax repair only);
- the parser itself omits incomplete final tokens, so the renderer never sees a
  crash from an arbitrary prefix.

Environment configuration:

| Variable | Purpose |
| --- | --- |
| `OPENUI_API_KEY` / `THESYS_API_KEY` | bearer token; an API key present makes live mode the default |
| `OPENUI_BASE_URL` | gateway base URL, default `https://api.thesys.dev/v1` |
| `OPENUI_MODEL` | model id, default `gpt-4.1` |
| `OPENUI_PROMPT` / `OPENUI_SYSTEM_PROMPT` | optional prompt overrides |
| `OPENUI_MAX_TOKENS` | request cap, default `900` |
| `OPENUI_TIMEOUT_MS` | HTTP timeout, default `120000` |
| `OPENUI_LIVE=1` | force live mode (falls back visibly if no key) |
| `OPENUI_STREAM_PACE_MS` | optional delay after each content delta, used to make recording readable |

`--fixture` / `--offline` forces deterministic offline mode even when a key is
present. No credential is committed or printed.
