# Headless core performance benchmark

`tests/perf_core/perf_core.n` measures the CPU work of NaxUI's core layout and
paint pipeline on six deterministic 800 × 600 scenes without opening a window.
It complements the end-to-end macOS comparison in [benchmarks/ui](../benchmarks/ui/README.md):
this harness isolates layout, caches and paint command generation.

## What it measures

Each frame builds a fresh node tree, calls `ui.layout`, and records paint
commands through `ui.paint_root_hashed`. The canvas is a counting adapter that
tracks how many rect, text, line and clip commands would be emitted; it does not
rasterize pixels. Text measurement and metrics come from deterministic callbacks,
so the timings exclude font shaping, glyph rasterization and window presentation.

Layout, paint and text caches are reset once before each scene's warmup and stay
live during sampling. Virtual-list caches are reused across frames for the
scrolling scenes. Timings cover node construction, layout, layout/paint cache
lookups and paint command recording.

## Scenes

| Scene | Per-frame change |
| --- | --- |
| `hover` | Alternates the highlighted background between two buttons |
| `repaint` | Alternates the form background between white and `#f3f4f6` |
| `typing` | Sets a single-line field to `frame % 24` copies of `字` |
| `select` | 1,000 virtual 28 pt options; alternates the highlight between two rows |
| `cards` | 200 virtual 112 pt rounded cards; scrolls 7 pt per frame |
| `list` | 100,000 virtual 40 pt rows with three labels; scrolls 8 pt per frame |

## Method

Each scene runs 10 warmup frames and 40 sampled frames. A sample covers
`build_scene`, `ui.layout` and `ui.paint_root_hashed`. Percentiles use an
ascending sort of the 40 nanosecond samples: median is `sorted[n / 2]` and P95 is
`sorted[floor((n - 1) * 95 / 100)]`. The comparison callback indexes the samples
by value, and the test block checks median/P95 on known samples so an index-only
comparator cannot silently corrupt the results.

Command counters below are cumulative over the 10 warmup and 40 sampled frames.

## Latest Linux result

Measured 2026-12-19 on `cb43bbe`: Linux x86_64, Intel Xeon Gold 5218 at 2.30 GHz,
32 logical CPUs, Nax v0.7.4 release build dated 2026-12-14.

| Scene | Median µs | P95 µs | rects | texts | clips |
| --- | ---: | ---: | ---: | ---: | ---: |
| `hover` | 89 | 132 | 50 | 150 | 0 |
| `repaint` | 115 | 158 | 150 | 150 | 0 |
| `typing` | 89 | 180 | 50 | 100 | 0 |
| `select` | 378 | 466 | 200 | 1200 | 100 |
| `cards` | 1282 | 2565 | 617 | 934 | 100 |
| `list` | 3211 | 4240 | 150 | 2925 | 100 |

```text
[perf-core] scene=hover frames=40 median_us=89 p95_us=132 rects=50 texts=150 lines=0 clips=0
[perf-core] scene=repaint frames=40 median_us=115 p95_us=158 rects=150 texts=150 lines=0 clips=0
[perf-core] scene=typing frames=40 median_us=89 p95_us=180 rects=50 texts=100 lines=0 clips=0
[perf-core] scene=select frames=40 median_us=378 p95_us=466 rects=200 texts=1200 lines=0 clips=100
[perf-core] scene=cards frames=40 median_us=1282 p95_us=2565 rects=617 texts=934 lines=0 clips=100
[perf-core] scene=list frames=40 median_us=3211 p95_us=4240 rects=150 texts=2925 lines=0 clips=100
```

## Reproduction

Build the release harness and run it:

```bash
./scripts/perf-core.sh
```

Run the correctness smoke suite through the canonical test flags:

```bash
./scripts/test-nax.sh tests/perf_core/perf_core.n
```

## Limitations

- The canvas only counts commands; image and SVG commands return `false` without
  compositing, and text is measured through a synthetic callback.
- It records full paint commands each frame instead of damage-clipped replay, so
  it is not a damage/present benchmark.
- Timings include Nax allocation and builtin costs, but exclude OS event
  dispatch, GPU/compositor work and end-to-end frame pacing.
- Compare numbers only on the same machine and build flags; single runs vary
  with CPU frequency and load. Use `benchmarks/ui` for cross-framework,
  window-presented comparisons.
