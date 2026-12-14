"""Time non-overlapping process CPU intervals between completed macOS UI frames."""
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
from run import display, replace_once, run

ROOT = HERE.parents[2]
BENCH = ROOT / 'benchmarks/ui'
SCENES = ('list', 'grid', 'document')
WRAPPER = '''
#include <pthread.h>
static uint64_t clear_cpu, present_cpu, completed_cpu;
static uint64_t update_total, paint_total, present_total;
static uint64_t phase_start[5], phase_frame[5], phase_total[5];
static pthread_t presenting_thread;
static uint64_t thread_start;

static uint64_t cpu(void) {
    return clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
}

void stage_begin(int64_t phase) { phase_start[phase] = cpu(); }
void stage_end(int64_t phase) { phase_frame[phase] += cpu() - phase_start[phase]; }

void nu_clear(int w, int h, int rgb) {
    clear_cpu = cpu();
    frame_stage_clear(w, h, rgb);
}
'''

DOCUMENT_TIMING = r'''
enum {
    DOC_BACKGROUND_RASTER, DOC_BACKGROUND_UPLOAD, DOC_GLYPHS, DOC_DRAWABLE,
    DOC_ENCODE, DOC_COMPLETION, DOC_STAGE_COUNT
};
static const char *document_stage_names[] = {
    "backgroundRaster", "backgroundUpload", "glyphsAndBuffers", "nextDrawable",
    "encodeAndCommit", "waitForCompletion",
};
static struct {
    uint64_t calls, cpu_start, wall_start, cpu_ns, wall_ns;
} document_stages[DOC_STAGE_COUNT];
static bool document_measuring;
static uint64_t document_measure_calls, document_wrap_calls, document_wrap_misses,
    document_hashed_bytes, document_uploaded_bytes, document_gpu_samples, document_gpu_ns;

static void document_begin(int stage) {
    if (!document_measuring) return;
    document_stages[stage].wall_start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    document_stages[stage].cpu_start = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
}

static void document_end(int stage) {
    if (!document_measuring) return;
    document_stages[stage].cpu_ns += clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)
        - document_stages[stage].cpu_start;
    document_stages[stage].wall_ns += clock_gettime_nsec_np(CLOCK_UPTIME_RAW)
        - document_stages[stage].wall_start;
    document_stages[stage].calls++;
}

static void document_report(void) {
    for (int i = 0; i < DOC_STAGE_COUNT; i++) {
        printf("DOCUMENT_STAGE %s %llu %llu %llu\n", document_stage_names[i],
               (unsigned long long)document_stages[i].calls,
               (unsigned long long)document_stages[i].cpu_ns,
               (unsigned long long)document_stages[i].wall_ns);
    }
    printf("DOCUMENT_WORK %llu %llu %llu %llu %llu %llu %llu\n",
           (unsigned long long)document_measure_calls, (unsigned long long)document_wrap_calls,
           (unsigned long long)document_wrap_misses, (unsigned long long)document_hashed_bytes,
           (unsigned long long)document_uploaded_bytes, (unsigned long long)document_gpu_samples,
           (unsigned long long)document_gpu_ns);
}
'''


