# Nax weekly.2026.51 idle CPU measurement

Measured on December 13, 2026 on the unlocked Apple M4 Mac mini. This run isolates the counter's idle CPU measurement and interleaves MyGo and NaxUI for five rounds. Each app waits five seconds after becoming visible, then process CPU is sampled across all threads for five seconds. The benchmark code and counter workload are unchanged from the current NaxUI worktree snapshot recorded in `records/results.json`.

| Framework | Idle CPU median, ms/s | Range, ms/s | Idle physical memory, MiB | Startup median, ms |
| --- | ---: | ---: | ---: | ---: |
| MyGo 1.0.0-beta.7 | 0.166 | 0.162–0.190 | 33.68 | 201.89 |
| NaxUI with Nax weekly.2026.51 | **0.444** | 0.383–0.555 | 34.50 | 164.26 |

The weekly.2026.51 result is **2.67× MyGo** in this same-run comparison. It is down **72.4%** from the previous NaxUI counter result of 1.610 ms/s measured with weekly.2026.50, which was about 11.9× the MyGo reference used at the time. The former 10× gap therefore does not describe the weekly.2026.51 measurement. The remaining difference is 0.278 ms of CPU per wall-clock second.

The CPU metric sums user and system CPU across every process thread. As a fraction of one core, 0.444 ms/s is 0.0444%, and 0.166 ms/s is 0.0166%. This was an idle-counter-only run, so it does not update list, dashboard, or long-document results.

## Run details

- The source snapshot is NaxUI revision `d64ffefd9a2e447a80fa5f2d0bb6ffc2fe94284f` plus the working-tree changes captured in `records/implementation.diff`.
- The comparison uses MyGo commit `904a74239c5fb0b0d1843abaf6d5aa7c485f3912`, Go 1.27.3, and the verified Nax weekly.2026.51 macOS arm64 release archive.
- The release archive SHA-256 is `7f75d43377fe0b65096b4ef7b6ffd7aa7dd2918f01e15d8fb12de43f33356edb`. Compiler and system details are in [`toolchain.txt`](records/toolchain.txt).
- The desktop session was unlocked before and after the run. The benchmark runner validated all ten samples against the raw log.

## Reproduce

On the Mac mini, from the same source worktree, export the local proxy and run the counter-only comparison:

```sh
export PATH="/opt/homebrew/bin:/usr/local/bin:/usr/local/go/bin:$PATH"
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export no_proxy=localhost,127.0.0.1,::1 NO_PROXY=localhost,127.0.0.1,::1
export NAX_ROOT="$HOME/Code/naxui-weekly51-idle-20261213/toolchains/weekly.2026.51/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"

benchmarks/ui/run-recorded.sh "$HOME/Code/naxui-weekly51-idle-20261213/recheck" \
  -only mygo,naxui -scene counter -runs 5 -idle 5s
```

## Records

- [`results.json`](records/results.json) has the five-round medians and ranges.
- [`samples.json`](records/samples.json) has every normalized sample.
- [`run.log`](records/run.log) has the raw benchmark output and compiler warnings.
- [`display-before.txt`](records/display-before.txt) and [`display-after.txt`](records/display-after.txt) record the unlocked desktop state.
- [`implementation.diff`](records/implementation.diff) captures the tested working-tree source changes.
