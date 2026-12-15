# Web keyboard event tokens: native parity

Date: 2026-12-15

## Change

`web/html/html.n::keyCodeFor()` now maps browser `KeyboardEvent.key` values to
the same platform event tokens used by Linux, macOS, and Windows instead of
leaking browser `keyCode` values:

- Left `1001`, Right `1002`, Home `1003`, End `1004`
- Up `1005`, Down `1006`, Delete `1007`, PageUp `1008`, PageDown `1009`
- Ctrl/Cmd+A/C/X/V `1010` / `1020` / `1021` / `1022`
- F1–F20 `1100`–`1119`
- Modifier-only key events return `0`; `keyCode` is only a fallback

PR: <https://github.com/wzzc-dev/naxui/pull/147>
Merge commit: `90518d0` (`fix(web): map browser keys to native event tokens`, #147)

## Local targeted run

The new Playwright case is
`navigation, edit and shortcut keys use native event tokens` in
`tests/web/e2e/event-model.spec.js`. It covers navigation keys, F1, Ctrl+A
(`code=1010 mods=0100`), and asserts that a bare Shift press does not change
the event counters.

```sh
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  ./scripts/build-web.sh tests/web_events/web_events.n \
    /tmp/naxui-web-keycode-parity-bin/web_events
NODE_PATH=/home/chuang/Code/NaxUI/node_modules \
NAXUI_WEB_BIN_DIR=/tmp/naxui-web-keycode-parity-bin \
  node_modules/.bin/playwright test tests/web/e2e/event-model.spec.js \
    --project=chromium --project=firefox
```

Result: `12 passed (27.4s)` — Chromium 6/6, Firefox 6/6. Raw log:
[`local-e2e.log`](local-e2e.log). Fixture binary SHA-256:
`61939b6d72b458b8de56266bddfd1cebc3a7c5a8175f1d1ef76b47a3da28b906`.

## CI full three-engine run

Workflow run `49497280796` on PR #147, head
`955331ee28feb7eb4a8595e630a2f1dfe6036895`, base `52e7266`:

| Engine | Job | Result |
|---|---|---|
| Chromium | `152378406755` | 98 passed |
| Firefox | `152378407168` | 97 passed, 1 skipped |
| WebKit | `152378407187` | 97 passed, 1 skipped |

Total: **292 passed / 2 skipped / 0 failed** over **294 engine-cases**. The two
skips are the existing Chromium-only safe-area cases. The extracted CI lines are
in [`ci-chromium.txt`](ci-chromium.txt), [`ci-firefox.txt`](ci-firefox.txt), and
[`ci-webkit.txt`](ci-webkit.txt).

Playwright WebKit is not real Safari; no Safari claim is made here. The host
does not have WebKit's `libevent-2.1.so.7`, so the local targeted run covers
Chromium and Firefox only and WebKit is evidenced by CI.

## Files

- `local-e2e.log` — local Chromium/Firefox targeted output
- `ci-*.txt` — exact pass/skip lines from the three CI jobs
- `SHA256SUMS` — hashes of all files above
