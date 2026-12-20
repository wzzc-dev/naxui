# NaxUI 生产级推进路线图

> 审计与推进基线：`main` / `3c49565`，2026-12-14；macOS 运行时证据更新至
> `docs/evidence/macos-p0-runtime-20261213-fixes/`，Windows 交互式 GUI 证据更新至
> `docs/evidence/windows-vm-20261213/`。
> 本文是源码级审计结论的落地版本：只把已有真实实现、测试或运行证据视为完成；计划项必须带验收标准，不以“接口存在”代替可用。

## 1. 当前定位与可用边界

NaxUI 是面向 Nax 语言的声明式、即时模式、值语义自绘 GUI 框架。`view()` 返回 `node_t` 树，事件更新 state/signal 后重建树，再执行 measure/arrange/paint；同一套核心可输出 Native、Web、WebView、headless 和 GPU 快照。

当前合理使用边界：

- **有条件可用**：Linux GTK3 多窗口内部工具、原型、受控环境桌面工具、Web/headless 辅助界面；X11/EGL 与 Cairo 回退仍是单窗口。
- **不应对外承诺**：通用生产级跨平台 GUI 框架、复杂多窗口桌面应用、完整无障碍生产环境、任意第三方主题/控件市场。
- **平台证据不均衡**：Linux 本机已有 GTK 双窗口、键盘 down/up、overlay/core 测试证据；macOS 有 Aqua/VoiceOver 证据；Windows 有 Windows 11 Console Session 1 的 counter/NVDA/UIA/WebView2 记录，以及 Windows 7 SP1 x86_64 QEMU TCG VM 的 window-state、多窗口、monitor/DPI 和 transformed click 交互证据。Windows VM 没有 UIA text nodes，D3D11 硬件不可用并回退 WARP/GDI；本文没有在当前 Linux 主机重新执行 Windows 主机证据，只按仓库证据目录、原始日志和截图引用。

## 2. 已落地能力

