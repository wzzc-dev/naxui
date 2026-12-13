# OpenUI Lang → NaxUI native renderer MVP

## What this is

A genuine OpenUI Lang renderer that produces native NaxUI `node_t` trees. The
repository-owned parser reads cumulative OpenUI text, the evaluator resolves
references and expressions, the schema layer validates component arguments, and
the renderer maps the evaluated tree onto NaxUI primitives.

There is no React, Vue, Svelte, WebView, browser, or hardcoded screen in the
render path. The demo window and PNG snapshot are produced from the checked-in
OpenUI fixture:

`examples/openui_stream/fixtures/order_form.openui`

## Submission evidence

Evidence lives in [`docs/evidence/openui-renderer-2026-12-14/`](evidence/openui-renderer-2026-12-14/):

- `openui-stream.png` — offscreen native render of the fully streamed fixture.
- `openui-stream-dump.txt` — headless statement/component counts, diagnostics,
  and the inspected native node tree.
- `tests.log` — the 17-test focused suite.
- `build.log` — native build output for the demo.

![OpenUI Lang fixture rendered as a native NaxUI tree](evidence/openui-renderer-2026-12-14/openui-stream.png)

Reproduce:

```bash
./scripts/openui-test.sh
./scripts/openui-demo.sh \
  --snapshot docs/evidence/openui-renderer-2026-12-14/openui-stream.png \
  --dump-tree \
  > docs/evidence/openui-renderer-2026-12-14/openui-stream-dump.txt 2>&1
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

1. Loads `order_form.openui` (or `--file <path>`).
2. Splits it into line chunks.
3. Emits one chunk every 190 ms from a Nax coroutine.
4. Invalidates the native view after each chunk.
5. Shows the cumulative source, stream progress, parse/render status, the native
   tree, diagnostics, and action log.

The fixture exercises `root`, forward references, Stack/Card/TextContent,
Form/Input/Select/Button with `@Set`, `@ToAssistant`, `@Reset`, Table/Col,
Divider, and BarChart.

## Run

```bash
./scripts/openui-demo.sh
```

Headless:

```bash
./scripts/openui-demo.sh --snapshot /tmp/openui-stream.png --dump-tree
./scripts/openui-demo.sh --layout-check
```

The script bootstraps the pinned toolchain if missing, builds the native demo,
and runs it. Linux x86_64 and macOS arm64 follow NaxUI's native targets. The demo
is offline and uses no credentials.

## Tests

```bash
./scripts/openui-test.sh
```

Result: **17/17 passing**. The suite covers parser/evaluator semantics,
forward-reference resolution, duplicate overrides, streaming partials, later
completion, diagnostics, representative form/table/chart rendering, field-state
preservation, `@Set`/`@Reset`, callbacks, unsupported `@Run`, and the demo
fixture.

## Limitations and next steps

Not implemented in this MVP:

- Query, Mutation, MCP, tool calls, and real assistant/SSE round trips.
- The full OpenUI default component library (tabs, accordions, date controls,
  richer form validation, etc.).
- Native open-URL handoff; `@OpenUrl` is an observable event only.
- Full charting, syntax highlighting, and cross-platform GUI parity claims.

Smallest submission follow-ups:

1. Record a short video of `./scripts/openui-demo.sh` showing progressive
   rendering, `@Set`, `@Reset`, and the assistant action callback.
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
