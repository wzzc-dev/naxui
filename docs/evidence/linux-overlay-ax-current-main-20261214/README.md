# Linux overlay AT-SPI + Orca evidence（2026-12-14，main）

本目录记录 NaxUI overlay 语义在真实 Linux X11 桌面栈上的运行证据：
modal 关闭后从 AT-SPI 树移除、popover 以 `dialog` 角色和正确 label 暴露、
toast 以 `status` live region 暴露、真实 AT-SPI `click` 关闭 toast，
以及 Orca 对 toast 恰好朗读一次。所有断言来自 Xvfb + Openbox +
AT-SPI registry + Orca + speech-dispatcher 的实际进程，不是 shared-core
单测、静态检查或只编译。

## 运行时基线与身份

- 运行时基线：`main` / `2ef7859fc9085825871d974887aab9277e6d6a90`
  （本次证据生成时的 `origin/main`；已包含 #104/#100）。
- 运行工作树：基线 + 本目录同 PR 的
  `scripts/audit-linux-orca-a11y.sh` 时序修复；该修复只把 toast 打开后的
  固定 `sleep 2` 换成轮询真实 `toast=open` 状态，未改 native/core 实现。
- 工具链：pinned Nax `weekly.2026.50`，commit
  `f19737caacc3a7aa270a74ae79ff0cd67fe79bce`，linux-amd64，
  tarball SHA-256
  `ace4a973c21c4da4aa7fb7936f172cc9c17a7dd61217d46ba24436683aa01568`，
  nax binary SHA-256
  `6f7ec2c4410e6e1a756ff941fb9e1dde39c0260ad7bd2dc16787e7653b4dc433`，
  `nax v0.7.4 - release build 2026-12-14`。
- 宿主：Ubuntu 24.04.3 LTS，x86_64，kernel `6.8.0-147-generic`；
  GTK3 `3.24.41` / `GtkGLArea`；Orca `46.1`；
  speech-dispatcher `0.12.0-rc2`。
- 桌面栈：`xvfb-run` 的 Xvfb 1280x1024x24，Openbox，`dbus-run-session`，
  AT-SPI registry 由 Orca 启动，应用为真实 GTK3 窗口。

## 精确命令与退出码

```sh
NATIVE_DIR=/tmp/naxui-orca-native.zNDW1R
NAXUI_LINUX_NATIVE_DIR="$NATIVE_DIR" \
NAXUI_ORCA_PREFIX=/tmp/naxui-orca-prefix.6EvQRj \
NAXUI_ORCA_SYSROOT=/tmp/naxui-orca-rt/root \
NAXUI_ORCA_SCENARIOS=overlay,widgets \
NAXUI_ORCA_ARTIFACT_DIR=/tmp/naxui-orca-current-2ef7859 \
  bash scripts/audit-linux-orca-a11y.sh
```

命令退出码 `0`。两个场景都以 `orca-a11y: status=pass` 结束：

```text
orca-a11y: status=pass scenario=overlay
orca-a11y: status=pass scenario=widgets
```

overlay 的 `results.txt` 为 50 行 PASS、0 行 FAIL；widgets 为
8 行 PASS、0 行 FAIL；两个 `failures.txt` 均为空。

## 断言矩阵

| 断言 | 结果 |
|---|---|
| 初始树不包含已关闭的 dialog/status；未打开 overlay 不暴露 | PASS |
| `Open dialog` 打开后模型 `modal=open`，焦点进入 dialog 的 `Save dialog` | PASS |
| Escape 关闭 dialog，焦点回到 `Open dialog`；关闭后 dialog 计数为 0 | PASS |
| popover 打开后暴露 `dialog 'Popover'` 与 `button 'Duplicate item'` | PASS |
| Escape 关闭 popover，模型 `popover=closed`，关闭后节点被剪除 | PASS |
| toast 打开后暴露 `status 'Draft saved'`，且 `liveRegion=true` | PASS |
| 对 `push button 'Dismiss'` 调用真实 AT-SPI `click` | PASS，`invoked=1` |
| action 后目标从 live AT-SPI 树移除 | PASS，`removed=1` |
| toast 模型 `toast=closed`，关闭后 `status 'Draft saved'` 计数为 0 | PASS |
| Orca 朗读 `Draft saved` 恰好一次 | PASS |
| 截图和 speech-dispatcher 音频非静音 | PASS |

关键 action 文本来自 `overlay/atspi-toast-dismiss.log`：

```text
atspi-action: app='overlay-app' frame='NaxUI Overlays' role='push button' name='Dismiss' actions=['click']
atspi-action: invoked=1
atspi-action: removed=1
atspi-action: PASS
```

## “只朗读一次”的精确证据

`overlay/orca-speech.log` 中 `SPEECH OUTPUT: 'Draft saved'` 恰好出现 1 次；
`results.txt` 的 `orca-speech-count-toast-announcement` 也记录为
`Draft saved occurred 1 time(s)`。`overlay/orca-debug.log` 还保留同一
toast episode 的 `object:announcement`／AT-SPI notification 路径，因此
这里证明的是 Orca 实际投递的一条语音，不是只看 AT-SPI JSON 里有一个
liveRegion 节点。

`overlay/audio-stats.txt` 为
`samples=5477070 duration=248.393s min=-30309 max=30308 nonzero=4240888`，
证明本次运行的 speech-dispatcher 音频 sink 确实产生了非静音 WAV。原始
`speech.wav`/`speech.raw` 体积约 11 MiB，未提交；上面的 Orca speech 行和
音频统计一起作为可复查的语音证据。

## 原始文件

- `overlay/results.txt`、`overlay/failures.txt`：overlay 断言汇总。
- `overlay/a11y-*.json`、`overlay/a11y-*.txt`：dialog/popover/toast 开与关的
  AT-SPI 语义快照。
- `overlay/focus-*.log`、`overlay/atspi-toast-dismiss.log`：真实 AT-SPI
  焦点和 action 记录。
- `overlay/orca-debug.log`、`overlay/orca-events.log`、
  `overlay/orca-speech.log`、`overlay/speechd-audio.log`、
  `overlay/speechd.out`：Orca 事件/语音和 speech-dispatcher 原始日志。
- `overlay/screenshot.png`：运行中的 820x900 overlay 截图。
- `overlay/app.log`、`overlay/openbox.log`、`overlay/outer.log`：
  应用、窗口管理器和总控日志。
- `widgets/`：同一基线的 widgets 回归证据（8/8 PASS、语义 role、焦点、
  Orca frame 朗读、截图和非静音音频统计）。
- `SHA256SUMS`：本目录已提交证据文件的校验和。

## 范围与限制

- 这是 Xvfb 模拟的 X11 seat，不是物理显示器或物理键盘；物理 Wayland
  seat、Wayland 键盘注入和其他读屏器仍未由本目录覆盖。
- 只验证 Orca 一个读屏器；不把本目录当成其他 Linux 读屏器的证据。
- 本目录覆盖 overlay 与 widgets 两个场景；不代表 counter/form 的所有
  Linux AT-SPI 行为。
- 语音证据是 Orca 文本输出和 speech-dispatcher 非静音音频统计，不替代
  人工听测。