| 能力 | 状态 | 证据/边界 |
|---|---|---|
| 节点/样式/主题 | 已实现 | `core/core.n`；Astryx dark 为默认主题，已有 dark/light token、按钮 hover/pressed/focus ring |
| 布局 | 较完整 | column/row/grid/wrap、absolute/sticky、scroll、RTL、transform、min/max/basis/grow/shrink；共享核心测试覆盖较强；measure/arrange 对超过 32 层的树 fail-closed，`layout_depth_exceeded()` 可查询；递归 measure 已改为指针接收并消除按值 `node_t` 临时，深树帧开销从约 100,960 B/层降到 31,088 B/层。早期标量路径曾取 40 层；X-mode 行/网格帧在 macOS CI 的 40 层测试中仍触发 SIGSEGV 后，`2580e84` 将共享 guard 校准为 32，并对 column/row/grid 都保留边界测试 |
| 布局/绘制缓存 | 部分完成 | `core/layout.n` 有 256 个 root 布局结果、256 个 measurement、512 个 arranged subtree 缓存和 32768 项四路 leaf-box 缓存；key 含 path、子树 fingerprint、约束、viewport、clip 和 direction，leaf cache 只服务无子节点且 arranged box 也无子节点的路径。5000 叶单点编辑实测首次 5001 次 arrange、编辑后 5011 次，4991 个未改叶复用，原始证据见 [`docs/evidence/layout-leaf-cache-20261213/`](docs/evidence/layout-leaf-cache-20261213/README.md)。`core/paint.n` 有 128 槽根级有界 display-list 命令缓存，按整树/盒/上下文 fingerprint 命中，动画树 bypass；命令列表另有 32768 条总 retained-command 预算（递归计入 fallback），冲突/替换先扣旧项，单列表或插入超预算时拒绝但仍正常重放。`layout_box_signature` 在 arrange 后固化子树签名，避免 paint 每帧重建同一几何哈希。paint 另有 128 槽有界哈希缓存，在 `layout_epoch` 与 layout revision 匹配时复用最近一次布局的整树指纹，避免 hover/tooltip 等同一布局内重复重绘再次递归遍历；常规公开 paint 与跨 epoch 调用仍回退完整哈希。2026-12-13 起 opt-in `layout_tracked`/`*_scoped` 入口可按 `signal_scoped(scope, path, initial)` 只重算脏路径，2026-12-14 的 incremental prepare 只重建脏叶及其祖先键并暴露 `prepare_nodes`；`native/native.n` 的 `rebuild_window`/`relayout_window`/root-scroll/resize 已统一走 `layout_window_root` 的 tracked 入口，真实 Linux GTK/Xvfb smoke 达到 `full_walks=3 incremental_walks=1 full_nodes=3009 incremental_nodes=2 fallbacks=0 dirty_paths=1`，证据在 [`docs/evidence/native-tracked-relayout-20261214/`](docs/evidence/native-tracked-relayout-20261214/README.md)。未标记变化、缺失路径、结构 insert/delete、继承方向/context revision 仍回退整树；macOS/Windows native 运行时尚未单独取证 |
| 绘制 | 部分完成 | `core/paint.n` + `canvas_t`；Native/Web/GPU 多后端；阴影、渐变、离屏图层仍缺 |
| Linux 原生 transform | 已完成 | `native/transform.h` 与 `core/layout.n::node_transform_coeffs` 共用 1e6 定点 affine；GTK3+GtkGLArea、X11/EGL、Cairo 均对 shape/line/text/image 应用 CTM，hit 与 paint 使用同一坐标；`tests/smoke/transform_linux_smoke.sh` 真实验证 translate/rotate/scale/嵌套 transform 与 transformed button 点击。旋转 GL clip 是保守 AABB，不是精确旋转裁剪 |
| 基础控件 | 部分完成 | 约 30 余个构造器；无统一 Widget 基类；`widget_desc(kind)` 已注册 23 个控件（24 个 `widget_control_t` 枚举值，含 NONE），为 BUTTON/INPUT/CHECKBOX/SWITCH/SLIDER/SELECT/PROGRESS/RADIO/RADIO_GROUP/TREE/TREE_ITEM/RICH_EDITOR/ACCORDION_HEADER/SEGMENTED_ITEM/STEPPER/STEPPER_BUTTON/RATING/RATING_STAR/BREADCRUMB_ITEM/TAB/MODAL/POPOVER_PANEL/TOAST 提供 role/hit_target/focusable/editable/clickable/actionable；role/hit/layout/paint/tap/serialize 语义已消费描述符，measure/arrange 已收敛到 `widget_layout_family`/`widget_arrange_family`/`widget_intrinsic_family`，HTML 顶层展示已收敛到 `widget_render_family`，HTML role 与事件属性已由 `widget_desc`/`default_role` 驱动；仅 `<input type=checkbox>`、`<select>`、`<td>` 等原生语义标签保留标签级结构；高级控件有限 |
| 富文本/Markdown/SVG | 部分完成 | 真实实现与测试；SVG 为受限子集；Linux/Windows 原生 SVG 仍显式 unsupported |
| Overlay/Toast/Tooltip | 部分完成 | 真实布局/命中/绘制/AX/Web；普通 scrolled 根的 viewport 泄漏已在本轮修复 |
| Native 窗口 | 部分完成 | GTK3/GtkGLArea 已真实支持 id `0..15` 多窗口与每窗口 GL/纹理/事件隔离，Xvfb 双窗口 smoke 通过；Linux GTK/X11 已真实支持 maximize/restore/minimize/fullscreen/position/borderless（Xvfb + openbox smoke）；X11/EGL 与 Cairo 仍仅 id 0；macOS 26.3 arm64 Aqua 已用 `examples/window_state_probe` 逐项验证 maximize/restore/minimize/restore/fullscreen/position/borderless，borderless 冲突组合显式 fail-closed，pending mode 消除 minimize 状态竞态，证据在 `docs/evidence/macos-p0-runtime-20261213-fixes/`；Windows 7 SP1 x86_64 QEMU TCG VM 的真实 Session 1 已用同一 probe 通过 14/14 window-state 动作（maximize/restore/minimize/restore/fullscreen/move/borderless 和冲突 fail-closed），并完成双窗口多实例、独立计数与 close-one/last-close，证据在 `docs/evidence/windows-vm-20261213/post-fix/` |
| Monitor/DPI 枚举 | 部分完成 | Linux GTK/Gdk 与 X11/XRandR 1.5 已接入 `monitor_count/primary/geometry/workarea/scale_milli` 和窗口所属 monitor；真实 Xvfb + `GDK_SCALE=2` smoke 通过，证据在 `docs/evidence/linux-monitor-20261212/`。macOS `NSScreen` 已编译并在真实 Aqua 运行：count=1、primary=0、窗口 scale_milli=2000、frame 0,0 1920x1080、work area 0,30 1920x986，证据在 `docs/evidence/macos-p0-runtime-20261213-fixes/`。Windows 已接 `EnumDisplayMonitors`/`GetMonitorInfoW`，实现动态 per-monitor DPI awareness V2（`SetProcessDpiAwarenessContext` → `SetProcessDpiAwareness` → `SetProcessDPIAware` 的 Win7-safe 回退）、`WM_DPICHANGED`、逻辑 96-DPI client 语义、物理 DIB/D3D 渲染和鼠标/IME/UIA 坐标转换；新增 `nu_monitor_dpi`/`nu_window_dpi` 与 Windows probe，并用 `tests/smoke/win_dpi_smoke.c` 在 CI 覆盖 DPI 数学。Windows 7 SP1 x86_64 VM Session 1 的旧证据实测 count=1、primary=0、window_scale_milli=1000、1024x768、work area 0,0 1024x728 且与 Windows Forms 交叉核对，证据在 `docs/evidence/windows-vm-20261213/post-fix/monitor/`；真实多屏/mixed-DPI 运行时仍未验证 |
| 键盘输入 | 部分完成 | core 已有 keydown/keyup、modifier/repeat、shortcut 与焦点目标派发；Linux GTK/X11 已接原生 keyup 并通过真实 smoke；macOS Aqua 已用真实 HID 键盘逐项验证 keydown/keyup、repeat、Command+A 的 down/up 且 clicks=0，borderless 窗口也能成为 key window，证据在 `docs/evidence/macos-p0-runtime-20261213-fixes/`；Windows 11 Session 1 已有真实键盘/IME 输入与 framebuffer 截图证据，Win32 已接 `WM_KEYUP`/重复位/Win 键。Windows 7 SP1 VM 的键盘证据在 `docs/evidence/windows-vm-keyboard-20261213/`，但来自 `keybd_event`、repeat 为显式重复 keydown，且部分断言仍是 harness 问题；交互式 smoke helper 已改为 `SendInput`/`KEYBDINPUT` + `MapVirtualKeyW` 扫描码，VM 停止后尚未重跑，不能宣称 Windows down/up/repeat/Win parity 已完成 |
| Web | 部分完成 | Nax HTTP + HTML；普通 session 已默认 `127.0.0.1`，非 loopback 需显式 opt-in，HTML/session 有 CSP/`no-store` 等安全头；P0-7 已改成每响应 nonce，`style-src`/`script-src` 无 `'unsafe-inline'`，`script-src-attr 'none'`，图片错误走捕获委托；节点样式以 `data-nax-style` 外置到 nonce 保护的动态 stylesheet，`style-src-attr 'none'`，无内联 `style=""`，tooltip/popover 定位规则也写入同一 nonce sheet（P1 residual 已关闭）。真实 Chromium/Firefox/WebKit 的严格 CSP/样式定向套件 **154 passed / 2 skipped / 0 failed**（52+51+51；两项 Chromium-only safe-area skip）；同一 head 的全量三引擎为 **292 passed / 2 skipped / 0 failed**（Chromium 98/98、Firefox 97+1、WebKit 97+1，294 engine-cases）；Web smoke 通过；响应更新使用增量 DOM patch：兼容树原地同步；直接子节点带稳定 `data-key` 时按 key 复用、移动、插入和删除；无 key 子节点按位置消费同类型旧节点；keyed/unkeyed 混排的插入、删除和重排均原地 patch，只有重复 key 或根缺失才回退 `outerHTML`。此前主分支全量三引擎为 **277 passed / 2 skipped / 0 failed**（Chromium 93/93、Firefox 92+1、WebKit 92+1，279 engine-cases）；证据在 `docs/evidence/web-style-nonce-20261214/`、`docs/evidence/web-csp-nonce-20261213/`、`docs/evidence/web-keyed-diff-20261212/`、`docs/evidence/web-dom-patch-20261212/`、`docs/evidence/web-positional-patch-20261213/`、`docs/evidence/web-keycode-tokens-20261215/` 和 `docs/evidence/web-mixed-key-20261213/`（基线 223 passed 在 `docs/evidence/web-e2e-full-20261212/`）；Playwright WebKit 不等于真实 Safari |
| 桌面服务/WebView | 部分完成 | macOS 证据较完整；Linux 多项 fail-closed；Windows WebView2 已有 Session 1 真实窗口/IPC 证据，但 Windows 菜单、托盘、deep-link、recent、start-at-login 等 shell 服务仍是编译/静态或精确 fail-closed，不能据此声称全部桌面服务可用 |
| Linux 无障碍 | 部分完成（多选区写侧已完成） | AT-SPI 语义树/action/焦点/读值已有真实 pyatspi smoke；caret/selection 读侧已接通（多字节、反向选区、clamp、信号）。角色映射覆盖 dialog/menu/menuitem/alert/status/tablist/tab/table/row/cell/list/listitem/img/navigation/link/spinbutton/heading，并解析 `liveRegion`。2026-12-12 真实 Orca 的 counter/form/overlay/widgets 均 `status=pass`：Space/多选、隐藏 dialog/Popover、toast live region、widgets role/focus 和 combobox value 通知已通过；`AtkText::setCaretOffset`/`setSelection`/`removeSelection`/`addSelection`/`getNSelections`/`getSelection` 已实现并由真实 pyatspi 验证（多选区、重叠合并、按索引删除、容量 fail-closed），证据在 `docs/evidence/linux-atspi-multiselect-20261212/`。X11/Xvfb 与 Weston 嵌套 Wayland 客户端均已验证 AT-SPI tree/action/grabFocus/AtkText，Wayland 证据在 `docs/evidence/linux-wayland-atspi-20261212/`；Fcitx5 本地解包环境已通过 preedit/commit 与 AT-SPI value；2026-12-15 又用发行版 Orca 46.1 + speech-dispatcher 0.12 复验 overlay/widgets，toast 仅朗读一次且关闭后无残留，证据在 `docs/evidence/linux-orca-system-20261215/`；其他读屏器、系统级 Fcitx5 安装状态、物理 seat 和物理键盘注入未验证 |

