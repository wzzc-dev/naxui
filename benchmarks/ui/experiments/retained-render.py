#!/usr/bin/env python3
"""Compare NaxUI's standard and retained rendering paths on one Mac."""

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import runpy
import statistics
import subprocess
import tempfile


EXPERIMENTS = Path(__file__).resolve().parent
BENCH = EXPERIMENTS.parent
ROOT = BENCH.parent.parent
WORKLOADS = ("list", "list-jumps", "grid")
FEATURES = ("NAXUI_BENCH_TILED_LIST", "NAXUI_BENCH_LIST_JUMPS", "NAXUI_BENCH_GPU_GRID",
            "NAXUI_BENCH_BATCH_GRID", "NAXUI_BENCH_VERIFY_INPUT", "NAXUI_BENCH_GRID_PIXELS",
            "NAXUI_MACOS_CONTROL_FILE", "NAXUI_MACOS_RENDER")


def run(command, env=None, timeout=150):
    result = subprocess.run(command, cwd=ROOT, env=env, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"{command[0]} exited {result.returncode}\n{result.stdout[-6000:]}")
    return result.stdout


def build(binary, out, pixels, input_check):
    command = [BENCH / "build-naxui-macos.sh", binary]
    if pixels or input_check:
        wrapper = binary.with_suffix(".m")
        macro = "NAXUI_BENCH_RETAINED_VERIFY" if pixels else "NAXUI_MACOS_TEST_CONTROL"
        wrapper.write_text(f"#define {macro} 1\n#include {json.dumps(str(BENCH / 'naxui-frames.m'))}\n")
        command.append(wrapper)
    (out / "build.log").write_text(run(command, env=dict(os.environ, NAXUI_ROOT=str(ROOT))))


def record_session(out, label):
    session = run([EXPERIMENTS / "run.sh", "session"])
    (out / f"display-{label}.txt").write_text(session)
    if not re.search(r"^CGSSessionScreenIsLocked=(0|\(null\))$", session, re.M) or not all(
        expected in session for expected in ("kCGSSessionOnConsoleKey=1", "kCGSessionLoginDoneKey=1", "asleep=0")
    ):
        raise RuntimeError("Mac mini requires an awake, unlocked console")


def sample(binary, workload, variant, warmup, frames, pixels):
    env = {key: value for key, value in os.environ.items() if key not in FEATURES}
    env.update(BENCH_WARMUP=str(warmup), BENCH_FRAMES=str(frames), NAXUI_BENCH_RETAINED_REPORT="1")
    scene = workload.removesuffix("-jumps")
    if pixels and scene == "grid":
        env["NAXUI_BENCH_GRID_PIXELS"] = "1"
    if workload == "list-jumps":
        env["NAXUI_BENCH_LIST_JUMPS"] = "1"
    if variant == "retained":
        env["NAXUI_BENCH_GPU_GRID" if scene == "grid" else "NAXUI_BENCH_TILED_LIST"] = "1"
    log = run([binary, scene, "-_NS_4445425547", "NO"], env=env, timeout=45)
    done = json.loads(re.search(r"^done (\{.*\})$", log, re.M)[1])
    data = json.loads(re.search(r"^RETAINED (\{.*\})$", log, re.M)[1])
    expected_composed = frames if scene == "list" and variant == "retained" else 0
    expected_decimal = frames if scene == "grid" and variant == "retained" else 0
    if done["frames"] != frames or (data["composed"], data["decimal"]) != (expected_composed, expected_decimal):
        raise RuntimeError(f"{workload}/{variant} did not use its expected backend\n{log[-3000:]}")
    sample = dict(workload=workload, variant=variant, frames=frames,
                  cpuMs=data["cpuNs"] / frames / 1e6, p99Ms=done["p99Us"] / 1000,
                  peakMiB=data["peakBytes"] / (1024 * 1024), tiles=data["tiles"],
                  composed=data["composed"], decimal=data["decimal"])
    return sample, log


@contextmanager
def input_window(binary, workload, directory):
    window_class = runpy.run_path(str(EXPERIMENTS / "window-controls.py"))["Window"]
    directory.mkdir()
    control = directory / "controls.txt"
    control.touch()
    env = {key: value for key, value in os.environ.items() if key not in FEATURES}
    env.pop("NAXUI_BENCH_RETAINED_REPORT", None)
    env.update(NAXUI_MACOS_CONTROL_FILE=str(control), NAXUI_BENCH_VERIFY_INPUT="1",
               NAXUI_BENCH_TILED_LIST="1", NAXUI_BENCH_GPU_GRID="1")
    if workload.endswith("-fallback"):
        env["NAXUI_MACOS_RENDER"] = "coregraphics"
    with (directory / "app.log").open("w") as log, subprocess.Popen(
        [binary, workload.removesuffix("-fallback")], env=env, stdout=log, stderr=subprocess.STDOUT
    ) as process:
        window = window_class(process, directory)
        try:
            if workload.endswith("-fallback"):
                window.wait(r"RENDER backend=coregraphics fallback=1")
            else:
                window.wait(r"RENDER backend=metal(?:-composition)? first-frame=1")
            yield window
            window.send("close")
            assert process.wait(timeout=8) == 0
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()


