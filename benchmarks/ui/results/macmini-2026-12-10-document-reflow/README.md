# 长文重排 POC

2026 年 12 月 10 日在 Apple M4 Mac mini 上，独立原型把长文重排的进程 CPU 降至 **1.156 ms/帧**。普通 NaxUI 路径为 **7.986 ms/帧**，MyGo 同机长文为 **2.896 ms/帧**。原型用掉 MyGo 的 39.9% CPU，分别以 1.175 和 1.136 ms/帧通过两轮对照。[最终逐轮数据](records/precise/samples.json) · [MyGo 三轮数据](records/mygo-document.json)

使用 macOS 26.5.2 和 Nax `weekly.2026.50`。窗口为 800 × 600 点、2× 缩放，栏宽取 450–750 点的原基准轨迹。每轮完整重排 40 段共 19,816 字节的正文，预热 20 帧后记录 120 帧。NaxUI 与原型记录 Metal 完成，MyGo 记录渲染回调。计时和像素读回独立运行。[运行环境](records/precise/system.txt) · [显示状态](records/precise/display-before.txt)

| 路径 | CPU ms/帧 | P99 间隔 ms | 峰值物理内存 MiB |
| --- | ---: | ---: | ---: |
| 普通 NaxUI | 7.986 | 18.147 | 142.75 |
| 原 Nax 视图，复用段落度量 | 7.802 | 17.955 | 143.40 |
| 原 Nax 视图，裁剪视口外的行 | 7.532 | 21.685 | 137.40 |
| 原 Nax 视图，度量复用与裁剪 | 6.186 | 18.904 | 134.84 |
| 独立原型，按可见行调用原生文字绘制 | 3.490 | 21.382 | 121.45 |
| 独立原型，复用字形与断行区间 | 1.571 | 21.183 | 99.43 |
| 独立原型，复用字形、断行区间与已验证的行宽 | **1.156** | 21.186 | 101.78 |
| MyGo | 2.896 | 17.738 | 124.70 |

普通 NaxUI 和最后两种原型取同批正序、倒序对照。其余 NaxUI 变体取前一批对照。最终原型按 59.99 次更新/秒运行。屏幕显示延迟和 WindowServer 开销尚未采集。[最终汇总](records/precise/summary.json) · [前序变体汇总](records/approaches/summary.json)

## 可复用的工作

1. **段落整形。** 准备阶段由 CoreText 生成字形和位置。调整栏宽时，从段落内累积位置算行宽，加上末字形单独整形时的前进宽度。普通快速路径在接近整数断点时复核原度量，独立原型将复核收窄到浮点误差附近。后者在这组字体和正文上通过了逐宽度校验，140 次更新里的 CoreText 边界复核从 386 次降到 1 次。
2. **断行结果。** 对每个行起点记录已验证的合法宽度区间。新宽度落在区间内就复用行尾。越过断点时查找新行尾，并保留后续仍适用的区间。两轮都记录到 11,245 次区间命中。计时仍计算所有 40 段的断行，准备阶段只塑形并填字形图集。
3. **可见行绘制。** 从段落的位置数据生成视口内的字形顶点，直接用现有 Metal 字形图集与管线绘制。最终两轮的段落准备耗时分别为 10.644 和 12.336 ms CPU，图集准备分别为 0.592 和 0.651 ms CPU，均在逐帧计时前完成。

[快速断行实现](../../experiments/document-reflow-poc.m) · [独立的原生绘制探针](../../experiments/document-reflow-direct.inc) · [最终逐轮日志](records/precise/)

## 一致性与适用范围

从 450 到 750 点逐点增加、再逐点减小栏宽，对 40 段共做 **24,080 次**逐行断点比较。原型与原路径的断点完全相同。独立的真实窗口测试记录了 **140 帧**离屏 BGRA 哈希，最终原型和原 NaxUI 路径逐帧一致。[断行校验](records/precise/width-parity.log) · [原型帧哈希](records/precise/pixels-retained-precise.log) · [原路径帧哈希](records/precise/pixels-standard.log)

原型覆盖 13 点系统字体、简单单字节正文与固定视口。**1.156 ms/帧**来自独立绘制路径，经原生窗口和 Metal 提交，未经过通用 Nax 视图树的布局、交互与无障碍发布。原 Nax 视图里已经验证的局部改动是 **6.186 ms/帧**。生产接入仍需校验任意文本、滚动、选区和无障碍行为。

## 复跑

在 Mac mini 的解锁桌面按[环境配置](../../README.md#run-on-macos-arm64)导出代理与 Nax 工具链，运行下列命令。第一条只比较普通 NaxUI 和最后两种长文原型。省略 `--variant` 可以验证所有长文变体。

```sh
work="$(mktemp -d)"
caffeinate -di python3 benchmarks/ui/experiments/document-reflow.py "$work/naxui" \
    --variant retained-intervals --variant retained-precise
benchmarks/ui/run-recorded.sh "$work/mygo" -only mygo -scene document
```
