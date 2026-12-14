# Web typography: font family and letter spacing

Date: 2026-12-15
Scope: `web/html/html.n` serialization of the core typography contract.
Classification: shared-core HTML serialization tests. This is not real-browser
GUI evidence; browser visual parity is covered by the Playwright suites.

## Toolchain

- Pinned Nax `weekly.2026.50`, commit
  `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`
- `nax v0.7.4`, linux-amd64
- Tarball SHA-256
  `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`
- `NAX_ROOT=/home/chuang/Code/NaxUI/.toolchain/nax-src`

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
    tests/web_layout_primitives/serializer/serializer.n \
    tests/visuals/visuals.n \
    tests/web_widgets/controls_wave1/controls_wave1.n
```

`serializer 5/5`, `visuals 21/21`, `web_widgets 9/9`. Raw log:
`adjacent-suites.log`.

## What the suite locks down

- Empty family and zero tracking emit no declarations.
- An explicit family is quoted; quotes, backslashes and ampersands use CSS hex
  escapes, so they survive both inline style and externalized nonce CSS.
- `2000`, `-1500` and `1` milli-pixels serialize as `2.000px`, `-1.500px` and
  `0.001px`.
- Rich text, input, textarea, select, button, tabs and badge text surfaces carry
  the node family and tracking.

The declarations are ordinary inline `style="..."` output. The nonce
stylesheet externalizer in the Web style PR moves them without a second CSP
mechanism.
