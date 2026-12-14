# Mac mini 原生属性绑定与列表刷新

本次在 Apple M4 Mac mini 上用 Nax weekly.2026.50 测试。原生交互探针使用 AppKit 进程内事件、Metal 帧缓冲和无障碍树，测量一次状态变化会引起哪些组件重新求值。吞吐量基准沿用 MyGo 提交 `904a742` 的三框架对照应用，测量启动、空闲和持续更新。上一轮 NaxUI 对照数据见[历史报告](../macmini-2026-12-10-refresh-granularity/README.md)。

## 三框架持续更新基准

三框架各运行 4 个场景、每场景 3 轮，共 36 组。动态场景预热 20 帧、采集 120 帧。计数器首帧后等待 5 秒，再测量 5 秒。上轮列取同机、同 Nax 工具链和相同负载的历史中位数。

| 指标（三轮中位数） | 上轮 NaxUI | 本轮 NaxUI | MyGo | GPUI |
| --- | ---: | ---: | ---: | ---: |
| 计数器启动，ms | 124.151 | 162.548 | 161.372 | 171.500 |
| 计数器空闲 CPU，ms/s | 3.124 | 3.204 | 0.204 | 3.094 |
| 计数器空闲物理内存，MiB | 34.548 | 34.814 | 33.564 | 32.579 |
| 虚拟列表 CPU/帧，ms | 5.760 | 6.157 | 2.040 | 2.861 |
| 600 格仪表盘 CPU/帧，ms | 8.632 | 8.762 | 6.219 | 12.300 |
| 长文 CPU/帧，ms | 7.864 | 8.123 | 2.777 | 3.623 |
| 虚拟列表 p99 帧间隔，ms | 30.881 | 31.414 | 17.199 | 18.498 |
| 仪表盘 p99 帧间隔，ms | 35.603 | 35.694 | 17.786 | 16.832 |
| 长文 p99 帧间隔，ms | 19.741 | 20.123 | 17.730 | 22.141 |

三个动态场景的 NaxUI 应用每帧显式请求全局刷新。上表衡量该负载下的端到端开销，稀疏属性更新的求值和布局次数见下方原生探针。NaxUI 以 Metal 命令缓冲完成时间记录帧间隔，MyGo 和 GPUI 使用渲染回调。

[原始日志](benchmark/run.log.gz) · [逐轮样本](benchmark/samples.json) · [完整指标与源码指纹](benchmark/results.json) · [实现补丁](benchmark/implementation.diff.gz) · [系统信息](benchmark/system.txt) · [运行前](benchmark/display-before.txt) / [运行后](benchmark/display-after.txt)显示状态

本轮列表、仪表盘、长文的 CPU/帧中位数分别比上轮高 6.9%、1.5%、3.3%。列表和长文仍高于 MyGo 与 GPUI。

## 普通节点布局调用对照

单独运行列表场景，检查将缓存判断移入原有布局函数能否解释 CPU 差距。两版均使用相同工具链、场景和显示设置，各测三轮。交付版为 6.082 ms/帧（5.041–6.085），实验版为 5.960（4.909–6.110）。实验版 p99 帧间隔从 30.867 ms 降至 29.611 ms。两组 CPU 样本区间大幅重叠，这次测量不足以把列表开销归因于这一层调用。交付版保留独立的布局缓存实现。[交付版样本](layout-experiment/control/samples.json) · [实验版样本](layout-experiment/inline/samples.json) · [实验版源码](layout-experiment/inline/implementation.diff.gz)

复跑这组对照时，在两个独立的 `d64ffef` 工作树分别应用 [交付版补丁](layout-experiment/control/implementation.diff.gz)和实验版补丁，将本分支的基准脚本放入工作树，然后分别运行 `./benchmarks/ui/run-recorded.sh build-macos/list-check -only naxui -scene list`。

## 原生交互

| 操作 | Mac mini 实测 |
| --- | --- |
| 点击按钮修改固定尺寸标签 | 响应式窗口的根视图求值 0 次，布局 0 次。默认窗口的根视图求值 1 次。点击前使文字度量缓存失效，以便发现意外的布局。 |
| 连续写两次标签信号 | 绑定求值 1 次，绘制最终文本，兄弟绑定求值 0 次。 |
| 自然尺寸标签变长 | 重新度量该标签，兄弟标签度量 0 次，根视图求值 0 次。 |
| 改变背景色再改回 | Metal 帧缓冲哈希按 A/B/A 变化，布局探针计数为 0。 |
| 编辑 A 行，同时将列表从 A/B 变为 C/A | A 行保留焦点，继续输入得到 `xy`。A、B、C 的行工厂各调用 1 次。移除 B 后改变其信号，B 的绑定求值 0 次。 |
| 显示和收起条件内容 | 新文本出现在原生无障碍树中，收起后消失。 |
| 后台协程写窗口信号 | 直接读取信号的窗口重新求值 1 次，无关窗口求值和重新布局均为 0。显式请求全局刷新时两个窗口都更新。 |

[探针和帧缓冲记录](verification/refresh-granularity.log.gz) · [Nax 探针](../../experiments/refresh-granularity.n) · [结构与焦点断言](../../experiments/retained-controls.py)

## 回归结果

18 套共 248 项单测全部通过。原生断行探针通过 2,440 组布局对照和 5 个共享路径用例。背景绘制通过 8 帧像素对照，协程唤醒、输入法、无障碍、Metal、字形与彩色 Emoji 协议自检、portable 构建均通过。[单测](verification/unit.log.gz) · [断行](verification/wrap-native.log.gz) · [背景](verification/background.log.gz) · [唤醒](verification/idle-wake.log.gz) · [协议](verification/protocols.log.gz) · [Portable 构建](verification/portable.log.gz)

计数器、多窗口、提示和覆盖层的进程内交互检查全部通过。多窗口示例已改用属性绑定，两窗都显示共享计数更新，模态框可打开并用 Escape 关闭。B 窗口初始无障碍树的 24 个节点与历史记录逐项比较，路径、角色、标签、值和几何一致。[交互结果](verification/in-process.log.gz) · [本轮窗口记录](verification/multiwindow.log.gz) · [历史窗口记录](../macmini-2026-12-09/records/upstream-integration/verification/in-process/multiwindow/app.log)

## 工具链

Mac mini 使用 Nax weekly.2026.50（2026-12-08 release build）。简化测试时复现了单行 `for … in` 循环报 `for stmt exception`，换成多行即可编译。最小复现只需要一个整数数组。[编译器诊断记录](../../issues/nax-weekly-2026-50-for-diagnostic.md)

## 复跑

在 Mac mini 已解锁的同一 SSH 会话中配置代理和工具链，再顺序执行以下命令。验证脚本同时检查 Nax 的退出状态和每套单测的通过标记。基准脚本会核对测量前后的显示状态并用逐轮日志复算汇总。[环境配置和场景定义](../../README.md#run-on-macos-arm64)

```sh
./benchmarks/ui/experiments/run.sh verify build-macos/retained-verification
./benchmarks/ui/run-recorded.sh build-macos/retained-benchmark
```
