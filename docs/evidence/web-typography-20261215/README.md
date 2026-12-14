# Web typography: font family and letter spacing

Date: 2026-12-15
Scope: `web/html/html.n` serialization of the core typography contract and the
real-browser computed-style check.
Classification: the Nax suites are shared-core HTML tests; the Playwright
Chromium/Firefox run below is real-browser evidence. WebKit is blocked locally
by a missing host shared library, so the CI `browser-e2e (webkit)` job is the
WebKit authority for this branch.

## Toolchain

- Pinned Nax `weekly.2026.50`, commit
  `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`
- `nax v0.7.4`, linux-amd64
- Tarball SHA-256
  `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`
- `NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`
- Playwright `1.65.2`, Chromium and Firefox run from the local browser cache
- Branch is rebased on `main`
  `d0c3cc8c4a319fbad35480b9cc506f19638f0f76` after PR #133 merged
- Rebased web fixture SHA-256:
  `8a39bd4ba23935e64d465b219a29ca22fecbab55d1066520abb701b5b55db9ea`

All commands and counts below were rerun on the rebased tree.

## Commands and results

```
cd /tmp/naxui-typography-web-20261215
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  ./scripts/test-nax.sh tests/typography/typography.n
```

`All 6 tests passed.` Raw log: `typography-test.log`.

```
NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src \
  ./scripts/test-nax.sh \
    tests/tests.n \
    tests/web_layout_primitives/serializer/serializer.n \
    tests/web_widgets/controls_wave1/controls_wave1.n
```

`tests.n` 121/121, `serializer` 6/6 and `controls_wave1` 9/9. The
`typography` command above passed 6/6. Raw logs: `postfix-suites.log` and
`typography-test.log`.

```
NAXUI_WEB_BIN_DIR=/tmp/naxui-typo-web-e2e-rebased \
  ./node_modules/.bin/playwright test tests/web/e2e/typography.spec.js \
    --project=chromium --project=firefox
```

`2 passed (5.8s)`: the real browser computed `font-family` contains
`DejaVu Sans Mono` and the tracked surfaces compute `2.5px`/`1.5px`
`letter-spacing`. Raw log: `browser-e2e-chromium-firefox.log`.

```
NAXUI_WEB_BIN_DIR=/tmp/naxui-typo-web-e2e-rebased \
  ./node_modules/.bin/playwright test tests/web/e2e/typography.spec.js \
    --project=webkit
```

Local WebKit failed before navigation because Ubuntu lacks
`libevent-2.1.so.7` (`MiniBrowser: error while loading shared libraries`,
exit 127). Raw log: `browser-e2e-webkit-blocker.log`. This is a host
packaging gap, not a typography assertion.

## What the suite locks down

- Empty family and zero tracking emit no declarations.
- An explicit family is quoted with CSS hex-escaped outer quotes
  (`font-family:\22 DejaVu Sans Mono\22 ;`); quotes, backslashes and ampersands
  inside the family also use CSS hex escapes, so the declaration survives both
  the inline `style` attribute and externalized nonce CSS.
- `2000`, `-1500` and `1` milli-pixels serialize as `2.000px`, `-1.500px` and
  `0.001px`.
- Rich text, input, textarea, select, button, tabs and badge text surfaces carry
  the node family and tracking.
- Playwright resolves the serialized declarations to real Chromium/Firefox
  computed styles; it does not inspect the HTML string alone.

The declarations start as ordinary inline `style="..."` output. The nonce
stylesheet externalizer in PR #129 moves them without a second CSP mechanism;
the hex-escaped outer quotes are what keep the value valid in both places.
