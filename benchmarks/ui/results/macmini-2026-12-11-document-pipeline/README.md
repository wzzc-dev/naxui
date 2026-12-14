# 长文测量与背景复用

2026 年 12 月 11 日在 M4 Mac mini 上，用原来的 40 段长文 `Text` 场景比较三个版本。窗口 800 × 600 点，Metal drawable 为 1600 × 1200 像素，Nax `weekly.2026.50`。每个 A/B 按 AB、BA 交替各跑两轮，预热 20 帧、计量 120 帧，取两轮中位数。[工具链](records/toolchain.txt) · [源码校验和](records/sources.sha256) · [二进制校验和](records/binaries.sha256)

| 版本 | 内容 |
| --- | --- |
| `before` | 上一轮归档的[段落坐标优化版本](../macmini-2026-12-11-document-coordinates/README.md) |
| `text` | `before` + 布局期段落测量复用 |
| `final` | `text` + 背景局部重绘与局部上传 |

| 对照 | CPU ms/帧 | P99 帧间隔 ms | 峰值内存 MiB |
| --- | ---: | ---: | ---: |
| `before` → `text` | 4.042 → **3.548**（−12.2%） | 17.70 → 17.67 | 129.41 → 129.24 |
| `text` → `final` | 3.602 → **2.969**（−17.6%） | 17.17 → 17.42 | 129.31 → 129.33 |
| `before` → `final` | 3.953 → **2.952**（−25.3%） | 17.23 → 17.39 | 129.27 → 129.06 |
| MyGo，同机历史参考 | 2.896 | 17.74 | 124.70 |

三行的 `before` 不是同一个二进制，所以逐行比较才是同轮对照。`before` 在总对照里跑到 3.953，上一轮归档是 3.805，同一版本存在约 4% 的轮间波动。`final` 与 MyGo 的参考值相差约 2%，但本轮没有与 MyGo 交错运行，不能据此说双方已经分出胜负。[逐轮数据](records/text-ab/samples.json) · [总对照](records/total-ab/samples.json) · [MyGo 原始数据](../macmini-2026-12-10-document-reflow/records/mygo-document.json)

## 两处改动

**布局期段落测量复用。** 父容器测量子项和排列子项时会各测一次，外层容器再测一次，同一段正文在一帧里因此被测量三遍。现在在一次布局调用内，以文本、字号、字重、有效宽度和度量版本为键复用结果。这个入口也覆盖没有挂载状态的普通 `Text`。原生侧优先命中上次处理的正文条目，先用地址选择候选，再比较内容字节，命中即复用排版条目与该宽度的断点。[布局缓存](../../../../core/layout_cache.n:45) · [调用点](../../../../core/layout.n:365) · [原生查找](../../../../native/macos.m:1278)

**背景局部重绘与局部上传。** 比较前后两张背景命令表，合并被改动、移走和删除矩形的可见覆盖区域。Core Graphics 只重画与损坏区相交的矩形并保持绘制顺序，Metal 从原位图的对应行上传。矩形在裁剪范围外的部分发生变化时，方角填充可以继续复用像素，长文里随正文高度伸缩的滚动容器白底正属于这一类。首次绘制、底色变化和纹理重建仍走完整路径；存在非矩形立即绘制命令时退回位图校验和与全量上传。[背景差分](../../../../native/macos.m:912) · [局部重绘](../../../../native/macos.m:945) · [局部上传](../../../../native/macos.m:3095)

## 每 120 帧的计数

| 计数 | `before` | `text` / `final` |
| --- | ---: | ---: |
| 布局调用 `nu_measure_wrapped_text` | 14,400 | **5,760** |
| 断行查询 `nui_wrap_text` | 19,200 | **10,560** |
| 断点缓存未命中 | 3,960 | 3,960 |
| 缓存查找扫描的正文字节 | 9,511,680 | **238,320** |
| 背景上传字节 | 153,600,000 | `text` 153,600,000 / `final` **0** |
| 背景栅格化，ms/帧 | 0.159 | `text` 0.154 / `final` **0.001** |
| 背景上传，ms/帧 | 0.349 | `text` 0.373 / `final` **0** |

三段构建使用同一套探针，数字来自各版本自己的 `DOCUMENT_WORK` 与 `DOCUMENT_STAGE` 行。[`text`](records/text-stages/0-document.log) · [`final`](records/final-stages/0-document.log) · [`before` 的同一探针](../macmini-2026-12-11-document-profile/records/stages/0-document.log)

指针命中把正文哈希扫描降到了原来的 **2.5%**。断点缓存未命中数没有变化，因为这一轮没有改动断点缓存本身；剩下每帧 33 次未命中仍是下一处可做的优化。

## 一致性

- **560 帧像素对照。** `before→text` 与 `text→final` 两组各检查普通长文和混合文字滚动，每组每场景 140 帧 BGRA 哈希逐帧一致。混合场景包含变宽、滚动、居中和右对齐、粗体、中文、阿拉伯文、Emoji 与组合字符。[普通长文](records/background-ab/pixels-document-after.log) · [混合长文](records/background-ab/pixels-document-mixed-after.log)
- **背景像素探针 29 帧。** 把实时 Metal 纹理与整屏 Core Graphics 重画逐字节比较，覆盖 Retina 与 1x、半透明叠色、裁剪变化、矩形移动、重排、删除、连续两次栅格化后才上传、非命令路径回退、纹理重建，以及 600 格背景。新增的裁剪面积相等和完全落在裁剪外两帧专门检查长文里的那种伸缩矩形。[探针](../../experiments/background-check.m:50) · [运行日志](records/background.log)
- **断点对照 53,256 组。** 四种字号、两种字重、标点、首尾空格、连字和窄至 1 点的列宽，0 次回退不一致。[日志](records/break-parity.log)
- **64 项测试通过。** 布局原语 23 项、对齐 9 项、组件 30 项、无障碍标签 2 项。新增的布局测试检查同轮复用的命中次数，以及宽度、字号、字重、正文变化和度量版本变化时重新测量。[布局](records/test-layout_primitives.log) · [对齐](records/test-alignment.log) · [组件](records/test-widgets.log) · [无障碍](records/test-accessibility_labels.log)

背景复用是有条件的：它只处理矩形命令序列，判断依据是可见覆盖面积和绘制顺序，因此对圆角、半透明叠层和裁剪外伸缩都要求退回完整重绘或保持命令一致。当前长文场景命中的是方角白底这一类。

## 复跑

在 Mac mini 的解锁桌面，从含本次实现的工作树根目录运行。脚本在临时目录重建三个版本，恢复 `native/native.n` 的共同源码快照，用两组差分还原各阶段并校验源码，再按交替顺序跑对照、保存逐帧像素、阶段计数和定向回归日志。该文件在这轮测量后继续演进，归档快照确保 A/B 使用本页记录的版本。

```sh
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export no_proxy=localhost,127.0.0.1,::1 NO_PROXY=localhost,127.0.0.1,::1
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"

bash benchmarks/ui/results/macmini-2026-12-11-document-pipeline/reproduce.sh "$PWD/document-pipeline-run"
```

`text.diff.gz` 是从 `before` 到 `text` 的实现差分，`background.diff.gz` 是从 `text` 到 `final` 的差分。两者反向应用可以精确还原 `records/sources.sha256` 中列出的三份源码。
