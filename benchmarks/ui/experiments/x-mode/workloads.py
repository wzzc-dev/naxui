"""Run identical headless layout and text workloads against two core implementations."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import tempfile

from run import HERE, run


def compare(control, candidate, out):
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as work:
        tmp = Path(work)
        for name, root in [('control', control), ('candidate', candidate)]:
            project = tmp / name
            project.mkdir()
            shutil.copytree(root / 'core', project / 'core')
            shutil.copy2(root / 'package.toml', project)
            shutil.copy2(HERE / 'workloads.n', project)
            run([os.environ['NAX_BIN'], 'build', '-o', 'bench', 'workloads.n'], project)
        samples = []
        for block in range(4):
            order = ('control', 'candidate') if block % 2 == 0 else ('candidate', 'control')
            for scene in ('wrap', 'text'):
                for name in order:
                    log = run([tmp / name / 'bench', scene])
                    elapsed = int(re.fullmatch(scene.upper() + r'_NS (\d+)\s*', log)[1])
                    samples.append(dict(block=block + 1, scene=scene, variant=name, elapsedNs=elapsed))
        (out / 'samples.json').write_text(json.dumps(samples, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('control', 'candidate', 'output'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    compare(args.control, args.candidate, args.output)