## 3. 当前最严重的缺口

| 优先级 | 缺口 | 证据 | 影响 |
|---|---|---|---|
| P0 | 已完成：Windows 窗口管理/多窗口/DPI/transform 交互证据 | Windows 7 SP1 x86_64 QEMU TCG VM 的真实 Session 1 已提交 window-state 14/14、多窗口双实例、monitor/DPI 和 transformed click 日志、截图与 SHA-256；证据在 `docs/evidence/windows-vm-20261213/` | P0 证据项已完成；仍保留 Win7/UIA text unavailable、D3D11 硬件不可用、真实多屏/mixed-DPI 未覆盖等边界，不把这些 VM 限制写成三平台 parity |
| P1 | 已完成：Windows 窗口状态专属运行时证据 | `docs/evidence/windows-vm-20261213/post-fix/window-state/probe.out` 逐项覆盖 maximize/restore/minimize/restore/fullscreen/move/borderless 和冲突 fail-closed；`close-probe` 证明正常 `WM_CLOSE` exit 0；证据来自真实 Session 1 桌面 | 窗口状态验收已完成；仍需在真实硬件/多屏环境覆盖 mixed-DPI、Win11 与 UIA text 边界 |
| P1 | Windows keyup/repeat/shortcut parity 仍缺完整运行时证据 | macOS Aqua 已逐项验证 keydown/keyup、repeat、Command+A，证据在 `docs/evidence/macos-p0-runtime-20261213-fixes/`；Windows 11 Session 1 已有真实键盘/IME 输入与 framebuffer 截图，Win32 已接 `WM_KEYUP`/重复位/Win 键；Windows 7 SP1 VM 有一次 `keybd_event` 证据，但 repeat 是显式重复 keydown，且 text/Win-no-text 仍有 harness 失败。`tests/smoke/windows_gui_helpers.ps1` 现在使用 `SendInput`/`KEYBDINPUT` + `MapVirtualKeyW`，尚未在可用 Windows 桌面重跑 | 不能证明同一控件在 Windows 与 Linux/macOS 的 down/up/repeat/shortcut 行为一致 |
| P1 | 多显示器/DPI 契约仍不完整 | Linux 已完成枚举与 scale 运行时验证；macOS 已完成单屏 `NSScreen` 运行时验证（scale=2000、1920x1080、work area 0,30 1920x986）；Windows 已实现 per-monitor V2/逻辑坐标转换并通过 strict COFF 编译和确定性 DPI 数学 smoke，但真实多屏/mixed-DPI 运行时未验证 | Windows 高分屏/多屏布局，以及所有平台的真实多屏 hotplug/mixed-DPI 仍不可对外承诺 |
| P1 | Windows transform 交互已通过，portable 仍降级 | `native/win32.c` 已实现固定点 CTM、局部 clip、逐像素逆变换和 transformed 文本 mask；Windows VM 的真实 transformed click 已命中两次、original-only miss 不计数、第二次 click 像素变化，证据在 `docs/evidence/windows-vm-20261213/post-fix/transform/`；`native/portable.c` 仍返回 0 | Windows Win32/DIB 的交互式 hit/paint 一致性已通过；D3D11/D2D 与 GDI 文本路径的独立 parity、portable 降级仍不能对外承诺 |
| P1 | 已完成：布局深树 fail-closed | `core/layout.n` 对 measure/arrange 超过 32 层的树停止递归并返回空盒，`layout_depth_exceeded()` 暴露状态；递归 measure 改为指针接收，常见嵌套列测量成本从约 100,960 B/层降到 31,088 B/层；递归 arrange 也改为指针接收，并把 `arrange_dispatch` 的 column/card 快路径与其余 kind 分离，常见列 arrange 路径从约 163 KiB/层降到 75,744 B/层，row/grid 保守预算 93,504 B/层。早期标量路径的 40 层 guard 在 macOS arm64 上曾验证 40 层通过、41 层拒绝；但 X-mode 行/网格帧在同一边界仍触发 CI SIGSEGV，`2580e84` 因此将共享 guard 校准为 32，并为 column/row/grid 都保留边界测试。静态 arm64 对象帧测量见 `docs/evidence/layout-depth-guard-20261214/` 与 `docs/evidence/linux-layout-frame-opt-20261214/` | 不再以进程栈溢出收场；当前契约由共享测试钉住为 `layout_max_depth() == 32`：32 层 fixture 通过，33 层被 fail-closed 拒绝且无 SIGSEGV；40 层数据作为被 32 层上限取代的历史证据保留 |
| P2 | Linux AT-SPI 其他读屏器/物理 seat 覆盖 | 多选区 `addSelection`/`getNSelections`/`getSelection` 已实现并通过 X11/Xvfb 真实 pyatspi smoke；Weston 13 + `GDK_BACKEND=wayland` 下 tree/action/grabFocus/AtkText 已真实 PASS，证据在 `docs/evidence/linux-wayland-atspi-20261212/`；Fcitx5 本地解包环境已通过 preedit/commit/AT-SPI value，发行版 Orca 46.1 已在 2026-12-15 复验 overlay/widgets；系统级 Fcitx5 安装状态、其他非 Orca 读屏器、物理 seat 和物理键盘注入仍未验证 | Wayland 客户端的 AT-SPI 路径、本地 Fcitx5 引擎和系统 Orca overlay/widgets 已证明；读屏器矩阵、系统 Fcitx5 安装状态和物理 seat 仍未覆盖 |
| P2 | scoped dirty-path + incremental prepare 的 native 平台矩阵待补 | `core/layout.n` 的 `layout_tracked`/`*_scoped` 入口可按 `signal_scoped(scope, path, initial)` 只重算脏路径；incremental prepare 进一步只重建脏叶及其祖先键，未标记/越界/结构变化/继承方向变化等场景全部回退整树；`native/native.n` 已把 `rebuild_window`/`relayout_window`/root-scroll/resize 统一到 `layout_window_root`，Linux GTK/Xvfb 真实窗口 smoke 通过 | 共享 core 12 项 scoped + 3 项 incremental prepare 用例和 Linux 真实窗口已通过；macOS/Windows native 运行时、每次 signal 写入 scope/path 的正确性仍未覆盖，生产环境的跨平台收益尚未落地 |
| P1 | 已完成：Widget 描述符已收敛 serialize 与 HTML render 路由 | `widget_desc(kind)` 已注册 23 个控件（24 个枚举值含 NONE），并由 role/hit-test/layout/paint/tap 消费；`widget_action_t` 让 BUTTON/CHECKBOX/SWITCH/RADIO/SELECT/SEGMENTED_ITEM/ACCORDION_HEADER/STEPPER_BUTTON/RATING_STAR 的 tap 通过统一 action 路由。measure 已通过 `widget_layout_family`/`widget_intrinsic_family` 收敛，arrange 已通过 `widget_arrange_family` 收敛；HTML serialize 的 role、toast live-region role 和 control 事件属性已消费 `widget_desc`/`default_role`，`widget_render_family` 已收敛 HTML 顶层展示路由；`serializer` 5/5 覆盖注册控件、结构 fallback、labelled group、alert 和 descriptor 事件属性 | 新控件不再需要改 a11y role/control event 分支或复制顶层 render kind cascade；原生语义标签仍由各自 renderer 保持 |
| P2 | 测试/文档漂移 | README 本轮已接近真实数字，但仍需每次 CI 后同步 | 使用者误判能力 |
| P2 | 已完成：Web 混合 key 的结构变化不再整树回退 | 兼容树已原地 patch；带稳定 `data-key` 的直接子树已按 key 复用并支持重排/插入/删除；无 key 子节点按位置消费同类型旧节点；keyed/unkeyed 混排的插入、删除和类型不匹配均原地 patch，只有重复 key 或根缺失回退 `outerHTML`。证据在 `docs/evidence/web-mixed-key-20261213/` | 混合 key 与未 key 大列表插入/删除不再重建整棵树；未 key 列表中间插入仍可能改变后续未 key 节点身份，需要稳定身份时应使用 `data-key` |

