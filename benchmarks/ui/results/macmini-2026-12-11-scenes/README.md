# Mac mini 场景复测

2026 年 12 月 11 日，用当前工作树的二进制在 M4 Mac mini 上复测四个场景。基线仍是 `0514f3d` 的历史记录，MyGo 1.0.0-beta.7 与 GPUI 0.2.2 取 12 月 10 日同机归档的三轮中位数，今天没有重跑这两个框架。[计数器](records/counter.json) · [列表](records/list/summary.json) · [仪表盘](records/grid/summary.json) · [长文](../macmini-2026-12-11-document-pipeline/records/total-ab/summary.json) · [MyGo 与 GPUI 原始数据](../macmini-2026-12-10-main/records/perf-three/results.json)

| 指标 | NaxUI 基线 | NaxUI 本批 | MyGo | GPUI | 基线 ÷ 本批 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 计数器启动，ms | 163.65 | 144.18 | 153.23 | 169.51 | 1.13× |
| 空闲 CPU，ms/s | 382.13 | **1.610** | 0.135 | 2.928 | **237.35×** |
| 空闲物理内存，MiB | 102.49 | 34.39 | 31.64 | 28.42 | 2.98× |
| 10 万行列表 CPU，ms/次更新 | 34.71 | **1.147** | 2.164 | 3.145 | **30.27×** |
| 600 格仪表盘 CPU，ms/帧 | 91.34 | **1.052** | 6.318 | 12.14 | **86.80×** |
| 长文重排 CPU，ms/帧 | 1,273.62 | **2.952** | 2.861 | 3.889 | **431.49×** |

| 场景 | p99 帧间隔，ms（NaxUI / MyGo / GPUI） | 峰值物理内存，MiB（NaxUI / MyGo / GPUI） |
| --- | ---: | ---: |
| 列表 | 21.28 / 17.21 / 18.66 | 105.15 / 114.49 / 94.80 |
| 仪表盘 | 17.28 / 17.28 / 16.70 | 106.95 / 125.83 / 107.02 |
| 长文 | 17.39 / 17.83 / 22.76 | 129.06 / 122.50 / 104.92 |

NaxUI 在 Metal 命令完成后记录帧时间，MyGo 和 GPUI 使用各自的渲染回调。计数器三行取加入空闲退避后的构建（124.83–188.15 ms 的启动跨度见下文），列表和仪表盘两行仍取同一棵树在改循环之前的三轮中位数；它们的绘制路径每帧都有待处理帧，不走空闲分支。

列表和仪表盘走覆盖式绘制路径，取两轮交替的 `retained` 中位数。长文取本轮 AB/BA 交替对照的后项。


> 更正（2026-12-11 06:05）：本页早前引用过"窗口在后台时 0.077 ms/s"和"MyGo 0.003 ms/s"两组数，那是测量工具把 `rusage_info` 的 arm64 时间单位当成了纳秒（实际是 mach 绝对时间 tick，约 41.7 倍），两者都偏低约 40 倍。修正后 NaxUI 后台与前台的空闲 CPU 基本一致，MyGo 的 0.135 ms/s 来自基准程序的标定读数，未受影响。

## 读这张表要注意的三件事

- **计数器启动的波动比差值大。** 三轮是 124.83、144.18、188.15 ms，中位数 144.18 比 12 月 10 日的 168.71 低，但这一轮的跨度覆盖了它。本轮没有改动启动路径，这个差值不能算成代码收益，需要更多轮次才能判断。空闲 CPU 的三轮是 1.57、1.61、1.61 ms/s，比较稳定。
- **MyGo 和 GPUI 没有和今天这版交错运行。** 同机、同工作负载源码、同测量参数，但不是同一时段，因此三方对比留有余量。12 月 10 日交错那轮里，NaxUI 的列表和仪表盘分别是 5.266 和 8.144，当时没有启用覆盖式绘制路径。
- **列表的 p99 仍高于另外两个框架。** 21.28 ms 对 MyGo 的 17.21 ms。逐块绘制的列表要等呈现缓冲区，这项在之前的阶段计时里也出现过，本轮没有改动。

## 空闲 CPU 的来源

空闲 CPU 的差距来自运行时的监控线程，不是渲染，也不是窗口是否在前台。逐线程拆开后，GUI 进程里 **1.25–1.37 ms/s** 花在运行时的 sysmon 线程上，主线程只有 0.11–0.29，AppKit 的事件线程 0.09；一个没有窗口的 Nax 程序同样要付这笔钱。基准条件下进程总空闲 CPU 从 3.19 降到 1.61 ms/s，MyGo 是 0.135。[逐线程数据](../macmini-2026-12-11-libuv-pump/records/idle-threads/threads.log)

