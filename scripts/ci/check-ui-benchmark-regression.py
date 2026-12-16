#!/usr/bin/env python3
"""Gate a fresh NaxUI UI benchmark result against the macOS Aqua baseline."""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import statistics
import sys
from typing import Any


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_BASELINE = (
    ROOT
    / "benchmarks"
    / "ui"
    / "results"
    / "macmini-2026-12-13-weekly51-unified"
)
FRAMEWORK = "naxui"
SCENE_ORDER = (
    "counter",
    "idlelist",
    "list",
    "grid",
    "document",
    "tree",
    "select",
    "textarea",
    "arabic",
    "cards",
    "hover",
    "typing",
    "repaint",
    "largelist",
    "largefull",
    "largecards",
)
IDLE_SCENES = ("counter", "idlelist")
GATED_SCENES = tuple(scene for scene in SCENE_ORDER if scene not in IDLE_SCENES)
CPU_MAX_REGRESSION_PERCENT = 5.0
FPS_MAX_DROP_PERCENT = 5.0
MIB = 1024.0 * 1024.0
STRETCH_STARTUP_MIB = 62.0
STRETCH_IDLE_MIB = 29.0


class GateError(Exception):
    """An input or schema error that must not be treated as a passing gate."""


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", type=Path, help="fresh NaxUI-only result JSON")
    parser.add_argument(
        "--baseline",
        type=Path,
        default=DEFAULT_BASELINE,
        help=(
            "historical results directory, or a results.json/samples.json file "
            f"(default: {DEFAULT_BASELINE})"
        ),
    )
    parser.add_argument("--summary", type=Path, help="write a Markdown summary")
    parser.add_argument("--json-summary", type=Path, help="write a JSON summary")
    return parser.parse_args()


def read_json(path: Path) -> dict[str, Any]:
    if not path.is_file():
        raise GateError(f"JSON file not found: {path}")
    try:
        document = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise GateError(f"could not read {path}: {error}") from error
    if not isinstance(document, dict):
        raise GateError(f"{path} must contain a JSON object")
    return document


def resolve_baseline(path: Path) -> Path:
    if path.is_file():
        return path
    if not path.is_dir():
        raise GateError(f"baseline path not found: {path}")
    candidates = (
        path / "records" / "results.json",
        path / "records" / "samples.json",
        path / "results.json",
        path / "samples.json",
    )
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    searched = ", ".join(str(candidate) for candidate in candidates)
    raise GateError(f"baseline directory has no results or samples file; searched: {searched}")


def aggregate_samples(document: dict[str, Any]) -> tuple[set[str], dict[str, Any]]:
    samples = document.get("samples")
    if not isinstance(samples, list) or not samples:
        raise GateError("sample-based baseline has no samples")

    grouped: dict[str, list[dict[str, float]]] = {}
    observed_frameworks: set[str] = set()
    for sample in samples:
        if not isinstance(sample, dict):
            raise GateError("sample entry must be a JSON object")
        framework = sample.get("framework")
        scene = sample.get("scene")
        if not isinstance(framework, str) or not framework:
            raise GateError("sample entry is missing a framework id")
        if not isinstance(scene, str) or not scene:
            raise GateError(f"sample entry for {framework} is missing a scene name")
        observed_frameworks.add(framework)
        if framework != FRAMEWORK:
            continue
        numeric = {
            key: float(value)
            for key, value in sample.items()
            if key not in {"round", "framework", "scene"}
            and isinstance(value, (int, float))
            and not isinstance(value, bool)
        }
        if not numeric:
            raise GateError(f"sample {FRAMEWORK}/{scene} has no numeric metrics")
        grouped.setdefault(scene, []).append(numeric)

    if not grouped:
        raise GateError(f"samples contain no {FRAMEWORK} entries")

    scenes: dict[str, dict[str, Any]] = {}
    for scene, rows in grouped.items():
        fields = set(rows[0])
        if any(set(row) != fields for row in rows):
            raise GateError(f"inconsistent sample metrics for {FRAMEWORK}/{scene}")
        scenes[scene] = {
            metric: statistics.median([row[metric] for row in rows])
            for metric in fields
        }
    return observed_frameworks, scenes