## 4. 生产级任务清单

### P0：先让框架“可用且不误导”

| 任务 | 状态 | 解决方案 | 验收标准 | 工作量 | 风险 |
|---|---|---|---|---|---|
| 普通根 viewport 泄漏 | 已完成 | `layout_scrolled_in_viewport` 保留 viewport，调用内部 arrange 而不是清空 viewport 的 `layout_scrolled` | `tests/overlays/overlays.n` 20/20，新增 scrolled-root viewport 用例通过；真实 native scrolled popover 不再越界 | S | 全局 layout 状态仍可能被其他入口污染 |
| Linux 多窗口 GL/texture 隔离 | 已完成 | `native/shim.c` 每窗口独立 GTK window/GL area/IM context，`native/gl.c` 每窗口独立 surface/context/queue/texture/VBO/program | `tests/smoke/multiwindow_linux_smoke.sh` 在 Xvfb 下打开两窗口、截图、关闭 A 后 B 像素不变、关闭 B 后退出 0；CI 正向 marker + smoke | L | X11/EGL 与 Cairo 仍单窗口，GTK 才有多窗口 |
| Web 默认 loopback + 安全头 | 已完成 | 普通 session 默认 `127.0.0.1`，`NAXUI_WEB_BIND_ADDR` 显式覆盖；非 loopback 需 opt-in；HTML/session 统一 CSP/`no-store`/XFO/Referrer-Policy/Permissions-Policy；P0-7 每响应 nonce、无 `unsafe-inline` script/style、`script-src-attr 'none'`、`style-src-attr 'none'`、样式属性外置、图片错误捕获委托 | `tests/smoke/web_smoke.sh` 通过（含外部化样式断言）；真实三引擎严格 CSP/样式定向 **154 passed / 2 skipped / 0 failed**（Chromium 52/52、Firefox 51+1、WebKit 51+1），全量三引擎 **292 passed / 2 skipped / 0 failed**（98+97+97，2 skip），均无页面控制台错误（过滤 Playwright 截图器注入样式告警）；Web DOM patch 全量回归保留主分支此前 **277 passed / 2 Chromium-only skipped / 0 failed** 基线 | S | 未加 COOP/COEP；Playwright WebKit 不等同真实 Safari |
| Windows Web auth 私密文件 DACL | 已完成 | `web/secure_private.windows_amd64.n` + `web/win32_secure.c` 在创建目录/临时文件时应用受保护 DACL，仅当前进程用户、`LOCAL SYSTEM`、`Administrators`；替换已有对象时移除继承 `Users` ACE；失败关闭并删除临时文件 | `tests/smoke/web_auth_acl_windows.ps1` 由 Windows CI 原生 NTFS 测试验证：目录/两个文件 DACL 仅允许三 SID、无继承 ACE、无 `.tmp-*` 残留、第二个标准本地用户读取被拒绝；原始 `icacls`/stdout/stderr 随 artifact 上传 | M | 仍为单进程数据目录；未覆盖安装器托管服务账户或域 ACL |
| 核心 keydown/keyup/shortcut | 部分完成 | core 增加 `key_ev_t`、焦点派发、modifier/repeat、shortcut；`keyUp` 只在目标有 up handler 时派发，up-only 焦点也保留 keydown token；Linux GTK/X11 已通过真实 smoke；macOS Aqua 已用真实 HID 逐项验证 keydown/keyup/repeat/Command+A down/up 且 clicks=0；Win32 已接线；Windows 交互式 helper 已从窗口消息换成 `SendInput`/`KEYBDINPUT`，并保留显式重复 down 注入 | `tests/keyboard/keyboard.n` 8/8；`tests/smoke/keyboard_linux_smoke.sh` 在 GTK 与 X11 下均 down/up、`clicks=0`；macOS 证据在 `docs/evidence/macos-p0-runtime-20261213-fixes/`；Windows 仍需在真实 Session 1 重跑 `SendInput` helper 的 keyup/repeat/Win 键逐项断言 | M | Windows 的 down/up/repeat/Win 键 parity 仍缺；`SendInput` 只证明注入路径，不证明硬件 autorepeat |
| 窗口状态/位置/全屏/边框 API | Linux、macOS 与 Windows VM 已完成运行时验证 | `window_spec_t` 增加 `x/y/mode/borderless`；新增 `set_window_mode/window_mode/set_window_position/window_position_known/window_x/window_y/set_window_borderless/window_borderless`；Linux GTK 走 `gtk_window_*`，Linux X11 走 `_NET_WM_STATE`/`XIconifyWindow`/`XMoveWindow`/`override_redirect`；macOS 走 `NSWindow` `zoom:`/`miniaturize:`/`toggleFullScreen:`/`setFrameOrigin:`/style mask；Windows 走 `ShowWindow`/`SetWindowPos`/`WS_POPUP`/`WINDOWPLACEMENT`/`WM_GETMINMAXINFO` | Linux smoke 已在 Xvfb + openbox 下分别跑 GTK 与 X11：maximize/restore/minimize/fullscreen/position/borderless 全部通过；macOS Aqua probe 已验证 maximize/restore/minimize/restore/fullscreen/position/borderless，borderless 冲突显式失败，证据在 `docs/evidence/macos-p0-runtime-20261213-fixes/`；Windows 7 VM Session 1 probe 已验证同一组动作与冲突 fail-closed，证据在 `docs/evidence/windows-vm-20261213/post-fix/window-state/` | L | 真实硬件多屏/mixed-DPI 与 Win11 仍未覆盖；Wayland 下 position/borderless 语义不同 |
| macOS/Windows 窗口状态真机 smoke | 已完成（Windows 为真实 Session 1 VM） | 复用 `examples/window_state_probe`，在 macOS Aqua 与 Windows Session 1 分别验证 maximize/minimize/restore/fullscreen/position/borderless，并断言冲突组合显式失败 | macOS：`docs/evidence/macos-p0-runtime-20261213-fixes/`；Windows：`docs/evidence/windows-vm-20261213/post-fix/window-state/probe.out` 的 14 项矩阵、原始日志和截图，close 均 exit 0 | M | Windows VM 为 Win7/QEMU TCG，不能替代真实硬件多屏和 D3D11 矩阵 |
| 多显示器/DPI 契约 | Linux、macOS 与 Windows VM 单屏已验证；真实多屏待验证 | 新增 `monitor_count/primary/monitor_info/window_monitor/window_scale_milli`、Windows `nu_monitor_dpi`/`nu_window_dpi` 与 `nu_monitor_*` ABI；Linux 优先 Gdk，X11/EGL 走 lazy XRandR 1.5，无法枚举时明确返回 0；Windows 枚举 `HMONITOR`/work area/DPI，动态加载 DPI API，使用 per-monitor V2 与逻辑 client/物理 render 坐标；macOS 用 `NSScreen`/`visibleFrame`/`backingScaleFactor`。工作区在 XRandR 下不伪造 dock inset | Linux `tests/smoke/monitor_linux_smoke.sh` 的 GTK 1x、GTK 2x、X11 1x 全部 PASS；macOS Aqua count=1、primary=0、scale=2000、1920x1080、work area 0,30 1920x986 全部 PASS；Windows VM count=1、primary=0、scale=1000、1024x768、work area 0,0 1024x728 全部 PASS，证据分别在 `docs/evidence/macos-p0-runtime-20261213-fixes/` 与 `docs/evidence/windows-vm-20261213/post-fix/monitor/`。新增 Windows DPI 数学 smoke 在 CI 运行，strict COFF 编译通过；上述 VM 证据未运行 per-monitor V2/mixed-DPI | L | 真实多屏 hotplug/mixed-DPI 未覆盖；Windows VM 的 Win7 路径没有真实 GetDpiForWindow/WM_DPICHANGED 运行时证据 |

