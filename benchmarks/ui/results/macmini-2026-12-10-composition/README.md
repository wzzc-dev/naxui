# 列表滚动合成与仪表盘交互 POC

共享 surface 的 10 万行列表连续滚动用 **0.316 ms CPU/更新**，两次均进入 0.347 ms 的预算。跳到未缓存位置用 **0.594 ms CPU/更新**。带点击和无障碍查询的仪表盘中位数是 **0.898 ms CPU/帧**，两次中有一次超出 0.913 ms 的预算。[列表数据](records/final-list/results.json) · [仪表盘数据](records/measured/results.json)

本轮在同一台 M4 Mac mini 上测试。两个窗口都是 800 × 600 点、2× 缩放，目标节拍 60 Hz。每种计时变体预热 20 次，测量接下来的 120 次，按正序和倒序各跑一遍。以 `0514f3d` 的整帧进程 CPU 为参照，列表和仪表盘的百分之一预算分别为 0.347 和 0.913 ms。[系统与工具链](records/measured/system.txt) · [历史基线](../macmini-2026-12-10-main/README.md#同机基线)

## 10 万行列表

列表保留原基准的 40 点行高、每次向下滚动 8 点、三个文本字段和滚动条。每个分块覆盖 8 行。缓存缺失时用当前 Metal 字形路径绘制到 `IOSurface`，并直接把完成的 surface 交给 Core Animation。最多缓存四块，连续滚动只移动裁剪视口，跨越分块边界时生成新块。此探针用 C 复现基准行的内容和坐标。独立构建原 Nax 基准，核对了原生绘制输入和末帧签名 `bab78c63235b06dc`。[列表源码](../../experiments/list-scroll-poc-check.m) · [原 Nax 基准绘制记录](records/reference/reference.log)

在离屏 layer 上对照原生 Metal 绘制，覆盖 140 个连续滚动位置和 9 个边界或大跨度跳转。图像块和共享 surface 两种后端均在 1600 × 1200 逐像素一致。实窗单测在 6 个滚动位置查询 Core Animation 的 presentation layer，核对已提交视口的偏移，再把该层树栅格化并对照原生参考。物理显示帧数和 WindowServer 的 CPU、GPU 开销需要单独采集。[滚动校验](records/final-list/run.log)

注入滚轮后，偏移从 8,100 变为 8,140 点。点击命中第 203 行。滚动前后的无障碍查询复用了同一个行元素，更新后的屏幕矩形覆盖点击位置。列表的无障碍子元素按查询生成当前可见行，应用无需每帧发布无障碍树。使用原有 `nu_ax_record` 的早期校验曾发现，在该用例中 AppKit 读回的元素屏幕坐标与直接转换相差一个窗口高度。POC 行元素用当前偏移计算屏幕矩形，并裁剪到可见区。[通过的输入与无障碍校验](records/final-list/run.log) · [早期坐标记录](records/first-pass/list.log)

### 计时

NaxUI 参考变体计到每个 Metal 命令缓冲完成。Core Animation 变体计到应用提交视口更新，逐帧显示由合成器调度。因此历史倍数用于衡量进程 CPU 预算，端到端验收还需要记录屏幕帧交付。跳转测试另外包含在接近列表首尾和中间的四个缓存外位置重新生成内容。[当前实现的计时](records/final-list/run.log) · [首轮读回路径](records/first-pass/results.json)

| 列表实窗路径 | 进程 CPU ms/更新 | p99 更新间隔 ms | 计时区内新分块 |
| --- | ---: | ---: | ---: |
| 原生参考，连续滚动 | 1.378 | 23.683 | — |
| 共享 surface，连续滚动 | 0.316 | 21.873 | 3 |
| 预热分块，连续滚动 | 0.255 | 21.655 | 0 |
| 原生参考，带跳转 | 1.391 | 23.601 | — |
| 共享 surface，带跳转 | 0.594 | 28.171 | 13 |

连续滚动的两次 CPU 为 0.335 和 0.296 ms/更新，较同二进制原生参考约快 4.4 倍。用历史 34.712 ms/帧换算约为 110 倍，距 100 倍预算约有 0.031 ms/更新余量。跳转路径的 13 次分块生成在 120 次更新里合计用掉约 29.6 ms CPU，平均每次更新约 0.246 ms。缓存缺失后的分块生成及页面提交仍决定跳转表现。[逐轮数据](records/final-list/results.json)

预热 6 个分块后，还单测了将已知连续轨迹一次交给 Core Animation 的情形。在 2 秒内按 120 个名义刷新槽计算，应用 CPU 为 0.010 ms/槽，初始准备另用约 23.9 ms CPU。实窗 presentation layer 在三个采样位置分别读到 168、656 和 1,112 点的滚动偏移。这组数据适用于轨迹已知且缓存就绪的动画。[逐次动画数据](records/final-list/results.json)

## 600 格仪表盘

使用同一个 Metal shader 和 600 个整数值的共享缓冲区。预先建立 600 个 AppKit 无障碍单元格，由查询者读取对应编号当前的值。AppKit 处理按键。每次运行通过窗口的原生视图输入路径注入五次点击，其中四次在计时区间。点击经 NaxUI 输入队列定位单元格，即时改值、更新焦点并发出 AppKit 通知。同时执行 20 次查询，核对焦点元素身份、值和窗口上的屏幕坐标。144 帧共享缓冲区输出继续通过逐像素对照。[交互源码](../../experiments/grid-gpu-poc-check.m) · [像素和交互日志](records/measured/grid.log)

| 仪表盘实窗路径 | 进程 CPU ms/帧 | GPU 执行 ms/帧 | p99 完成帧间隔 ms |
| --- | ---: | ---: | ---: |
| 仅 AppKit 键盘校验 | 0.912 | 0.211 | 21.221 |
| 点击改值、更新无障碍焦点并查询值和坐标 | 0.898 | 0.210 | 20.203 |

交互版的两次 CPU 为 0.876 和 0.920 ms/帧，中位数在 0.913 ms/帧 预算内，一次超出。两组范围重叠。此处计量的是固定布局的原生探针，应用信号、完整 VoiceOver 会话和生产视图树还需要端到端验证。[逐轮数据](records/measured/results.json)

## 复跑

在 Mac mini 的解锁桌面运行，由 SSH 会话加载代理和工具链设置。两个 POC 都由脚本构建原生二进制。每种变体也可单独传给脚本。

```sh
probe=benchmarks/ui/experiments/run.sh
caffeinate -di "$probe" list-scroll-poc
caffeinate -di "$probe" list-scroll-poc tiles-warm animation animation tiles-warm
caffeinate -di "$probe" grid-gpu-poc \
    verify buffered-appkit buffered-interactive buffered-interactive buffered-appkit
```

独立核对原始 Nax 列表的绘制输入。

```sh
work="$(mktemp -d)"
benchmarks/ui/build-naxui-macos.sh "$work/list-reference" \
    "$PWD/benchmarks/ui/experiments/list-scroll-reference.m"
BENCH_WARMUP=20 BENCH_FRAMES=120 caffeinate -di "$work/list-reference" list
```