def load_record(path: Path, label: str) -> tuple[dict[str, Any], set[str], dict[str, Any]]:
    document = read_json(path)
    if "samples" in document:
        frameworks, scenes = aggregate_samples(document)
        return document, frameworks, scenes

    frameworks_value = document.get("frameworks")
    if not isinstance(frameworks_value, dict) or not frameworks_value:
        raise GateError(f"{label} has neither a frameworks map nor samples")
    frameworks = {
        framework for framework, value in frameworks_value.items()
        if isinstance(framework, str) and isinstance(value, dict)
    }
    if set(frameworks_value) != frameworks:
        raise GateError(f"{label} has a malformed framework entry")
    if FRAMEWORK not in frameworks_value:
        found = ", ".join(sorted(frameworks)) or "none"
        raise GateError(f"{label} has no NaxUI framework (found: {found})")
    framework_value = frameworks_value[FRAMEWORK]
    scenes = framework_value.get("scenes")
    if not isinstance(scenes, dict) or not scenes:
        raise GateError(f"{label} has no NaxUI scenes")
    return document, frameworks, scenes


def require_scene_set(scenes: dict[str, Any], label: str) -> None:
    expected = set(SCENE_ORDER)
    actual = set(scenes)
    missing = [scene for scene in SCENE_ORDER if scene not in actual]
    unexpected = sorted(actual - expected)
    issues: list[str] = []
    if missing:
        issues.append(f"missing scene(s): {', '.join(missing)}")
    if unexpected:
        issues.append(f"unexpected scene name(s)/id(s): {', '.join(unexpected)}")
    if issues:
        raise GateError(f"{label} scene set mismatch; {'; '.join(issues)}")


def finite_number(value: Any, label: str) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise GateError(f"{label} is not numeric")
    number = float(value)
    if not math.isfinite(number):
        raise GateError(f"{label} is not finite")
    return number


def metric_median(scene: dict[str, Any], metric: str, label: str) -> float:
    if metric not in scene:
        raise GateError(f"{label} is missing metric {metric}")
    value = scene[metric]
    if isinstance(value, dict):
        if "median" not in value:
            raise GateError(f"{label}/{metric} has no median")
        value = value["median"]
    number = finite_number(value, f"{label}/{metric}")
    if number <= 0.0:
        raise GateError(f"{label}/{metric} must be greater than zero")
    return number


def format_change(candidate: float, baseline: float) -> str:
    return f"{(candidate / baseline - 1.0) * 100.0:+.2f}%"


def format_mib(number: float) -> str:
    return f"{number / MIB:.2f}"


