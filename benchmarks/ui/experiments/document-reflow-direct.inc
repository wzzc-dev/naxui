#include <assert.h>
#include "document-fixture.h"

enum {
    document_window_width = 800,
    document_window_height = 600,
    document_padding = 12,
    document_gap = 8,
    document_line_height = 18,
};

static document_metrics_t *document_runs[document_paragraphs];
static bool document_retained;
static bool document_profile;
static uint64_t document_reflow_ns;
static uint64_t document_encode_ns;
static int document_profile_frames;

typedef struct {
    CGGlyph glyph;
    bool prepared;
    bool visible;
    nu_glyph_atlas_entry_t atlas;
} document_atlas_glyph_t;

static document_atlas_glyph_t document_atlas[128];

static void document_direct_prepare(void) {
    uint64_t started = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    char text[document_fixture_bytes];
    int bytes = 0;
    for (int i = 0; i < document_paragraphs; i++) {
        document_fixture(text, (uint32_t)i + 1);
        int length = (int)strlen(text);
        assert(length < document_max_bytes);
        document_runs[i] = document_metrics(text, length);
        assert(document_runs[i]);
        bytes += length;
    }
    uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - started;
    printf("DOCUMENT_PREPARE paragraphs=%d bytes=%d cpu_ms=%.6f\n",
           document_paragraphs, bytes, cpu / 1e6);
}

static void document_direct_reflow(int width) {
    int inner_width = width - 2 * document_padding;
    for (int i = 0; i < document_paragraphs; i++)
        assert(document_wrap(document_runs[i], inner_width) > 0);
}

static void document_direct_queue(void) {
    int y = document_padding;
    nu_clear(document_window_width, document_window_height, 0xffffff);
    for (int i = 0; i < document_paragraphs; i++) {
        document_metrics_t *entry = document_runs[i];
        int count = entry->break_count;
        if (y < document_window_height + document_line_height) {
            char slice[document_max_bytes];
            int start = 0;
            for (int row = 0; row < count; row++) {
                int end = entry->breaks[row];
                int line_y = y + row * document_line_height;
                if (line_y >= document_window_height + document_line_height) break;
                memcpy(slice, entry->text + start, (size_t)(end - start));
                slice[end - start] = '\0';
                document_standard_text(document_padding, line_y, slice, 13, 0, 0x1f232b, 255);
                start = end;
            }
        }
        y += count * document_line_height + document_gap;
    }
}

static void document_prepare_atlas(void) {
    uint64_t started = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    CTFontRef font = nui_font_for(13, 0, 0);
    uint64_t font_key = nui_glyph_font_key(font, 13, 0);
    assert(g_glyph_atlas && g_mtl_layer);
    // Use the renderer's glyph rasterizer and populate the atlas in document order.
    for (int i = 0; i < document_paragraphs; i++) {
        document_metrics_t *entry = document_runs[i];
        for (int j = 0; j < entry->length; j++) {
            document_atlas_glyph_t *glyph = &document_atlas[(unsigned char)entry->text[j]];
            if (glyph->prepared) {
                assert(glyph->glyph == entry->glyphs[j]);
                continue;
            }
            glyph->glyph = entry->glyphs[j];
            glyph->prepared = true;
            uint64_t key = nui_hash_mix(font_key, &glyph->glyph, sizeof(glyph->glyph));
            glyph->visible = nui_glyph_has_ink(font, glyph->glyph, key);
            if (glyph->visible) {
                nu_glyph_request_t request = {font, glyph->glyph};
                assert(nu_glyph_atlas_ensure(g_glyph_atlas, key, &request,
                                            nui_rasterize_glyph, &glyph->atlas));
            }
        }
    }
    assert(nui_metal_upload_atlas());
    g_view.layer = g_mtl_layer;
    g_mtl_layer.contentsScale = g_pixel_scale;
    g_mtl_layer.frame = g_view.bounds;
    g_mtl_layer.drawableSize = CGSizeMake(document_window_width * g_pixel_scale,
                                          document_window_height * g_pixel_scale);
    uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - started;
    printf("DOCUMENT_ATLAS glyphs=%d cpu_ms=%.6f\n", nu_glyph_atlas_glyph_count(g_glyph_atlas),
           cpu / 1e6);
}

static void document_retained_queue(void) {
    const int scale = g_pixel_scale;
    const int height = document_window_height * scale;
    g_glyph_vertex_count = 0;
    g_glyph_batch_count = 1;
    g_glyph_quad_count = 0;
    g_glyph_batches[0] = (nu_glyph_batch_t){
        .clip_w = document_window_width, .clip_h = document_window_height,
    };
    int y = document_padding;
    for (int i = 0; i < document_paragraphs && y < document_window_height; i++) {
        document_metrics_t *entry = document_runs[i];
        int start = 0;
        for (int row = 0; row < entry->break_count && y < document_window_height; row++) {
            int end = entry->breaks[row];
            double origin = document_padding - entry->starts[start];
            float baseline = (float)((y + entry->ascent) * scale);
            for (int j = start; j < end; j++) {
                const document_atlas_glyph_t *glyph = &document_atlas[(unsigned char)entry->text[j]];
                if (!glyph->visible) continue;
                float top = baseline + glyph->atlas.quad_y;
                if (top >= height || top + glyph->atlas.quad_height <= 0) continue;
                float left = (float)((origin + entry->starts[j]) * scale) + glyph->atlas.quad_x;
                assert(g_glyph_vertex_count + 6 <= NU_GLYPH_QUAD_MAX * 6);
                nui_emit_glyph_quad(&glyph->atlas, left, top, 31 / 255.0f, 35 / 255.0f,
                                    43 / 255.0f, 1.0f);
                g_glyph_quad_count++;
            }
            start = end;
            y += document_line_height;
        }
        y += document_gap;
    }
    g_glyph_batches[0].count = g_glyph_vertex_count;
    assert(nui_metal_upload_vertices(&g_mtl_glyph_buffer, g_glyph_vertices, g_glyph_vertex_count));
}