def instrument_document(backend, source):
    code = backend.read_text()
    anchor = 'static nu_typesetter_cache_t *nui_typesetter_for('
    code = replace_once(code, anchor, DOCUMENT_TIMING + '\n' + anchor)
    code = replace_once(code, '    uint64_t hash = nui_hash_mix(1469598103934665603ULL, text, (size_t)length);',
                        '    if (document_measuring) document_hashed_bytes += length;\n'
                        '    uint64_t hash = nui_hash_mix(1469598103934665603ULL, text, (size_t)length);')
    code = replace_once(code, '    nu_wrap_t *wrap = &ways[g_wrap_layout_next[set]];',
                        '    if (document_measuring) document_wrap_misses++;\n'
                        '    nu_wrap_t *wrap = &ways[g_wrap_layout_next[set]];')
    code = replace_once(code, '    *count = 0;\n    if (length <= 0 || length >= NU_TEXT_BYTES_MAX',
                        '    if (document_measuring) document_wrap_calls++;\n'
                        '    *count = 0;\n    if (length <= 0 || length >= NU_TEXT_BYTES_MAX')
    code = replace_once(code, '    nui_wrap_text(text, length, size, bold, width, count, &entry);',
                        '    if (document_measuring) document_measure_calls++;\n'
                        '    nui_wrap_text(text, length, size, bold, width, count, &entry);')

    start = code.index('static int nui_metal_present(void) {')
    end = code.index('\n}', start) + 2
    present = code[start:end]
    for name, first, last in (
        ('BACKGROUND_RASTER', '    nui_rasterize_background(&g_back);',
         '    nui_rasterize_background(&g_back);'),
        ('BACKGROUND_UPLOAD', '        [g_mtl_texture replaceRegion:', 'bytesPerRow:stride];'),
        ('GLYPHS', '    glyph_status = nui_build_glyph_quads();\n    if (glyph_status == 2) {',
         '    g_mtl_layer.contentsScale = g_pixel_scale;'),
        ('DRAWABLE', '    drawable = [g_mtl_layer nextDrawable];', '    drawable = [g_mtl_layer nextDrawable];'),
        ('ENCODE', '    command_buffer = [g_mtl_queue commandBuffer];', '    [command_buffer commit];'),
        ('COMPLETION', '    [command_buffer waitUntilCompleted];', '    [command_buffer waitUntilCompleted];'),
    ):
        indent = first[:len(first) - len(first.lstrip())]
        present = replace_once(present, first, f'{indent}document_begin(DOC_{name});\n{first}')
        present = replace_once(present, last, f'{last}\n{indent}document_end(DOC_{name});')
    upload_bytes = ('upload_region.size.width * upload_region.size.height * 4'
                    if 'replaceRegion:upload_region' in present else 'height * stride')
    present = replace_once(present, '        document_end(DOC_BACKGROUND_UPLOAD);',
                           '        document_end(DOC_BACKGROUND_UPLOAD);\n'
                           f'        if (document_measuring) document_uploaded_bytes += {upload_bytes};')
    present = replace_once(present, '    document_end(DOC_COMPLETION);', '''
    document_end(DOC_COMPLETION);
    if (document_measuring) {
        double gpu_start = command_buffer.GPUStartTime;
        double gpu_end = command_buffer.GPUEndTime;
        if (gpu_start > 0 && gpu_end >= gpu_start) {
            document_gpu_samples++;
            document_gpu_ns += (uint64_t)((gpu_end - gpu_start) * 1e9);
        }
    }'''.lstrip('\n'))
    backend.write_text(code[:start] + present + code[end:])
    source = replace_once(source, '        presenting_thread = pthread_self();',
                          '        document_measuring = true;\n        presenting_thread = pthread_self();')
    source = replace_once(source, '            printf("UPDATE ', '            document_report();\n            printf("UPDATE ')
    return source


def document_details(log, frames):
    work = re.search(r'^DOCUMENT_WORK ((?:\d+ ?){7})$', log, re.M)
    fields = ('measureCalls', 'wrapCalls', 'wrapCacheMisses', 'hashedTextBytes',
              'uploadedBackgroundBytes', 'gpuSamples', 'gpuNs')
    result = dict(zip(fields, map(int, work[1].split())))
    result['gpuMs'] = result['gpuNs'] / (1e6 * result['gpuSamples']) if result['gpuSamples'] else None
    result['metal'] = {
        name: dict(calls=int(count), mainThreadMs=int(cpu) / (1e6 * frames),
                   wallMs=int(wall) / (1e6 * frames))
        for name, count, cpu, wall in re.findall(r'^DOCUMENT_STAGE (\w+) (\d+) (\d+) (\d+)$', log, re.M)
    }
    return result


