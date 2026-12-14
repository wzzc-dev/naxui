# 用 C 驱动运行时 libuv：POC

2026 年 12 月 11 日，M4 Mac mini，Nax `weekly.2026.50`。目标是验证一个假设：不改调度器，只从 C 侧驱动运行时的 libuv 循环，能不能让 AppKit 主线程无限期阻塞，同时主 processor 上的协程定时器照常触发。

## 结论

**机制成立，收益不成立。** 主线程可以完全不用超时；主处理器上的 `co.sleep` 仍然按时触发；但空闲 CPU 只从 1.610 降到 **1.451 ms/s**，说明剩下的开销根本不在轮询上。

## 做法

运行时把唯一的 libuv 循环导出成全局符号 `uv_loop_t global_loop`，并且已经导出了一个带拥有者 CAS 的入口 `global_loop_run(timeout_ms)`——`tcp.h`、`tls.h`、`coroutine.c` 里的定时器都是往 `global_loop` 上注册的，和标准库用法一致。所以不需要动调度器，只要：

1. 起一个辅助线程循环调用 `global_loop_run(30000)`，返回后 `nu_post_wake()` 投一个 NSEvent；
2. 把空闲等待的截止时间改成 `[NSDate distantFuture]`。

改动一共 74 行，其中 C 侧 26 行、Nax 侧 3 行。[实现差分](records/libuv-pump.diff.gz)

关键点是走 `global_loop_run` 而不是直接 `uv_run`：它内部用 `global.loop_owner` 的 CAS 串行化，processor 线程和辅助线程不会同时跑回调。`sleep_timer_cb` 唤醒协程时是往目标 processor 的 `runnable_list` 里推，这个 push 带互斥锁，跨线程安全。

## 验证

- **主处理器定时器**：新写的探针 `pump-wake.n` 开一个没有动画、没有提示的窗口，`@async(..., co.SAME)` 在主 processor 上 `co.sleep(300)` 两次再退出。POC 构建 **784 ms 后正常退出并打印 PASS**；把 `nui_start_uv_pump()` 注释掉的同一个探针，8 秒后仍在运行——证明唤醒确实来自辅助线程的 libuv 泵。[PASS](records/pump-wake.log) · [负对照](records/pump-wake-nopump.log)
- **原有行为**：`idle-wake` 探针（后台信号、同线程协程、提示过期、空闲退出）在无限等待下仍然通过。[日志](records/idle-wake.log)
- **空闲 CPU**：三轮 1.42 / 1.451 / 1.461 ms/s，中位数 **1.451**。[数据](records/counter-poc.json)

| 版本 | 空闲 CPU ms/s |
| --- | ---: |
| 固定 100 ms 轮询 | 3.386 |
| 退避到 1 秒 | 1.610 |
| 固定 5 秒 | 1.448 |
| **libuv 泵 + 无限等待** | **1.451** |

四种等待策略落在 1.45 附近，只有最初的 100 ms 轮询明显更贵。也就是说超时长度在 1 秒以上之后，主循环已经不是成本所在。

## 那 1.45 到底是谁花的

按线程拆开了：在同一个进程里每 3 秒读一次每个线程的 CPU，同时用 `thread_get_state` 取每个线程当前的 PC 做符号化，这样能区分同名/无名的线程。

| 线程 | 空闲 CPU ms/s | 采样时的栈 |
| --- | ---: | --- |
| 运行时 sysmon（5 ms 一跳） | **1.25–1.37** | `__semwait_signal`（它的 `usleep`） |
| 主线程 | 0.11–0.29 | `mach_msg2_trap`（AppKit 等待） |
| `com.apple.NSEventThread` | 0.09 | `mach_msg2_trap` |
| libdispatch 工作线程若干 | 0.03–0.21 | `__workq_kernreturn` |

这一轮测得的进程总空闲 CPU 是 1.79 ms/s，其中 sysmon 占约四分之三。[逐线程原始数据](records/idle-threads/threads.log) · [同轮空闲测量](records/idle-threads/counter6.json)

对照实验说明这不是 GUI 特有的：一个**没有窗口**的 Nax 程序（主协程阻塞在 `libc.usleep`，8 秒后退出）用 `/usr/bin/time` 量到 user 0.00 s、sys 0.01 s，也就是约 **1.25 ms/s**——和 GUI 进程里的 sysmon 线程同一个量级。5 ms 一跳、200 跳/秒，乘 6.5 µs 正好是 1.3 ms/s。[无窗口对照](../../experiments/sysmon-probe.n)[无窗口对照](../../experiments/sysmon-probe.n) · [测量记录](records/idle-threads/sysmon-probe.log) · 监控循环在 Nax 运行时的 `runtime/sysmon.c`（`wait_sysmon`，固定 `usleep(5ms)`）

结论：这部分开销在**运行时**，不在 NaxUI 的循环里，也不在 AppKit 的事件线程上。应用侧改等待策略最多省 0.16 ms/s；要再往下降，得让运行时的 5 ms 监控在"主 processor 停泊"时降频或走快路径。

## 为什么没继续优化

辅助线程在 12 秒里被唤醒不到 200 次（`PUMP returns` 一行都没打印），说明泵本身没有空转。剩下的 1.45 ms/s 已按线程定位到运行时的 sysmon 线程，见下一节。

另外这条路径有两个工程前提需要先解决才能进主干：`global_loop_run` 是运行时的 C 符号，不是对外承诺的嵌入接口；泵线程上会执行运行时的回调（本次只涉及协程定时器，网络回调会假设 processor 上下文）。若要产品化，应该由运行时提供一个显式的"唤醒主线程"回调，而不是让应用从外部泵它。

## 复跑

```sh
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"
work=$(mktemp -d)
gzip -dc benchmarks/ui/results/macmini-2026-12-11-libuv-pump/records/libuv-pump.diff.gz \
    | (cd "$work" && git init -q && git apply -)
cd "$work"
NAXUI_BUILD_SUPPORT_BINARIES=0 ./scripts/build-native-macos.sh \
    benchmarks/ui/experiments/pump-wake.n "$work/pump-wake"
"$work/pump-wake"
NAXUI_BENCH_OUTPUT="$work/counter.json" ./benchmarks/ui/run.sh -only naxui -scene counter -runs 3
```
