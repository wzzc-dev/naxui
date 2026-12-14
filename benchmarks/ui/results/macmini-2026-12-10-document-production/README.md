# 长文重排生产路径

2026 年 12 月 10 日在 M4 Mac mini 上，保留 NaxUI 通用布局、滚动、绘制和无障碍路径的长文场景，进程 CPU 从 **8.181 降到 7.082 ms/帧，下降 13.4%**。P99 完成帧间隔从 19.08 升到 21.23 ms。测试环境为 macOS 26.5.2、Nax `weekly.2026.50`，窗口 800 × 600 点，Metal drawable 1600 × 1200 像素。

| 路径 | CPU ms/帧 | P99 完成帧间隔 ms | 峰值物理内存 MiB |
| --- | ---: | ---: | ---: |
| 优化前的通用 `Text` | 8.181 | 19.08 | 142.52 |
| 优化后的通用 `Text` | **7.082** | 21.23 | 135.99 |

两版使用同一份 40 段长文工作负载，按 AB、BA 交替运行。每轮预热 20 帧、计量 120 帧，表格取两轮中位数。CPU 在 Metal 完成帧之间计量。此前 MyGo 的同机参考值为 **2.896 ms CPU/帧**，完成边界为渲染回调。初版的分段计时中，原生断行占 **5.17 ms CPU/帧**，可见区裁剪后的绘制阶段占 **0.57 ms CPU/帧**。[逐轮数据](records/samples.json) · [汇总](records/summary.json) · [初版阶段计时](records/initial-stage-timing.txt) · [MyGo 参考数据](../macmini-2026-12-10-document-reflow/records/mygo-document.json)

## 实现

- 测量宽度和行数共用一次原生查询。测高获取行数，绘制按需取得断点或字形。共享 Unicode 回退在测高时也只计数。
- 复用符合条件的段落整形。按列宽缓存完整断点，回到近期宽度时直接使用已有布局。遇到新宽度时按行检查由精确 CoreText 宽度确认的区间，超出区间则沿用原来的断行规则。
- 按实际裁剪范围跳过不可见行。可见行首次比较独立 CoreText 行的字体、基线、字形和位置。匹配时从段落整形数据生成 Metal 字形顶点，否则使用独立整形结果。多字形簇、双向排版及软件绘制可走各自的原路径。

## 验证

通过 **30,840 次断点对照**，覆盖四种字号、两种字重、混合大小写和空格、长标识符、正序/倒序/打乱宽度。原长文和混合文本滚动分别比对了 **140 帧 BGRA 哈希**。混合场景包含变宽、滚动、居中和右对齐、粗体、中文、阿拉伯文、Emoji 和组合字符。[断点日志](records/break-parity.log) · [普通长文像素日志](records/pixels-document-after.log) · [混合文本像素日志](records/pixels-document-mixed-after.log)

布局、对齐、组件和无障碍标签共通过 63 项单测。四个套件可分别复跑。[布局](records/test-layout_primitives.log) · [对齐](records/test-alignment.log) · [组件](records/test-widgets.log) · [无障碍标签](records/test-accessibility_labels.log)

渲染验证还定位了 Nax 在 Darwin arm64 调用具有多个栈传参的 C 函数时出现的 `i32` 参数错位。生产代码改用按指针传递绘制参数结构体。[最小复现](../../issues/nax-weekly-2026-50-darwin-ffi-stack-i32.md)

## 复跑

在 Mac mini 的解锁桌面，从本工作树根目录运行。优化前的副本反向应用 `implementation.diff.gz`，两个副本使用相同的 benchmark 文件。[测量源码校验和](records/sources.sha256)

```sh
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export no_proxy=localhost,127.0.0.1,::1 NO_PROXY=localhost,127.0.0.1,::1
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"

record="$PWD/benchmarks/ui/results/macmini-2026-12-10-document-production"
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
    (cd "$work/$variant" && ./benchmarks/ui/build-naxui-macos.sh "$work/bin/$variant")
    (cd "$work/$variant" && ./benchmarks/ui/build-naxui-macos.sh "$work/bin/$variant-pixels" "$work/pixels.m")
done
caffeinate -di python3 "$work/after/benchmarks/ui/experiments/document-reflow-production.py" \
    "$work/records" "$work/bin/before" "$work/bin/after" --mixed-pixels
(cd "$work/after" && ./benchmarks/ui/experiments/run.sh wrap-native --paragraph-parity)
```
