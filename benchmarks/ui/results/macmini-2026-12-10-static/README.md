# Mac mini 行布局与绘制对照

固定高度的虚拟列表保留行内相对坐标，滚动时沿用已有测量结果。四个配对中列表的进程 CPU 都下降，中位数从 **4.283** 降到 **3.681 ms/帧**（14.1%）。p99 帧间隔为 19.015 → 19.032 ms，八次运行的末帧签名均为 `bab78c63235b06dc`。行复用仍会递归检查文字与样式，并为新位置构造盒子树。[样本和日志](list-layout/) · [实测补丁](row-layout-first.diff)

M4 Mac mini 使用 Nax `weekly.2026.50`。各组按 AB、BA、AB、BA 运行，每次预热 20 帧、采集 120 个完成的 Metal 帧。下表取四轮中位数，CPU 单位为 ms/帧，p99 单位为 ms。每组仪表盘的末帧签名皆为 `e0e5826a105cdd34`。

| 仪表盘实验 | CPU 对照 → 候选 | p99 对照 → 候选 | 记录 |
| --- | ---: | ---: | --- |
| 复用固定尺寸流布局 | 7.564 → 7.609 | 21.261 → 24.083 | [样本](grid-fixed-only/samples.json) · [补丁](fixed-flow-first.diff) |
| 批量测量短文本 | 8.238 → 8.179 | 20.377 → 22.383 | [样本](grid-text/samples.json) · [补丁](text-batch.diff) |
| 跳过兄弟排序与延迟分配索引数组合测 | 7.915 → 7.749 | 21.801 → 22.270 | [样本](sibling-paint/combined/samples.json) |
| 跳过普通兄弟节点排序 | 7.883 → 7.993 | 21.200 → 20.805 | [样本](sibling-paint/paint-order/samples.json) · [补丁](paint-source-order.diff) |
| 延迟分配索引数组 | 7.784 → 7.929 | 22.819 → 21.930 | [样本](sibling-paint/empty-sibling-allocation/samples.json) · [补丁](empty-sibling-allocation.diff) |

拆开测量时，另一项绘制改动同时在对照与候选中启用。两项各有三轮 CPU 上升，合测的 2.1% 降幅没有在单项复测中得到支持。固定尺寸流布局、批量测宽和两项绘制试验均留在可复跑的补丁中。数字字形方案也有单独的对照记录。[数字字形和图集复用](../macmini-2026-12-10-numeric-rendering/README.md)

## 整帧预算

相对历史提交 `0514f3d`，列表和仪表盘的 CPU/帧分别降低到原来的约 1/9.43 和 1/11.56。100 倍目标分别要求 0.347 和 0.913 ms/帧，以本报告中的列表候选和数字字形对照组计算，还需分别降低约 10.60 和 8.65 倍。历史数据使用 weekly.2026.49，前序同机的 Metal 呈现阶段单独已占列表约 1.06 ms、仪表盘约 1.56 ms。[历史基线与阶段计时](../macmini-2026-12-10-main/README.md)

列表滚动可以复用行内坐标和绘制数据，让视口偏移独立于行布局，只有进入视口或内容发生变化的行才更新对应数据。仪表盘的 600 个值每帧都变，布局本身固定。可将属性更新送到持久的绘制缓冲，批量处理格式化、更新字形和实例数据，保留未变的背景及布局。两项都需要用同样的内容和完成帧指标重新测量。

## 复跑

在 Mac mini 上按[环境配置](../../README.md#run-on-macos-arm64)导出代理与工具链。以下命令以含行布局改动的性能工作树为起点，在临时副本中应用或撤回对应补丁。原始应用和每帧工作量相同。

```sh
report="$PWD/benchmarks/ui/results/macmini-2026-12-10-static"
compare="$PWD/benchmarks/ui/experiments/x-mode/compare.py"
work=$(mktemp -d)
rsync -a --exclude .git --exclude /.toolchain/ --exclude '/build*/' \
    --exclude /node_modules/ --exclude /benchmarks/ui/results/ ./ "$work/base/"
cp -R "$work/base" "$work/no-row-cache"
(cd "$work/no-row-cache" && git apply -R "$report/row-layout-first.diff")
caffeinate -di python3 "$compare" "$work/no-row-cache" "$work/base" \
    "$work/list-ab" --scene list

cp -R "$work/base" "$work/sorted"
cp -R "$work/base" "$work/allocated"
cp -R "$work/base" "$work/both"
(cd "$work/sorted" && git apply "$report/empty-sibling-allocation.diff")
(cd "$work/allocated" && git apply "$report/paint-source-order.diff")
(cd "$work/both" && git apply "$report/paint-source-order.diff" \
    "$report/empty-sibling-allocation.diff")
caffeinate -di python3 "$compare" "$work/base" "$work/both" "$work/combined" --scene grid
caffeinate -di python3 "$compare" "$work/sorted" "$work/both" "$work/order" --scene grid
caffeinate -di python3 "$compare" "$work/allocated" "$work/both" "$work/allocation" --scene grid
```

固定尺寸流布局对照可复制 `base` 后应用 `fixed-flow-first.diff`，批量测宽可在另一个副本应用 `text-batch.diff`。均以 `base` 为对照，逐项运行 `--scene grid`。

收尾验证在 Mac mini 上执行。布局套件检查折行、滚动裁剪、命中测试和浮层顺序，原生断行对照通过 2,445 项。[布局日志](layout-primitives.log) · [断行日志](wrap-native.log) · [控件与虚拟列表日志](widgets.log)
