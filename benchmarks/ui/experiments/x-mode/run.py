#!/usr/bin/env python3
"""Compare .n, .x and asm without editing the application checkout (macOS arm64)."""
import argparse
import itertools
import json
import os
from pathlib import Path
import platform
import re
import shutil
import statistics
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BENCH = HERE.parent.parent
ROOT = BENCH.parent.parent
WARMUP = 20
FRAMES = 120


def run(args, cwd=None, env=None, timeout=180):
    p = subprocess.run(args, cwd=cwd, env=env, text=True, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=timeout)
    if p.returncode:
        raise RuntimeError(f"{args[0]} exited {p.returncode}\n{p.stdout[-5000:]}")
    return p.stdout


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"source no longer matches {old!r}")
    return text.replace(old, new)


def instrument(text):
    # Both clocks are read at completed-frame boundaries. The native smoke
    # hash includes the bitmap and queued text commands, and is read afterward.
    text = "#define NAXUI_MACOS_TEST_CONTROL 1\n" + text
    text = replace_once(text, "static uint64_t started_ns;",
                        "static uint64_t started_ns, cpu_start_ns;")
    text = replace_once(text, "started_ns = now;",
                        "started_ns = now;\n        cpu_start_ns = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);")
    text = replace_once(text, "            qsort(", '''            uint64_t elapsed = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu_start_ns;
            printf("CPU_NS %llu HASH %016llx\\n", (unsigned long long)elapsed, nui_frame_hash());
            qsort(''')
    return replace_once(text, "            fflush(stdout);",
                        "            fflush(stdout);\n            exit(0);")


def save_disassembly(binary, output):
    symbols = [s for s in run(["xcrun", "nm", "-j", binary]).splitlines()
               if re.search(r"(\.ops\.(offset|offset_scalar|offset_simd|clamp_dim)|\.clamp_work)$", s)]
    if not symbols:
        raise RuntimeError(f"no kernel symbols in {binary}")
    output.write_text(run(["xcrun", "llvm-objdump", "-d",
                           "--disassemble-symbols=" + ",".join(symbols), binary]))


def check_fp16(tmp, out, env):
    flags = run(["sysctl", "-a"]).splitlines()
    names = {"hw.optional.arm.FEAT_FP16", "hw.optional.arm.FEAT_CSSC",
             "machdep.cpu.brand_string"}
    features = dict(line.split(": ", 1) for line in flags if line.partition(":")[0] in names)
    (out / "cpu-features.json").write_text(json.dumps(features, indent=2) + "\n")
    if features.get("hw.optional.arm.FEAT_FP16") != "1":
        (out / "fp16.txt").write_text("Skipped: FEAT_FP16 is unavailable.\n")
        return
    shutil.copy2(HERE / "fp16.x", tmp)
    binary = tmp / "fp16-probe"
    run([env["NAX_BIN"], "build", "-o", binary, "fp16.x"], tmp, env)
    log = run([binary], env=env)
    if log.strip() != "FP16_OK":
        raise RuntimeError(log)
    symbol, = (s for s in run(["xcrun", "nm", "-j", binary]).splitlines()
               if s.endswith(".add_half8"))
    assembly = run(["xcrun", "llvm-objdump", "-d", "--mattr=+fullfp16",
                    "--disassemble-symbols=" + symbol, binary])
    (out / "fp16.txt").write_text(log + assembly)


def build_grid_counter(project, bench, layout, clamp_text, binary, env):
    # Count in a separate process so the counter adds no work to the timed variants.
    declaration, body = clamp_text.split("\n", 1)
    counted = ("#linkid naxui_bench_count_clamp\nfn naxui_bench_count_clamp()\n\n" +
               declaration + "\n    naxui_bench_count_clamp()\n" + body)
    (project / "core/layout.n").write_text(replace_once(layout, clamp_text, counted))
    wrapper = bench / "naxui-frames.m"
    source = replace_once(wrapper.read_text(), "static int warmup_frames;", """static int warmup_frames;
static uint64_t clamp_calls;
void naxui_bench_count_clamp(void) { ++clamp_calls; }
""")
    source = replace_once(source, "        started_ns = now;", "        clamp_calls = 0;\n        started_ns = now;")
    source = replace_once(source, "            qsort(", '''            printf("CLAMP_CALLS %llu\\n", (unsigned long long)clamp_calls);
            qsort(''')
    wrapper.write_text(source)
    return run([bench / "build-naxui-macos.sh", binary], project, dict(env, NAXUI_ROOT=str(project)))


