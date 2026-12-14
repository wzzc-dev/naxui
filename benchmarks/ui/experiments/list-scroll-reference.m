// Build with build-naxui-macos.sh to inspect the original Nax benchmark workload.
#define NAXUI_MACOS_TEST_CONTROL 1
#define nu_present reference_present
#include "../../../native/macos.m"
#undef nu_present
#include <assert.h>

static int total_frames;

void naxui_bench_configure(int warmup, int frames) {
    total_frames = warmup + frames;
    assert(total_frames > 1);
}

int naxui_bench_frame_index(void) {
    return g_metal_frames;
}

int naxui_bench_has_next_frame(void) {
    return g_metal_frames + 1 < total_frames;
}

void nu_present(void) {
    int frame = g_metal_frames;
    if (frame <= 1 || frame == total_frames - 1) {
        printf("LIST_SHAPE frame=%d clear=%06x count=%d text=%d scale=%d\n", frame,
               g_back.background.color, g_back.background.count, g_text_command_count, g_pixel_scale);
        for (int i = 0; i < g_back.background.count; ++i) {
            nu_background_rect_t r = g_back.background.rects[i];
            printf("RECT box=%.0f,%.0f,%.0f,%.0f clip=%.0f,%.0f,%.0f,%.0f rgb=%06x alpha=%d radius=%d\n",
                   r.rect.origin.x, r.rect.origin.y, r.rect.size.width, r.rect.size.height,
                   r.clip.origin.x, r.clip.origin.y, r.clip.size.width, r.clip.size.height,
                   r.rgb, r.alpha, r.radius);
        }
        for (int i = 0; i < 7 && i < g_text_command_count; ++i) {
            nu_text_command_t t = g_text_commands[i];
            printf("TEXT x=%d y=%d clip=%d,%d,%d,%d width=%.5f font=%d rgb=%06x alpha=%d\n",
                   t.x, t.y, t.clip_x, t.clip_y, t.clip_w, t.clip_h,
                   CTLineGetTypographicBounds(t.line, NULL, NULL, NULL), t.size, t.rgb, t.alpha);
        }
    }
    reference_present();
    assert(g_metal_frames == frame + 1);
    if (g_metal_frames == total_frames) {
        unsigned long long signature = nui_frame_hash();
        printf("LIST_SHAPE finished=%d signature=%016llx\n", g_metal_frames, signature);
        assert(signature == 0xbab78c63235b06dcULL || total_frames != 140);
        exit(0);
    }
}
