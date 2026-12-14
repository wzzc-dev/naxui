# Mac mini 上的信号依赖收集与整帧性能

NaxUI 的原生窗口在求值视图时记录它读过的 signal。局部刷新工作树原有的去重算法每读一个新来源，都在全局信号锁内从头扫描已有依赖。一个视图首次读取 64,000 个不同来源时，总共做 2,047,968,000 次来源比较。新实现为每次求值分配序号，同一来源在当前求值中只追加一次，保留第一次读取的版本。较新的嵌套或并发求值读过同一来源时，较早的求值用自己的读取列表核对。常用路径还按协程身份复用当前求值的引用。[实现](../../../../core/signal.n)

## 哪些场景达到了 100 倍

64,000 项合计窗口在四轮同口径 A/B 中，平均完成帧间隔从 8,564.02 ms 降到 15.50 ms（552.6 倍）。长跑单独检验稳定性，四轮各 120 帧，最终版平均帧间隔的中位数为 16.78 ms（约 59.6 帧/秒），各轮 p99 的中位数为 24.37 ms。短测每轮只有 3 帧，其 p99 没有代表性。[配对样本](release/samples.json) · [持续刷新样本](release/sustained.json)

| 原生窗口 | 对照 CPU ms/帧 | 优化后 CPU ms/帧 | 对照帧间隔 ms | 优化后帧间隔 ms |
| --- | ---: | ---: | ---: | ---: |
| 合计 600 项 | 7.28 | 2.39 | 16.52 | 16.57 |
| 合计 64,000 项 | 8,562.45 | 7.18 | 8,564.02 | 15.50 |
| 虚拟列表 | 5.71 | 5.78 | 16.61 | 16.56 |
| 600 格仪表盘 | 8.35 | 8.31 | 17.60 | 17.58 |
| 长文重排 | 8.02 | 7.97 | 16.55 | 16.55 |

仪表盘每帧改变 600 个可见单元格的数值和样式。它和上表中的 600 项合计是两个工作负载。列表与长文也没有大量不同的信号依赖，这三项整帧 CPU 的变化都在约 1.4% 以内。逐场景的计时基于应用侧回调或 Metal 完成标记，不能直接换算成显示面板的呈现时间。

| 依赖数量 | 对照单次收集 ms | 优化后单次收集 ms | 倍数 |
| ---: | ---: | ---: | ---: |
| 1 | 0.0012 | 0.0006 | 1.9× |
| 600 | 1.191 | 0.0182 | 65.6× |
| 10,000 | 217.68 | 0.281 | 774.7× |
| 64,000 | 8,551.34 | 1.622 | 5,273.1× |

独立进程基准在预热后计时，包含求值、累加、结果校验和相邻轮次之间对第一项的写入，没有原生窗口。[工作负载源码](../../experiments/signal-capture/aggregate.n) · [逐轮日志核对脚本](../../experiments/signal-capture/summarize.py)

## 工作负载与测量

合计窗口每帧修改第一项的金额，逐项读取各自可观察的金额，计算合计，校验预期值并绘制一个新标签。两边都执行相同的加法、视图求值、订阅、布局和绘制。64,000 表示参与计算的 signal 数量，屏幕上只有一个合计标签。MyGo 和 GPUI 使用上游的四个标准场景，合计窗口仅用于 NaxUI 版本间比较。这里测量的是应用主动请求更新后的连续帧；键盘或鼠标到显示器的物理延迟需要另行测量。[基准应用](../../ui.n)

M4 Mac mini，macOS 26.5.2，Nax weekly.2026.50，显示器 60 Hz。对照版本保留逐项扫描，双方都带有观察者修复，否则旧版可能在测量期间崩溃。四个区组交替使用 AB、BA、AB、BA。每轮取全部计时帧的平均值，汇总取四轮中位数。CPU 为进程 CPU 时间，帧间隔为两次 Metal 完成标记之间的实际经过时间。每个 A/B 对均校验帧数、Metal 后端及末帧签名。64,000 项的慢速对照每轮预热 1 帧、计时 3 帧，其余配对场景预热 20 帧、计时 120 帧。另对最终实现单独预热 20 帧、计时 120 帧，测四轮持续刷新表现。[环境与哈希](system.txt) · [测量脚本](../../experiments/signal-capture/compare.py)

## 与 MyGo、GPUI 及历史基线的差距

同一台已解锁的 Mac mini 交错运行三个框架，每框架每场景三轮。表中列出中位数。最后一列用历史 NaxUI `0514f3d` 的同机记录除以当前值，包含分支演进和编译器变化。600 格仪表盘逐帧改变文字和背景，列表每帧滚动 8 点，长文每帧修改栏宽。[三方结果](three/results.json) · [逐轮样本](three/samples.json) · [原始日志](three/run.log) · [历史基线](../macmini-2026-12-09/baseline-unlocked.json)

| 指标 | 当前 NaxUI | MyGo | GPUI | 历史 NaxUI | 历史 ÷ 当前 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 启动 ms | 166.97 | 150.06 | 152.80 | 163.65 | 1.0× |
| 空闲 CPU ms/s | 3.46 | 0.12 | 3.00 | 382.13 | 110.5× |
| 空闲内存 MiB | 34.53 | 33.64 | 32.33 | 102.49 | 3.0× |
| 虚拟列表 CPU ms/帧 | 5.50 | 2.32 | 3.01 | 34.71 | 6.3× |
| 仪表盘 CPU ms/帧 | 8.12 | 6.34 | 12.27 | 91.34 | 11.2× |
| 长文 CPU ms/帧 | 7.86 | 3.10 | 3.78 | 1,273.62 | 162.0× |