def check_input(binary, workload, out):
    with input_window(binary, workload, out / workload) as window:
        before = window.state("before")
        if workload == "list":
            assert "render=metal-composition " in before
            window.send("scroll 24 12 -40")
            window.send("click 24 12")
            window.wait(r"^INPUT list row=203$")
            window.send("a11y-native scrolled")
            window.wait(r"^SMOKE a11y-native node .*label=Updated 203 .*local=12,-17,\d+,18$")
            changed = window.state("changed")
            assert int(re.search(r"tile-builds=(\d+)", changed)[1]) > int(re.search(r"tile-builds=(\d+)", before)[1])
            window.send("resize 750 600")
            resized = window.state("resized")
            assert "content=750x600" in resized and "render=metal-composition " in resized, resized
            assert int(re.search(r"tile-builds=(\d+)", resized)[1]) > int(re.search(r"tile-builds=(\d+)", changed)[1])
            window.send("resize 750 640")
            fallback = window.state("fallback")
            assert "content=750x640" in fallback and "render=metal " in fallback, fallback
        else:
            expect = "coregraphics" if workload.endswith("-fallback") else "metal"
            assert f"render={expect} " in before, before
            if expect == "metal":
                assert re.search(r"\bdecimal-frames=[1-9]", before), before
            window.send("click 20 10")
            window.wait(r"^INPUT grid cell=0 cents=4321$")
            window.send("a11y-native clicked")
            window.wait(r"^SMOKE a11y-native node .*label=43\.21 .*id=0\.0\.0\.0 .*local=0,0,40,20$")
    print(f"{workload}: native input and accessibility checks passed", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--scene", choices=WORKLOADS)
    parser.add_argument("--binary", type=Path, help="Use an existing benchmark build")
    verification = parser.add_mutually_exclusive_group()
    verification.add_argument("--pixels", action="store_true")
    verification.add_argument("--input", action="store_true")
    args = parser.parse_args()
    if args.input and args.scene == "list-jumps":
        parser.error("--input accepts list or grid")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    workloads = [args.scene] if args.scene else WORKLOADS
    system = run(["sw_vers"]) + run(["sysctl", "-n", "machdep.cpu.brand_string"])
    if os.environ.get("NAX_BIN"):
        system += run([os.environ["NAX_BIN"], "--version"])
    (out / "system.txt").write_text(system)
    record_session(out, "before")
    with tempfile.TemporaryDirectory(prefix="naxui-retained-") as work:
        binary = args.binary.resolve() if args.binary else Path(work) / "bench"
        if not args.binary:
            build(binary, out, args.pixels, args.input)
        if args.input:
            for workload in ("list", "grid", "grid-fallback"):
                if not args.scene or workload == args.scene or workload == f"{args.scene}-fallback":
                    check_input(binary, workload, out)
            record_session(out, "after")
            return
        samples = []
        for block in range(1 if args.pixels else 2):
            order = ("standard", "retained") if block == 0 else ("retained", "standard")
            for workload in workloads:
                hashes = {}
                for variant in order:
                    data, log = sample(binary, workload, variant, 20, 120, args.pixels)
                    (out / f"{block + 1}-{workload}-{variant}.log").write_text(log)
                    samples.append(dict(round=block + 1, **data))
                    if args.pixels:
                        hashes[variant] = re.findall(r"^PIXELS frame=(\d+) hash=([0-9a-f]+)$", log, re.M)
                if args.pixels:
                    if len(hashes["standard"]) != 140 or hashes["standard"] != hashes["retained"]:
                        mismatches = [(a, b) for a, b in zip(hashes["standard"], hashes["retained"]) if a != b]
                        raise RuntimeError(f"{workload}: pixel hashes differ {mismatches[:5]}")
                    print(f"{workload}: 140 matching BGRA frames", flush=True)
    record_session(out, "after")
    if args.pixels:
        return
    (out / "samples.json").write_text(json.dumps(samples, indent=2) + "\n")
    summary = {}
    for workload in workloads:
        summary[workload] = {}
        for variant in ("standard", "retained"):
            rows = [row for row in samples if row["workload"] == workload and row["variant"] == variant]
            summary[workload][variant] = {key: statistics.median(row[key] for row in rows)
                                          for key in ("cpuMs", "p99Ms", "peakMiB", "tiles")}
    result = json.dumps(summary, indent=2) + "\n"
    (out / "summary.json").write_text(result)
    print(result, end="")


if __name__ == "__main__":
    main()
