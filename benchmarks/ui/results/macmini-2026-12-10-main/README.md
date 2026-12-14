# 虚拟列表与 600 格仪表盘的每帧 CPU 开销

列表滚动时，行内容已经得到复用，重复开销主要在可见行排版和原生无障碍坐标更新。把激活点的计算移到客户端实际查询时，列表 CPU 从 5.24 降到 4.22 ms/帧。仪表盘的主要开销是给每帧的 600 个新数字准备字符串、测量文字和生成字形。两项负载有不同的优化方向。

后续用单场景 A/B 测得行内坐标复用把列表 CPU 从 4.28 降到 3.68 ms/帧。仪表盘的固定布局、兄弟排序和数字字形试验没有得到可重复的整帧 CPU 改善。下文的阶段计时来自更早的工作树。[行布局与绘制](../macmini-2026-12-10-static/README.md) · [数字字形](../macmini-2026-12-10-numeric-rendering/README.md)

## 同机基线

单位为进程 CPU 毫秒/帧。M4 Mac mini，macOS 26.5.2，2× 缩放，60 Hz。列表有 10 万行，每帧滚动 8 点。仪表盘的 600 个数值每帧都变化。两场景均先预热 20 帧，再记录 120 个完成帧。三框架结果取三轮中位数。表内工作树是本次坐标改动**之前**的版本。[主线原始记录](records/main/run.log) · [工作树原始记录](records/perf-three/run.log)

| 场景 | 历史 NaxUI，0514f3d | 当天 main，fc0fb28 | 性能工作树，d64ffef 加改动 | MyGo | GPUI | 历史的百分之一 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 列表 | 34.712 | 8.336 | 5.266 | 2.164 | 3.145 | 0.347 |
| 仪表盘 | 91.340 | 10.558 | 8.144 | 6.318 | 12.142 | 0.913 |

历史基线用 weekly.2026.49，当天主线和工作树都用官方 weekly.2026.50。MyGo、GPUI 两列取与工作树交错运行的同场数据。当天主线对照的 MyGo 为 2.194 / 6.321、GPUI 为 3.140 / 12.118。两组的 MyGo、GPUI 及 NaxUI 工作负载源码相同，NaxUI 计时至 Metal 命令完成，另外两者使用各自的渲染回调。[历史基线](../macmini-2026-12-09/baseline-unlocked.json) · [主线结果和版本](records/main/results.json) · [工作树结果和版本](records/perf-three/results.json)

