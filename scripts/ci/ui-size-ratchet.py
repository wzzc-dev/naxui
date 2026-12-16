#!/usr/bin/env python3
"""Decide the benchmarks/ui macOS size gate and emit its JSON evidence.

The ratchet baseline is the owner-approved liveness artifact measured with
Apple `strip -x`. The 11.5 MiB and 9.5 MiB targets are recorded as stretch
targets and never affect the exit code.
"""

from __future__ import annotations

import argparse
import json
import platform
import sys
from pathlib import Path


def load_config(path: Path) -> dict:
    with path.open(encoding="utf-8") as handle:
        config = json.load(handle)
    required = (
        "artifact",
        "ratchet_baseline_bytes",
        "ratchet_tolerance_bytes",
        "stretch_11_5_bytes",
        "stretch_9_5_bytes",
        "historical_bytes",
    )
    missing = [key for key in required if key not in config]
    if missing:
        raise SystemExit(f"error: {path} is missing {', '.join(missing)}")
    for key in required[1:]:
        if not isinstance(config[key], int) or isinstance(config[key], bool):
            raise SystemExit(f"error: {path}: {key} must be an integer")
    return config


def stretch_status(measured: int, target: int) -> str:
    return "met" if measured <= target else "not-met"


def evaluate(config: dict, liveness: int, liveness_strip: str) -> dict:
    baseline = config["ratchet_baseline_bytes"]
    tolerance = config["ratchet_tolerance_bytes"]
    limit = baseline + tolerance
    delta = liveness - baseline
    stripped = liveness_strip == "stripped"
    return {
        "ratchet_baseline_bytes": baseline,
        "ratchet_tolerance_bytes": tolerance,
        "ratchet_limit_bytes": limit,
        "ratchet_delta_bytes": delta,
        "ratchet_pass": stripped and liveness <= limit,
        "stretch_11_5": stretch_status(liveness, config["stretch_11_5_bytes"]),
        "stretch_9_5": stretch_status(liveness, config["stretch_9_5_bytes"]),
    }


def build_document(
    config: dict,
    liveness: int,
    canonical: int | None,
    liveness_strip: str,
    canonical_strip: str,
) -> dict:
    evaluation = evaluate(config, liveness, liveness_strip)
    liveness_stripped = liveness_strip == "stripped"
    canonical_stripped = canonical_strip == "stripped"
    gate_11_5 = stretch_status(liveness, config["stretch_11_5_bytes"])
    gate_9_5 = stretch_status(liveness, config["stretch_9_5_bytes"])
    return {
        "artifact": config["artifact"],
        "host": {
            "system": platform.system(),
            "machine": platform.machine(),
            "mac_ver": platform.mac_ver()[0],
        },
        "strip": "Apple strip -x",
        "liveness_strip_status": liveness_strip,
        "canonical_strip_status": canonical_strip,
        "liveness_bytes": liveness,
        "canonical_bytes": canonical,
        "liveness_stripped_bytes": liveness if liveness_stripped else None,
        "canonical_stripped_bytes": canonical if canonical_stripped else None,
        "delta_stripped_bytes": canonical - liveness
        if canonical is not None and liveness_stripped and canonical_stripped
        else None,
        "historical_bytes": config["historical_bytes"],
        "ratchet_baseline_bytes": evaluation["ratchet_baseline_bytes"],
        "ratchet_tolerance_bytes": evaluation["ratchet_tolerance_bytes"],
        "ratchet_limit_bytes": evaluation["ratchet_limit_bytes"],
        "ratchet_delta_bytes": evaluation["ratchet_delta_bytes"],
        "ratchet_pass": evaluation["ratchet_pass"],
        "stretch_11_5": evaluation["stretch_11_5"],
        "stretch_9_5": evaluation["stretch_9_5"],
        "target_11_5_bytes": config["stretch_11_5_bytes"],
        "target_9_5_bytes": config["stretch_9_5_bytes"],
        "gap_11_5_bytes": max(0, liveness - config["stretch_11_5_bytes"])
        if liveness_stripped
        else None,
        "gap_9_5_bytes": max(0, liveness - config["stretch_9_5_bytes"])
        if liveness_stripped
        else None,
        "gate_11_5": {
            "target_bytes": config["stretch_11_5_bytes"],
            "status": gate_11_5,
            "gap_bytes": max(0, liveness - config["stretch_11_5_bytes"])
            if liveness_stripped
            else None,
            "enforced": False,
        },
        "gate_9_5": {
            "target_bytes": config["stretch_9_5_bytes"],
            "status": gate_9_5,
            "gap_bytes": max(0, liveness - config["stretch_9_5_bytes"])
            if liveness_stripped
            else None,
            "enforced": False,
        },
    }


def write_document(path: Path, document: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8") as handle:
        json.dump(document, handle, indent=2)
        handle.write("\n")


def report(document: dict, liveness: int, canonical: int | None) -> int:
    print(
        f"benchmarks/ui liveness: {liveness:,} B "
        f"({liveness / (1024 * 1024):.3f} MiB) "
        f"strip={document['liveness_strip_status']}"
    )
    if canonical is not None:
        print(
            f"benchmarks/ui canonical: {canonical:,} B "
            f"({canonical / (1024 * 1024):.3f} MiB) "
            f"strip={document['canonical_strip_status']}"
        )

    baseline = document["ratchet_baseline_bytes"]
    tolerance = document["ratchet_tolerance_bytes"]
    limit = document["ratchet_limit_bytes"]
    delta = document["ratchet_delta_bytes"]
    outcome = "PASS" if document["ratchet_pass"] else "FAIL"
    print(
        f"benchmarks/ui ratchet: {liveness:,} B baseline={baseline:,} "
        f"tolerance={tolerance:,} limit={limit:,} delta={delta:,} B {outcome}"
    )
    def gap_text(value: int | None) -> str:
        return "unknown" if value is None else f"{value:,} B"

    print(
        "stretch 11.5 MiB: "
        f"{document['stretch_11_5']} gap={gap_text(document['gap_11_5_bytes'])}"
    )
    print(
        "stretch 9.5 MiB: "
        f"{document['stretch_9_5']} gap={gap_text(document['gap_9_5_bytes'])}"
    )

    if document["liveness_strip_status"] != "stripped":
        print(
            "error: benchmarks/ui liveness artifact is not stripped "
            f"({document['liveness_strip_status']}); "
            "refusing to pass an unmeasured gate",
            file=sys.stderr,
        )
        return 1
    if liveness > limit:
        print(
            f"error: benchmarks/ui liveness artifact regressed by {delta:,} B "
            f"over the {baseline:,} B baseline "
            f"(limit {limit:,} B)",
            file=sys.stderr,
        )
        return 1
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--liveness-bytes", required=True, type=int)
    parser.add_argument("--liveness-strip", required=True)
    parser.add_argument("--canonical-bytes", type=int)
    parser.add_argument("--canonical-strip", default="unknown")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    config = load_config(args.config)
    document = build_document(
        config,
        args.liveness_bytes,
        args.canonical_bytes,
        args.liveness_strip,
        args.canonical_strip,
    )
    write_document(args.output, document)
    return report(document, args.liveness_bytes, args.canonical_bytes)


if __name__ == "__main__":
    raise SystemExit(main())
