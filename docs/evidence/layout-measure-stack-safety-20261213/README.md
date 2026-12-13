# Layout measure stack safety (2026-12-13)

Base: `main` at `f3eb4d38bdbff57bc9cedff0977dfa8d2d98e994`. The earlier
dirty-path layout work reduced the deep-tree test from depth 12 to 4 as a
workaround for arm64 stack exhaustion. This change removes the workaround
by splitting the recursive `node_t.measure` body into a wrapper, a match
dispatcher, and kind-specific content helpers, using pointer receivers so
the dispatcher does not materialize a full `node_t` copy per return arm.
The duplicated `COLUMN`/`CARD` arm in `measure_flow_column_content` is also
collapsed into one implementation.

Toolchain: pinned Nax `weekly.2026.50`, commit
`f19737caacc3a7aa270a74ae79ff0cd67fe79bce`, `nax v0.7.4` Linux build
(2026-12-12). Functional host: Linux x86_64. arm64 frames were measured by
cross-compiling the same tests to a Mach-O object with `--target darwin_arm64`.

## arm64 stack frames

Measured from the generated core Mach-O object by decoding the first
`sub sp, sp, ...` in each function. These are generated arm64 frames, not
guessed x86 numbers.

| Function | Frame bytes |
|---|---:|
| `node_t.measure` | 38,832 |
| `measure_content` dispatcher | 832 |
| `measure_text_content` | 28,368 |
| `measure_flow_column_content` | 31,088 |
| `measure_flow_row_content` | 42,672 |
| `measure_flow_stack_content` | 42,864 |
| `measure_single_child_content` | 224 |
| `measure_panel_content` | 8,064 |
| `measure_table_content` | 62,368 |
| `measure_segments_content` | 15,984 |
| `measure_accordion_item_content` | 4,048 |

The deep-tree test recurses through
`measure (38,832) + dispatcher (832) + flow_column (31,088) = 70,752`
bytes per level. The heaviest recursive kind path is
`measure + dispatcher + table = 102,032` bytes per level.

Those frames are only the measure recursion. They are not a complete stack
budget: the native test binary already uses most of the 8,176 KiB macOS
main-thread stack before entering measure. A real macOS 26.3 arm64 run at
depth 32 still terminated with `EXC_BAD_ACCESS` / `SIGSEGV` and the crash
report message `Thread stack size exceeded due to excessive recursion`.
The faulting stack pointer was 8,388,176 bytes below the stack top, so the
full stack had been consumed and exceeded by about 15.6 KiB. A bisect on
the same arm64 host passed at depths 16, 20, and 22, and failed at depths 23
and 24. The regression test therefore uses depth 16, leaving runtime headroom
rather than relying on a measure-frame-only calculation or the highest
borderline depth.

## Commands and results

All commands were run from the branch worktree with `NAX_ROOT` pointing at
the pinned toolchain source.

```sh
nax test tests/tests.n
# All 88 tests passed, including depth 16 in
# "tracked layout rehashes ancestors in a deep tree"

nax test tests/overlays/overlays.n
# All 20 tests passed

nax test tests/rtl_transform/rtl_transform.n
# All 13 tests passed

nax test tests/tooltip/tooltip.n
# All 10 tests passed

nax test tests/layout_primitives/layout_primitives.n
# All 21 tests passed
```

Raw Linux local logs:

- `/tmp/naxui-pr92-final-16-logs/all.stdout.log`
- `/tmp/naxui-pr92-final-16-logs/all.stderr.log`

## macOS follow-up

The Linux toolchain cannot link the `darwin_arm64` test binary because its
Darwin runtime archive is not installed. The frame numbers above come from
real arm64 code generation. Runtime depth checks were performed on a real
Apple M4 macOS 26.3 arm64 host with the pinned toolchain; Linux results are
not macOS GUI evidence. The macOS job in CI is the required final exact-SHA
runtime gate for this branch.
