# OpenUI Lang → NaxUI native renderer

This directory contains a self-contained OpenUI Lang front end and native
renderer for NaxUI. It is not a browser wrapper and does not depend on React,
Vue, Svelte, a WebView, or a hardcoded screen. The pipeline is:

```text
OpenUI Lang text
  → openui/lang: tokens, parser, AST, evaluator
  → openui/library: component schemas, prop validation, defaults
  → openui/render: stateful native ui.node_t tree
  → NaxUI measure / arrange / paint
```

The renderer reparses the cumulative text on every frame. A chunk can complete
an earlier expression, a forward reference can resolve later, and a transient
parse error never destroys the last coherent tree or the form state.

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

Streaming is incremental at the source level:

```nax
var parsed = lang.parse_chunk(state.source, 'title = TextContent("Loaded later")\n')
render.set_source(state, state.source + 'title = TextContent("Loaded later")\n')
var next = render.render(state)
```

Actions can be observed without inspecting click-closure internals:

```nax
render.set_action_callback(fn(render.action_event_t event) {
    println(event.kind + ': ' + event.name + ' ' + event.detail)
})
```

`kind` is one of `assistant`, `open_url`, `state`, or `unsupported`.

Submission write-up and evidence: [`../docs/openui-renderer.md`](../docs/openui-renderer.md).

## Modules

| Module | Responsibility |
| --- | --- |
| `openui/lang` | Line-oriented parser, expression AST, evaluator, built-ins, forward-reference resolution, diagnostics, partial-stream handling. |
| `openui/library` | Default component subset registry: required/optional props, expected types, defaults, child kinds, visible fallback metadata. |
| `openui/render` | Evaluated component tree → native `ui.node_t`. Form values, variables, `@Set`/`@Reset`, button dispatch, event log, streaming status. |

The parser has no component-specific branches. Component knowledge lives in
`openui/library`; native construction lives in `openui/render`.

## Supported OpenUI Lang subset

| Feature | Status |
| --- | --- |
| `name = Expression`, `root`, forward references, duplicate identifier override | supported |
| Positional and named call arguments | supported |
| Strings and escapes, numbers, booleans, `null` | supported |
| Arrays, objects, nested values | supported |
| Identifier and `$variable` references | supported |
| Member access (`obj.field`), array pluck (`rows.field`), numeric index | supported |
| Ternary, arithmetic, comparison, logical and unary operators | supported |
| `@` actions and action arrays (`Action([...])`) | supported |
| Built-ins `Count`, `Sum`, `Avg`, `Min`, `Max`, `First`, `Last`, `Round`, `Abs`, `Floor`, `Ceil` | supported |
| Multi-line calls and arrays | supported |
| Cumulative text + new chunk, incomplete final statement omitted | supported |
| Later chunks complete earlier expressions | supported |
| `parse-failed`, `unknown-component`, `missing-required`, `null-required`, `type-mismatch`, `excess-args`, `unknown-prop`, `inline-reserved`, `unknown-function`, `no-root`, `unknown-reference`, `runtime-error`, `render-error` | supported |

Invalid statements produce diagnostics and are skipped; valid sibling statements
still evaluate and render.

## Component matrix

| Component | Native mapping | Notes |
| --- | --- | --- |
| `Stack` | `COLUMN` / `ROW` | direction, gap, align, wrap |
| `Card` | `CARD` | variant, layout props, nested children |
| `TextContent` | `TEXT` | size, numeric/large text, bold at large sizes |
| `Button` | `BUTTON` variants | label, variant, `@Set`, `@Reset`, `@ToAssistant`, `@OpenUrl`; click dispatch |
| `Buttons` | `ROW` / `COLUMN` | groups button children |
| `Input` | `INPUT` | value binding, `on_input`, field state preserved across reparses |
| `Select` | `SELECT` | option labels, selected index, `on_select`, field state |
| `Form` | `COLUMN` | form name, fields, action buttons |
| `FormControl` | label + input + hint | native column composition |
| `Table` / `Col` | `TABLE` | columns, rows, real table cells |
| `Divider` | `DIVIDER` | horizontal; vertical maps to a thin native rule |
| `Image` | `IMAGE` | src, alt, optional width/height |
| `BarChart` | native row/column bars | simple MVP chart built from NaxUI primitives |

Unknown components render a visible diagnostic card and do not crash the
document.

## Actions and state

- `@Set($name, value)` updates the variable override and the matching form field.
- `@Reset($name, ...)` removes variable and field overrides so document defaults apply.
- Button clicks go through the native `on_click` path and invalidate the view.
- `@ToAssistant` emits an observable assistant action event.
- `@OpenUrl` emits an observable open-URL action event and logs it. The MVP has
  no portable native URL opener, so it does not claim an OS handoff.
- `@Run` / Query / Mutation are intentionally unsupported; they produce a visible
  event and a persistent `runtime-error` diagnostic instead of pretending to run.

Rendering is deterministic. `render.render_source(source)` is the pure entry
point used by tests and `--dump-tree`. `render.render(state)` additionally
retains variables and field values across frames.

## Demo

```bash
# native window, streams one line every 190 ms
./scripts/openui-demo.sh

# headless evidence: PNG and inspected native tree
./scripts/openui-demo.sh --snapshot /tmp/openui-stream.png --dump-tree

# repo-idiomatic responsive layout guard
./scripts/openui-demo.sh --layout-check

# choose another fixture or window size
./scripts/openui-demo.sh --file examples/openui_stream/fixtures/order_form.openui \
  --width 1280 --height 900
```

Prerequisites are the repository's normal native prerequisites (`scripts/bootstrap-nax.sh`,
then Linux GTK3/CMake or macOS arm64 Xcode/CMake). The demo builds offline against
checked-in fixtures and never reads API keys.

## Tests

```bash
./scripts/openui-test.sh
# or the narrow pinned-toolchain command:
NAX_ROOT=$PWD/.toolchain/nax-src \
  .toolchain/nax-src/build/nax test tests/openui_renderer/openui_renderer.n
```

The suite covers literals/operators, escapes, forward references, duplicate
identifiers, member access/pluck, actions, diagnostics, incomplete streams,
later-chunk completion, render-tree replacement, unknown components, missing
props, type mismatch, unknown references, form/table/chart rendering, input
state preservation, `@Set`/`@Reset`, action callbacks, unsupported `@Run`, and
the checked-in demo fixture.

## Limitations

- No Query, Mutation, MCP, tool execution, or assistant round trip. `@Run`
  is diagnosed as unsupported.
- Not the full OpenUI default library. Tabs, accordions, date inputs, and other
  library components are not implemented yet.
- Form validation rules are parsed and retained but not evaluated.
- `@OpenUrl` is an observable event, not an OS URL open.
- The bar chart is intentionally simple; there are no axes, tooltips, stacking,
  or charting dependencies.
- Text is native text; source display does not provide syntax highlighting.
- The pinned Nax compiler has known codegen limits around very large result
  structs, so the renderer keeps native trees and metadata in two heap boxes.

## Attribution

The language syntax and component signatures follow the public OpenUI
specification and default component library (MIT-licensed):

- <https://www.openui.com/docs/openui-lang/specification>
- <https://www.openui.com/docs/openui-lang/syntax>
- <https://www.openui.com/docs/openui-lang/renderer>
- <https://github.com/thesysdev/openui>

This implementation is a from-specification Nax parser/evaluator and native
renderer; it does not vendor or copy OpenUI's React renderer.
