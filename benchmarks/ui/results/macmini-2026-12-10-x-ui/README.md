# X 模式在 NaxUI 布局、绘制和文本路径上的测量

Apple M4 Mac mini，Nax weekly.2026.50。对照为包含局部刷新和属性绑定的工作树。本次把行、列和折行布局的临时整数向量合并为一个由 X 模式分配的工作缓冲，在本次容器布局返回时释放。折行按连续区间遍历，省去每行重扫全部子项的开销。文本计数与回退测宽对纯 ASCII 使用一次字节扫描，遇到非 ASCII 交回原来的 Unicode 路径。绘制静态节点时直接读取颜色、透明度和偏移，只在需要动画、主题色和边框时计算相关值。

## 优化前后

在同一台已解锁机器上构建两个二进制，按 AB、BA、AB、BA 的顺序对每个场景测四轮。每次预热 20 帧，测 120 帧。CPU 是 Metal 完成帧边界之间的全进程 CPU 时间。P99 是完成帧间隔，峰值取进程生命周期物理占用。表中列出四轮中位数。每个场景的新旧末帧签名均相同。[逐轮数据](paired/samples.json) · [完整汇总](paired/summary.json)

| 场景 | CPU ms/帧，旧 → 新 | CPU 降幅 | P99 ms，旧 → 新 | 峰值 MiB，旧 → 新 |
| --- | ---: | ---: | ---: | ---: |
| 虚拟列表 | 5.316 → 4.757 | 10.5% | 29.52 → 29.09 | 141.70 → 143.56 |
| 600 格仪表盘 | 9.362 → 8.638 | 7.7% | 36.43 → 35.52 | 238.91 → 239.01 |
| 长文 | 8.177 → 7.921 | 3.1% | 21.38 → 19.55 | 150.67 → 149.84 |

绝对时间受同机后台任务影响。百分比使用交替对照的中位数计算。以上数据衡量所有改动的合并效果，没有单独计量 GC 次数或暂停时间。

## 与 MyGo、GPUI 对照

沿用 MyGo 的四个场景，每种框架每场景测三轮，共 36 组。下表取中位数。三框架跑分使用外部进程采样，和前表的进程内计时口径不同。NaxUI 以 Metal 完成帧计帧间隔，另两者使用渲染回调。[原始报告](three-frameworks/results.json) · [逐轮样本](three-frameworks/samples.json) · [运行环境](three-frameworks/system.txt)

| 指标 | NaxUI | MyGo | GPUI |
| --- | ---: | ---: | ---: |
| 计数器启动，ms | 151.69 | 161.60 | 171.64 |
| 计数器空闲 CPU，ms/s | 3.13 | 0.12 | 2.92 |
| 计数器空闲物理内存，MiB | 34.95 | 33.75 | 32.35 |
| 列表 CPU，ms/帧 | 4.878 | 1.800 | 2.335 |
| 仪表盘 CPU，ms/帧 | 8.372 | 5.523 | 13.936 |
| 长文 CPU，ms/帧 | 8.026 | 2.668 | 3.331 |
| 列表 P99 帧间隔，ms | 29.63 | 17.05 | 18.62 |
| 仪表盘 P99 帧间隔，ms | 36.43 | 17.86 | 25.42 |
| 长文 P99 帧间隔，ms | 20.83 | 17.72 | 21.14 |
| 列表峰值物理内存，MiB | 143.88 | 117.33 | 97.49 |
| 仪表盘峰值物理内存，MiB | 240.38 | 128.17 | 116.88 |
| 长文峰值物理内存，MiB | 150.89 | 124.49 | 107.38 |

## 布局与文本专项

512 个子项在 64 点宽度内折成 128 行。每次计时完成 20 次布局，并逐项校验几何，四轮中位数从 28.12 ms 降到 10.73 ms（2.62 倍）。对 2,048 字节纯 ASCII 字符串计数 2,000 次，从 77.87 ms 降到 7.32 ms（10.64 倍）。这两项各自衡量一个工作负载。[样本](focused/samples.json) · [工作负载](../../experiments/x-mode/workloads.n)

Mac mini 上原有 18 套 248 项单测通过。新增折行用例后，布局套件 22 项全部通过。双窗口原生探针验证了局部文本更新、帧缓冲变化、键控列表移动后的焦点和卸载后的订阅释放。[全套日志](unit.log) · [布局回归](wrap-test.log) · [原生刷新探针](refresh-final.log)

## 叶节点绘制

普通叶节点完成自身绘制后可以直接返回。行、列和滚动容器仍按原顺序绘制普通子项、滚动条和浮动子项。以上一阶段的 X 模式实现为对照，列表在四轮中每轮 CPU 都下降，中位数从 5.572 到 5.430 ms/帧（−2.5%）。仪表盘从 8.422 到 8.475（+0.6%），长文从 8.001 到 7.928（−0.9%）。长文的 P99 从 18.79 到 19.49 ms。本组与上一阶段各有独立对照，百分比不能相加。三个场景逐一核对末帧签名，全套 249 项测试通过。[补丁](leaf-paint.diff) · [逐轮样本](leaf-paint/samples.json) · [汇总](leaf-paint/summary.json) · [测试日志](leaf-paint/unit.log)

## 复跑

在 Mac mini 上从含本实验的 NaxUI 工作树根目录执行。两个补丁各自基于同一提交，包含当时未提交的实现。基准脚本和工作负载从当前工作树取得。

```sh
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy" no_proxy=localhost,127.0.0.1,::1
export PATH="/opt/homebrew/bin:/usr/local/go/bin:$PATH"
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"
d=benchmarks/ui/results/macmini-2026-12-10-x-ui
work=$(mktemp -d)
for v in control candidate; do
    git worktree add --detach "$work/$v" d64ffef
    gzip -dc "$d/$v.diff.gz" | git -C "$work/$v" apply -
done
caffeinate -di python3 benchmarks/ui/experiments/x-mode/compare.py "$work/control" "$work/candidate" "$work/paired"
caffeinate -di python3 benchmarks/ui/experiments/x-mode/workloads.py "$work/control" "$work/candidate" "$work/focused"
git worktree add --detach "$work/leaf" d64ffef
gzip -dc "$d/candidate.diff.gz" | git -C "$work/leaf" apply -
git -C "$work/leaf" apply "$PWD/$d/leaf-paint.diff"
caffeinate -di python3 benchmarks/ui/experiments/x-mode/compare.py "$work/candidate" "$work/leaf" "$work/leaf-ab"
# 三框架历史表使用 leaf-paint.diff 之前的实现和本工作树的基准脚本。
rsync -a --exclude results benchmarks/ui/ "$work/candidate/benchmarks/ui/"
(cd "$work/candidate" && ./benchmarks/ui/run-recorded.sh "$work/three-frameworks")
```