拆开看，把空闲等待的超时从 100 ms 改成 1 秒、5 秒，同一条件下是 **3.386 → 1.671 → 1.448 ms/s**。[三份测量](records/idle/) 说明约 **1.9 ms/s** 来自每 100 ms 一次的超时返回（每次约 0.19 ms），剩下约 **1.4 ms/s** 与超时长度无关，是窗口在前台时每个 AppKit 更新在 NaxUI 循环里的成本。

MyGo 的做法不是"更短的空闲等待"，而是**根本不轮询**：`Run()` 直接调用 `[NSApp run]`，主线程无限期阻塞在 `nextEventMatchingMask`；任何 goroutine 需要主线程时调用 `CFRunLoopSourceSignal` 加 `CFRunLoopWakeUp`，唤醒走 run loop source，不唤醒时不花 CPU。它源码里那个 0.5 秒超时的 `Step()` 只用于拨测，不在正常路径上。

NaxUI 的空闲分支是自己写的循环，每次超时都要跑完整一轮 `nu_poll`——单实例检查、事件抽取、视图版本与绘制帧原子量、动画和减少动效状态——再让出 1 ms。它不能像 MyGo 那样完全阻塞，因为 Nax 的协程调度器跑在主线程上，而协程定时器目前没有唤醒主线程的通路。

按这个方向改了一处：空闲等待从固定的 100 ms 改成逐次加倍、上限 1 秒，任何事件都会把它重置回 100 ms。跨线程工作本来就通过 `nu_post_wake` 投递 NSEvent，不依赖这个超时。代价是：如果用户代码在处理器里 `co.sleep`，而循环已经连续空转了三轮（100、200、400 ms），那次唤醒最多会晚 1 秒。框架自己的动画、提示和绘制帧都计入 `scheduled_work`，不走这条路径。[实测](records/idle/counter-backoff-1s.json)：空闲 CPU **3.386 → 1.610 ms/s**（三轮 1.57–1.61），后台信号、同线程协程、提示过期和空闲退出探针仍然通过。[探针日志](records/idle/idle-wake-backoff.log) · [循环实现](../../../../native/native.n:2270)

剩下的约 1.45 ms/s 与超时长度无关：5 秒固定超时是 1.448，退避到 1 秒是 1.610，退避到 3.2 秒是 1.494，无限等待加 libuv 泵是 1.451。逐线程测量把这块归到了运行时的 sysmon 线程（5 ms 一跳，约 6.5 µs/跳）。它不属于这个循环，应用侧改等待策略最多省 0.16 ms/s。要再往下降得让运行时的监控在处理器停泊时降频或走快路径，那是运行时的改动。

## 空闲内存的来源

`footprint` 显示 NaxUI 35.1–36.9 MB、MyGo 30.4 MB（后台实测）。分项是 NaxUI 脏页 36 MB、文件映射 18 MB，MyGo 脏页 32 MB、文件映射 24 MB：NaxUI 多的是脏堆（720 × 520 的呈现缓冲区约 1.5 MB、1 MB 字形图集、运行时堆），少的是二进制映射。历史批次里 NaxUI 的空闲内存是 31.95、34.84、35.22、40.31 MiB，本身有 ±4 MiB 的波动，所以 2.8 MiB 的差距里只有约 2–3 MiB 是稳定的。

## 交叉检查

同一次运行里，列表和仪表盘的普通路径分别是 3.247、7.906 ms/帧，12 月 10 日是 3.213、8.003，都在轮间波动范围内，说明本轮的段落测量与背景改动没有让这两个场景退化；收益来自覆盖式绘制路径本身。列表每帧重建 3 个分块，与上一批一致。

## 复跑

```sh
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"
work=$(mktemp -d)
./benchmarks/ui/build-naxui-macos.sh "$work/naxui"
caffeinate -di python3 benchmarks/ui/experiments/retained-render.py "$work/list" --binary "$work/naxui" --scene list
caffeinate -di python3 benchmarks/ui/experiments/retained-render.py "$work/grid" --binary "$work/naxui" --scene grid
NAXUI_BENCH_OUTPUT="$work/counter.json" ./benchmarks/ui/run.sh -only naxui -scene counter -runs 3
```

长文场景的复跑见[段落与背景复用报告](../macmini-2026-12-11-document-pipeline/README.md)。`retained-render.py` 需要桌面解锁，脚本会在测量前后各记录一次显示状态。
