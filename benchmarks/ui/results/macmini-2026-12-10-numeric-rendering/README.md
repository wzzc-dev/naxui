# Mac mini 数字字形对照

仪表盘每帧更新 600 个两位小数。实验版缓存数字字形、字距和图集条目，测量的 120 帧共走了 72,000 次数字绘制路径，命中 424,037 次已缓存的图集条目，测量区间内无需为这些命中查询图集或初始化数字对的字距。`0.00` 到 `999.99` 的 100,000 个值和抽样的粗体、斜体均通过 CoreText 对照。[正确性日志](numeric-parity.log) · [逐轮计数](samples.json)

M4 Mac mini、Nax `weekly.2026.50`。四轮交错 A/B 各预热 20 帧并计时 120 个完成的 Metal 帧，八次末帧签名均为 `e0e5826a105cdd34`。整帧 CPU 中位数 **7.903 → 7.933 ms/帧**，p99 帧间隔 **20.869 → 23.663 ms**。此次替换没有带来整帧 CPU 收益，实验实现和计数器保存在可复跑的补丁中。[汇总](summary.json) · [原生实现](native-numeric.diff) · [对照工具](numeric-probes.diff)

## 复跑

在 Mac mini 上按[环境配置](../../README.md#run-on-macos-arm64)导出代理与工具链。从含本记录的性能工作树运行以下命令。

```sh
report="$PWD/benchmarks/ui/results/macmini-2026-12-10-numeric-rendering"
work=$(mktemp -d)
rsync -a --exclude .git --exclude /.toolchain/ --exclude '/build*/' \
    --exclude /node_modules/ --exclude /benchmarks/ui/results/ ./ "$work/control/"
cp -R "$work/control" "$work/candidate"
(
    cd "$work/candidate"
    git apply "$report/native-numeric.diff" "$report/numeric-probes.diff"
    benchmarks/ui/experiments/run.sh numeric-text-parity
)
caffeinate -di python3 "$work/candidate/benchmarks/ui/experiments/x-mode/compare.py" \
    "$work/control" "$work/candidate" "$work/grid-ab" --scene grid
```
