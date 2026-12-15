# Linux full Nax suite: 25 suites, 423 assertions

Date: 2026-12-15

## Subject

- Repository: `wzzc-dev/naxui`
- Base commit: `52e7266a43de3e8e726f640af01ce74de1124f8e` (`main`, before the docs-only count sync)
- Working tree: clean; no source changes were made for this run
- Host: Linux x86_64

## Toolchain

From `.nax-pin`:

```text
tag=weekly.2026.50
commit=f19737caacc3a7aa270a74ae79ff0cd67fe79bce
platform=linux-amd64
tarball=https://codeload.github.com/naxlang/nax/tar.gz/refs/tags/weekly.2026.50
sha256=ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568
patches=scripts/patches/nax-float-constant-key.patch+scripts/patches/nax-windows-int64-fold.patch+scripts/patches/nax-windows-rename-replace.patch
```

`nax --version`: `nax v0.7.4 - release build 2026-12-14`.

## Command

```sh
./scripts/test-nax.sh
```

The complete stdout/stderr was captured to `full.log`. Exit status: `0`.

## Result

All 25 suites printed `All N tests passed.`; no assertion failures, panics, or
missing summaries. Per-suite counts are in `suite-counts.txt`:

```text
25 suites, 423 assertions
```

Highlights where the count moved since the previous 401-test record:

- `tests/tests.n` 122/122 (was 115/115)
- `tests/rich_text/rich_text.n` 18/18
- `tests/rich_editor/rich_editor.n` 19/19
- `tests/alignment/alignment.n` 13/13
- `tests/web_layout_primitives/serializer/serializer.n` 6/6
- `tests/typography/typography.n` 6/6 (new suite)

## Scope

This is the Linux x86_64 execution of NaxUI's shared Nax core, layout, paint,
HTML serializer, widget, overlay, tooltip, accessibility-label, desktop-shell,
SVG, and fuzz tests. It is **not** native window/GTK runtime evidence and does
not cover macOS, Windows, browser engines, or AT-SPI. Native runtime evidence
is kept in the platform-specific directories under `docs/evidence/`.

Files:

- `full.log` — raw combined stdout/stderr
- `suite-counts.txt` — one `suite count` line per completed suite
- `SHA256SUMS` — hashes of both artifacts