| 场景 | p99 帧间隔 ms（NaxUI / MyGo / GPUI） | 峰值物理内存 MiB（NaxUI / MyGo / GPUI） |
| --- | ---: | ---: |
| 虚拟列表 | 31.00 / 17.17 / 17.53 | 143.22 / 116.41 / 97.52 |
| 仪表盘 | 35.69 / 17.50 / 16.69 | 239.69 / 127.99 / 109.47 |
| 长文 | 18.96 / 17.75 / 22.94 | 150.59 / 124.36 / 107.50 |

NaxUI 记录 Metal 命令完成时间，MyGo 与 GPUI 使用各自的渲染回调。三方 runner 的 CPU 采样与前面的进程内 A/B 独立。原有场景中，历史长文 CPU 和空闲 CPU 均已达到百倍改善，列表与仪表盘仍有差距。

## 普通场景的 CPU 去向

每个场景测三轮，每轮预热 20 帧、计时 120 帧。计时点放在原生循环和 Metal 提交路径，使用进程 CPU 时钟。各列取逐轮中位数，单位为 ms/帧；表中的“其余”是清屏前未归入前四列的时间。绘制与提交为另外两个互不重叠的区间。提交包含组装字形、传输和编码等 CPU 工作。[逐轮数据](detailed/samples.json) · [插桩脚本](../../experiments/frame-stages.py)

| 场景 | 视图与滚动状态 | 重新布局 | 焦点与命中树整理 | 无障碍更新 | 清屏前其余 | 绘制 | 提交 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 列表 | 0.36 | 0.98 | 0.10 | 2.13 | 0.88 | 0.50 | 0.88 |
| 仪表盘 | 1.25 | 0.64 | 0.06 | 2.77 | 0.55 | 1.97 | 1.01 |
| 长文 | 0.05 | 4.80 | 0.01 | 0.28 | 0.18 | 2.01 | 0.72 |

列表和仪表盘最大的单项是 `update_accessibility`。目前一次发布会生成整树 JSON，并在 macOS 端解析及重建原生无障碍元素。分段计时覆盖整次发布，尚未将序列化和 AppKit 两部分单独计量。长文最大的单项是 `relayout_window`，这一段包括文本测量和放置。下轮可以分别验证增量发布无障碍节点，以及改变栏宽时复用段落测量，并用同一组输入检查焦点、可访问内容、断行与末帧签名。

## 订阅正确性

旧实现的指针键映射在反复安装和释放订阅时留下无效条目。原生测试中出现两种崩溃堆栈，一处在发布信号时通知观察者，另一处在注册依赖时扩展映射。独立复现只需 Nax 标准类型。NaxUI 直接保存第一个观察者引用，共享来源的额外订阅使用可直接摘除的链表。回归用例覆盖重复读、第一次读取后的写入、嵌套求值、跨协程读取和重复释放共享订阅。编译器或运行时的具体根因尚待定位。[两次崩溃堆栈](old-observer-crashes.txt) · [最小复现和诊断](../../issues/nax-weekly-2026-50-observer-map-churn.md) · [回归测试](../../../../tests/tests.n)

最终版本在 Mac mini 上通过 18 套共 252 项单测。双窗口原生探针验证读取窗口和无关窗口的更新次数、普通及响应式点击、受控输入焦点、键控列表移动和卸载订阅，三次切换颜色得到 A/B/A 帧缓冲签名。此次实机范围为 macOS arm64。[单测日志](release-unit.log) · [原生窗口探针](refresh.log) · [三方测量使用的实现补丁](three/implementation.diff)

## 复跑

在解锁的 macmini 上从含本次改动的仓库根目录执行。复制当前源文件可以保留局部刷新工作树中尚未提交的实现。补丁将对照树的信号收集还原成测量时的线性扫描。测试过程中用 caffeinate 保持会话唤醒。

```sh
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy" no_proxy=localhost,127.0.0.1,::1
export PATH="/opt/homebrew/bin:/usr/local/go/bin:$PATH"
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"
work=$(mktemp -d)
rsync -a --exclude .git --exclude .toolchain --exclude build-macos --exclude results ./ "$work/control/"
patch -d "$work/control" -p1 < benchmarks/ui/results/macmini-2026-12-10-signal-capture/linear-scan.diff
caffeinate -di python3 benchmarks/ui/experiments/signal-capture/compare.py "$work/control" "$PWD" "$work/paired"
caffeinate -di python3 benchmarks/ui/experiments/frame-stages.py "$work/stages"
python3 benchmarks/ui/experiments/signal-capture/summarize.py "$work/paired"
scripts/test-nax-macos.sh
caffeinate -di benchmarks/ui/experiments/run.sh refresh-granularity
NAXUI_BENCH_WORKDIR="$HOME/Code/naxui-ui-benchmark" benchmarks/ui/run-recorded.sh "$work/three"
```

第一阶段仅增加求值序号，保留每次读取的协程映射查找。该阶段在 64,000 项窗口测得 8,514.03 → 40.37 ms/帧。最终源码应用 uncached-capture.diff 即可重建这一阶段。[第一阶段原始数据](final/samples.json) · [阶段差异](uncached-capture.diff) · [扫描对照差异](linear-scan.diff)
