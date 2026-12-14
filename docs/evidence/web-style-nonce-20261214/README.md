# Web style-attribute externalization evidence (2026-12-14)

Base: `origin/main` / `14e6536093aca12656159a897ca62c603a84df51`.
Branch head used for this run:
`c127aacb5f4292e21cd33723123d1b5bea4dbd42`
(`feat(web): externalize inline styles into nonce stylesheet`); the final PR
head is recorded in the PR body.

Host: Ubuntu 24.04.3 LTS, Linux x86_64, kernel `6.8.0-147-generic`.
Pinned compiler: `weekly.2026.50`
(`f19737caacc3a7aa270a74ae79ff0cd67fe79bce`,
tarball SHA-256 `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`),
`nax v0.7.4 - release build 2026-12-14`, patches
`float-constant-key` + `windows-int64-fold` + `windows-rename-replace`.
Playwright 1.65.2 (Chromium 1259, Firefox 1572, WebKit 2388).

## What changed

- `web/html/html.n::externalize_style_attributes()` rewrites every
  `style="decls"` in the rendered markup into `data-nax-style="N"` and appends
  `#naxui-root [data-nax-style="N"]{decls}` to the nonced dynamic
  stylesheet. The root-scoped selector outranks component selectors without
  `!important` and keeps the rules inside this UI tree.
- Client tooltip/popover positioning no longer assigns `element.style.*`;
  `setRuntimeRule()` appends `#naxui-root #id{…}` rules to the same nonced
  sheet. `applyServerStyle()` preserves those runtime rules when a server HTML
  patch replaces the stylesheet.
- `web/web.n::csp_policy()` now emits `style-src-attr 'none'` (previously
  `'unsafe-inline'`); `script-src-attr 'none'` is unchanged.
- Tests: the serializer suite asserts no `style="..."` in fragments or pages
  and scoped marker rules; `tests.n`, widgets, controls wave 1, rich text and
  RTL expectations switch to the marker form; `web.spec.js` asserts the
  no-inline-style contract on a live page; `auth.spec.js` asserts
  `style-src-attr 'none'`; `rtl-transform.spec.js` checks computed logical
  properties plus `style=null` and a marker id; `web_smoke.sh` checks initial,
  event-fragment and session-reset responses.

## Build

```bash
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
export NAXUI_WEB_BIN_DIR=/tmp/naxui-web-style-bins-rebased
mkdir -p "${NAXUI_WEB_BIN_DIR}"
# Two builds at a time (pool 2) to stay under the ~10 GB/target compiler peak.
for entry in \
  "examples/web_counter/web_counter.n:web_counter" \
  "examples/todo/todo.n:todo" \
  "tests/web_scroll/web_scroll.n:web_scroll" \
  "tests/web_e2e/web_e2e.n:web_e2e" \
  "tests/web_widgets/web_widgets.n:web_widgets" \
  "examples/tooltip/tooltip.n:tooltip" \
  "tests/web_overlays/web_overlays.n:web_overlays" \
  "tests/web_rtl_transform/web_rtl_transform.n:web_rtl_transform" \
  "tests/web_auth/web_auth.n:web_auth"; do
  src="${entry%%:*}"
  name="${entry##*:}"
  bash scripts/build-web.sh "${src}" "${NAXUI_WEB_BIN_DIR}/${name}"
done
```

All nine targets exited 0; the binaries used by the five focused specs were
rebuilt from the rebased head.

## Nax/static suites

```bash
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
bash scripts/test-nax.sh tests/web_layout_primitives/serializer/serializer.n
bash scripts/test-nax.sh tests/tests.n
bash scripts/test-nax.sh tests/widgets/widgets.n
bash scripts/test-nax.sh tests/controls_wave1/controls_wave1.n
bash scripts/test-nax.sh tests/rich_text/rich_text.n
bash scripts/test-nax.sh tests/overlays/overlays.n
```

| Suite | Result | Exit | Raw log |
|---|---|---:|---|
| serializer | 6/6 passed | 0 | [`nax-serializer.log`](nax-serializer.log) |
| tests | 115/115 passed | 0 | [`nax-tests.log`](nax-tests.log) |
| widgets | 30/30 passed | 0 | [`nax-widgets.log`](nax-widgets.log) |
| controls wave 1 | 13/13 passed | 0 | [`nax-controls-wave1.log`](nax-controls-wave1.log) |
| rich text | 15/15 passed | 0 | [`nax-rich-text.log`](nax-rich-text.log) |
| overlays | 20/20 passed | 0 | [`nax-overlays.log`](nax-overlays.log) |

