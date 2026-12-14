# weekly.2026.50 can retain a deleted key after observer churn

On the M4 Mac mini (macOS 26.5.2, Nax weekly.2026.50 darwin_arm64), a standalone program creates 600 independent maps with pointer keys. On each iteration it inserts one freshly allocated reference into each map, checks the length and value identity, deletes that same key and checks the length again. Every map should be empty after deletion. All references used for a given insertion and deletion remain live.

```sh
"$NAX_BIN" build -o /tmp/map-churn benchmarks/ui/issues/observer-map-churn.n
/tmp/map-churn
```

Five independent launches of a freshly built binary on December 10 printed `length after 1 27` and exited 1. The final integer is the zero-based iteration. The failing iteration may vary with allocation. The standalone case uses the Nax runtime and one coroutine. The exact cause of the incorrect length remains open. [Nax issue #394](https://github.com/naxlang/nax/issues/394) · [Reproduction log](../results/macmini-2026-12-10-main/map-delete.txt)

In the NaxUI aggregate window, repeated disposal and installation of view observers previously crashed in `enqueue_signal_observer` after a signal write. Another run with reads only crashed in `map_grow` under `watch_signal_reads`. NaxUI now keeps observer references directly and unlinks the subscription on disposal. The exact underlying compiler or runtime defect remains unconfirmed.
