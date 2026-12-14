"""Count work in the existing list and grid scenes between completed Metal frames."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'x-mode'))
from run import FRAMES, WARMUP, display, instrument, replace_once, run

COUNTERS = """rowFactories listArranges arrangedRows gridUpdates gridCells
    viewEvaluations windowLayouts frameCallbacks rowLayoutHits rowRecordings rowReplays
    axCommits axRows axRebuilds axNoFlatTree axCountChanges axOtherFallbacks
    lineRequests lineShapes backgroundRasterizations backgroundRects changedRectSlots
    backgroundUploads uploadedBytes""".split()


def insert(text, marker, addition):
    return replace_once(text, marker, marker + '\n' + addition)


def instrument_project(root, tmp):
    project = tmp / 'source'
    for folder in ('core', 'desktop', 'native', 'scripts'):
        shutil.copytree(root / folder, project / folder)
    shutil.copy2(root / 'package.toml', project)
    bench = project / 'benchmarks/ui'
    bench.mkdir(parents=True)
    for name in ('ui.n', 'naxui-frames.m', 'build-naxui-macos.sh'):
        shutil.copy2(root / 'benchmarks/ui' / name, bench)
    grid_values = root / 'benchmarks/ui/grid_values.x'
    if grid_values.is_file():
        shutil.copy2(grid_values, bench)
    layout = project / 'core/layout.n'
    signature = 'fn node_t.arrange_virtual(self, string path, int x, int y, int w, int h):box_t {'
    layout.write_text(replace_once(layout.read_text(), signature,
        '#linkid probe_list_arrange\nfn probe_list_arrange(int rows)\n\n' +
        signature + '\n    probe_list_arrange(self.children.len())'))
    native = project / 'native/native.n'
    src = native.read_text()
    for marker, counter in (
        ('fn eval_window_view(ref<run_window_t> w):ui.node_t {', 'viewEvaluations'),
        ('fn layout_root_scrolled(ui.node_t node, int w, int h, int scroll_y):ui.box_t {', 'windowLayouts'),
        ('if (w.update_frame as window_frame_fn_t)(w.root) {', 'frameCallbacks'),
    ):
        if marker in src:
            src = insert(src, marker, f'    probe_{counter}()')
            src += f'\n#linkid probe_{counter}\nfn probe_{counter}()\n'
    native.write_text(src)
    for filename, probes in (
        ('virtual_layout.n', [('if virtual_row_matches(&prior, &self) {', 'rowLayoutHits')]),
        ('virtual_paint.n', [('var created = new row_commands_t(parent_alpha = parent_alpha, theme_revision = g_theme_revision)',
                             'rowRecordings'),
                            ('var saved = recording as ref<row_commands_t>\n    if saved.commands.len() > 0 {',
                             'rowReplays')]),
    ):
        path = project / 'core' / filename
        if path.is_file():
            src = path.read_text()
            for marker, counter in probes:
                src = insert(src, marker, f'        probe_{counter}()')
                src += f'\n#linkid probe_{counter}\nfn probe_{counter}()\n'
            path.write_text(src)
    app = bench / 'ui.n'
    driver = insert(app.read_text(), 'fn list_row(int index):ui.node_t {', '    probe_new_row()')
    driver = insert(driver, 'fn update_grid(ui.node_t grid, int frame) {', '    probe_grid_update()')
    driver = driver.replace('var cells = row.children', 'var cells = row.children\n        probe_grid_cells(cells.len())')
    batch = 'fn update_grid_values(ui.node_t grid, [grid_values.cell_t] values, int frame) {'
    if batch in driver:
        driver = insert(driver, batch, '    probe_grid_update()')
    app.write_text(replace_once(driver, '#linkid naxui_bench_configure',
        '#linkid probe_new_row\nfn probe_new_row()\n#linkid probe_grid_update\nfn probe_grid_update()\n' +
        '#linkid probe_grid_cells\nfn probe_grid_cells(int cells)\n\n#linkid naxui_bench_configure'))

    backend = project / 'native/macos.m'
    src = backend.read_text()
    src = insert(src, 'if (ascent) *ascent = 0;\n    if (!text || !text[0] || size <= 0) return NULL;',
                 '    ++work.lineRequests;')
    src = insert(src, 'if (!attributed) return NULL;\n        CTLineRef line = CTLineCreateWithAttributedString(attributed);',
                 '        ++work.lineShapes;')
    src = insert(src, 'void nu_ax_record(const nu_ax_record_t *r, int64_t depth) {', '    ++work.axRows;')
    src = insert(src, 'void nu_ax_commit(void) {', '    ++work.axCommits;')
    src = replace_once(src, 'if (!ctx.axPassiveElements || old.rows.length != next.rows.length) return NO;',
        'if (!ctx.axPassiveElements) { ++work.axNoFlatTree; return NO; }\n' +
        '    if (old.rows.length != next.rows.length) { ++work.axCountChanges; return NO; }')
    src = insert(src, 'if (!nui_ax_patch(ctx, next, screenChanged)) {', '        ++work.axRebuilds;')
    src = insert(src, 'surface->rasterized_background.signature != surface->background.signature) {', """
        ++work.backgroundRasterizations;
        work.backgroundRects += surface->background.count;
        for (int i = 0; i < surface->background.count; ++i) {
            nu_background_rect_t now = surface->background.rects[i];
            if (!surface->rasterized_background_valid || i >= surface->rasterized_background.count) {
                ++work.changedRectSlots;
                continue;
            }
            nu_background_rect_t old = surface->rasterized_background.rects[i];
            if (!CGRectEqualToRect(now.rect, old.rect) || !CGRectEqualToRect(now.clip, old.clip) ||
                now.rgb != old.rgb || now.alpha != old.alpha || now.radius != old.radius)
                ++work.changedRectSlots;
        }""")
    src = insert(src, 'background_hash != g_mtl_background_hash) {',
        '        ++work.backgroundUploads;\n        work.uploadedBytes += height * stride;')
    backend.write_text(src)

    wrapper = bench / 'naxui-frames.m'
    fields = ', '.join(COUNTERS)
    counters = 'static struct { unsigned long long ' + fields + '; } work;\n'
    counters += """void probe_new_row(void) { ++work.rowFactories; }
