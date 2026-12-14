#include "../../../native/macos.m"
#include <assert.h>

static const CGRect cell_clip = {{12, 8}, {64, 52}};
static const CGRect cell_bounds = {{8, 4}, {54, 38}};
static const int grid_colors[] = {
    0x345678, 0x56789a, 0x789abc, 0x9abcde, 0xbcdef0, 0xdef012,
};

static void compare_background_pixels(nu_surface_t *expected) {
    size_t width = CGBitmapContextGetWidth(expected->ctx);
    size_t height = CGBitmapContextGetHeight(expected->ctx);
    size_t stride = CGBitmapContextGetBytesPerRow(expected->ctx);
    size_t bytes = height * stride;
    assert(width == CGBitmapContextGetWidth(g_back.ctx) && width == g_mtl_texture.width);
    assert(height == CGBitmapContextGetHeight(g_back.ctx) && height == g_mtl_texture.height);
    const void *reference = CGBitmapContextGetData(expected->ctx);
    assert(memcmp(reference, CGBitmapContextGetData(g_back.ctx), bytes) == 0);
    void *texture_pixels = malloc(bytes);
    assert(texture_pixels);
    [g_mtl_texture getBytes:texture_pixels bytesPerRow:stride
                 fromRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0];
    assert(memcmp(reference, texture_pixels, bytes) == 0);
    free(texture_pixels);
}

static void stage_background(nu_surface_t *expected, const nu_background_rect_t *rects,
                              int count, bool raster_tail) {
    nu_clear(expected->logical_width, expected->logical_height, 0x102030);
    for (int i = 0; i < count; i++) {
        nu_background_rect_t rect = rects[i];
        if (raster_tail && i + 1 == count) nui_begin_raster_draw(&g_back);
        nu_push_clip((int)rect.clip.origin.x, (int)rect.clip.origin.y,
                     (int)rect.clip.size.width, (int)rect.clip.size.height);
        nu_rect((int)rect.rect.origin.x, (int)rect.rect.origin.y,
                (int)rect.rect.size.width, (int)rect.rect.size.height,
                rect.rgb, rect.alpha, rect.radius);
        nu_pop_clip();
    }
}

static void check_background(nu_surface_t *expected, const nu_background_rect_t *rects, int count) {
    nu_present();
    assert(g_present_backend == NU_PRESENT_METAL);
    nui_fill_background(expected, 0x102030);
    for (int i = 0; i < count; i++) nui_draw_background_rect(expected->ctx, rects[i]);
    compare_background_pixels(expected);
}

static void check_damage_frames(nu_surface_t *expected) {
    const CGRect full = nui_full_clip(expected);
    const CGRect far_bounds = CGRectMake(321, 363, 40, 31);
    nu_background_rect_t rects[] = {
        {cell_bounds, cell_clip, 0xced1af, 255, 0},
        {CGRectMake(40, 32, 42, 32), full, 0x879abc, 180, 7},
        {far_bounds, full, 0x345678, 200, 10},
    };
    stage_background(expected, rects, 3, false);
    check_background(expected, rects, 3);

    rects[0].rgb = 0xfd9644;
    stage_background(expected, rects, 3, false);
    nui_rasterize_background(&g_back);
    assert(CGRectEqualToRect(g_back.background_damage, CGRectIntersection(cell_bounds, cell_clip)));
    check_background(expected, rects, 3);
    stage_background(expected, rects, 3, false);
    nui_rasterize_background(&g_back);
    assert(CGRectIsEmpty(g_back.background_damage));
    check_background(expected, rects, 3);

    nu_background_rect_t clipped_out[] = {
        rects[0], {far_bounds, cell_clip, 0x123456, 255, 0}, rects[1], rects[2],
    };
    stage_background(expected, clipped_out, 4, false);
    nui_rasterize_background(&g_back);
    assert(CGRectIsEmpty(g_back.background_damage));
    check_background(expected, clipped_out, 4);

    rects[0].rect.origin.x -= 5;
    rects[0].rect.size.width += 5;
    stage_background(expected, rects, 3, false);
    nui_rasterize_background(&g_back);
    assert(CGRectIsEmpty(g_back.background_damage));
    check_background(expected, rects, 3);

    rects[1].rect.origin.x = 21;
    rects[1].alpha = 123;
    rects[1].radius = 11;
    stage_background(expected, rects, 3, false);
    check_background(expected, rects, 3);
    nu_background_rect_t reordered[] = {rects[1], rects[0], rects[2]};
    stage_background(expected, reordered, 3, false);
    check_background(expected, reordered, 3);
    stage_background(expected, reordered, 2, false);
    check_background(expected, reordered, 2);

    // Two bitmap versions can be produced before the texture is updated.
    reordered[0].clip = cell_clip;
    stage_background(expected, reordered, 2, false);
    nui_rasterize_background(&g_back);
    stage_background(expected, reordered, 3, false);
    nui_rasterize_background(&g_back);
    assert(CGRectEqualToRect(g_back.background_damage, CGRectUnion(rects[1].rect, far_bounds)));
    check_background(expected, reordered, 3);

    reordered[2].rgb = 0xabcdef;
    stage_background(expected, reordered, 3, true);
    check_background(expected, reordered, 3);
    stage_background(expected, reordered, 2, false);
    check_background(expected, reordered, 2);

    g_mtl_texture = nil;
    stage_background(expected, reordered, 2, false);
    check_background(expected, reordered, 2);

    // Recreate the backing bitmap with matching texture dimensions.
    nui_surface_free(&g_back);
    assert(nui_surface_alloc(&g_back, expected->logical_width, expected->logical_height,
                             expected->scale));
    stage_background(expected, reordered, 3, false);
    check_background(expected, reordered, 3);
}

static void check_grid_frame(nu_surface_t *expected, int frame) {
    nu_clear(800, 600, 0xfafafa);
    for (int index = 0; index < 600; index++) {
        int color = grid_colors[(index + frame) % 6];
        nu_rect((index % 20) * 40, (index / 20) * 20, 40, 20,
                color, 255, 0);
    }
    nu_present();
    assert(g_present_backend == NU_PRESENT_METAL);

    nui_fill_background(expected, 0xfafafa);
    for (int index = 0; index < 600; index++) {
        CGRect rect = CGRectMake((index % 20) * 40, (index / 20) * 20, 40, 20);
        nui_draw_background_rect(expected->ctx,
            (nu_background_rect_t){rect, nui_full_clip(expected),
                                   grid_colors[(index + frame) % 6], 255, 0});
    }
    compare_background_pixels(expected);
}

int main(void) {
    @autoreleasepool {
        assert(nu_open(800, 600, "NaxUI background probe"));
        nu_surface_t expected = {0};
        assert(nui_surface_alloc(&expected, nu_window_width(0),
                                 nu_window_height(0), g_pixel_scale));
        check_damage_frames(&expected);
        assert(nui_surface_alloc(&expected, 640, 480, 1));
        assert(nui_surface_alloc(&g_back, 640, 480, 1));
        check_damage_frames(&expected);
        assert(nui_surface_alloc(&expected, 800, 600, g_pixel_scale));
        check_grid_frame(&expected, 0);
        check_grid_frame(&expected, 1);
        check_grid_frame(&expected, 2);
        nui_surface_free(&expected);
        nu_close();
        puts("Full Core Graphics raster and live Metal texture agree on 29 frames "
             "covering Retina and 1x, overlapping alpha, clip changes, moves, "
             "reordering, removals, deferred upload, fallback, recreation, and 600-cell redraws.");
    }
    return 0;
}
