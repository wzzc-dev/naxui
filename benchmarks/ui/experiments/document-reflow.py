#!/usr/bin/env python3
"""Verify and time the document reflow POC on an unlocked Mac."""

import argparse
import hashlib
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
SOURCE = EXPERIMENTS / "document-reflow-poc.m"
DIRECT = ("direct", "retained", "retained-intervals", "retained-precise")
VARIANTS = ("standard", "reflow", "cull", "both", *DIRECT)
MODE = "NAXUI_BENCH_DOCUMENT_REFLOW"
SOURCES = (
    "benchmarks/ui/ui.n",
    "benchmarks/ui/naxui-frames.m",
    "benchmarks/ui/experiments/document-reflow-poc.m",
    "benchmarks/ui/experiments/document-reflow-direct.inc",
    "benchmarks/ui/experiments/document-fixture.h",
    "benchmarks/ui/experiments/retained-pixels.inc",
    "core/core.n",
    "core/layout.n",
    "core/paint.n",
    "native/macos.m",
    "native/native.n",
)


def command(arguments, log, env=None, timeout=180):
    with log.open("w") as stream:
        result = subprocess.run(arguments, cwd=ROOT, env=env, text=True,
                                stdout=stream, stderr=subprocess.STDOUT, timeout=timeout)
    text = log.read_text()
    if result.returncode:
        raise RuntimeError(f"{log.name} exited {result.returncode}\n{text[-5000:]}")
    return text


def build(directory, output, pixels):
    nax = directory / ("nax-pixels" if pixels else "nax")
    direct = directory / ("direct-pixels" if pixels else "direct")
    source = SOURCE
    if pixels:
        source = directory / "pixels.m"
        source.write_text(f'#define NAXUI_BENCH_RETAINED_VERIFY 1\n#include {json.dumps(str(SOURCE))}\n')
    command([BENCH / "build-naxui-macos.sh", nax, source], output / f"{nax.name}-build.log",
            env=dict(os.environ, NAXUI_ROOT=str(ROOT)))
    flags = ["-DNAXUI_BENCH_RETAINED_VERIFY=1"] if pixels else []
    frameworks = ("Cocoa", "Carbon", "CoreText", "ImageIO", "IOSurface", "Metal",
                  "QuartzCore", "ServiceManagement", "UserNotifications")
    for framework in frameworks:
        flags.extend(("-framework", framework))
    command(["xcrun", "clang", "-O2", "-fobjc-arc", "-fblocks",
             "-DNAXUI_BENCH_DOCUMENT_DIRECT=1", SOURCE, ROOT / "native/platform.c",
             ROOT / "native/glyph_atlas.c", *flags, "-o", direct],
            output / f"{direct.name}-build.log")


def trial(binaries, variant, output, pixels, shared):
    binary = "direct" if variant in DIRECT else "nax"
    if pixels:
        binary += "-pixels"
    env = {key: value for key, value in os.environ.items()
           if key not in shared["FEATURES"] and key not in (MODE, "NAXUI_BENCH_DOCUMENT_PROFILE")}
    env.update(BENCH_WARMUP="20", BENCH_FRAMES="120", NAXUI_BENCH_RETAINED_REPORT="1")
    if variant in ("reflow", "cull", "both"):
        env[MODE] = "verify" if variant == "reflow" and pixels else variant
    scene = variant if variant in DIRECT else "document"
    text = command([binaries / binary, scene, "-_NS_4445425547", "NO"],
                   output, env=env, timeout=45)
    assert re.search(r"^RENDER backend=metal first-frame=1 .+drawable=1600x1200 ", text, re.M), output
    done = json.loads(re.search(r"^done (\{.*\})$", text, re.M)[1])
    stats = json.loads(re.search(r"^RETAINED (\{.*\})$", text, re.M)[1])
    assert done["frames"] == 120 and stats["composed"] == 0 and stats["decimal"] == 0, output
    return text, dict(variant=variant, cpuMs=stats["cpuNs"] / 120e6,
                      p99Ms=done["p99Us"] / 1000, peakMiB=stats["peakBytes"] / 2**20,
                      updatesPerSecond=120e6 / done["wallUs"])


def verify(binaries, output, shared, variants):
    text = command([binaries / "direct-pixels", "breaks"], output / "width-parity.log")
    assert "widths=301 paragraphs=40 directions=2 comparisons=24080" in text
    print(text.strip(), flush=True)
    expected = None
    for variant in variants:
        log = output / f"pixels-{variant}.log"
        text, _ = trial(binaries, variant, log, True, shared)
        hashes = re.findall(r"^PIXELS frame=(\d+) hash=([0-9a-f]+)$", text, re.M)
        assert len(hashes) == 140, log
        if expected is None:
            expected = hashes
        differences = [frame for (frame, reference), (_, actual) in zip(expected, hashes)
                       if reference != actual]
        if differences:
            raise RuntimeError(f"{variant} pixels differ at {len(differences)} frames, first {differences[:8]}")
        print(f"{variant}: 140 matching BGRA frames", flush=True)


def time_variants(binaries, output, shared, variants):
    samples = []
    for i, order in enumerate((variants, tuple(reversed(variants))), 1):
        for variant in order:
            _, result = trial(binaries, variant, output / f"{i}-{variant}.log", False, shared)
            samples.append(dict(round=i, **result))
            print(f"{i} {variant}: {result['cpuMs']:.3f} ms CPU/frame", flush=True)
    (output / "samples.json").write_text(json.dumps(samples, indent=2) + "\n")
    summary = {variant: {key: statistics.median(row[key] for row in samples if row["variant"] == variant)
                         for key in ("cpuMs", "p99Ms", "peakMiB", "updatesPerSecond")}
               for variant in variants}
    text = json.dumps(summary, indent=2) + "\n"
    (output / "summary.json").write_text(text)
    print(text, end="")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--phase", choices=("all", "verify", "timing"), default="all")
    parser.add_argument("--variant", action="append", choices=VARIANTS,
                        help="Compare a selected variant with the standard path")
    parser.add_argument("--binaries", type=Path, help="Reuse builds named nax, direct and their -pixels variants")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True)
    variants = tuple(v for v in VARIANTS if not args.variant or v == "standard" or v in args.variant)
    systems = [["sw_vers"], ["sysctl", "-n", "machdep.cpu.brand_string"]]
    if os.environ.get("NAX_BIN"):
        systems.append([os.environ["NAX_BIN"], "--version"])
    (output / "system.txt").write_text("".join(subprocess.check_output(cmd, text=True) for cmd in systems))
    (output / "sources.sha256").write_text("".join(
        f"{hashlib.sha256((ROOT / name).read_bytes()).hexdigest()}  {name}\n" for name in SOURCES))
    shared = runpy.run_path(str(EXPERIMENTS / "retained-render.py"))
    shared["record_session"](output, "before")
    with tempfile.TemporaryDirectory(prefix="naxui-document-") as directory:
        binaries = args.binaries.resolve() if args.binaries else Path(directory)
        if args.phase in ("all", "verify"):
            if not args.binaries:
                build(binaries, output, pixels=True)
            verify(binaries, output, shared, variants)
        if args.phase in ("all", "timing"):
            if not args.binaries:
                build(binaries, output, pixels=False)
            time_variants(binaries, output, shared, variants)
    shared["record_session"](output, "after")


if __name__ == "__main__":
    main()