void probe_list_arrange(long long rows) { ++work.listArranges; work.arrangedRows += rows; }
void probe_grid_update(void) { ++work.gridUpdates; }
void probe_grid_cells(long long cells) { work.gridCells += cells; }
"""
    for counter in ('viewEvaluations', 'windowLayouts', 'frameCallbacks',
                    'rowLayoutHits', 'rowRecordings', 'rowReplays'):
        counters += f'void probe_{counter}(void) {{ ++work.{counter}; }}\n'
    printed = '\n'.join(f'            printf("COUNT {k} %llu\\n", work.{k});' for k in COUNTERS)
    text = insert(instrument(wrapper.read_text()), 'started_ns = now;', '        memset(&work, 0, sizeof(work));')
    text = insert(text, '    } else if (frame > warmup_frames) {',
                  '        printf("FRAME %d %016llx\\n", frame - warmup_frames, nui_frame_hash());')
    text = replace_once(text, '            qsort(',
        '            work.axOtherFallbacks = work.axRebuilds - work.axNoFlatTree - work.axCountChanges;\n' +
        printed + '\n            qsort(')
    wrapper.write_text(counters + text)
    return project


def measure(root, out, reference, scenes=('list', 'grid'), grid_control=False):
    previous = json.loads(reference.read_text())
    out.mkdir(parents=True)
    display(out, 'before')
    result = {}
    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        project = instrument_project(root, tmp)
        binary = tmp / 'frame-counts'
        env = dict(os.environ, NAXUI_ROOT=str(project), BENCH_WARMUP=str(WARMUP), BENCH_FRAMES=str(FRAMES))
        env.pop('NAXUI_MACOS_CONTROL_FILE', None)
        (out / 'build.txt').write_text(run([project / 'benchmarks/ui/build-naxui-macos.sh', binary], project, env))
        if grid_control:
            env['NAXUI_BENCH_BATCH_GRID'] = '1'
        runs = [(scene, scene, env) for scene in scenes]
        if grid_control:
            runs.append(('grid-control', 'grid', dict(env, NAXUI_BENCH_BATCH_GRID='2')))
        for name, scene, run_env in runs:
            log = run([binary, scene, '-_NS_4445425547', 'NO'], env=run_env)
            (out / (name + '.txt')).write_text(log)
            done = json.loads(re.search(r'^done (.*)$', log, re.M)[1])
            signature = re.search(r'^CPU_NS \d+ HASH (\w+)$', log, re.M)[1]
            hashes = {r['hash'] for r in previous if r['scene'] == scene}
            counts = {k: int(v) for k, v in re.findall(r'^COUNT (\w+) (\d+)$', log, re.M)}
            frames = re.findall(r'^FRAME (\d+) (\w+)$', log, re.M)
            if (done['frames'] != FRAMES or 'RENDER backend=metal first-frame=1' not in log
                    or hashes != {signature} or set(counts) != set(COUNTERS)
                    or [int(i) for i, _ in frames] != list(range(1, FRAMES + 1))):
                raise ValueError(log)
            result[name] = dict(frames=FRAMES, hash=signature, counts=counts,
                                frameHashes=[h for _, h in frames])
        if grid_control:
            if result['grid']['frameHashes'] != result['grid-control']['frameHashes']:
                raise ValueError('grid frame signatures differ')
            batch = result['grid']['counts']
            if (batch['viewEvaluations'], batch['windowLayouts'], batch['frameCallbacks']) != (0, 0, FRAMES):
                raise ValueError(f'expected one paint callback per frame and no view evaluations or layouts: {batch}')
    display(out, 'after')
    (out / 'counts.json').write_text(json.dumps(result, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('root', 'output', 'reference_samples'):
        parser.add_argument(key, type=Path)
    parser.add_argument('--scene', choices=('list', 'grid'))
    parser.add_argument('--grid-control', action='store_true')
    args = parser.parse_args()
    if args.grid_control and (args.scene == 'list' or
                              not (args.root / 'benchmarks/ui/grid_values.x').is_file()):
        parser.error('--grid-control requires a checkout with the batched grid workload')
    measure(args.root.resolve(), args.output.resolve(), args.reference_samples.resolve(),
            (args.scene,) if args.scene else ('list', 'grid'), args.grid_control)