def measure(out, scenes=SCENES, blocks=3, grid_control=False, detail_document=False):
    out.mkdir(parents=True)
    source = (BENCH / 'naxui-frames.m').read_text()
    source = '#define nu_clear frame_stage_clear\n' + source
    source = source.replace('"../../native/macos.m"', json.dumps(str(ROOT / 'native/macos.m')))
    source = replace_once(source, '#undef nu_present', '#undef nu_present\n#undef nu_clear\n' + WRAPPER)
    source = replace_once(source, '    naxui_bench_platform_present();',
                          '    present_cpu = cpu();\n    naxui_bench_platform_present();\n    uint64_t end = cpu();')
    source = replace_once(source, '    if (frame == 1)', '''
    if (frame == warmup_frames) {
        presenting_thread = pthread_self();
        thread_start = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    }
    if (frame == warmup_frames + measured_frames) {
        if (!pthread_equal(presenting_thread, pthread_self())) exit(2);
        uint64_t elapsed = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - thread_start;
        printf("FRAME_THREAD %d %llu\\n", pthread_main_np(), (unsigned long long)elapsed);
    }
    if (frame > warmup_frames) {
        if (clear_cpu < completed_cpu || present_cpu < clear_cpu || end < present_cpu) exit(2);
        update_total += clear_cpu - completed_cpu;
        paint_total += present_cpu - clear_cpu;
        present_total += end - present_cpu;
    }
    for (int i = 0; i < 5; i++) {
        if (frame > warmup_frames) phase_total[i] += phase_frame[i];
        phase_frame[i] = 0;
    }
    completed_cpu = end;
    if (frame == 1)''')
    source = replace_once(source, '            qsort(', '''
            printf("UPDATE %llu %llu %llu %llu %llu\\n", phase_total[0], phase_total[1],
                   phase_total[2], phase_total[3], phase_total[4]);
            printf("STAGES %llu %llu %llu\\n", update_total, paint_total, present_total);
            qsort(''')
    source = replace_once(source, '            fflush(stdout);', '            fflush(stdout);\n            exit(0);')
    samples = []
    with tempfile.TemporaryDirectory() as work:
        wrapper = Path(work) / 'stages.m'
        binary = Path(work) / 'stages'
        project = Path(work) / 'project'
        for directory in ('core', 'native', 'desktop'):
            shutil.copytree(ROOT / directory, project / directory)
        for path in ('package.toml', 'scripts/lib.sh', 'benchmarks/ui/ui.n'):
            (project / path).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / path, project / path)
        grid_values = ROOT / 'benchmarks/ui/grid_values.x'
        if grid_values.is_file():
            shutil.copy2(grid_values, project / 'benchmarks/ui')
        native = project / 'native/native.n'
        code = native.read_text()
        # These calls do not overlap in the animated benchmark scenes.
        calls = ('w.root = apply_saved_scroll_offsets(eval_window_view(w), w.scroll_offsets)',
                 'relayout_window(w)', 'settle_window_tree(w)', 'update_accessibility(w, now)')
        a = code.index('fn settle_window(ref<run_window_t> w)')
        b = code.index('fn settle_window_tree', a)
        settle = code[a:b]
        for phase, call in enumerate(calls[:3]):
            settle = replace_once(settle, '    ' + call,
                                  f'    stage_begin({phase})\n    {call}\n    stage_end({phase})')
        code = code[:a] + settle + code[b:]
        code = replace_once(code, '            ' + calls[3],
                            '            stage_begin(3)\n            ' + calls[3] + '\n            stage_end(3)')
        callback = '                if nu_select_window(w.state.id) != 0 { update_window_frame(w) }'
        if callback in code:
            code = replace_once(code, callback,
                                f'                stage_begin(4)\n{callback}\n                stage_end(4)')
        native.write_text(code + '\n#linkid stage_begin\nfn stage_begin(int phase)\n'
                          + '#linkid stage_end\nfn stage_end(int phase)\n')
        if detail_document:
            backend = project / 'native/macos.m'
            source = replace_once(source, json.dumps(str(ROOT / 'native/macos.m')), json.dumps(str(backend)))
            source = instrument_document(backend, source)
        wrapper.write_text(source)
        run([BENCH / 'build-naxui-macos.sh', binary, wrapper], project,
            env=dict(os.environ, NAXUI_ROOT=str(project)))
        display(out, 'before')
        env = dict(os.environ, BENCH_WARMUP='20', BENCH_FRAMES='120')
        env.pop('NAXUI_MACOS_CONTROL_FILE', None)
        if grid_control:
            env['NAXUI_BENCH_BATCH_GRID'] = '2'
        for block in range(blocks):
            for scene in scenes:
                log = run([binary, scene, '-_NS_4445425547', 'NO'], env=env)
                (out / f'{block}-{scene}.log').write_text(log)
                done = json.loads(re.search(r'^done (.*)$', log, re.M)[1])
                if done['frames'] != 120 or 'RENDER backend=metal first-frame=1' not in log:
                    raise ValueError(log)
                fields = re.search(r'^STAGES (\d+) (\d+) (\d+)$', log, re.M).groups()
                row = dict(zip(['beforeClearMs', 'paintMs', 'presentMs'],
                               [int(n) / 120e6 for n in fields]))
                fields = re.search(r'^UPDATE (\d+) (\d+) (\d+) (\d+) (\d+)$', log, re.M).groups()
                parts = ['viewAndScrollMs', 'relayoutMs', 'settleTreeMs', 'accessibilityMs', 'frameUpdateMs']
                row.update(zip(parts, [int(n) / 120e6 for n in fields]))
                row['otherBeforeClearMs'] = row['beforeClearMs'] - sum(row[name] for name in parts)
                if row['otherBeforeClearMs'] < 0:
                    raise ValueError(f'Overlapping CPU intervals: {row}')
                thread = re.search(r'^FRAME_THREAD ([01]) (\d+)$', log, re.M)
                row['presentingThreadIsMain'] = thread[1] == '1'
                row['presentingThreadMs'] = int(thread[2]) / 120e6
                if detail_document:
                    row['document'] = document_details(log, done['frames'])
                samples.append(dict(scene=scene, block=block, **row))
    display(out, 'after')
    (out / 'samples.json').write_text(json.dumps(samples, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--scene', choices=SCENES)
    parser.add_argument('--blocks', type=int, default=3)
    parser.add_argument('--grid-control', action='store_true')
    parser.add_argument('--document-details', action='store_true')
    args = parser.parse_args()
    if args.blocks < 1:
        parser.error('--blocks must be positive')
    if args.grid_control and args.scene != 'grid':
        parser.error('--grid-control requires --scene grid')
    if args.document_details and args.scene != 'document':
        parser.error('--document-details requires --scene document')
    measure(args.output.resolve(), (args.scene,) if args.scene else SCENES, args.blocks,
            args.grid_control, args.document_details)
