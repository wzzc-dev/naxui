# NaxUI 列表合成与数字格批绘制

两条路径已接入 `native.run_windows`。在 M4 Mac mini 上，使用应用自己的行工厂、事件循环和无障碍树，连续滚动为 **1.212 ms CPU/更新**，带冷跳转的滚动为 **1.515 ms CPU/更新**，600 格仪表盘为 **1.045 ms CPU/帧**。对同二进制的普通渲染路径，分别为 **2.65×、2.13×、7.66×**。[逐轮数据](records/timing/samples.json) · [原始日志](records/timing/)

## 同机对照

窗口为 800 × 600 点，2× 缩放，目标节拍 60 Hz。每轮预热 20 帧，测量接下来的 120 帧，按 AB、BA 顺序各测一轮。CPU 数值为进程所有线程的 CPU 时间中位数。两种列表场景使用同一批 10 万行数据，冷跳转场景另外在中段、近尾和靠近开头的位置切换。Nax 版本为 `weekly.2026.50`，构建日期为 2026 年 12 月 8 日。[系统与编译器](records/timing/system.txt) · [显示状态](records/timing/display-before.txt)

| 场景 | 普通 CPU ms | 接入后 CPU ms | 普通 → 接入后 p99 间隔 ms | 普通 → 接入后峰值 MiB |
| --- | ---: | ---: | ---: | ---: |
| 10 万行列表，连续滚动 | 3.213 | 1.212 | 17.785 → 21.288 | 128.51 → 105.33 |
| 同一列表，带冷跳转 | 3.227 | 1.515 | 18.098 → 30.701 | 129.50 → 113.13 |
| 600 格仪表盘 | 8.003 | 1.045 | 21.281 → 17.188 | 138.45 → 108.67 |

连续滚动的计时区间新建 3 个分块，带跳转的区间新建 13 个。分块生成使用应用的 Nax 行工厂和现有字形路径。热滚动只提交视口变化。列表记到 Core Animation 接受视口更新，仪表盘和普通路径记到 Metal 命令缓冲完成。屏幕帧交付与 WindowServer 的 CPU、GPU 开销需另行采集。[生产列表后端](../../../../native/macos_list_tiles.inc) · [生产数字格后端](../../../../native/macos_decimal_grid.inc)

| 场景 | 历史 `0514f3d` | 已存档主线 `fc0fb28` | MyGo | GPUI | 接入后 | 历史的 100× 预算 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 连续滚动 | 34.712 | 8.336 | 2.164 | 3.145 | 1.212 | 0.347 |
| 仪表盘 | 91.340 | 10.558 | 6.318 | 12.142 | 1.045 | 0.913 |

单位为 ms CPU/更新或帧。主线和三方数据来自已存档的同机对照。MyGo 和 GPUI 按各自的渲染回调计量。相对历史 NaxUI，生产路径分别达到 **28.65×** 和 **87.42×**。连续滚动距预算仍差 **0.865 ms/更新**，仪表盘距预算差 **0.132 ms/帧**。前序独立 POC 的连续列表和交互仪表盘分别为 0.316 和 0.898 ms，两组数据覆盖的应用工作量不同。[同机历史对照](../macmini-2026-12-10-main/README.md#同机基线) · [独立 POC](../macmini-2026-12-10-composition/README.md)

## 验证

- 连续滚动、带跳转滚动和仪表盘各比对 140 帧 BGRA 输出。两组列表核对合成 layer 的像素和普通 Metal 输出。仪表盘两路使用同样的数字字形图集排布，以排除边界像素受图集位置影响的取样差异。仪表盘的值由实际 Nax `.x` 回调生成，颜色分档与数字定位在 GPU 完成。像素读回和计时独立执行。[逐帧哈希](records/pixels/) · [像素探针](../../experiments/retained-pixels.inc)
- 列表通过原生滚动输入队列、点击第 203 行、数据与主题更新后的分块失效、宽度变化，以及窗口几何变化后的普通 Metal 回退检查。仪表盘在 Metal 和强制 CoreGraphics 下点击第一格均得到 `43.21`，AppKit 查询返回该标签和 `(0, 0, 40, 20)` 的窗口内矩形。[交互日志](records/input/)
- 控件 30 项和无障碍标签 2 项通过，原生无障碍探针覆盖焦点、激活点、选区和双窗口隔离。普通 macOS native 构建也通过。新的 Nax 编译器断言已缩小到独立复现，生产代码通过单独的闭包参数避开。[控件回归](records/production-widgets.log) · [无障碍标签](records/production-a11y-unit.log) · [原生无障碍](records/production-verified-a11y.log) · [编译器问题](../../issues/nax-weekly-2026-50-captured-field-assignment.md)

## 复跑

在 Mac mini 的 SSH 会话中按[环境配置](../../README.md#run-on-macos-arm64)设置代理和 Nax 工具链，保持桌面解锁。

```sh
probe=benchmarks/ui/experiments/retained-render.py
work="$(mktemp -d)"
caffeinate -di python3 "$probe" "$work/timing" --scene list
caffeinate -di python3 "$probe" "$work/pixels" --pixels
caffeinate -di python3 "$probe" "$work/input" --input
```

计时命令可将 `--scene list` 换为 `--scene list-jumps` 或 `--scene grid`。省略 `--scene` 时测量这三项。`--binary` 可复用已有的对应构建。
