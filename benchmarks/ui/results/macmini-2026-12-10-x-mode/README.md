# Mac mini 上的 Nax X 模式、SIMD 与 ARM64 自定义指令

在 M4 上，对连续坐标做四路 FP32 加法，通用 SIMD 汇编比普通 Nax 循环快约 11.8 倍。单独把 NaxUI 布局的尺寸限制函数 `clamp_dim` 改为 ARM64 条件选择，600 格仪表盘的整帧 CPU 开销没有可辨别的改善。两项实验测量不同的代码。

机器为 Apple M4 Mac mini，macOS 26.5.2，Nax weekly.2026.50。应用使用 `d64ffef` 上的属性绑定与局部刷新工作树。三框架的端到端对照另见[同机报告](../macmini-2026-12-10-retained/README.md)。

## 连续数组

两个预分配的 4,096 元素数组执行 `positions[i] += deltas[i]`。每个进程预热 128 遍，计时 8,192 遍，结束后逐元素核对结果。下表是同一组实验中每种实现 8 次运行的中位数。[驱动源码](../../experiments/x-mode/micro.n) · [样本](micro/samples.jsonl)

| 实现 | ns/元素 |
| --- | ---: |
| 普通 `.n` | 0.917 |
| 同一函数体放入 `.x` | 0.924 |
| 标量 `asm` | 0.320 |
| 四路 FP32 `asm`，使用 `VADD` | 0.078 |

普通 Nax 的循环包含数组边界检查。标量汇编直接寻址，向量版每次读写四个元素，将循环次数降为四分之一。标量汇编到向量汇编这一段的提速约 4.1 倍。[Nax 反汇编](micro/n.asm.txt) · [汇编实现](../../experiments/x-mode/kernels.x)

另一组实验只比较 `VADD` 和用 `inst` 编码的 `FADD4S`，两者都生成 `fadd.4s`，目的寄存器不同。每版 4 次的中位数分别为 0.166 和 0.207 ns/元素，范围分别为 0.131–0.536 和 0.130–0.548。样本波动较大，这组数据没有显示手写编码的额外收益。[逐次计时](inst/micro/samples.jsonl) · [VADD 反汇编](inst/micro/asm-simd.asm.txt) · [自定义指令反汇编](inst/micro/arm64-inst.asm.txt)

## M 系列的可选指令

在 `.x` 中，`#target arm64` 可配合 `inst`，使用编译器分配的寄存器编号构造一个或多个 ARM64 指令字。把同一探针的目标改成 `#target m4`，weekly.2026.50 报 `unknown target 'm4'`。针对具体机器分派时，需要检查要用的指令特性。

本机的 `hw.optional.arm.FEAT_FP16` 为 1。探针用 `inst` 发出 `fadd.8h`，在 M4 上执行并逐项通过 8 个半精度结果的位模式校验。此项验证指令可执行性和这组输入的正确性。FP16 会改变精度，探针没有测量 FP16 吞吐量。[特性记录](inst/micro/cpu-features.json) · [探针源码](../../experiments/x-mode/fp16.x) · [运行与反汇编](inst/micro/fp16.txt)

## 600 格仪表盘

三种实现使用相同窗口、Metal 后端和负载。每帧更新 600 格文字和背景色，变体只替换布局尺寸限制函数。ARM64 版把上下界判断改成 `CMP` / `CSEL`，保留负上界表示无限制的分支。六轮覆盖三种实现的全部执行顺序，每个进程预热 20 帧、测量 120 帧。指标为测量窗口内的进程 CPU 时间除以帧数，窗口起止均取 Metal 帧完成时刻。[工作负载](../../ui.n) · [ARM64 实现](../../experiments/x-mode/arm64.x)

| 尺寸限制函数 | CPU ms/帧，中位数 | 6 次范围 |
| --- | ---: | ---: |
| 普通 Nax | 8.759 | 8.744–8.793 |
| 通用标量汇编 | 8.750 | 8.659–8.856 |
| ARM64 `inst` 条件选择 | 8.812 | 8.772–8.886 |

自定义指令版比普通 Nax 多 0.052 ms/帧（约 0.6%），两组范围重叠。18 次运行的末帧签名均为 `e0e5826a105cdd34`，签名覆盖背景位图和文字命令。这组实验没有把数组微基准的向量加法接入仪表盘。[逐轮样本](inst/grid/samples.jsonl) · [汇总](inst/grid/summary.json) · [早先的普通 .x 对照](grid/summary.json)

## 标量调用与栈帧

同一个 Nax 调用循环每轮计时 67,108,864 次，结果求和校验，三种实现交错运行六轮。普通 Nax、标量汇编、相同汇编加 `#naked` 的中位数依次为 1.635、1.345、1.093 ns/次（含循环开销）。在后两者的反汇编中，`#naked` 省下 5 条建立和撤销栈帧的指令，调用方仍有 `bl` 和寄存器保存、恢复。[驱动](../../experiments/x-mode/leaf.n) · [逐轮计时](naked/micro/samples.jsonl) · [普通汇编](naked/micro/asm-scalar.asm.txt) · [naked 汇编](naked/micro/asm-naked.asm.txt)

单独给仪表盘加计数器，120 帧调用 893,400 次，平均 7,445 次/帧。按微基准每次节省 0.252 ns 粗估，整帧约省 0.0019 ms。未插桩的三版整帧 CPU 中位数分别为 8.849、8.743、8.781 ms/帧，两个汇编版本的区间重叠。全部 18 次运行的末帧签名相同。本组只测函数栈帧，裸 `CALL` 和 arena 的收益需要另测。[调用计数](naked/grid/clamp-count.txt) · [整帧样本](naked/grid/samples.jsonl)

## 复跑

在已解锁的 Mac mini 上，从有本实验的工作树根目录运行。工具链路径为本次机器上已安装的 weekly.2026.50。脚本在临时目录中构建各变体。[基准脚本](../../experiments/x-mode/run.py)

```sh
export http_proxy=http://127.0.0.1:7890 https_proxy=http://127.0.0.1:7890
export HTTP_PROXY="$http_proxy" HTTPS_PROXY="$https_proxy"
export PATH="/opt/homebrew/bin:$PATH"
export NAX_ROOT="$HOME/Code/naxui-ui-benchmark/toolchains/weekly.2026.50/nax"
export NAX_BIN="$NAX_ROOT/bin/nax"
output=$(mktemp -d)
runner=benchmarks/ui/experiments/x-mode/run.py
python3 "$runner" micro "$output/micro"
python3 "$runner" grid "$output/grid"
python3 "$runner" micro "$output/inst/micro" --inst
python3 "$runner" grid "$output/inst/grid" --inst
python3 "$runner" micro "$output/naked/micro" --naked
python3 "$runner" grid "$output/naked/grid" --naked
```
