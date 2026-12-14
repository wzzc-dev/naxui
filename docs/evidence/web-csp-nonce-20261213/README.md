# Web CSP nonce hardening evidence (2026-12-13)

> Superseded for the style-attribute residual: the
> [`web-style-nonce-20261214`](../web-style-nonce-20261214/README.md) run
> removes inline `style="..."` attributes and changes CSP to
> `style-src-attr 'none'`. The rest of this document records the nonce
> hardening baseline that preceded it.

Baseline: `main` / `f3eb4d38bdbff57bc9cedff0977dfa8d2d98e994`.
The commands below ran against a worktree containing this branch's changes.
Final PR head is the commit recorded in the PR body.

Host: Ubuntu 24.04, Linux x86_64, kernel 6.8.0-147.
Pinned compiler: `weekly.2026.50` (`f19737caacc3a7aa270a74ae79ff0cd67fe79bce`),
`nax v0.7.4 - release build 2026-12-12`.
Playwright: 1.65.2 (Chromium, Firefox, WebKit 2388).

## What changed

- Full HTML responses now generate a fresh 32-byte nonce and put it on the base
  `<style>`, the dynamic `<style data-naxui-dynamic="1">`, and the client
  `<script>`.
- CSP has `style-src 'self' 'nonce-…'` and
  `script-src 'self' 'nonce-…'`, with no `'unsafe-inline'` in either directive.
- `script-src-attr 'none'`; image failure fallback uses a capture-phase
  `error` listener instead of `onerror="..."`.
- `style-src-attr 'unsafe-inline'` remains while the renderer still emits
  inline `style="..."` attributes. This is documented as a P1 residual; it
  does not allow inline scripts or event handlers.

## Build

```bash
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
export OUT=/tmp/naxui-csp-build
mkdir -p "${OUT}"
for entry in \
  "examples/web_counter/web_counter.n:web_counter" \
  "examples/todo/todo.n:todo" \
  "tests/web_scroll/web_scroll.n:web_scroll" \
  "tests/web_e2e/web_e2e.n:web_e2e" \
  "tests/web_widgets/web_widgets.n:web_widgets" \
  "tests/web_auth/web_auth.n:web_auth"; do
  src="${entry%%:*}"
  name="${entry##*:}"
  ./scripts/build-web.sh "${src}" "${OUT}/${name}"
done
```

The six binaries used by `web.spec.js` and `auth.spec.js` were built from this
worktree. Nax/HTML unit targets were run separately with the pinned compiler.

## Nax/static checks

```bash
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
bash scripts/test-nax.sh \
  tests/visuals/visuals.n \
  tests/fuzz/fuzz.n \
  tests/web_widgets/controls_wave1/controls_wave1.n
```

Result: `visuals` 12/12, `fuzz` 5/5, `controls_wave1` 8/8; all passed.
Raw log: [`nax-targeted.log`](nax-targeted.log).

The shared core suite and overlay suite were also run after the HTML changes:

```bash
bash scripts/test-nax.sh tests/tests.n
bash scripts/test-nax.sh tests/overlays/overlays.n
```

Result: `tests.n` **88/88**, `overlays.n` **20/20**. Raw logs:
[`nax-tests.log`](nax-tests.log), [`overlays.log`](overlays.log).

## Real browser E2E

```bash
export NAXUI_WEB_BIN_DIR=/tmp/naxui-csp-build
./node_modules/.bin/playwright test \
  tests/web/e2e/web.spec.js tests/web/e2e/auth.spec.js --project=chromium
./node_modules/.bin/playwright test \
  tests/web/e2e/web.spec.js tests/web/e2e/auth.spec.js --project=firefox
export LD_LIBRARY_PATH=/tmp/libevent-local/root/usr/lib/x86_64-linux-gnu:/tmp/naxui-webkit-deps/root/usr/lib/x86_64-linux-gnu
export GST_PLUGIN_PATH=/tmp/naxui-webkit-deps/root/usr/lib/x86_64-linux-gnu/gstreamer-1.0
./node_modules/.bin/playwright test \
  tests/web/e2e/web.spec.js tests/web/e2e/auth.spec.js --project=webkit
```

| Engine | Result |
|---|---|
| Chromium | **30/30 passed** |
| Firefox | **29 passed / 1 skipped / 0 failed** (skip is the existing Chromium-only safe-area case) |
| WebKit | **29 passed / 1 skipped / 0 failed** (same existing skip) |

The security test asserts the CSP has matching style/script nonces, no
`unsafe-inline` in `style-src` or `script-src`, `script-src-attr 'none'`, and
both the server style and dynamic style carry the response nonce. The auth test
checks nonces on the anonymous login page, invalid-login page, and
authenticated page. The image-failure test verifies there are no inline
handlers and that a delegated `error` event hides the image and reveals the
fallback.

Raw logs: [`chromium.log`](chromium.log), [`firefox.log`](firefox.log),
[`webkit.log`](webkit.log).

### WebKit screenshot note

Playwright's screenshotter injects a temporary `body {}` stylesheet from its
utility world. WebKit reports a CSP console error for that synthetic stylesheet
because it has no nonce; Chromium/Firefox do not. The test helper filters only
this exact console message on WebKit, and the page's real nonce is asserted
separately. Without the filter, the app's functional assertions pass but the
after-test console assertion fails.

## Web smoke

```bash
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
bash tests/smoke/web_smoke.sh
```

Result: all checks passed, including `html-csp=present` and
`security-headers=all`. Raw log: [`web-smoke.log`](web-smoke.log).

## Boundaries

- Playwright WebKit is not real Safari; it is a real WebKit engine and covers
  the CSP/nonce behavior but not Safari's exact CSP implementation.
- The full cross-spec suite still reports the previously recorded full matrix;
  this evidence is the focused strict-CSP/auth subset.
- At the time of this run `style-src-attr 'unsafe-inline'` was still present
  pending migration of inline style attributes; that migration is recorded in
  the superseding evidence above.