def build(mode, tmp, out, env, suite):
    layout = (ROOT / "core/layout.n").read_text()
    start = layout.index("fn clamp_dim(")
    clamp_text = layout[start:layout.index("\n}", start) + 2]
    plain = "pub " + clamp_text + "\n"
    asm = (HERE / "kernels.x").read_text()
    scalar_clamp = asm.split("\npub asm offset_scalar")[0]
    naked_clamp = replace_once(scalar_clamp, "pub asm clamp_dim", "#naked\npub asm clamp_dim")
    variants = ("n", "x", "asm-scalar", "asm-simd") if mode == "micro" else ("n", "x", "asm-scalar")
    if suite == "naked":
        variants = ("n", "asm-scalar", "asm-naked")
    elif suite == "inst":
        arm64 = (HERE / "arm64.x").read_text()
        variants = ("asm-simd", "arm64-inst") if mode == "micro" else ("n", "asm-scalar", "arm64-inst")
        if mode == "micro":
            check_fp16(tmp, out, env)
    project = tmp / "source"
    project.mkdir()
    if mode == "grid":
        for folder in ("core", "desktop", "native", "scripts"):
            shutil.copytree(ROOT / folder, project / folder)
        shutil.copy2(ROOT / "package.toml", project)
        bench = project / "benchmarks/ui"
        bench.mkdir(parents=True)
        for file in ("ui.n", "build-naxui-macos.sh"):
            shutil.copy2(BENCH / file, bench)
        if (BENCH / "grid_values.x").is_file():
            shutil.copy2(BENCH / "grid_values.x", bench)
        (bench / "naxui-frames.m").write_text(instrument((BENCH / "naxui-frames.m").read_text()))
    for variant in variants:
        binary = tmp / variant
        if mode == "micro":
            # Use separate module directories to avoid .n/.x filename resolution
            # affecting which implementation is linked.
            folder = project / variant
            folder.mkdir()
            extension = "n" if variant == "n" else "x"
            source = plain + (HERE / "offset.n").read_text() if variant in ("n", "x") else asm
            if suite == "naked":
                source = {"n": plain, "asm-scalar": scalar_clamp, "asm-naked": naked_clamp}[variant]
            elif variant == "arm64-inst":
                loop = asm[asm.index("pub asm offset_simd"):].replace("VADD p, d", "FADD4S p, d")
                source = arm64 + "\n" + loop
            (folder / f"ops.{extension}").write_text(source)
            driver_file = "leaf.n" if suite == "naked" else "micro.n"
            driver = (HERE / driver_file).read_text().replace('"ops.n"', f'"ops.{extension}"')
            if variant == "arm64-inst":
                driver = driver.replace("ops.offset(", "ops.offset_simd(")
            elif suite != "naked" and variant.startswith("asm-"):
                driver = driver.replace("ops.offset(", "ops.offset_" + variant[4:] + "(")
            (folder / "main.n").write_text(driver)
            log = run([env["NAX_BIN"], "build", "-o", binary, "main.n"], folder, env)
            save_disassembly(binary, out / f"{variant}.asm.txt")
        else:
            if variant != "n":
                module = project / "core/xprobe"
                module.mkdir(exist_ok=True)
                helper = plain if variant == "x" else scalar_clamp
                if variant == "arm64-inst":
                    helper = arm64
                elif variant == "asm-naked":
                    helper = naked_clamp
                (module / "limits.x").write_text(helper)
                moved = replace_once(layout, clamp_text + "\n", "").replace("clamp_dim(", "limits.clamp_dim(")
                moved = replace_once(moved, "import fmt", 'import fmt\nimport "xprobe/limits.x"')
                (project / "core/layout.n").write_text(moved)
            log = run([bench / "build-naxui-macos.sh", binary], project,
                      dict(env, NAXUI_ROOT=str(project)))
        (out / f"{variant}.build.txt").write_text(log)
    if suite == "naked" and mode == "grid":
        log = build_grid_counter(project, bench, layout, clamp_text, tmp / "count", env)
        (out / "count.build.txt").write_text(log)
    return variants


def display(out, when):
    status = run([BENCH / "experiments/run.sh", "session"])
    (out / f"display-{when}.txt").write_text(status)
    if not re.search(r"^CGSSessionScreenIsLocked=(0|\(null\))$", status, re.M) or \
       "kCGSSessionOnConsoleKey=1" not in status or "kCGSessionLoginDoneKey=1" not in status:
        raise RuntimeError("an unlocked console is required for the grid benchmark")