def compare(
    candidate_path: Path,
    baseline_path: Path,
) -> tuple[bool, list[dict[str, Any]], list[dict[str, Any]], dict[str, Any], dict[str, Any]]:
    baseline_document, _, baseline_scenes = load_record(baseline_path, "baseline")
    candidate_document, candidate_frameworks, candidate_scenes = load_record(
        candidate_path, "fresh result"
    )
    if candidate_frameworks != {FRAMEWORK}:
        found = ", ".join(sorted(candidate_frameworks)) or "none"
        raise GateError(
            f"fresh result must contain exactly one NaxUI framework; found: {found}"
        )

    require_scene_set(baseline_scenes, "baseline")
    require_scene_set(candidate_scenes, "fresh result")

    rows: list[dict[str, Any]] = []
    failures: list[str] = []
    for scene_name in GATED_SCENES:
        baseline_scene = baseline_scenes[scene_name]
        candidate_scene = candidate_scenes[scene_name]
        baseline_cpu = metric_median(
            baseline_scene, "cpuMsPerFrame", f"baseline/{scene_name}"
        )
        candidate_cpu = metric_median(
            candidate_scene, "cpuMsPerFrame", f"fresh result/{scene_name}"
        )
        baseline_fps = metric_median(baseline_scene, "fps", f"baseline/{scene_name}")
        candidate_fps = metric_median(
            candidate_scene, "fps", f"fresh result/{scene_name}"
        )

        cpu_limit = baseline_cpu * (1.0 + CPU_MAX_REGRESSION_PERCENT / 100.0)
        fps_floor = baseline_fps * (1.0 - FPS_MAX_DROP_PERCENT / 100.0)
        cpu_ok = candidate_cpu <= cpu_limit
        fps_ok = candidate_fps >= fps_floor
        if not cpu_ok:
            failures.append(
                f"{scene_name} CPU {format_change(candidate_cpu, baseline_cpu)} "
                f"(limit +{CPU_MAX_REGRESSION_PERCENT:.1f}%)"
            )
        if not fps_ok:
            failures.append(
                f"{scene_name} FPS {format_change(candidate_fps, baseline_fps)} "
                f"(limit -{FPS_MAX_DROP_PERCENT:.1f}%)"
            )
        rows.append(
            {
                "scene": scene_name,
                "baselineCpuMsPerFrame": baseline_cpu,
                "candidateCpuMsPerFrame": candidate_cpu,
                "cpuChangePercent": (candidate_cpu / baseline_cpu - 1.0) * 100.0,
                "cpuPass": cpu_ok,
                "baselineFps": baseline_fps,
                "candidateFps": candidate_fps,
                "fpsChangePercent": (candidate_fps / baseline_fps - 1.0) * 100.0,
                "fpsPass": fps_ok,
            }
        )

    if not rows:
        raise GateError("baseline contains no CPU/FPS scenes; refusing to pass")

    idle_rows: list[dict[str, Any]] = []
    for scene_name in IDLE_SCENES:
        baseline_scene = baseline_scenes[scene_name]
        candidate_scene = candidate_scenes[scene_name]
        baseline_startup = metric_median(
            baseline_scene, "startupPeakMemory", f"baseline/{scene_name}"
        )
        candidate_startup = metric_median(
            candidate_scene, "startupPeakMemory", f"fresh result/{scene_name}"
        )
        baseline_idle = metric_median(
            baseline_scene, "idleMemory", f"baseline/{scene_name}"
        )
        candidate_idle = metric_median(
            candidate_scene, "idleMemory", f"fresh result/{scene_name}"
        )
        idle_rows.append(
            {
                "scene": scene_name,
                "baselineStartupPeakBytes": baseline_startup,
                "candidateStartupPeakBytes": candidate_startup,
                "startupChangePercent": (candidate_startup / baseline_startup - 1.0) * 100.0,
                "baselineIdleBytes": baseline_idle,
                "candidateIdleBytes": candidate_idle,
                "idleChangePercent": (candidate_idle / baseline_idle - 1.0) * 100.0,
            }
        )

    metadata = {
        "baseline": baseline_document,
        "candidate": candidate_document,
    }
    result = {
        "cpuMaxRegressionPercent": CPU_MAX_REGRESSION_PERCENT,
        "fpsMaxDropPercent": FPS_MAX_DROP_PERCENT,
        "stretchStartupPeakMiB": STRETCH_STARTUP_MIB,
        "stretchIdleMiB": STRETCH_IDLE_MIB,
        "status": "fail" if failures else "pass",
        "failures": failures,
        "scenes": rows,
        "idleScenes": idle_rows,
    }
    return not failures, rows, idle_rows, result, metadata


