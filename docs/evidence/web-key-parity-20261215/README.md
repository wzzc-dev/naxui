# Web keydown/keyup parity

Date: 2026-12-15
Scope: generic keyboard events on Web, from browser `KeyboardEvent` through
the nonce-CSP `/event` request to core focused-key dispatch.

## What changed

- Nodes with `on_key_down` / `on_key_up` now serialize
  `data-key-down="1"` / `data-key-up="1"` markers.
- `web/html/html.n` derives the platform-neutral key code from
  `KeyboardEvent.keyCode`, named navigation keys, `KeyboardEvent.code`, or a
  single-character `KeyboardEvent.key`.
- The browser sends `key`, `focus`, `shift`, `ctrl`, `alt`, `meta` and
  `repeat`; `web/web.n` calls `dispatch_focused` so key events only reach the
  currently focused node and do not leak to a different target.
- The `web-events` fixture exposes keydown/keyup counts, last key, modifiers,
  repeat count and target path. The Playwright test covers a real key press,
  then a synthetic repeat+Shift+Ctrl sequence.

## Toolchain

- Pinned Nax `weekly.2026.50`, commit
  `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`
- `nax v0.7.4`, linux-amd64
- `NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`
- Playwright `1.65.2`, Chromium and Firefox from the local browser cache
- Branch base: `d0c3cc8c4a319fbad35480b9cc506f19638f0f76` (`main` after
  PR #133 merged)
- Rebased web-events fixture SHA-256:
  `9fe5fed6d8d54088462e94c226af812fa5ae65d861134682ed6f609a02128538`

All commands and counts below were rerun after the rebase.

## Commands and results

```
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  ./scripts/test-nax.sh tests/tests.n tests/keyboard/keyboard.n
```

`tests.n` 122/122 and `keyboard` 8/8. Raw log: `nax-suites.log`.

```
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  ./scripts/build-web.sh tests/web_events/web_events.n \
    /tmp/naxui-web-key-e2e-rebased/web_events
```

Build exited 0.

```
NAXUI_WEB_BIN_DIR=/tmp/naxui-web-key-e2e-rebased \
  ./node_modules/.bin/playwright test tests/web/e2e/event-model.spec.js \
    --project=chromium --project=firefox
```

`10 passed (19.9s)` across both engines. The focused-key test observed
`key down=1 up=1 code=75 ... path=0.20` for a real `K` press and
`down=2 up=2 ... mods=1100 ... seen=1` for the synthetic repeat+Shift+Ctrl
sequence. Raw log: `browser-e2e-event-model.log`.

The focused spec alone is `browser-e2e-key-spec.log` (`2 passed (6.5s)`).
Local WebKit was not claimed: the host is missing `libevent-2.1.so.7`; the CI
`browser-e2e (webkit)` job is the authoritative WebKit run for this PR.

## Boundaries

This is real-browser evidence, not a native host or screen-reader run. It
proves generic Web key delivery and focused-target isolation. IME text,
browser-default suppression, and WebKit/Safari parity remain separate
platform/runtime checks.