Each log ends with the exact `All N tests passed.` summary; the runner exits
0 on assertion failure, so the summaries (not the exit codes alone) are the
pass evidence.

## Web HTTP smoke

```bash
export NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src
bash tests/smoke/web_smoke.sh
```

Result: exit 0, all checks passed, including the new
`assert_externalized_styles()` checks on `GET /`, `POST /event` and
`POST /session/reset`, `html-csp=present`, and
`security-headers=all` with `style-src-attr 'none'`.
Raw log: [`web-smoke.log`](web-smoke.log).

## Live page contract

Captured from `web_e2e` on `GET /` (see [`page-contract.txt`](page-contract.txt),
[`page.html`](page.html), [`page.headers`](page.headers); the session cookie is
redacted):

- 124,068-byte page; 0 inline `style="..."` attributes.
- 166 `data-nax-style="N"` occurrences = 83 attribute markers + 83 externalized
  rules (one rule per styled node, no repeated-selector fan-out).
- CSP: `style-src 'self' 'nonce-…'`, `style-src-attr 'none'`,
  `script-src 'self' 'nonce-…'`, `script-src-attr 'none'`.
- The dynamic `<style data-naxui-dynamic="1" nonce="…">` nonce matches the
  `style-src` nonce in the same response.

## Real browser E2E

```bash
export NAXUI_WEB_BIN_DIR=/tmp/naxui-web-style-bins-rebased
./node_modules/.bin/playwright test \
  tests/web/e2e/web.spec.js \
  tests/web/e2e/auth.spec.js \
  tests/web/e2e/rtl-transform.spec.js \
  tests/web/e2e/tooltip.spec.js \
  tests/web/e2e/overlays.spec.js \
  --project=chromium
./node_modules/.bin/playwright test \
  tests/web/e2e/web.spec.js \
  tests/web/e2e/auth.spec.js \
  tests/web/e2e/rtl-transform.spec.js \
  tests/web/e2e/tooltip.spec.js \
  tests/web/e2e/overlays.spec.js \
  --project=firefox
export LD_LIBRARY_PATH=/tmp/libevent-local/root/usr/lib/x86_64-linux-gnu:/tmp/naxui-webkit-deps/root/usr/lib/x86_64-linux-gnu
export GST_PLUGIN_PATH=/tmp/naxui-webkit-deps/root/usr/lib/x86_64-linux-gnu/gstreamer-1.0
./node_modules/.bin/playwright test \
  tests/web/e2e/web.spec.js \
  tests/web/e2e/auth.spec.js \
  tests/web/e2e/rtl-transform.spec.js \
  tests/web/e2e/tooltip.spec.js \
  tests/web/e2e/overlays.spec.js \
  --project=webkit
```

| Engine | Passed | Skipped | Failed | Exit | Raw log |
|---|---:|---:|---:|---:|---|
| Chromium | 52 | 0 | 0 | 0 | [`chromium.log`](chromium.log) |
| Firefox | 51 | 1 | 0 | 0 | [`firefox.log`](firefox.log) |
| WebKit | 51 | 1 | 0 | 0 | [`webkit.log`](webkit.log) |

Total: **154 passed / 2 skipped / 0 failed** over 156 engine-cases. The two
skips are the existing Chromium-only safe-area inset test
(`Chromium applies safe-area inset overrides`), which is skipped by design on
Firefox and WebKit.

### Full cross-spec suite

The complete `tests/web/e2e` directory (all 17 fixture binaries, built from the
same rebased head) was also run per engine:

| Engine | Passed | Skipped | Failed | Exit | Raw log |
|---|---:|---:|---:|---:|---|
| Chromium | 94 | 0 | 0 | 0 | [`chromium-full.log`](chromium-full.log) |
| Firefox | 93 | 1 | 0 | 0 | [`firefox-full.log`](firefox-full.log) |
| WebKit | 93 | 1 | 0 | 0 | [`webkit-full.log`](webkit-full.log) |

Total: **280 passed / 2 skipped / 0 failed** over 282 engine-cases. This
supersedes the earlier 277-case baseline (one test was added by the current
`main`); the only skips remain the Chromium-only safe-area case.

## Boundaries

- This is real-browser HTML/CSP verification, not native GUI runtime
  evidence. Native window/AT-SPI evidence is recorded separately.
- Both the focused five-spec subset and the full cross-spec suite were run
  locally against the rebased head; `web.yml` re-runs the full suite per engine
  in CI.
- Playwright WebKit is a real WebKit engine, not real Safari; Safari-specific
  CSP behavior is not claimed.
- The `style-src-attr 'unsafe-inline'` residual is closed by this change; no
  `style="..."` attribute is emitted and the directive is `'none'`.