def render_summary(
    candidate_path: Path,
    baseline_path: Path,
    rows: list[dict[str, Any]],
    idle_rows: list[dict[str, Any]],
    metadata: dict[str, Any],
    passed: bool,
) -> str:
    candidate = metadata["candidate"]
    baseline = metadata["baseline"]
    candidate_meta = (
        f"runs={candidate.get('runs', 'unknown')}, "
        f"warmup={candidate.get('warmup', 'unknown')}, "
        f"frames={candidate.get('frames', 'unknown')}"
    )
    lines = [
        "# macOS Aqua NaxUI benchmark gate",
        "",
        f"- Candidate: `{candidate_path}` ({candidate_meta})",
        f"- Baseline: `{baseline_path}`",
        f"- Baseline commit: `{baseline.get('commit', 'unknown')}`",
        f"- Result: **{'PASS' if passed else 'FAIL'}**",
        (
            f"- Gate: CPU ms/frame may rise by at most "
            f"{CPU_MAX_REGRESSION_PERCENT:.1f}%; FPS may fall by at most "
            f"{FPS_MAX_DROP_PERCENT:.1f}%."
        ),
        (
            f"- Owner stretch references, reported but not enforced: startup peak "
            f"{STRETCH_STARTUP_MIB:.0f} MiB; idle memory {STRETCH_IDLE_MIB:.0f} MiB."
        ),
        "",
        "The historical 16-scene suite contains 14 CPU/FPS scenes and two idle "
        "scenes. Only the CPU/FPS rule decides pass or fail.",
        "",
        "## CPU and FPS",
        "",
        "| Scene | CPU baseline ms/frame | CPU candidate ms/frame | CPU change | CPU gate | "
        "FPS baseline | FPS candidate | FPS change | FPS gate |",
        "| --- | ---: | ---: | ---: | :---: | ---: | ---: | ---: | :---: |",
    ]
    for row in rows:
        lines.append(
            f"| `{row['scene']}` | {row['baselineCpuMsPerFrame']:.3f} | "
            f"{row['candidateCpuMsPerFrame']:.3f} | {row['cpuChangePercent']:+.2f}% | "
            f"{'PASS' if row['cpuPass'] else 'FAIL'} | {row['baselineFps']:.3f} | "
            f"{row['candidateFps']:.3f} | {row['fpsChangePercent']:+.2f}% | "
            f"{'PASS' if row['fpsPass'] else 'FAIL'} |"
        )

    lines.extend(
        [
            "",
            "## Startup peak and idle memory",
            "",
            "| Scene | Startup peak baseline MiB | Startup peak candidate MiB | "
            "Startup change | Idle memory baseline MiB | Idle memory candidate MiB | "
            "Idle change |",
            "| --- | ---: | ---: | ---: | ---: | ---: | ---: |",
        ]
    )
    for row in idle_rows:
        lines.append(
            f"| `{row['scene']}` | {format_mib(row['baselineStartupPeakBytes'])} | "
            f"{format_mib(row['candidateStartupPeakBytes'])} | "
            f"{row['startupChangePercent']:+.2f}% | "
            f"{format_mib(row['baselineIdleBytes'])} | "
            f"{format_mib(row['candidateIdleBytes'])} | "
            f"{row['idleChangePercent']:+.2f}% |"
        )

    if not passed:
        lines.extend(["", "## Failures", ""])
        for row in rows:
            if not row["cpuPass"]:
                lines.append(
                    f"- CPU regression in `{row['scene']}`: "
                    f"{row['cpuChangePercent']:+.2f}%"
                )
            if not row["fpsPass"]:
                lines.append(
                    f"- FPS regression in `{row['scene']}`: "
                    f"{row['fpsChangePercent']:+.2f}%"
                )
    lines.append("")
    return "\n".join(lines)


def write_outputs(
    summary_path: Path | None,
    json_summary_path: Path | None,
    markdown: str,
    result: dict[str, Any] | None,
) -> None:
    if summary_path is not None:
        summary_path.parent.mkdir(parents=True, exist_ok=True)
        summary_path.write_text(markdown)
    if json_summary_path is not None:
        if result is None:
            raise GateError("cannot write JSON summary without a comparison result")
        json_summary_path.parent.mkdir(parents=True, exist_ok=True)
        json_summary_path.write_text(json.dumps(result, indent=2) + "\n")


def main() -> int:
    args = parse_args()
    try:
        baseline_path = resolve_baseline(args.baseline)
        passed, rows, idle_rows, result, metadata = compare(
            args.candidate, baseline_path
        )
        markdown = render_summary(
            args.candidate, baseline_path, rows, idle_rows, metadata, passed
        )
    except GateError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    print(markdown, end="")
    try:
        write_outputs(args.summary, args.json_summary, markdown, result)
    except (GateError, OSError) as error:
        print(f"error: could not write summary: {error}", file=sys.stderr)
        return 2
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
