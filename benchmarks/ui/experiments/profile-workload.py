"""Collect symbolized main-thread stacks during the stock Mac UI workloads."""
import argparse
import gzip
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'x-mode'))
from run import display


def stack_counts(report, groups):
    """Count each main-thread sample once per named group, including callees."""
    graph = report.split('Call graph:\n', 1)[1]
    main = re.search(r'^    (\d+) Thread_[^\n]*Main Thread[^\n]*\n(.*?)(?=^    \d+ Thread_|^Total number in stack)',
                     graph, re.M | re.S)
    if not main:
        raise ValueError('No main thread call graph')
    counts = dict.fromkeys(groups, 0)
    active = []
    for line in main[2].splitlines():
        frame = re.match(r'^    ([+!:| ]+?)(\d+) (.+?)  \(in ', line)
        if not frame:
            continue
        indent = len(frame[1])
        while active and active[-1][0] >= indent:
            active.pop()
        inherited = active[-1][1] if active else set()
        matched = {key for key, pattern in groups.items() if pattern.search(frame[3])}
        for key in matched - inherited:
            counts[key] += int(frame[2])
        active.append((indent, inherited | matched))
    return {'mainThreadSamples': int(main[1]), 'inclusiveSamples': counts}


GROUPS = {k: re.compile(v) for k, v in {
    'appX': r'\.core\.kernels\.(?:ascii|geometry|flex)\.',
    'axUpdate': r'\.native\.update_accessibility$',
    'axCommit': r'^nu_ax_commit$',
    'axNativeBuildOrPatch': r'^nui_ax_(?:patch|publish)$|^nui_a11y_(?:rebuild|build_node)$',
    'axRectLookup': r'^NSAccessibilityGetRectValueForAttribute$',
    'drawState': r'\.native\.draw_state_ui$',
    'hitRoot': r'\.native\.hit_root$',
    'windowRelayout': r'\.native\.relayout_window$',
    'columnArrange': r'\.core\.node_t\.arrange_column$',
    'measureNode': r'\.core\.node_t\.measure_node$',
    'nativeWrap': r'^nui_wrap_text$',
    'fittingLineWidth': r'\.core\.fitting_line_width$',
    'coreTextShaping': r'^CTLineCreateWithAttributedString$',
    'glyphQuads': r'^nui_build_glyph_quads$',
    'backgroundRaster': r'^nui_rasterize_background$',
    'backgroundTextureUpload': r'^-\[IOGPUMetalTexture replaceRegion:',
    'gridUpdate': r'(?:^|\.)update_grid$',
    'format': r'\.sprintf(?:_|$)|fmt\.sprintf',
    'setAdd': r'^rt_set_add$',
    'directionResolution': r'\.with_resolved_directions$',
    'transitionTree': r'\.transition_(?:tree|from)$',
    'gcAllocation': r'^gc_malloc(?:_size)?$|^rti_gc_malloc$|^rt_(?:gc_malloc|gc_malloc_size)$',
    'gcWork': r'^runtime_gc$|^gc_work$|^sweep_span$|^mark_ptr$',
    'nextDrawable': r'nextDrawable\]$',
    'metalCompletion': r'waitUntilCompleted\]$',
    'metalDrawableOrCompletion': r'nextDrawable\]|waitUntilCompleted\]',
}.items()}


def profile(binary, scene, out):
    log = out / f'{scene}.log'
    env = dict(os.environ, BENCH_WARMUP='20', BENCH_FRAMES='900')
    env.pop('NAXUI_MACOS_CONTROL_FILE', None)
    raw = out / f'{scene}.sample.txt'
    with log.open('w') as stream:
        app = subprocess.Popen([binary, scene, '-_NS_4445425547', 'NO'],
                               env=env, stdout=stream, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 30
            while '\nstart\n' not in log.read_text():
                if app.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(log.read_text())
                time.sleep(.05)
            subprocess.run(['/usr/bin/sample', str(app.pid), '8', '1', '-file', raw], check=True)
            # A profile covering idle frames is invalid.
            if '\ndone ' in log.read_text():
                raise RuntimeError(f'{scene} finished during sampling')
            deadline = time.monotonic() + 50
            while '\ndone ' not in log.read_text():
                if app.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(log.read_text())
                time.sleep(.1)
            done = json.loads(re.search(r'^done (.*)$', log.read_text(), re.M)[1])
            if done['frames'] != 900 or 'RENDER backend=metal first-frame=1' not in log.read_text():
                raise ValueError(log.read_text())
        finally:
            if app.poll() is None:
                app.terminate()
                app.wait(timeout=10)
    report = raw.read_text()
    result = stack_counts(report, GROUPS)
    (out / (raw.name + '.gz')).write_bytes(gzip.compress(report.encode(), mtime=0))
    raw.unlink()
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path, help='normal benchmark executable, with symbols')
    parser.add_argument('output', type=Path)
    parser.add_argument('--scene', action='append', choices=('list', 'grid', 'document'),
                        help='capture the selected scene, repeat for additional scenes')
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True)
    display(out, 'before')
    scenes = args.scene or ('list', 'grid', 'document')
    results = {scene: profile(args.binary.resolve(), scene, out) for scene in scenes}
    display(out, 'after')
    (out / 'counts.json').write_text(json.dumps(results, indent=2) + '\n')
