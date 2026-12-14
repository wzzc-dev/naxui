# 列表行复用与仪表盘更新

列表沿用可见行的相对坐标和绘制指令。滚动时更新行的位置，几何、命中和无障碍查询按需恢复窗口坐标。仪表盘试验按帧批量生成 600 个两位小数和背景色，原地更新已有固定尺寸节点。

## 整帧结果

M4 Mac mini，2× 缩放，60 Hz，Nax `weekly.2026.50`。每个对照按 AB、BA、AB、BA 运行。每次预热 20 帧，记录 120 个完成的 Metal 帧。下表取四轮中位数。历史提交 `0514f3d` 用 `weekly.2026.49`。MyGo、GPUI 和当天 `main` 的数值沿用单独的同机对照，另两框架的计时边界是各自的渲染回调。[机器和编译器](records/system.txt) · [历史与三方对照](../macmini-2026-12-10-main/README.md#同机基线)

| 场景和改动 | CPU ms/帧，改前 → 改后 | p99 帧间隔 ms，改前 → 改后 | 峰值内存 MiB，改前 → 改后 |
| --- | ---: | ---: | ---: |
| 列表相对坐标和绘制指令复用 | 3.547 → 3.131 | 19.200 → 19.563 | 129.02 → 128.24 |
| 仪表盘批量更新，同二进制 | 7.811 → 7.919 | 21.712 → 21.724 | 137.43 → 128.88 |
| 仪表盘 Metal 字形实例化，单独试验 | 7.896 → 7.826 | 22.066 → 22.030 | 137.75 → 136.37 |
| 仪表盘 Metal 矩形绘制，批量更新同时启用 | 7.792 → 7.774 | 20.832 → 20.285 | 128.88 → 114.49 |

列表四对样本的 CPU 均下降，四轮中位数减少 11.7%。相比历史 34.712 ms/帧为 **11.08 倍**，距 100 倍要求的 0.347 ms/帧还差约 9 倍。批量仪表盘 CPU 未下降，峰值物理内存少了 8.55 MiB。用仪表盘对照组的 7.811 ms/帧计算，当前是历史 91.340 ms/帧的 **11.69 倍**，100 倍要求 0.913 ms/帧。批量更新由 `NAXUI_BENCH_BATCH_GRID=1` 显式启用。列表末帧签名均为 `bab78c63235b06dc`，仪表盘均为 `e0e5826a105cdd34`。[列表四轮](records/list-final-ab/samples.json) · [仪表盘同二进制四轮](records/grid-batch-ab/samples.json)

列表回放初版的四轮 CPU 中位数为 3.529 → 3.244 ms/帧。上表使用加入行内容与尺寸检查后的复测数据。[初版记录](records/list-replay-checked/samples.json)

字形实例化把每个字形上传量由 192 字节压到 48 字节，整帧 CPU 中位数差约 0.9%，四个配对的方向并不一致。保留现行字形实现，此试验的补丁和样本另存。[样本](records/instance-grid-checked/samples.json) · [补丁](metal-instances.diff)

Metal 矩形试验让同裁剪区的不透明直角矩形直接进入 Metal。离屏探针中，三个 600 格画面和 Core Graphics 逐像素一致。实窗 A/B 的 CPU 中位数相差 0.018 ms/帧，候选首帧确认绘制 601 个背景矩形。试验保存在补丁中供复跑。[四轮结果](records/grid-metal-rects-verified/samples.json) · [像素对照](records/metal-rects-verified.log) · [补丁](metal-background.diff)

## 实际减少的工作

单独的计数进程逐帧核对仪表盘的 120 个签名，每帧与同二进制对照相同。签名包含 CPU 背景像素和提交给 Metal 的文字及坐标。性能表的数据来自独立计时进程。

| 120 帧里的工作 | 列表 | 仪表盘对照 | 仪表盘批量 |
| --- | ---: | ---: | ---: |
| 根视图求值 / 窗口布局 | 120 / 120 | 120 / 120 | 0 / 0 |
| 行工厂 / 行布局复用 / 行绘制回放 | 24 / 2,352 / 2,376 | — | — |
| 更新回调 / 更新的文本格子 | 0 / 0 | 0 / 72,000 | 120 / 72,000 |
| 文本行查找 / CoreText 整形 | 7,320 / 388 | 144,000 / 72,000 | 144,000 / 72,000 |
| 全窗口背景上传次数 / 字节 | 0 / 0 | 58 / 445,440,000 | 58 / 445,440,000 |

列表还会每帧更新可见范围、行位置和滚动条。仪表盘单轮分段显示，清屏前 CPU 由 3.617 降到 0.880 ms/帧，批量回调占其中 0.116 ms。绘制和呈现合计由 4.209 升到 6.636 ms/帧。分段计时包含 GC 和系统线程，其结果可以定位耗时落在哪个区间，具体调用的开销还需要进一步验证。[计数和逐帧签名](records/work-counts-final/counts.json) · [常规分段](records/stages-grid-control/samples.json) · [批量分段](records/stages-grid-batch/samples.json)

列表控件 28 项、无障碍标签 2 项和原生无障碍探针通过。控件测试覆盖跨行滚动、宽度与字体度量变化、行内容修改，以及留存布局的命中和无障碍几何。原生探针覆盖标签、滚动后的绝对坐标和激活点、焦点选区及双窗口隔离。[控件](records/widgets-final.log) · [无障碍标签](records/accessibility-final.log) · [原生无障碍](records/a11y-native-final.log)

将批量仪表盘改为显式启用后，用交付版二进制复核列表、仪表盘默认路径和批量路径。三次均完成 120 帧，签名与 A/B 记录一致。当前框架的三个 `.x` 模块合计 113 行，占 `.n` 与 `.x` 源码行数的 0.38%。仪表盘批量格式化位于基准代码中。[交付版签名](records/delivery-check.log) · [源码统计](records/source-share.json)

## 现有呈现路径的 CPU 预算

在同一台 M4 Mac mini 上创建 800 × 600 点、2× 缩放的窗口，预先画好静态背景。探针以 60 Hz 调用现有后端的呈现函数，重复使用同一张纹理。三次独立运行各预热 20 帧，并计到 120 个 Metal 命令缓冲完成。进程 CPU 中位数为 **0.972 ms/帧**，范围为 **0.932–1.001 ms/帧**，平均帧间隔约 16.67 ms。CPU 计时包含事件处理、帧节拍和 Metal 呈现。列表滚动和 600 格更新沿用各自的整帧基准。[三次原始记录](records/present-reuse/) · [探针源码](../../experiments/present-reuse-check.m)

三次静态呈现的 CPU 都超过列表 **0.347 ms/帧** 和仪表盘 **0.913 ms/帧** 的整帧预算。列表的预算需要容纳视口变化、进入可见范围的行和呈现。仪表盘的预算需要容纳 600 个值的生成、更新的图元和呈现。压缩共用的呈现路径后，可分别验证持久的 GPU 绘制缓冲是否能在只改滚动偏移或数值数据时达到这两个预算。实际验收仍使用同样的输入、逐帧输出校验和完成帧边界。

## Metal 呈现 POC

在同一二进制里比较现有路径、复用渲染描述符的同步提交和异步提交。后两种共用静态纹理和编码代码，将窗口尺寸和缩放设置放在第一次呈现。异步版最多同时提交两帧，结束计时前等待所有完成回调。六次运行按正序和倒序各执行一遍，每次预热 20 帧并测量 120 个完成帧。六次的离屏 Metal 输出均与同一份 Core Graphics 位图逐像素一致。[实验源码](../../experiments/present-poc-check.m) · [原始日志](records/present-poc/run.log)

| 呈现方式 | 进程 CPU ms/帧 | p99 完成帧间隔 ms |
| --- | ---: | ---: |
| 现有后端 | 0.930 | 17.279 |
| 复用资源并同步提交 | 0.815 | 19.268 |
| 复用资源并异步提交 | 0.904 | 17.185 |

表中取两轮中位数。同步 POC 省了约 12% 的 CPU，仍超过列表的整帧预算，给仪表盘约留 0.10 ms/帧用于其余工作。异步 POC 的 CPU 高于同样复用资源的同步版。两种方式均高于静态呈现的 0.20 ms/帧 验证目标，代码保留在实验目录。数据对应静态纹理呈现。[逐次计时](records/present-poc/results.json)

## GPU 生成仪表盘数字和背景

600 格仪表盘的 GPU 探针搭配 AppKit 事件循环，实窗进程 CPU 为 **0.896 ms/帧**。用 `0514f3d` 的 91.340 ms/帧 换算约为 **102 倍**，在 0.913 ms/帧 的目标内。这组结果覆盖原生绘制、呈现和一项键盘输入校验。生产路径还需要接入应用状态、布局变动、命中和无障碍。[AppKit 原始日志](records/grid-gpu-appkit/run.log) · [历史整帧基线](../macmini-2026-12-10-main/README.md#同机基线)

同一个原生探针比较现有 Core Graphics 背景与 CoreText 字形路径，以及一次 Metal 实例绘制。GPU 版预先创建数字、小数点的字形图集和字距表。每帧由 GPU 选背景色、拆数字并定位字形。公式版只传帧号，缓冲区版由 CPU 生成 600 个整数，写进预分配的 2,400 字节共享 `MTLBuffer`。每次提交完成后才复用同一缓冲区。两条 GPU 路径均以 800 × 600 点、2× 缩放绘制。[探针](../../experiments/grid-gpu-poc-check.m) · [Metal shader](../../experiments/grid-gpu-poc.metal)

公式版逐像素核对了 140 帧。共享缓冲区版核对了同样的 140 帧和另外 4 帧独立输入，额外覆盖数字位数变化与颜色分档边界。参考帧的末帧签名 `e0e5826a105cdd34` 与 NaxUI 仪表盘基准相同。像素对照独立运行，计时过程没有纹理读回。[像素校验日志](records/grid-gpu-appkit/verify.log)

在解锁的 M4 Mac mini 上，各路径按正序和倒序各跑一遍，每次预热 20 帧、计量 120 个完成的 Metal 帧。CPU 是进程所有线程的 CPU 时间。GPU 是 Metal 命令缓冲区的 `GPUEndTime - GPUStartTime`，不包含 WindowServer 的合成或屏幕扫描。帧间隔按完成时刻统计，目标节拍为 60 Hz。[逐次计时](records/grid-gpu-buffered/results.json) · [机器与编译器](records/grid-gpu-buffered/system.txt)

| 路径 | 进程 CPU ms/帧 | GPU 执行 ms/帧 | p99 完成帧间隔 ms |
| --- | ---: | ---: | ---: |
| 同二进制，现有原生绘制和呈现 | 8.366 | — | 26.982 |
| GPU 从帧号算数值，实窗 | 1.008 | 0.218 | 23.628 |
| CPU 传入 600 个值，实窗 | 0.981 | 0.232 | 23.224 |
| CPU 传值，实窗，跳过事件轮询 | 0.861 | 0.226 | 23.733 |
| CPU 传值，离屏，保留事件轮询 | 0.465 | 0.208 | 24.288 |

共享缓冲区实窗版的 CPU 开销约为同二进制参考版的 1/8.5，离 100 倍要求的 0.913 ms/帧 差 0.068 ms/帧。较早的公式版核对 140 帧，参考和 GPU 版 CPU 为 7.971 和 0.927 ms/帧，提供了另一组同机样本。[公式版首次记录](records/grid-gpu-initial/run.log)

GPU 执行不到 0.24 ms/帧。保留更新和绘制，改为离屏后 CPU 从 0.981 降到 0.465 ms/帧。这一差额反映本次探针中实窗和离屏路径的差异，包含 drawable 交换和呈现。两种方式均以约 16.67 ms 为一帧，因此未测 GPU 的饱和吞吐。跳过轮询的 0.861 ms/帧 低于仪表盘预算，但这条路径不处理应用输入。列表的整帧预算是 0.347 ms/帧，先前单测同步静态纹理呈现为 0.815 ms/帧，本探针未验证列表滚动。

### AppKit 事件循环

进一步用 `NSApplication.run` 处理事件，以 60 Hz 定时器提交同一共享缓冲区和 shader。每帧只读取已经在 NaxUI 输入队列里的事件。预热期向 AppKit 投递 `Shift+Enter`，确认键盘事件进入 NaxUI 队列。两次均通过并完成 120 个计时帧，CPU 分别为 0.906 和 0.886 ms/帧。合成鼠标点击测试未观测到队列事件，指针路径仍待验证。[键盘与计时日志](records/grid-gpu-appkit/run.log) · [鼠标尝试](records/grid-appkit-mouse/run.log)

| 实窗事件循环，配对对照 | 进程 CPU ms/帧 | GPU 执行 ms/帧 | p99 完成帧间隔 ms |
| --- | ---: | ---: | ---: |
| 每帧调用 NaxUI 事件轮询 | 0.998 | 0.229 | 23.476 |
| AppKit 分发事件，定时提交 | 0.896 | 0.218 | 19.379 |

两轮配对的 CPU 中位数下降 10.2%，GPU 执行时间接近。与历史整帧 CPU 预算相比，探针只剩约 0.018 ms/帧 余量。当前数字缓冲区的实窗耗时与 GPU 自算数值的耗时接近。X 模式适合接入真实应用时批量写缓冲区，是否值得用汇编或自定义指令取决于接入后数据准备的实测开销。[逐次计时](records/grid-gpu-appkit/results.json)

## 复跑

在 Mac mini 上按[工具链与代理配置](../../README.md#run-on-macos-arm64)准备环境。当前工作树在 `d64ffef` 之上含前序性能改动。用[本轮源码补丁](frame-reuse.diff)反向恢复对照，基准脚本仍从当前工作树启动。

```sh
report="$PWD/benchmarks/ui/results/macmini-2026-12-10-frame-reuse"
probe="$PWD/benchmarks/ui/experiments"
work=$(mktemp -d)
rsync -a --exclude .git --exclude '/.toolchain/' --exclude '/build*/' \
    --exclude '/node_modules/' --exclude '/benchmarks/ui/results/' ./ "$work/control/"
(cd "$work/control" && git apply -R "$report/frame-reuse.diff")
caffeinate -di python3 "$probe/x-mode/compare.py" "$work/control" "$PWD" \
    "$work/list" --scene list
caffeinate -di python3 "$probe/x-mode/compare.py" "$PWD" "$PWD" \
    "$work/grid" --scene grid --grid-batch
caffeinate -di python3 "$probe/frame-work-counts.py" "$PWD" "$work/counts" \
    "$PWD/benchmarks/ui/results/macmini-2026-12-10-main/records/main-vs-perf/samples.json" --grid-control
```

单测现有静态纹理的呈现开销时，在 Mac mini 的解锁桌面运行 `caffeinate -di benchmarks/ui/experiments/run.sh present-reuse`。输出包含完成帧数、进程 CPU 与挂钟耗时。

对照三种静态纹理呈现方式时，在同一环境运行 `caffeinate -di benchmarks/ui/experiments/run.sh present-poc`。该命令构建一次二进制并执行六次计时。

在同一环境运行 `caffeinate -di benchmarks/ui/experiments/run.sh grid-gpu-poc`。命令构建一次原生探针，执行像素对照和十次计时。命令后可加 `verify`、`reference`、`gpu`、`buffered`、`buffered-no-poll` 或 `buffered-offscreen`，只运行指定变体。`display-link` 是单独的诊断入口，Mac mini 复测只收到 2 个回调，未纳入计时对照。[失败日志](records/grid-display-link/run.log)

用以下命令独立复跑 AppKit 事件循环的两轮配对计时。

```sh
caffeinate -di benchmarks/ui/experiments/run.sh grid-gpu-poc \
    buffered-appkit buffered buffered buffered-appkit
```

复跑 Metal 矩形试验时，用当前工作树创建一个副本，应用 `metal-background.diff`，先运行副本的 `benchmarks/ui/experiments/run.sh background`，再用 `NAXUI_BENCH_BATCH_GRID=1` 和 `compare.py --scene grid` 对照副本与当前工作树。