static id<MTLCommandBuffer> document_encode(id<MTLTexture> target) {
    id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(1, 1, 1, 1);
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    assert(nui_metal_draw_glyph_quads(encoder, target.width, target.height));
    [encoder endEncoding];
    return buffer;
}

static void document_direct_present(void) {
    if (!document_retained) {
        naxui_bench_platform_present();
        return;
    }
    id<CAMetalDrawable> drawable = [g_mtl_layer nextDrawable];
    assert(drawable);
    id<MTLCommandBuffer> buffer = document_encode(drawable.texture);
    [buffer presentDrawable:drawable];
    [buffer commit];
    [buffer waitUntilCompleted];
    assert(buffer.status == MTLCommandBufferStatusCompleted);
    g_metal_frames++;
    g_present_frames++;
    g_present_backend = NU_PRESENT_METAL;
    if (g_metal_frames == 1)
        printf("RENDER backend=metal first-frame=1 frames=1 drawable=%zux%zu text=prepared-document quads=%d\n",
               (size_t)drawable.texture.width, (size_t)drawable.texture.height, g_glyph_quad_count);
}

#ifdef NAXUI_BENCH_RETAINED_VERIFY
static uint64_t document_direct_pixels(NaxUIWindowContext *ctx) {
    if (!document_retained) return bench_metal_pixels(ctx);
    size_t w = document_window_width * g_pixel_scale;
    size_t h = document_window_height * g_pixel_scale;
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [g_mtl_device newTextureWithDescriptor:descriptor];
    assert(target);
    id<MTLCommandBuffer> buffer = document_encode(target);
    [buffer commit];
    [buffer waitUntilCompleted];
    assert(buffer.status == MTLCommandBufferStatusCompleted);
    void *pixels = malloc(w * h * 4);
    assert(pixels);
    [target getBytes:pixels bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    uint64_t hash = nui_hash_mix(1469598103934665603ULL, pixels, w * h * 4);
    free(pixels);
    return hash;
}
#endif

static unsigned document_verify_sweep(int first, int last, int step) {
    unsigned comparisons = 0;
    for (int width = first; width != last + step; width += step) {
        int inner_width = width - 2 * document_padding;
        for (int i = 0; i < document_paragraphs; i++) {
            document_metrics_t *entry = document_runs[i];
            assert(document_wrap(entry, inner_width) > 0);
            document_check_breaks(entry, inner_width);
            comparisons++;
        }
    }
    return comparisons;
}

static void document_direct_verify(void) {
    document_reuse_intervals = true;
    document_boundary_margin = 0.000001;
    unsigned comparisons = document_verify_sweep(450, 750, 1);
    comparisons += document_verify_sweep(750, 450, -1);
    printf("DOCUMENT_WIDTH_PARITY widths=301 paragraphs=%d directions=2 comparisons=%u margin=%.6f\n",
           document_paragraphs, comparisons, document_boundary_margin);
}

static void document_report_stages(void) {
    if (document_profile_frames > 0) {
        printf("DOCUMENT_STAGES frames=%d reflow_ms=%.6f queue_ms=%.6f\n",
               document_profile_frames, document_reflow_ns / (1e6 * document_profile_frames),
               document_encode_ns / (1e6 * document_profile_frames));
    }
}

int main(int argc, char **argv) {
    @autoreleasepool {
        document_direct_prepare();
        if (argc == 2 && strcmp(argv[1], "breaks") == 0) {
            document_direct_verify();
            return 0;
        }
        assert(nu_open(document_window_width, document_window_height, "Benchmark"));
        naxui_bench_configure(20, 120);
        assert(report_cpu);
        bool precise = argc > 1 && strcmp(argv[1], "retained-precise") == 0;
        document_reuse_intervals = precise || (argc > 1 && strcmp(argv[1], "retained-intervals") == 0);
        document_retained = document_reuse_intervals || (argc > 1 && strcmp(argv[1], "retained") == 0);
        // This experiment verifies these plain, single-run advances over the
        // whole width sweep. Keep exact shaping for floating-point ties.
        if (precise) document_boundary_margin = 0.000001;
        document_profile = getenv("NAXUI_BENCH_DOCUMENT_PROFILE") != NULL;
        atexit(document_report);
        if (document_profile) atexit(document_report_stages);
        if (document_retained) document_prepare_atlas();
        NSTimer *timer = [NSTimer timerWithTimeInterval:1.0 / 60 repeats:YES block:^(NSTimer *tick) {
            @autoreleasepool {
                while (g_queue_count > 0) nu_poll();
                int frame = naxui_bench_frame_index();
                int width = (int)lround(600.0 + 150.0 * sin(frame / 30.0));
                bool measure = document_profile && frame >= 20;
                uint64_t start = measure ? clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) : 0;
                document_direct_reflow(width);
                uint64_t reflow_end = measure ? clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) : 0;
                if (document_retained) document_retained_queue();
                else document_direct_queue();
                if (measure) {
                    document_profile_frames++;
                    document_reflow_ns += reflow_end - start;
                    document_encode_ns += clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - reflow_end;
                }
                nu_present();
            }
        }];
        [[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
        [g_app run];
        [timer invalidate];
        nu_close();
    }
    return 1;
}
