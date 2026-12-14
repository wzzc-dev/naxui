# Mac mini 原生刷新粒度验证

2026 年 12 月 10 日北京时间 01:41 起，在同一台 Apple M4 Mac mini（Mac16,10、16 GiB、macOS 26.5.2）对比上游 `d64ffef` 和刷新粒度改动。两版使用 Nax `weekly.2026.50` 和相同的基准源码，各跑三轮。动态场景每轮预热 20 帧、采集 120 帧。计数器首帧后等待 5 秒，再采集 5 秒空闲数据。两次运行前后桌面均解锁，逻辑分辨率为 1920 × 1080，CVDisplayLink 每秒约 60 次回调。

## NaxUI 基准结果

| 指标 | `d64ffef` | 本次改动 | 中位数变化 |
| --- | ---: | ---: | ---: |
| 虚拟列表 CPU/帧，ms | 5.786 | 5.760 | −0.45% |
| 仪表盘 CPU/帧，ms | 8.615 | 8.632 | +0.19% |
| 长文 CPU/帧，ms | 7.867 | 7.864 | −0.03% |
| 计数器空闲 CPU，ms/s | 3.083 | 3.124 | +1.32% |

三个动态场景的每帧 CPU 中位数变化均小于 0.5%。这些单窗口场景每帧持续更新滚动位置、单元格或排版宽度。双窗口探针单独测量稀疏更新时的 `view()`、布局和文本绑定求值次数。三框架数据见 [12 月 9 日 Mac mini 报告](../macmini-2026-12-09/README.md)。

- 基线的 [汇总](baseline/results.json)、[逐轮数据](baseline/samples.json)、[日志](baseline/run.log.gz)和[显示状态](baseline/display-before.txt)。
- 本次改动的 [汇总](candidate/results.json)、[逐轮数据](candidate/samples.json)、[日志](candidate/run.log.gz)、[显示状态](candidate/display-before.txt)和[源码差异](candidate/implementation.diff.gz)。

两组汇总和逐轮数据已用原始日志复核。基准源码的 SHA-256 为 `c05b0380182e7281af60d108e307249c49724187edc4ed27d75a8ed9ad410248`。本次运行的实现源码 SHA-256 为 `92ecf176f926946da6f8e364340f44b4bbacea2601376f8acdece1c46d4833fe`，归档的差异对应这个实现。

## 双窗口刷新探针

- 后台协程写入一个窗口的信号后，该窗口求值 `view()` 一次，无关窗口的 `view()` 和布局次数均为零。
- 连续两次写入固定尺寸文本的信号合并为一次绑定求值，兄弟绑定、所属窗口的 `view()` 和布局次数均为零。
- 自然尺寸文本更新时，使用保留的节点树重新布局所属窗口，两个窗口的 `view()` 求值次数均为零。
- 两个窗口都打开时，通过进程内 AppKit 事件点击已聚焦窗口的按钮，目标窗口求值 `view()` 一次并重新布局，无关窗口的 `view()` 和布局次数均为零。
- 显式 `native.request_frame()` 会让两个窗口重新求值。

文本绑定更新后的绘制范围是所属窗口。跨窗口共享的普通变量可以通过 `native.request_frame()` 请求全局刷新，或使用由各窗口读取的信号。[探针日志](verification/refresh-granularity.log.gz)

Nax `weekly.2026.50` 的 18 套共 246 项单测通过。计数器、多窗口、提示和覆盖层的进程内交互测试、空闲协程唤醒探针及 portable 构建也通过。[单测](verification/unit.log.gz) · [进程内验证](verification/in-process.log.gz) · [唤醒](verification/idle-wake.log.gz) · [Portable 构建](verification/portable.log.gz)

## 复跑

按[基准运行说明](../../README.md#run-on-macos-arm64)在 Mac mini 的同一个 SSH 会话配置代理和 Nax 工具链。分别在 `d64ffef` 工作树和应用本次改动的工作树执行第一条命令。在改动工作树运行第二条命令。需要重建被测实现时，可以在 `d64ffef` 工作树应用归档的源码差异。

```sh
./benchmarks/ui/run-recorded.sh build-macos/refresh-benchmark -only naxui
./benchmarks/ui/experiments/run.sh refresh-granularity
```
