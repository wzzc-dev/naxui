# 长文重排 Profile

2026 年 12 月 11 日在 M4 Mac mini 上采集上一轮优化后的正式 `Text` 路径。相同的 Metal 构建在预热 20 帧后持续渲染 900 帧，平均 **3.805 ms CPU/帧**，P99 完成间隔为 **18.50 ms**。暖机后用 `/usr/bin/sample` 采栈 8 秒，采样间隔参数为 1 ms。另一份诊断构建记录 120 帧的进程 CPU、主线程 CPU 和 Metal 时间戳，平均 **3.659 ms CPU/帧**。环境为 macOS 26.5.2、Nax `weekly.2026.50`、800 × 600 点窗口和 1600 × 1200 像素 drawable。[运行日志](records/document.log) · [环境和二进制校验和](records/system.txt) · [上一轮源码校验和](../macmini-2026-12-11-document-coordinates/records/sources.sha256)

## CPU 开销

| 工作 | ms/帧 | 计时口径 |
| --- | ---: | --- |
| 重新布局 | 0.881 | 进程 CPU |
| 背景栅格化与上传 | 0.508 | 主线程 CPU |
| 绘制树遍历与排队 | 0.255 | 进程 CPU |
| 字形顶点与缓冲区准备 | 0.188 | 主线程 CPU |
| Metal 编码与提交 | 0.112 | 主线程 CPU |
| 无障碍更新 | 0.079 | 进程 CPU |

列出的是独立计时区间。Metal 呈现整个区间共 **1.480 ms 进程 CPU/帧**，其中包含表中的背景、字形缓冲和编码。主线程整帧使用 **2.972 ms CPU**。采样里框架内层调用可能与外层重叠，按调用栈样本定位代码，按 CPU 时钟计量开销。[阶段数据](records/stages/samples.json) · [带计数的原始日志](records/stages/0-document.log)

- 布局每帧向原生后端测量文字 **120 次**，绘制又查 **40 次**。120 帧共有 19,200 次断行查询、3,960 次断点缓存未命中。查询每次都对正文做一遍哈希，共扫描 9,511,680 字节。`nui_wrap_text` 有 203 个主线程样本，其中 184 个位于布局调用内。反汇编将其中的热点对应到逐字节哈希循环和断点二分循环。CoreText 的独立整形在这份调用栈中命中 0 次。[调用栈](records/document.sample.txt.gz) · [样本计数](records/counts.json) · [反汇编](records/wrap.disassembly.txt.gz)
- 120 帧中有 20 帧更新背景纹理，每次上传整张 7.68 MB 位图，总计 **153.6 MB**。这些上传在发生的帧上平均占 **2.10 ms 主线程 CPU**，摊到全部帧为 **0.349 ms/帧**。栈内能看到 `replaceRegion` 进入 AGX 的纹理写入和压缩。[上传计数和时间](records/stages/0-document.log) · [调用栈](records/document.sample.txt.gz)

这两处已在下一轮实现中分别验证：[段落测量与背景局部更新](../macmini-2026-12-11-document-pipeline/README.md)。

## 显示等待与 GPU

| 工作 | 经过时间 ms/帧 | 主线程 CPU ms/帧 |
| --- | ---: | ---: |
| `CAMetalLayer nextDrawable` | 6.421 | 0.061 |
| `waitUntilCompleted` | 1.299 | 0.015 |
| GPU 命令缓冲执行 | 0.401 | — |

GPU 时间取完成后 `GPUEndTime - GPUStartTime`，120 帧都有有效值。`waitUntilCompleted` 的经过时间包含从 CPU 等待到驱动发出完成通知的区间，GPU 时间与其有重叠。采样的 5,466 个主线程栈中，3,130 个处于 `nextDrawable` 调用，3,099 个还在其信号量等待处。此次显示环境是 60 Hz，应用完成约 60 帧每秒。GPU 时间覆盖应用提交的命令缓冲，系统合成器的 GPU 时间属于另一个进程。[采样记录](records/document.sample.txt.gz) · [Metal 时间戳](records/stages/samples.json) · [显示状态](records/display-before.txt)

## 复跑

在 Mac mini 的解锁桌面，从工作树根目录运行。采栈取正常 Metal 基准二进制，细分计时在临时源码副本中插入探针。

```sh
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export no_proxy=localhost,127.0.0.1,::1 NO_PROXY=localhost,127.0.0.1,::1
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"

work=$(mktemp -d)
./benchmarks/ui/build-naxui-macos.sh "$work/naxui"
NAXUI_BENCH_RETAINED_REPORT=1 caffeinate -di python3 benchmarks/ui/experiments/profile-workload.py \
    "$work/naxui" "$work/profile" --scene document
caffeinate -di python3 benchmarks/ui/experiments/frame-stages.py \
    "$work/stages" --scene document --blocks 1 --document-details
xcrun llvm-objdump -d --disassemble-symbols=_nui_wrap_text "$work/naxui" > "$work/wrap.disassembly.txt"
```
