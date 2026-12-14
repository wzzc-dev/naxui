#!/usr/bin/env python3
"""Print a Markdown comparison from the validated four-framework results."""

import argparse
import json
from pathlib import Path


FRAMEWORKS = ("mygo", "naxui", "gpui", "cpui")
SCENES = {
    "list": "10 万行滚动",
    "grid": "600 格仪表盘",
    "document": "40 段长文重排",
    "tree": "展开目录滚动",
    "select": "千项选单高亮",
    "textarea": "万行文本局部更新",
    "arabic": "双向文字混排",
    "cards": "200 张卡片滚动",
    "hover": "按钮高亮切换",
    "typing": "单行文字更新",
    "repaint": "表单背景切换",
    "largelist": "大窗口列表滚动",
    "largefull": "大窗口滚动并换底色",
    "largecards": "大窗口卡片滚动",
}
MIB = 1024 * 1024


def heading(title, first_column):
    print(f"\n## {title}\n")
    print(f"| {first_column} | MyGo | NaxUI | GPUI | CPUI |")
    print("| --- | ---: | ---: | ---: | ---: |")


def row(label, values, digits, scale=1):
    cells = [f"{value / scale:.{digits}f}" for value in values]
    print("| " + " | ".join([label, *cells]) + " |")


def tables(result):
    apps = [result["frameworks"][name] for name in FRAMEWORKS]

    def medians(scene, field):
        return [app["scenes"][scene][field]["median"] for app in apps]

    heading("启动与空闲", "指标")
    row("可执行文件 MiB", [app["size"] for app in apps], 2, MIB)
    for scene, name in [("counter", "计数器"), ("idlelist", "10 万行列表")]:
        row(name + "启动 ms", medians(scene, "startupMs"), 2)
        row(name + "启动峰值 MiB", medians(scene, "startupPeakMemory"), 2, MIB)
        row(name + "空闲 CPU ms/s", medians(scene, "idleCpuMsPerSec"), 3)
        row(name + "空闲内存 MiB", medians(scene, "idleMemory"), 2, MIB)
        row(name + "空闲帧数", medians(scene, "idleFrames"), 1)

    for field, title, digits, scale in [
        ("cpuMsPerFrame", "进程 CPU 时间（ms/帧）", 3, 1),
        ("peakMemory", "峰值物理内存（MiB）", 2, MIB),
        ("fps", "应用帧率（FPS）", 2, 1),
        ("p50Ms", "P50 帧间隔（ms）", 3, 1),
        ("p95Ms", "P95 帧间隔（ms）", 3, 1),
        ("p99Ms", "P99 帧间隔（ms）", 3, 1),
        ("maxMs", "每轮最大帧间隔的中位数（ms）", 3, 1),
    ]:
        heading(title, "场景")
        for scene, label in SCENES.items():
            row(label, medians(scene, field), digits, scale)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("result", type=Path)
    args = parser.parse_args()
    tables(json.loads(args.result.read_text()))