### P1：核心能力补齐

| 任务 | 状态 | 解决方案 | 验收标准 | 工作量 | 风险 |
|---|---|---|---|---|---|
| 事件冒泡/捕获/拦截 | 已完成 | `core/core.n` 增加 `propagation_t`、`on_click_capture`/`on_click_bubble`、通用 `on_event_capture`/`on_event_bubble`、`capture_at`/`bubble_at`/`dispatch_path` 和 `tap_at`；命中、原生指针和 Web `data-click` 都走同一路径，`stop()` 可在任意阶段拦截，无效路径 fail-closed。新增值语义 `pointer_capture_t`、pointer down/up/cancel、wheel、focus/blur；Native 按下建立 capture，拖拽/抬起回到 press target，窗口失焦发 pointer_cancel 并按显式焦点派发一次 blur；原生点击优先命中最深可点击祖先，非可点击 tooltip 子节点不会吞掉祖先 click | `tests/events/events.n` 20/20 覆盖顺序、target/ancestor 拦截、无效路径、禁用祖先、原生 tap、pointer capture、wheel、focus transition、窗口焦点丢失 blur 一次与最深可点击目标；`tests/web/e2e/event-model.spec.js` 在 Chromium/Firefox 8/8 覆盖 pointer/wheel/focus；Linux GTK/X11 Xvfb 真实 `xdotool` 点击 PASS，证据在 `docs/evidence/linux-event-propagation-20261212/` | M | Web 仍无跨请求 pointer capture，key 未全量映射；多指只跟踪最近一次 press target |
| Windows/portable transform | Windows 交互式 hit/paint 已通过，portable 未实现 | Linux GTK/X11/Cairo 与 Windows Win32/DIB 都已接 1e6 定点 affine；Windows 对 rect/stroke/line/image/text 做逆变换采样并保存局部 clip+CTM；portable 保持 identity 契约。Windows VM 已用真实 transformed click 验证命中与像素 repaint；D2D/D3D 与 GDI 文本路径仍需分别验证 | Windows numeric smoke 全过；Windows DIB 640×560 快照的 translate/rotate/scale/嵌套/按钮像素断言通过；`docs/evidence/windows-vm-20261213/post-fix/transform/` 证明两次 transformed click 命中、original-only miss 不计数、第二次 click 像素变化；portable `nu_transform_supported()==0` 有 CI 契约 | L | DIB 逆变换逐像素成本、文本 mask 上限、D2D/D3D 与 GDI 路径差异 |
| GL/GPU 容量诊断 | 已完成 | 四类队列累计 dropped count、首次 stderr 报告、退出汇总；容量仍固定 | `tests/smoke/gpu_capacity_smoke.sh` 覆盖 SHAPES/TEXTS/IMAGES/CLIPS，CI 运行；仍为进程级、非 per-window、单线程假设 | S/M | 超限仍会少画，后续可改为可配置容量/分批 |
| Linux AT-SPI caret/selection | 已完成（多选区） | 读侧 caret/anchor/selection 已接入 AT-SPI，UTF-8 字节转 Unicode 字符偏移，越界 clamp，发 `text-caret-moved`/`text-selection-changed`；写侧 `setCaretOffset`/`setSelection`/`addSelection`/`removeSelection`/`getNSelections`/`getSelection` 已实现，支持最多 16 个选区、重叠合并、按索引替换/删除和容量 fail-closed | `bash tests/smoke/atspi_smoke.sh` 在真实 GTK+AT-SPI 下 PASS：多字节 `你好🙂B`、反向选区、空/全选、inactive、信号、两选区追加/重叠/删除/空范围；Orca counter/form/overlay/widgets 均 `status=pass`；`tests/smoke/wayland_atspi_smoke.sh` 在 Weston 13 + `GDK_BACKEND=wayland` 下验证同一组写侧。证据在 `docs/evidence/linux-atspi-multiselect-20261212/`、`docs/evidence/linux-atspi-write-20261212/`、`docs/evidence/linux-orca-counter-form-20261212/`、`docs/evidence/linux-overlay-ax/` 和 `docs/evidence/linux-wayland-atspi-20261212/` | M | X11/Xvfb 与嵌套 Wayland 已覆盖；系统级 Fcitx5、其他读屏器、物理 seat 和物理键盘注入未验证；选区上限 16 |
| Linux opt-in soft-CPU runtime transport | 部分完成（GTK/Cairo damage-region 传输 + grayscale-AA text/raster） | `NAXUI_RENDER_BACKEND=soft` 只在 Linux GTK3 + GtkGLArea 与 X11 Cairo（`NAXUI_NATIVE=cairo`）接受；`auto`/`reference` 保持原路径。GTK3 保留 CPU shadow，用 `glTexSubImage2D` 把 damage rect 传入单纹理后再画一个完整 quad，capability=1，`partial_transfer_frames` 只在异步 GL draw 成功后计数，`partial_present_frames` 保持 0；X11 Cairo 将裁剪后的 damage rect 拷入 retained surface 并呈现这些 damage clip，capability=2，transfer/present 计数在 flush 成功后递增。无效 rect、resize/expose、context 失效或 partial 失败强制完整帧回退/重传并唤醒重绘；GTK pending damage 最多合并 3 个不同 rect。paint-only 固定尺寸 `update_frame` 与 binding 更新保留 layout epoch、仅 reset paint hash cache，从而支持 retained damage；composited-list scroll 仍不支持。无效 selector、`NAXUI_NATIVE=gl`/`x11`、GTK 缩放、缺 display 和 unsupported host/snapshot 仍 fail-closed；离屏快照直接写 premultiplied ARGB PNG。2026-12-20 soft AA/text 切片增加 signed text-bitmap origin 以保留 bold-italic ink 的左/上溢出，修正 legacy rich bold 权重为 700；transformed rect/圆角/stroke/line/clip 使用确定性 4×4 coverage AA，整数对齐 rect/clip 走 crisp fast path；平台整形/栅格后的整段文本 bitmap 有有界缓存和 raster/blit/composite 计数，并明确不是 glyph atlas | `tests/smoke/soft_window_linux_smoke.sh` 实测原图 28,800 RGB parity、独立 text fixture 在 grayscale AA (`rgba=none`) 下 `0/64,800` RGB mismatches 与一致覆盖 (`ink=4530 partial=2874`)、五类 fail-closed、GTK/Cairo gate close、真实窗口 resize→unmap/map parity，以及 `soft_damage_probe` 的初始完整帧、paint-only `update_frame` damage、binding damage 与 unmap/map expose 完整帧回退（capability 1/2、transfer/present 计数和截图差异/parity）；`soft_text_probe` PASS 并验证真实平台文本与缓存计数；`suite_paint2` 82/82、`suite_paint` 22/22、`suite_layout` 29/29；Linux CI 构建/上传 text snapshot 与 damage probe，并保存独立 text smoke 产物 | M | 文本 parity 只覆盖 opaque white Latin plain/styled/bold-italic fixture 与受控 grayscale AA；整段 bitmap 缓存不是 glyph atlas。仍有 GTK 完整 quad（非真正 GPU partial present，`partial_present_frames=0`），未承诺 Cairo LCD subpixel/一般 AA parity、性能阈值、通用 CPU 后端、macOS/Windows 或 X11 EGL/多窗口/高缩放 soft 路径 |
| 布局/绘制增量或缓存 | 部分完成（整树缓存 + 路径键测量缓存 + 叶级路径复用 + scoped dirty-path + incremental prepare + native 已接线；macOS/Windows native runtime 未取证） | plain/metric/rich 文本测量使用 512 槽有界缓存；`core/layout.n` 新增 256 root/32768 path-keyed measurement/512 arranged subtree 缓存、32768 项四路 leaf-box 缓存和 64 项测量探针上限；叶节点按 path + subtree fingerprint + constraints/viewport/clip 命中，单叶内容编辑时未改兄弟不再重新 arrange，仍保留整树 fingerprint 作为正确性门禁。`core/paint.n` 新增 128 槽根级命令缓存、32768 条总 retained-command 预算和 128 槽 layout-epoch 整树哈希缓存；动画树 bypass，主题/字体/hook revision 整体失效，`reset_text_cache()` 也会递增布局 revision；floating 与 z-index 已进入对应缓存键。2026-12-13 新增 opt-in `layout_tracked`/`layout_scrolled_tracked`/`layout_viewport_tracked`/`layout_scrolled_in_viewport_tracked` 与 `*_scoped` wrapper，按 `signal_scoped` 只 rehash 脏路径；未标记变化、generation-only、缺失路径、未标记结构插入、context revision 等均回退整树。2026-12-14 的 incremental prepare 在 tracked/scoped 路径上只重建脏叶及其祖先键，结构 insert/delete 与继承方向变化仍强一致回退；`layout_cache_stats()` 暴露 `prepare_nodes` 以验证不遍历整树。`native/native.n` 的 `rebuild_window`/`relayout_window`/root-scroll/resize 已统一到 `layout_window_root`，Linux GTK/Xvfb 真实窗口 smoke 为 `full_walks=3 incremental_walks=1 full_nodes=3009 incremental_nodes=2 fallbacks=0 dirty_paths=1`，证据在 `docs/evidence/native-tracked-relayout-20261214/` | `tests/tests.n` 122/122，含 48 项文本/布局/绘制缓存用例（文本 4 项 + layout/paint/hash 29 项，其中叶级路径复用 4 项 + scoped dirty-path 12 项 + incremental prepare 3 项）。layout 2 万节点重复基准 `root_hits=20/root_misses=1`；5000 叶单点编辑：`measure_calls=2`、`measure_hits=9999`、`measure_size=5003`，全量 `full_nodes=5001`，scoped 增量 `incremental_nodes=2`、`fallbacks=0`、`dirty_paths=1`；20k 首次布局 `measure_calls=20001`、`arrange_calls=20001`；现有 25 套件 **423/423** 全过；Linux 真实 native 窗口已通过；仍需补 macOS/Windows tracked relayout 运行时和每个 signal 写入 scope/path 的正确性验证 | XL | 直接映射/四路组相联冲突会覆盖或淘汰；值结构树与整树缓存的失效正确性；paint 缓存需要防止动画/资源状态被冻结；命令预算按条数而非字节精确计量；路径表 32768 项满后静默 miss；native 接线必须保证每个 signal 写入都带正确 scope/path |
| 统一 Widget 描述符 | 部分完成（语义/事件/render 已收敛） | 已新增 `widget_control_t`/`widget_desc_t` 与 `widget_desc(kind)` 作为控件语义契约；23 个控件（24 个枚举值含 NONE）已注册 role/hit_target/focusable/editable/clickable/actionable，`default_role()`、hit-test、layout focus/editable、paint button 和 tap action 已消费描述符。`widget_action_t` 统一 CLICK/CHANGE/SWITCH/RADIO/SELECT/RANGE/ACCORDION 路由，CHECKBOX 等控件不再依赖散落的 kind 分支；`widget_layout_family`、`widget_arrange_family`、`widget_intrinsic_family` 已分别收敛 measure 与 arrange 路由，`widget_render_family` 已收敛 HTML 顶层展示路由；HTML serialize 的 role/事件属性已消费描述符 | `tests/tests.n` 122/122，含 9 项 descriptor/action/family 用例；`tests/web_layout_primitives/serializer/serializer.n` 5/5 覆盖注册控件、结构 fallback、labelled group、toast alert 和 descriptor 事件属性 | L | 无统一 Widget 基类；原生语义标签结构仍由各 renderer 保持 |
| Web SSR 状态保持 + 增量 DOM patch + keyed diff | 已完成 | `send()` 先快照 activeElement/caret/selection/scroll；`applyRenderedHtml()` 在结构兼容时原地同步文本/属性/表单状态并保留运行时绑定；直接子节点含稳定 key 时 `patchKeyedChildren()` 按 key 复用/移动/插入/删除，无 key 子节点按位置消费同类型旧节点，混排结构不再整树回退；双方都无 key 时 `patchPositionalChildren()` 按位置复用重叠节点、插入/删除剩余节点，单个节点类型不兼容时只替换该子树；仅重复 key 或根缺失回退，patch 成功时保留真实滚动位置 | `web.spec.js` 覆盖 root/style identity 不变、`__naxuiPatchStats` 无 fallback、未 key 插入/删除原位 patch、无服务端控制时 scrollTop 保持、input 焦点/光标、rich editor 选区，以及 keyed reorder/insert/delete、混合 keyed/unkeyed 插入/删除/类型不匹配的节点身份、焦点和滚动保持；Chromium 26/26、Firefox 25+1、WebKit 25+1（本地 libevent 目录）；证据在 `docs/evidence/web-keyed-diff-20261212/`、`docs/evidence/web-dom-patch-20261212/`、`docs/evidence/web-positional-patch-20261213/` 和 `docs/evidence/web-mixed-key-20261213/` | L | 重复 key 仍回退；未 key 列表中间插入可能改变后续未 key 节点身份；Playwright WebKit 不等于真实 Safari |
| 资源管理/异步图片 | 部分完成 | Native 的路径图片解码已有进程级有界 LRU（默认 8 项/64 MiB）、字节/项数淘汰、超预算 transient ownership、统计和清空；失败解码不污染缓存。新增 `naxui_image_retain()` 引用计数：保留条目在淘汰/清空时转为 retired，最后一次 release 才释放，全部保留时新解码回退 transient。原生 C 新增有界 `naxui_image_prefetch()`/`poll()`/`acquire()`/`async_cancel()`/`async_clear()` 异步 API（最多 16 个请求槽、优先级、重复路径合并、取消和 clear；worker 只生成 owned 像素，import 后才进入缓存）。native renderer/UI 已接线：Linux GTK/X11/GL、Win32/DIB 和 macOS `nu_image()` 都先 `acquire()`，加载中绘制 placeholder，完成通过进程级 `nu_image_version()` 标记 dirty；GPU/Cairo 离屏路径仍同步 `naxui_image_decode()`。macOS completion hook 额外 post paint wake。Linux/Windows 没有跨线程 UI wake，但 `nu_poll()` 非阻塞且 `nu_wait_idle()` 立即返回，native loop 在 16ms coroutine idle fallback 后重查 image version；macOS 的 100ms→1s idle timeout 不是 Linux/Windows 的延迟保证。缓存仍为进程级 | `tests/fuzz/image_cache_test.c` 和 `tests/fuzz/image_async_test.c` 在 ASan/UBSan 下覆盖命中、LRU、预算、transient、禁用、失败保持、retain/retired/清空、pinned 饱和回退，以及真实 PNG 的 prefetch/poll/acquire、queued/ready/running 取消、重复合并、槽位上限和 clear；`tests/tests.n` 122/122、`visuals` 21/21、`rtl_transform` 13/13、`overlays` 20/20；证据在 `docs/evidence/resource-lifecycle-20261213/`、`docs/evidence/resource-lifecycle-refcount-20261213/` 与本轮 sanitizer 日志 | M | 仍是单线程进程缓存；每窗口 texture cache 独立；大图 transient 路径未做异步预取；Linux/Windows 的最终重绘依赖 16ms idle poll，且本机未做真实 GUI 取证；GPU/Cairo 离屏未接异步 |

