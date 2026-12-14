"""Build two NaxUI checkouts and compare completed Metal frames on one Mac."""
import argparse
import json
import os
from pathlib import Path
import re
import statistics
import tempfile

from run import FRAMES, WARMUP, display, instrument, run

SCENES = ('list', 'grid', 'document')


def build(root, binary, nax_root=None):
    bench = root / 'benchmarks/ui'
    wrapper = instrument((bench / 'naxui-frames.m').read_text())
    wrapper = wrapper.replace('"../../native/macos.m"', json.dumps(str(root / 'native/macos.m')))
    wrapper = '#include <libproc.h>\n' + wrapper
    wrapper = wrapper.replace('            printf("CPU_NS', '''            struct rusage_info_v4 usage = {0};
            if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&usage) != 0) exit(1);
            printf("PEAK_BYTES %llu\\n", (unsigned long long)usage.ri_lifetime_max_phys_footprint);
            printf("CPU_NS''')
    source = binary.with_suffix('.m')
    source.write_text(wrapper)
    env = dict(os.environ, NAXUI_ROOT=str(root))
    if nax_root is not None:
        env['NAX_ROOT'] = str(nax_root)
    run([bench / 'build-naxui-macos.sh', binary, source], cwd=root, env=env)


def compare(control, candidate, out, scenes=SCENES, candidate_nax_root=None, grid_batch=False):
    out.mkdir(parents=True)
    env = dict(os.environ, BENCH_WARMUP=str(WARMUP), BENCH_FRAMES=str(FRAMES))
    env.pop('NAXUI_MACOS_CONTROL_FILE', None)
    with tempfile.TemporaryDirectory() as work:
        binaries = {name: Path(work) / name for name in ('control', 'candidate')}
        build(control, binaries['control'])
        if grid_batch:
            binaries['candidate'] = binaries['control']
        else:
            build(candidate, binaries['candidate'], candidate_nax_root)
        display(out, 'before')
        samples = []
        for block in range(4):
            order = ('control', 'candidate') if block % 2 == 0 else ('candidate', 'control')
            for scene in scenes:
                for name in order:
                    run_env = env
                    if grid_batch:
                        run_env = dict(env, NAXUI_BENCH_BATCH_GRID='2' if name == 'control' else '1')
                    log = run([binaries[name], scene, '-_NS_4445425547', 'NO'], env=run_env)
                    (out / f'{block + 1}-{scene}-{name}.txt').write_text(log)
                    done = json.loads(re.search(r'^done (\{.*\})$', log, re.M)[1])
                    if done['frames'] != FRAMES or 'RENDER backend=metal first-frame=1' not in log:
                        raise ValueError(log)
                    cpu, signature = re.search(r'^CPU_NS (\d+) HASH ([0-9a-f]{16})$', log, re.M).groups()
                    peak = int(re.search(r'^PEAK_BYTES (\d+)$', log, re.M)[1])
                    samples.append(dict(block=block + 1, scene=scene, variant=name,
                                        hash=signature, cpuMs=int(cpu) / FRAMES / 1e6,
                                        p99Ms=done['p99Us'] / 1000, peakMiB=peak / 2**20))
        display(out, 'after')
    (out / 'samples.json').write_text(json.dumps(samples, indent=2) + '\n')
    summary = {}
    for scene in scenes:
        rows = [s for s in samples if s['scene'] == scene]
        if len({s['hash'] for s in rows}) != 1:
            raise ValueError(f'{scene}: final frame signatures differ')
        summary[scene] = {}
        for variant in ('control', 'candidate'):
            summary[scene][variant] = {key: statistics.median(
                r[key] for r in rows if r['variant'] == variant) for key in ('cpuMs', 'p99Ms', 'peakMiB')}
    (out / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('control', 'candidate', 'output'):
        parser.add_argument(arg, type=Path)
    parser.add_argument('--scene', choices=SCENES,
                        help='limit the comparison to one workload')
    parser.add_argument('--candidate-nax-root', type=Path,
                        help='use a separate NAX_ROOT for the candidate build')
    parser.add_argument('--grid-batch', action='store_true',
                        help='compare grid update paths in one binary built from the same checkout')
    args = parser.parse_args()
    if args.grid_batch and (args.scene != 'grid' or args.control.resolve() != args.candidate.resolve()
                            or args.candidate_nax_root or
                            not (args.control / 'benchmarks/ui/grid_values.x').is_file()):
        parser.error('--grid-batch requires --scene grid, one checkout and one Nax toolchain')
    selected = (args.scene,) if args.scene else SCENES
    nax_root = args.candidate_nax_root.resolve() if args.candidate_nax_root else None
    compare(args.control.resolve(), args.candidate.resolve(), args.output.resolve(),
            selected, nax_root, args.grid_batch)
