"""Compare capture cost and completed macOS Metal frames in two NaxUI trees."""
import json
import os
from pathlib import Path
import re
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'x-mode'))
from compare import build
from run import display, run


def frame_sample(binary, scene, count, warmup, frames, out, block, variant):
    env = dict(os.environ, BENCH_WARMUP=str(warmup), BENCH_FRAMES=str(frames),
               BENCH_AMOUNTS=str(count))
    env.pop('NAXUI_MACOS_CONTROL_FILE', None)
    log = run([binary, scene, '-_NS_4445425547', 'NO'], env=env)
    (out / f'{block}-{scene}-{count}-{variant}.log').write_text(log)
    done = json.loads(re.search(r'^done (.*)$', log, re.M)[1])
    cpu, signature = re.search(r'^CPU_NS (\d+) HASH (\w+)$', log, re.M).groups()
    if done['frames'] != frames or 'RENDER backend=metal first-frame=1' not in log:
        raise ValueError(log)
    return dict(block=block, count=count, scene=scene, variant=variant, frames=frames,
                cpuMs=int(cpu) / frames / 1e6, wallMs=done['wallUs'] / frames / 1000,
                p99Ms=done['p99Us'] / 1000, hash=signature)


def compare(control, candidate, out):
    out.mkdir(parents=True)
    display(out, 'before')
    samples = []
    with tempfile.TemporaryDirectory() as tmp:
        for variant, root in [('control', control), ('candidate', candidate)]:
            program = Path(tmp) / variant
            run([os.environ['NAX_BIN'], 'build', '-o', str(program) + '-capture',
                 str(root / 'benchmarks/ui/experiments/signal-capture/aggregate.n')], root)
            build(root, program)
        for block in range(4):
            order = ('control', 'candidate') if block % 2 == 0 else ('candidate', 'control')
            for count, passes in [(1, 500), (600, 10), (10000, 2), (64000, 1)]:
                for variant in order:
                    program = Path(tmp) / variant
                    log = run([str(program) + '-capture', str(count), str(passes)])
                    elapsed = int(re.fullmatch(r'TOTAL_NS (\d+)\s*', log)[1])
                    samples.append(dict(block=block, count=count, variant=variant,
                                        captureMs=elapsed / passes / 1e6))
            (out / 'samples.json').write_text(json.dumps(samples, indent=2) + '\n')
            for scene, count in [('aggregate', 600), ('aggregate', 64000),
                                 ('list', 0), ('grid', 0), ('document', 0)]:
                warmup, frames = (1, 3) if count == 64000 else (20, 120)
                for variant in order:
                    samples.append(frame_sample(Path(tmp) / variant, scene, count, warmup, frames,
                                                out, block, variant))
                if samples[-1]['hash'] != samples[-2]['hash']:
                    raise ValueError(f'Frame mismatch for {scene} at {count}')
            (out / 'samples.json').write_text(json.dumps(samples, indent=2) + '\n')
        sustained = [frame_sample(Path(tmp) / 'candidate', 'aggregate', 64000, 20, 120,
                                  out, i, 'sustained') for i in range(4)]
        (out / 'sustained.json').write_text(json.dumps(sustained, indent=2) + '\n')
    display(out, 'after')


if __name__ == '__main__':
    compare(*(Path(arg).resolve() for arg in sys.argv[1:]))