> 异步图片补充（2026-12-15）：失败路径有有界自动重试（默认 3 次、250 ms 指数退避、4 s 上限）、显式 `naxui_image_async_retry()` 和可调策略；worker 首次初始化串行化且失败可重试。GPU/Cairo 离屏路径仍由 `gpu/shim.c` 的 `nu_gpu_image()`/`draw_cairo_image()` 同步调用 `naxui_image_decode()`，不声称异步。

### P2：完整度与工程化

| 任务 | 状态 | 解决方案 | 验收标准 | 工作量 | 风险 |
|---|---|---|---|---|---|
| 主题/状态样式补齐 | 部分完成 | 把 hover/focus/disabled/pressed 统一到 token；补阴影/outline/渐变 | 所有基础控件状态截图/测试一致；主题切换无硬编码色 | M | 视觉回归基线维护 |
| 动画时间线/取消 | 部分完成 | `anim_t`/`color_anim_t` 已支持 delay、有限 repeat、normal/reverse/alternate/alternate-reverse、pause/resume、cancel 和 reduced-motion 直接落到终值；Web 同步序列化 delay/count/direction/paused；仍无任意多关键帧 authoring API | `visuals` 21/21 覆盖时间线边界、暂停后不活跃、恢复位移、取消、reduced motion 和 HTML 序列化；动画活动检测保持为无状态树遍历，避免 Nax 编译器在 Linux CI 上因 retained motion memo 膨胀而 OOM；`tests/tests.n` 122/122 | M | 时钟/帧同步；宿主恢复暂停动画时仍需显式 request_frame |
| 文档/测试数字同步 | 部分完成 | CI 生成测试矩阵并在 README 校验 | 文档数字与 CI 一致；脚本可自动更新 | S | 多平台计数差异 |
| 浏览器/平台真机回归 | 部分完成 | Playwright Chromium/Firefox/WebKit 已全量复跑 **292 passed / 2 skipped / 0 failed**（Chromium 98/98、Firefox 97+1、WebKit 97+1，294 engine-cases）并留存 `docs/evidence/web-keyed-diff-20261212/`、`docs/evidence/web-dom-patch-20261212/` 与 `docs/evidence/web-keycode-tokens-20261215/`；基线 223 passed 在 `docs/evidence/web-e2e-full-20261212/`；真实 Safari 仍缺；Windows 窗口状态/多窗口/monitor/DPI/transform 已在真实 Session 1 VM 通过，证据在 `docs/evidence/windows-vm-20261213/`；macOS 窗口状态/键盘/monitor smoke 已完成 | 每个浏览器/平台有可复现命令、原始日志和证据目录 | L | 环境/凭据/硬件 |
| 崩溃/日志/性能工具 | 部分完成 | 统一错误边界、日志等级、帧时间/内存采样 | 故障可诊断；基准可重复 | M | 跨平台后端差异 |

