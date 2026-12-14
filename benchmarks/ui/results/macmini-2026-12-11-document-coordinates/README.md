# 长文重排的段落坐标复用

2026 年 12 月 11 日在 M4 Mac mini 上，用同一棵 40 段正文的 `Text` 组件树做 A/B。进程 CPU 从 **7.123 降到 3.805 ms/帧，下降 46.6%**。每轮预热 20 帧并计量 120 帧，按 AB、BA 交替运行，取两轮中位数。运行环境为 macOS 26.5.2、Nax `weekly.2026.50` 和 800 × 600 点的窗口，Metal drawable 为 1600 × 1200 像素。[逐轮数据](records/samples.json) · [汇总](records/summary.json) · [环境](records/system.txt)

| 路径 | CPU ms/帧 | P99 帧间隔 ms | 峰值物理内存 MiB |
| --- | ---: | ---: | ---: |
| 上一版正式 `Text`，本轮对照 | 7.123 | 20.55 | 136.06 |
| 段落坐标复用，正式 `Text` | **3.805** | 18.33 | 129.26 |
| MyGo，同机参考 | 2.896 | 17.74 | 124.70 |
| 独立原生 POC | 1.156 | 21.19 | 101.78 |

MyGo 取此前同机三轮中位数，CPU 在渲染回调之间计量。NaxUI 与原型在 Metal 完成帧之间计量。独立原型使用固定的正文、字体与视口，直接提交字形。正式 `Text` 计入通用布局、滚动、绘制与无障碍更新。优化后的正式路径仍比 MyGo 的参考值高约 **31%**。[MyGo 原始数据](../macmini-2026-12-10-document-reflow/records/mygo-document.json) · [POC 的范围与数据](../macmini-2026-12-10-document-reflow/README.md)

## 断行和绘制

上一版可以复用已经算过的断点与宽度区间，新断点仍需要整形候选行。现在先从整段的字形起点和孤立末字形的前进宽度构建单调坐标，再二分查找行尾。符合条件的同字体、单字形对应段落先以 CoreText 核对实际断点、候选宽度和字形位置。接近整数边界、字体或字形检查不通过的情况使用原有度量和回退路径。通过坐标校验的可见行直接复用字形。居中或右对齐接近整数宽度时使用精确度量。

独立计数构建在相同的 120 帧内，将 `CTLineCreateWithAttributedString` 从 **25,049 次降到 2 次**，`CTTypesetterSuggestClusterBreak` 从 **20,966 次降到 1 次**。首轮整形和核验发生在段落进入缓存时。阶段计时中，布局占 **0.90 ms/帧**，绘制占 **0.26 ms/帧**，Metal 提交占 **1.46 ms/帧**。另一轮提交探针包含预热，共 140 帧，其中 26 帧更新了背景纹理。[对照调用记录](records/control-coretext.log) · [优化后调用记录](records/coordinates-coretext.log) · [阶段数据](records/stages.json) · [提交探针](records/metal-stages.log)

## 一致性验证

- **53,256 次断点对照**覆盖四种字号、两种字重、标点、开头和结尾空格、连字及窄至 1 点的列宽。另检查了五类共享排版回退输入。[断点日志](records/break-parity.log)
- 普通长文和混合滚动长文各有 **140 帧 BGRA 哈希逐帧一致**。混合场景包含变宽、滚动、居中和右对齐、粗体、中文、阿拉伯文、Emoji 与组合字符。[普通长文](records/pixels-document-after.log) · [混合长文](records/pixels-document-mixed-after.log)
- 布局、对齐、组件和无障碍标签共 **63 项测试通过**。[布局](records/test-layout_primitives.log) · [对齐](records/test-alignment.log) · [组件](records/test-widgets.log) · [无障碍标签](records/test-accessibility_labels.log)

## 复跑

在 Mac mini 的解锁桌面从本工作树根目录运行。对照副本反向应用 `implementation.diff.gz`，两版仍使用同一份工作负载和计量代码。[源码校验和](records/sources.sha256)

```sh
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export no_proxy=localhost,127.0.0.1,::1 NO_PROXY=localhost,127.0.0.1,::1
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"

record="$PWD/benchmarks/ui/results/macmini-2026-12-11-document-coordinates"
work=$(mktemp -d)
mkdir -p "$work/before" "$work/after" "$work/bin"
for variant in before after; do
    tar --exclude=benchmarks/ui/results -cf - package.toml naxui.n core native desktop \
        headless web webview third_party scripts tests benchmarks/ui \
        | tar -xf - -C "$work/$variant"
done
gzip -dc "$record/implementation.diff.gz" | (cd "$work/before" && git apply --reverse)
(cd "$work" && shasum -a 256 -c "$record/records/sources.sha256")
printf '#define NAXUI_BENCH_RETAINED_VERIFY 1\n#include "naxui-frames.m"\n' > "$work/pixels.m"
for variant in before after; do
    (
        cd "$work/$variant"
        ./benchmarks/ui/build-naxui-macos.sh "$work/bin/$variant"
        ./benchmarks/ui/build-naxui-macos.sh "$work/bin/$variant-pixels" "$work/pixels.m"
    )
done
caffeinate -di python3 "$work/after/benchmarks/ui/experiments/document-reflow-production.py" \
    "$work/records" "$work/bin/before" "$work/bin/after" --mixed-pixels
(cd "$work/after" && ./benchmarks/ui/experiments/run.sh wrap-native --paragraph-parity)
```

要重测 CoreText 次数，把 `benchmarks/ui/experiments/document-reflow-trace.m` 的绝对路径作为 `build-naxui-macos.sh` 的第二个参数，分别构建两版跟踪程序。设置 `BENCH_WARMUP=20 BENCH_FRAMES=120 NAXUI_BENCH_RETAINED_REPORT=1` 后依次运行两版的 `document` 场景，程序在退出前打印 `CORETEXT` 行。阶段计时可通过 `frame-stages.py "$work/stages" --scene document --blocks 1` 复跑。