两个 NaxUI 版本还做过四轮交错 A/B，列表为 8.397 → 5.159，仪表盘为 10.825 → 8.236。主线有工作树尚未集成的变换和方向处理。主线绘制函数在命中表为空时会遍历整棵树生成命中项，即便这帧没有焦点或工具提示。在主线绘制函数的采样中，列表 550 个样本里有 338 个位于这个调用，仪表盘为 458 / 1,312。这组跨版本差额包含多个实现差异。下面的定向对照每次只改变一个因素。[四轮对照](records/main-vs-perf/samples.json) · [主线采样](records/profile-upstream/counts.json) · [主线绘制函数](https://github.com/wzzc-dev/NaxUI/blob/fc0fb283830ce0594663c9891b4cb2c9cfe309e7/native/native.n#L845)

## 列表滚动的开销

- 120 帧只调用了 24 次行工厂，符合每 5 帧跨过一行的步长。同期布局了 120 次虚拟列表，共处理 2,376 行，平均每帧 19.8 行，包含预加载行。分段计时的重新布局为 1.01 ms/帧。滚动还发起了 19 次无障碍发布，传了 1,913 条节点记录。其中 9 次因为前后节点总数不同，回到了整树构建路径。这里的整树覆盖已挂载节点，应用没有遍历全部 10 万行。[工作量原始日志](records/work-counts/list.txt) · [分段 CPU](../macmini-2026-12-10-accessibility/delta-stages/samples.json)
- 坐标改动前，无障碍更新占 1.48 ms/帧。列表主线程的 524 个 `nu_ax_commit` 样本中，多处进入了 AppKit 的 `NSAccessibilityGetRectValueForAttribute`。AppKit 会沿可访问元素的父级解析坐标。原实现为了比较和写回矩形、计算激活点，在发布时为各元素多次读回这些属性。现在发布直接写入已知矩形，由客户端读取激活点时计算当前屏幕矩形的中心。[原始调用栈](records/profile-candidate/list.sample.txt.gz) · [单项代码差异](records/list-check/geometry.diff)
- 同一工作树、官方工具链，以 AB / BA / AB / BA 顺序运行列表。四对样本的 CPU 均下降。改前与改后使用同一原生探针，逐步比较嵌套元素滚动、插入和删除兄弟节点后的父坐标、屏幕坐标与激活点，同时检查焦点、文本选区、元素身份及双窗口隔离。四个步骤的坐标逐字相同，八次计时的末帧签名均为 `bab78c63235b06dc`。[逐轮 CPU 和帧签名](records/list-geometry/samples.json) · [改前几何](records/list-check/candidate.txt) · [改后几何](records/list-check/geometry.txt)

| 列表指标，四轮中位数 | 改前 | 改后 |
| --- | ---: | ---: |
| CPU ms/帧 | 5.237 | 4.221 |
| p99 帧间隔 ms | 27.214 | 19.513 |
| 峰值物理内存 MiB | 134.74 | 126.39 |

**坐标修复后的列表分段。** 在同一台 Mac mini 上单独采了 120 个滚动帧，预热 20 帧。进程 CPU 平均为 **4.096 ms/帧**，其中主线程使用 3.321 ms。下表按互不重叠的阶段列出进程 CPU 时间。Metal 呈现阶段的数字不包含线程休眠期间的挂钟时间。此处为单轮归因，整帧性能比较仍取上表的四轮中位数。[原始记录](records/list-geometry-stages/0-list.log) · [分段数据](records/list-geometry-stages/samples.json) · [实现和负载指纹](records/list-geometry-stages/source-sha256.txt)

| 列表阶段 | 平均 CPU ms/帧 |
| --- | ---: |
| Metal 呈现 | 1.058 |
| 重新布局 | 1.012 |
| 清屏前其余工作，尚未细分 | 0.752 |
| 绘制 | 0.515 |
| 无障碍更新 | 0.331 |
| 视图求值与滚动状态 | 0.325 |
| 整理树状态 | 0.104 |

呈现和布局合计占这次样本的 50.5%。固定行高的滚动可复用行内相对坐标，只调整行的视口位置。字体度量、宽度、行内容和布局属性改变时需要重新排版。1.012 ms 包含全部布局，即使这段 CPU 全部省掉，也不足以填平与 MyGo 约 2.06 ms/帧的差额。

## 仪表盘的开销

| 工作，坐标改动前 | 每帧 CPU，三轮中位数 | 同一工作负载的定向计数和调用栈 |
| --- | ---: | --- |
| 绘制 | 2.923 ms | 每帧 1,200 次文本行查找，600 次进入 CoreText 整形。绘制函数的 981 个主线程样本中，830 个位于单行宽度测量，601 个进入 CoreText 创建文本行。 |
| 视图求值与滚动状态 | 1.866 ms | 每帧更新 600 格并执行 600 次 `fmt.sprintf('%.2f', value)`。格子更新的 573 个样本中，475 个在格式化函数内。 |
| 提交 | 1.555 ms | 120 帧中背景颜色实际改变了 67 个矩形槽位。58 帧重画并上传整张背景，共画 34,858 个矩形，传输 445,440,000 字节。 |
| 重新布局 | 0.972 ms | 基准在每个动画帧显式请求根视图更新，格子宽高始终为 40 × 20 点。 |
| 无障碍更新 | 0.210 ms | 18 次发布均走增量或相同快照路径，整树重建次数为 0。 |

CPU 列来自已有分段计时。工作量列来自独立的调用计数与主线程栈。栈采样包含等待时间，各层调用相互包含，样本数不能直接换算成 CPU 百分比。分段和计数二进制均没有用于三框架排名。[阶段数据](../macmini-2026-12-10-accessibility/delta-stages/samples.json) · [计数日志](records/work-counts/grid.txt) · [原始调用栈](records/profile-candidate/grid.sample.txt.gz)

背景传输量很大，但先前同一负载已有局部更新实验，四轮中位数是局部背景 6.65、全背景 6.70 ms/帧。该试验使用更早的实现。减少上传字节数有带宽价值，现有数据没有显示相应的整帧 CPU 降幅。[历史背景实验及逐轮数据](../macmini-2026-12-09/README.md#渲染与布局实验)

仪表盘更值得处理的是固定尺寸数值标签。Metal 字形图集已经缓存字形纹理，但短字符串的行缓存按完整字符串查找。每一个新数值仍要创建一条 CoreText 行以取得宽度和字形位置。MyGo 的同一负载把更新绑定到单元格的文字与颜色上，并明确设置单行。NaxUI 的基准每帧请求更新根视图。后续可分别验证固定尺寸标签跳过祖先布局，以及复用数字字形和位置。后一项必须用 CoreText 对照小数点、字距、字体和宽度边界，保持绘制与换行一致。[NaxUI 绘制路径](../../../../core/paint.n) · [MyGo 工作负载](https://github.com/egoist/mygo/blob/904a74239c5fb0b0d1843abaf6d5aa7c485f3912/benchmarks/mygo/main.go#L170)

### 格式串解析的单因素实验

weekly.2026.50 的 `fmt.sprintf` 为每个格式符构造一个七元素集合，验证是否属于支持的转换。在工具链的独立副本里把这一步替换为七个字符比较，编译器可执行文件和 UI 源码完全相同。反汇编确认 `sprintf` 对 `rt_set_add` 的直接调用位置由 7 个变成 0 个。仅测仪表盘的四轮交错 A/B，官方版本为 **8.062 ms/帧**，实验版为 **8.281 ms/帧**，末帧签名都为 `e0e5826a105cdd34`。单改这处没有获得整帧 CPU 收益，交付版沿用官方标准库。[精确补丁](weekly50-fmt.diff) · [编译器和标准库指纹](records/fmt-source-sha256.txt) · [生成代码核查](records/fmt-grid/sprintf-codegen.json) · [八次运行](records/fmt-grid/samples.json)

以官方标准库的最新定向结果计算，列表为历史基线的 **8.22×**，仪表盘为 **11.33×**。距 100× 的目标，CPU/帧还要分别再降 **12.16 倍**、**8.83 倍**。三方对照与分段计时均沿用归档数据。本次改动前的回归已有 18 套 253 项通过，本次坐标改动另用原生无障碍探针和列表对照验证。[前序单测日志](../macmini-2026-12-10-accessibility/delta-verify/unit.log.gz) · [坐标改动前后的列表对照](records/list-geometry/summary.json) · [官方版与格式解析实验](records/fmt-grid/summary.json)

## X 模式与 GC

`fc0fb28` 的框架源码中没有 `.x` 文件。坐标改动前的工作树有 3 个生产 `.x` 文件，合计 113 行，占 Nax 源码 29,518 行的 0.38%。它们处理 ASCII 控制字符扫描和部分布局运算。计数包含注释和空行，排除了基准和第三方依赖。能归入这三个模块的主线程栈样本分别为列表 12 / 5,378、仪表盘 9 / 6,063。内联代码和后台 GC 的 CPU 用时无法从这两个比例推出。已有 ARM64 实验中，四路 SIMD 加法取得了约 11.8×，该数组内核没有承担数字格式化、CoreText 整形或 AppKit 坐标处理。[源码统计](perf-source.json) · [主线统计](main-source.json) · [栈计数](records/profile-candidate/counts.json) · [ARM64 实验](../macmini-2026-12-10-x-mode/README.md)

周版中指针键删除后长度异常另有独立复现，五次均在第 28 次循环退出。这个正确性问题与上述两个场景中的 CPU 耗时分别验证。[复现日志](map-delete.txt) · [Nax issue #394](https://github.com/naxlang/nax/issues/394)

## 复现单个热点

在 Mac mini 上进入含本报告的性能工作树。以下命令从工作树基点加归档补丁还原了实测源码，保留三方对照使用的原版场景。

```sh
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy" no_proxy=localhost,127.0.0.1,::1
export NO_PROXY="$no_proxy" PATH="/opt/homebrew/bin:/usr/local/go/bin:$PATH"
export NAXUI_BENCH_WORKDIR="$HOME/Code/naxui-ui-benchmark"
export NAX_ROOT="$NAXUI_BENCH_WORKDIR/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"
probe="$PWD/benchmarks/ui/experiments"
report="$PWD/benchmarks/ui/results/macmini-2026-12-10-main"
work=$(mktemp -d)
mkdir "$work/before"
git archive d64ffef | tar -x -C "$work/before"
patch -s -d "$work/before" -p1 < "$report/records/perf-three/implementation.diff"
cp "$probe/a11y-reuse-check.m" "$probe/run.sh" "$work/before/benchmarks/ui/experiments/"
mkdir -p "$work/before/benchmarks/ui/experiments/x-mode"
cp "$probe/frame-stages.py" "$work/before/benchmarks/ui/experiments/"
cp "$probe/x-mode/run.py" "$work/before/benchmarks/ui/experiments/x-mode/"
cp -R "$work/before" "$work/after"
patch -s -d "$work/after" -p1 < "$report/records/list-check/geometry.diff"
```

按要核对的问题选择入口。计数探针每场景只启动一个进程，校验完成帧数、Metal 后端及归档末帧签名。交错 A/B 每个实现运行四次，只测指定场景。

```sh
# 列表和仪表盘具体执行了多少次工作
caffeinate -di python3 "$probe/frame-work-counts.py" "$work/before" "$work/counts" \
    "$report/records/main-vs-perf/samples.json"

# 核对原生焦点、选区、坐标和嵌套元素的激活点
for variant in before after; do
    (cd "$work/$variant" && caffeinate -di benchmarks/ui/experiments/run.sh a11y-reuse) \
        > "$work/$variant.txt" 2>&1
    grep '^AX_GEOMETRY' "$work/$variant.txt" > "$work/$variant-geometry.txt"
done
diff -u "$work/before-geometry.txt" "$work/after-geometry.txt"

# 只测列表的坐标改动
caffeinate -di python3 "$probe/x-mode/compare.py" "$work/before" "$work/after" \
    "$work/list" --scene list

# 单独采一次修复后的列表 CPU 分段
caffeinate -di python3 "$work/after/benchmarks/ui/experiments/frame-stages.py" \
    "$work/list-stages" --scene list --blocks 1

# 只测仪表盘，工具链副本只改格式符检查
cp -Rc "$NAX_ROOT" "$work/fmt-root"
patch -s -d "$work/fmt-root" -p1 < "$report/weekly50-fmt.diff"
caffeinate -di python3 "$probe/x-mode/compare.py" "$work/after" "$work/after" \
    "$work/grid" --scene grid --candidate-nax-root "$work/fmt-root"
```

若要补一份当前列表调用栈，可用标准 benchmark 可执行文件执行 `python3 benchmarks/ui/experiments/profile-workload.py /path/to/naxui "$work/profile" --scene list`。仓库内已归档两个版本的列表、仪表盘和长文原始报告，可用 `gzip -dc` 直接阅读。[采样脚本](../../experiments/profile-workload.py) · [工作量探针](../../experiments/frame-work-counts.py) · [分场景 A/B](../../experiments/x-mode/compare.py)