### P3：高级能力

- Touch/gesture、原生文件拖放、Linux 菜单/tray/通知/deep link、Windows GPU glyph atlas、WASM/browser runtime、主题包与组件市场。
- 这些能力不应在 P0/P1 前抢占资源；WASM 已有独立可行性报告，但不能作为近期生产阻塞项。

## 5. 分阶段路线图

### 阶段 0：基线与 P0 修复（已完成）

- 目标：让已承诺的能力不再 fail-closed，先消除安全与正确性风险。
- 任务：普通根 viewport、Linux 多窗口、Web loopback/安全头、核心 key 事件；补齐对应测试。
- 交付：可重复的 Linux 基线测试、Web smoke、多窗口真实运行日志、key 事件测试。
- 完成判断：viewport、Linux GTK 多窗口、Web 默认安全、Linux key 桥接、Linux GTK/X11 窗口状态和 Windows Session 1 VM 的窗口状态/多窗口/monitor/DPI/transform 交互证据均已有真实测试/运行日志；剩余项属于 P1/P2 的 parity、mixed-DPI、UIA text 和硬件矩阵，不再把 P0 描述为阻塞。

### 阶段 1：窗口与输入核心（当前）

- 目标：补齐窗口状态/位置/DPI/多显示器 API；统一 keyboard/IME/focus/shortcut。Linux 的 monitor/scale 契约已完成单屏与模拟 2x 验证，macOS 已完成 Aqua 窗口状态/键盘/monitor 单屏验证，Windows 已完成 Session 1 VM 的窗口状态/多窗口/monitor/DPI/transform 验证，真实多屏仍是后续项。
- 依赖：阶段 0 的多窗口与 key 事件契约。
- 交付：三平台窗口 API、Linux/macOS/Windows VM 真实验证、输入法回归；Windows 硬件/多屏矩阵仍待补。
- 并行：窗口 API 与 DPI 枚举可分平台并行；事件迁移需在 key 契约稳定后做。