def grid_sample(binary, env):
    log = run([binary, "grid", "-_NS_4445425547", "NO"],
              env=dict(env, BENCH_WARMUP=str(WARMUP), BENCH_FRAMES=str(FRAMES)), timeout=45)
    done = json.loads(re.search(r"^done (\{.*\})$", log, re.M)[1])
    m = re.search(r"^CPU_NS (\d+) HASH ([0-9a-f]{16})$", log, re.M)
    if done["frames"] != FRAMES or not m or "RENDER backend=metal first-frame=1" not in log:
        raise RuntimeError(log)
    done.update(cpuNs=int(m[1]), frameHash=m[2], cpuMsPerFrame=int(m[1]) / (FRAMES * 1e6))
    return done, log


def benchmark(mode, out, suite):
    if platform.system() != "Darwin" or platform.machine() != "arm64":
        raise RuntimeError("run on an Apple Silicon Mac")
    out.mkdir(parents=True)
    env = dict(os.environ)
    env.setdefault("NAX_BIN", str(Path(env["NAX_ROOT"]) / "bin/nax"))
    env.pop("NAXUI_MACOS_CONTROL_FILE", None)
    (out / "system.txt").write_text(run(["date", "-u"]) + run(["sw_vers"]) +
                                    run(["sysctl", "hw.model", "hw.memsize", "machdep.cpu.brand_string"]) +
                                    run([env["NAX_BIN"], "--version"]) + run(["git", "rev-parse", "HEAD"], ROOT))
    with tempfile.TemporaryDirectory(prefix="naxui-x-mode-") as work:
        tmp = Path(work)
        variants = build(mode, tmp, out, env, suite)
        if mode == "grid":
            display(out, "before")
        if mode == "grid" or suite == "naked":
            orders = list(itertools.permutations(variants))
        else:
            rotations = [variants[i:] + variants[:i] for i in range(len(variants))]
            orders = rotations + [tuple(reversed(row)) for row in rotations]
        samples = []
        with (out / "samples.jsonl").open("w") as data:
            for block, order in enumerate(orders, 1):
                for position, variant in enumerate(order, 1):
                    sample = dict(block=block, position=position, variant=variant)
                    if mode == "micro" and suite == "naked":
                        log = run([tmp / variant], env=env)
                        calls, elapsed, total = map(int, re.search(r"^LEAF (\d+) (\d+) (\d+)$", log, re.M).groups())
                        if calls <= 0 or calls % 32 or total != calls // 32 * 296:
                            raise RuntimeError(log)
                        sample.update(calls=calls, elapsedNs=elapsed, checksum=total, nsPerCall=elapsed / calls)
                    elif mode == "micro":
                        log = run([tmp / variant], env=env)
                        elapsed = int(re.search(r"^KERNEL_NS (\d+)$", log, re.M)[1])
                        sample.update(elapsedNs=elapsed, nsPerElement=elapsed / (4096 * 8192))
                    else:
                        done, log = grid_sample(tmp / variant, env)
                        sample.update(done)
                        (out / f"{block}-{variant}.txt").write_text(log)
                    samples.append(sample)
                    data.write(json.dumps(sample) + "\n")
                    data.flush()
        if mode == "grid":
            if suite == "naked":
                counted, log = grid_sample(tmp / "count", env)
                (out / "clamp-count.txt").write_text(log)
                if not re.search(r"^CLAMP_CALLS \d+$", log, re.M) or counted["frameHash"] != samples[0]["frameHash"]:
                    raise RuntimeError(log)
            display(out, "after")
            if len({s["frameHash"] for s in samples}) != 1:
                raise RuntimeError("different final frames")
        if mode == "grid":
            field = "cpuMsPerFrame"
        else:
            field = "nsPerCall" if suite == "naked" else "nsPerElement"
        summary = {}
        for variant in variants:
            vals = [s[field] for s in samples if s["variant"] == variant]
            summary[variant] = dict(median=statistics.median(vals), low=min(vals), high=max(vals))
        print(json.dumps({field: summary}, indent=2))
        (out / "summary.json").write_text(json.dumps({field: summary}, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["micro", "grid"])
    parser.add_argument("output", type=Path, help="new directory for this run")
    suite = parser.add_mutually_exclusive_group()
    suite.add_argument("--inst", dest="suite", action="store_const", const="inst",
                       help="compare explicit ARM64 instruction encodings")
    suite.add_argument("--naked", dest="suite", action="store_const", const="naked",
                       help="compare scalar clamp calls with and without a compiler-generated frame")
    args = parser.parse_args()
    benchmark(args.mode, args.output.resolve(), args.suite)
