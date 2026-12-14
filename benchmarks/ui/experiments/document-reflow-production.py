#!/usr/bin/env python3
"""Compare two NaxUI builds on the ordinary macOS document workload."""

import argparse
import json
import os
from pathlib import Path
import re
import runpy
import statistics


def compare_pixels(sample, binaries, out, scene):
    hashes = {}
    for name, binary in binaries.items():
        pixels = binary.with_name(binary.name + "-pixels")
        _, log = sample(pixels, scene, "standard", 20, 120, True)
        (out / f"pixels-{scene}-{name}.log").write_text(log)
        hashes[name] = re.findall(r"^PIXELS frame=(\d+) hash=([0-9a-f]+)$", log, re.M)
    if len(hashes["before"]) != 140 or hashes["before"] != hashes["after"]:
        differences = [a[0] for a, b in zip(hashes["before"], hashes["after"]) if a != b]
        raise RuntimeError(f"{scene}: pixel comparison failed. Changed frames: {differences[:12]}")
    print(f"{scene}: 140 matching BGRA frames", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--phase", choices=("all", "pixels", "timing"), default="all",
                        help="Pixel-check binaries have a -pixels suffix")
    parser.add_argument("--mixed-pixels", action="store_true",
                        help="Also check the scrolled document with mixed fonts and scripts")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    runner = runpy.run_path(str(Path(__file__).with_name("retained-render.py")))
    runner["record_session"](out, "before")
    system = runner["run"](["sw_vers"]) + runner["run"](["sysctl", "-n", "machdep.cpu.brand_string"])
    if os.environ.get("NAX_BIN"):
        system += runner["run"]([os.environ["NAX_BIN"], "--version"])
    (out / "system.txt").write_text(system)
    binaries = {"before": args.before.resolve(), "after": args.after.resolve()}

    if args.phase in ("all", "pixels"):
        compare_pixels(runner["sample"], binaries, out, "document")
        if args.mixed_pixels:
            compare_pixels(runner["sample"], binaries, out, "document-mixed")

    if args.phase in ("all", "timing"):
        samples = []
        for block, order in enumerate((("before", "after"), ("after", "before")), 1):
            for name in order:
                data, log = runner["sample"](binaries[name], "document", "standard", 20, 120, False)
                data.update(round=block, variant=name)
                samples.append(data)
                (out / f"{block}-{name}.log").write_text(log)
                print(f"{block} {name}: {data['cpuMs']:.3f} ms CPU/frame", flush=True)
        summary = {
            name: {key: statistics.median(s[key] for s in samples if s["variant"] == name)
                   for key in ("cpuMs", "p99Ms", "peakMiB")}
            for name in binaries
        }
        (out / "samples.json").write_text(json.dumps(samples, indent=2) + "\n")
        (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    runner["record_session"](out, "after")


if __name__ == "__main__":
    main()