### 阶段 2：渲染与布局一致性

- 目标：transform 跨平台一致、容量诊断、增量布局/绘制缓存（容量诊断已完成；文本测量、整树 layout、叶级 path 复用、paint 命令缓存、signal 级 scoped dirty-path 与 incremental prepare 已实现，native 的 rebuild/relayout/scroll/resize 已接入 tracked 入口；macOS/Windows native 运行时仍待补；Linux native transform 已有三种后端的像素/点击证据；Windows Win32/DIB 已实现数值与离屏快照覆盖，交互式点击仍待补；portable 保持 fail-closed identity）。
- 依赖：阶段 1 的窗口/DPI 坐标契约。
- 交付：跨平台 fixture、性能基准、容量诊断、缓存失效测试。

### 阶段 3：控件与开发体验

- 目标：统一 Widget 描述符、补高级控件、资源/动画/主题能力。
- 依赖：阶段 2 的渲染/布局契约。
- 交付：控件注册 API、组件目录真实交互 demo、文档与示例。

### 阶段 4：生产验证与发布

- 目标：三平台真机、浏览器矩阵、读屏、压力/内存、安装包、版本发布。
- 交付：CI/证据目录、发布清单、回滚/升级路径。
- 完成判断：MVP/生产级标准全部满足，且有可复现证据。

## 6. MVP 与生产级判断

### MVP 还需要什么

- Linux GTK 窗口真实可用：稳定窗口生命周期（含多窗口）、文本输入/IME、基础控件、滚动/overlay、崩溃边界。
- Windows 达到可复现的真实 GUI 证据；当前已有 Windows 11 counter/NVDA/UIA/WebView2 和 Windows 7 VM 的窗口状态、多窗口、单屏 monitor/DPI、transform 交互证据；仍缺真实硬件多屏/mixed-DPI、UIA text 和 D3D11 文本矩阵。macOS 已完成 Aqua 窗口状态、键盘、多窗口和单屏 monitor/DPI 证据。Web 作为辅助目标有真实浏览器回归。
- 一套可复现的 smoke + 核心测试 + 文档，不依赖手工口头验证。

### 生产级还需要什么

- 窗口状态/位置/DPI/多显示器、跨平台 transform 一致、资源生命周期、错误诊断。
- 无障碍（读屏/键盘/焦点/选区）真实证据，不只是 DOM/ARIA 静态检查。
- 性能基准与回归阈值、长时间压力、安装/升级/签名/发布流程。
- 清晰的兼容性承诺与平台支持矩阵；不支持的能力必须显式 fail-closed。

## 7. 验证约定

- Nax 测试进程即使断言失败也可能 exit 0；必须检查 `All N tests passed` 或逐条断言文本。
- 每个平台结论必须注明“真实运行 / 仅编译 / 仅共享核心测试 / 未验证”，不得混用。
- 真实 GUI 证据至少包含：可复现命令、stdout/stderr、截图或日志、退出码、失败测试名。
- 共享 core 测试不能冒充 Linux/macOS/Windows GUI 证据；Web DOM/ARIA 检查不能冒充真实读屏。

## 8. 下一步立即执行

1. Windows 窗口生命周期、多窗口、monitor/DPI 和 transform 的第一轮 Session 1 证据已完成，下一步补 Windows keyup/repeat/Win 键、焦点和 IME 的逐项 parity，并保留冲突组合的显式失败。
2. 在真实的 Windows 硬件/多屏环境复跑 window-state/multiwindow/monitor/DPI，覆盖 mixed-DPI、per-monitor V2 和 UIA text；VM 的 Win7/WARP/GDI 结果不替代硬件矩阵。
3. 处理 Linux AT-SPI 剩余边界：Weston 嵌套 Wayland 的 tree/action/grabFocus/AtkText 已完成；系统安装的 Orca 46.1 已在 2026-12-15 复验 overlay/widgets，Fcitx5 本地解包环境已通过；继续覆盖系统级 Fcitx5 安装状态、其他非 Orca 读屏器、物理 Wayland seat 和物理键盘注入，不再把 Wayland AT-SPI 本身列为阻塞项。
4. 在 Windows 交互式桌面复跑 transform probe 的点击/窗口截图，并分别验证 D2D/D3D 与 GDI 文本路径；Windows DIB 的数值与离屏快照覆盖已接入 CI，Linux GTK/X11/Cairo 已完成并有 `docs/evidence/linux-transform/` 证据。
5. 在多屏真机验证 monitor/DPI 契约，并验证已实现的 Windows per-monitor V2 与逻辑坐标转换；当前 Linux 单屏 + `GDK_SCALE=2`、macOS 单屏 1920x1080 scale=2 已通过，真实多屏/mixed-DPI 仍不能对外承诺。
