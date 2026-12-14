"""Audit a completed aggregate benchmark directory and print the comparison tables."""
import json
from pathlib import Path
import re
from statistics import median
import sys


def audit_frame(directory, sample):
    block, scene, count, variant = (sample[k] for k in ('block', 'scene', 'count', 'variant'))
    log = (directory / f'{block}-{scene}-{count}-{variant}.log').read_text()
    result = json.loads(re.search(r'^done (.*)$', log, re.M)[1])
    cpu, signature = re.search(r'^CPU_NS (\d+) HASH ([a-f0-9]{16})$', log, re.M).groups()
    frames = sample['frames']
    assert result['frames'] == frames and 'RENDER backend=metal first-frame=1' in log
    assert sample['wallMs'] == result['wallUs'] / frames / 1000
    assert sample['cpuMs'] == int(cpu) / frames / 1e6
    assert sample['p99Ms'] == result['p99Us'] / 1000
    assert sample['hash'] == signature


def main(directory):
    samples = json.loads((directory / 'samples.json').read_text())
    groups = [(None, n) for n in (1, 600, 10000, 64000)]
    groups += [('aggregate', 600), ('aggregate', 64000), ('list', 0), ('grid', 0), ('document', 0)]
    assert len(samples) == len(groups) * 8
    for scene, count in groups:
        group = [r for r in samples if (r.get('scene'), r['count']) == (scene, count)]
        for variant in ('control', 'candidate'):
            assert sorted(r['block'] for r in group if r['variant'] == variant) == list(range(4))
        if scene:
            assert len({r['hash'] for r in group}) == 1
            for r in group:
                audit_frame(directory, r)
        for metric in (('wallMs', 'cpuMs') if scene else ('captureMs',)):
            old, new = [median(r[metric] for r in group if r['variant'] == variant)
                        for variant in ('control', 'candidate')]
            print(f'{scene or "capture":>10} {count:5} {metric:>9} {old:10.4f} {new:9.4f} {old / new:9.2f}x')
    sustained = json.loads((directory / 'sustained.json').read_text())
    assert sorted(r['block'] for r in sustained) == list(range(4))
    assert len({r['hash'] for r in sustained}) == 1
    for r in sustained:
        assert (r['scene'], r['count'], r['variant'], r['frames']) == ('aggregate', 64000, 'sustained', 120)
        audit_frame(directory, r)
    print('Sustained 64000', {k: median(r[k] for r in sustained) for k in ('cpuMs', 'wallMs', 'p99Ms')})


if __name__ == '__main__':
    main(Path(sys.argv[1]))
