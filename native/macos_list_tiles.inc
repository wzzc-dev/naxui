// Consumed on the native UI thread. Each published tile owns its IOSurface
// for as long as Core Animation holds the contents.
enum { NUI_LIST_TILE_SLOTS = 4, NUI_LIST_MIN_ROWS = 8 };

typedef struct {
    int64_t id, revision, theme, metrics;
    int32_t width, height, item_height, total, offset, bg;
    int32_t track_rgb, thumb_rgb, thumb_alpha, track_w, thumb_y, thumb_h;
} nu_list_frame_t;

@interface NaxListTiles : NSObject {
@public
    CALayer *root, *viewport, *scrollbar;
    CALayer *layers[NUI_LIST_TILE_SLOTS];
    id surfaces[NUI_LIST_TILE_SLOTS];
    id scrollbar_contents;
    int ids[NUI_LIST_TILE_SLOTS], shown[NUI_LIST_TILE_SLOTS];
    nu_surface_t scratch, strip;
    nu_list_frame_t frame, displayed;
    int rows, scale, displayed_scale;
    int builds;
    BOOL scrollbar_changed;
}
@end

@implementation NaxListTiles
- (instancetype)init {
    if (!(self = [super init])) return nil;
    root = [CALayer layer];
    root.opaque = YES;
    viewport = [CALayer layer];
    viewport.masksToBounds = YES;
    [root addSublayer:viewport];
    for (int i = 0; i < NUI_LIST_TILE_SLOTS; i++) {
        CALayer *layer = [CALayer layer];
        layer.opaque = YES;
        layer.minificationFilter = kCAFilterNearest;
        layer.magnificationFilter = kCAFilterNearest;
        layer.hidden = YES;
        [viewport addSublayer:layer];
        layers[i] = layer;
        ids[i] = shown[i] = -1;
    }
    scrollbar = [CALayer layer];
    scrollbar.opaque = YES;
    [root addSublayer:scrollbar];
    return self;
}

- (void)dealloc {
    nui_surface_free(&scratch);
    nui_surface_free(&strip);
}
@end

static void nui_list_detach(NaxUIWindowContext *ctx) {
    if (!ctx.listTiles) return;
    ctx.listPending = NO;
    if (ctx.view.layer == ctx.listTiles->root) {
        ctx.view.wantsLayer = NO;
        ctx.view.layer = nil;
    }
}

int nu_list_stage(const nu_list_frame_t *frame) {
    NaxUIWindowContext *ctx = nui_active_context();
    ctx.listPending = NO;
    if (g_snapshot || !g_mtl_ready || g_mtl_failed || !ctx.metalLayer ||
        frame->id <= 0 || frame->item_height <= 0 || frame->total <= 0 ||
        frame->offset < 0 || frame->width != ctx->back.logical_width ||
        frame->height != ctx->back.logical_height || frame->track_w <= 4 ||
        frame->track_w >= frame->width) return 0;
    int scale = ctx->pixel_scale;
    int rows = MAX(NUI_LIST_MIN_ROWS, 1 + frame->height / frame->item_height / 3);
    int64_t width = (int64_t)(frame->width - frame->track_w) * scale;
    int64_t height = (int64_t)rows * frame->item_height * scale;
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192 ||
        width * height > 4 * 1024 * 1024) return 0;
    NaxListTiles *tiles = ctx.listTiles;
    if (!tiles) ctx.listTiles = tiles = [NaxListTiles new];
    const nu_list_frame_t *old = &tiles->frame;
    if (old->id != frame->id || old->revision != frame->revision ||
        old->theme != frame->theme || old->metrics != frame->metrics ||
        old->width != frame->width || old->height != frame->height ||
        old->total != frame->total || old->item_height != frame->item_height ||
        old->track_w != frame->track_w || old->bg != frame->bg ||
        tiles->scale != scale || rows != tiles->rows) {
        for (int i = 0; i < NUI_LIST_TILE_SLOTS; i++) {
            tiles->ids[i] = tiles->shown[i] = -1;
            tiles->surfaces[i] = nil;
        }
    }
    tiles->scale = scale;
    tiles->rows = rows;
    tiles->frame = *frame;
    return rows;
}

int nu_list_has_tile(int64_t tile) {
    NaxListTiles *tiles = nui_active_context().listTiles;
    return tiles && tile >= 0 && tiles->ids[tile % NUI_LIST_TILE_SLOTS] == tile;
}

int nu_list_begin_tile(void) {
    NaxListTiles *tiles = nui_active_context().listTiles;
    if (!tiles || g_list_tile_surface) return 0;
    int width = tiles->frame.width - tiles->frame.track_w;
    int height = tiles->frame.item_height * tiles->rows;
    if (!nui_surface_alloc(&tiles->scratch, width, height, tiles->scale)) return 0;
    g_list_tile_surface = &tiles->scratch;
    nu_clear(width, height, tiles->frame.bg);
    return 1;
}

static id nui_list_render_tile(NaxListTiles *tiles) {
    nu_surface_t *scratch = &tiles->scratch;
    size_t w = (size_t)scratch->logical_width * tiles->scale;
    size_t h = (size_t)scratch->logical_height * tiles->scale;
    int status = nui_build_glyph_quads();
    if (status == 2) {
        nu_glyph_atlas_reset(g_glyph_atlas);
        status = nui_build_glyph_quads();
    }
    if (status != 1 || g_color_quad_count ||
        !nui_metal_upload_atlas() ||
        !nui_metal_upload_vertices(&g_mtl_glyph_buffer, g_glyph_vertices, g_glyph_vertex_count)) {
        return nil;
    }
    // A glyph spanning a tile boundary would also be painted in its
    // neighbouring tile by the regular painter.
    for (int i = 0; i < g_glyph_vertex_count; i++) {
        if (g_glyph_vertices[i].y < 0 || g_glyph_vertices[i].y > h) return nil;
    }
    NSDictionary *properties = @{
        (__bridge NSString *)kIOSurfaceWidth: @(w),
        (__bridge NSString *)kIOSurfaceHeight: @(h),
        (__bridge NSString *)kIOSurfaceBytesPerElement: @4,
        (__bridge NSString *)kIOSurfaceBytesPerRow: @(IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, w * 4)),
        (__bridge NSString *)kIOSurfacePixelFormat: @0x42475241,
    };
    IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
    if (!surface) return nil;
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [g_mtl_device newTextureWithDescriptor:descriptor iosurface:surface plane:0];
    id contents = CFBridgingRelease(surface);
    if (!target) return nil;

    id<MTLTexture> background = nil;
    if (!scratch->background_pending || scratch->background.count) {
        nui_rasterize_background(scratch);
        descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                  width:w height:h mipmapped:NO];
        descriptor.usage = MTLTextureUsageShaderRead;
        background = [g_mtl_device newTextureWithDescriptor:descriptor];
        if (!background) return nil;
        [background replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0
                         withBytes:CGBitmapContextGetData(scratch->ctx)
                       bytesPerRow:CGBitmapContextGetBytesPerRow(scratch->ctx)];
    }
    CGFloat r, g, b;
    nui_unpack_rgb(tiles->frame.bg, &r, &g, &b);
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(r, g, b, 1);
    id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    if (!encoder) return nil;
    if (background) {
        [encoder setRenderPipelineState:g_mtl_pipeline];
        [encoder setFragmentTexture:background atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    }
    int drawn = nui_metal_draw_glyph_quads(encoder, w, h);
    [encoder endEncoding];
    if (!drawn) return nil;
    [buffer commit];
    [buffer waitUntilCompleted];
    return buffer.status == MTLCommandBufferStatusCompleted ? contents : nil;
}

int nu_list_end_tile(int64_t tile, int64_t valid) {
    NaxListTiles *tiles = nui_active_context().listTiles;
    if (!tiles || !g_list_tile_surface) return 0;
    @autoreleasepool {
        id surface = valid && !g_text_frame_software ? nui_list_render_tile(tiles) : nil;
        g_list_tile_surface = NULL;
        nui_clear_text_commands();
        nui_clip_reset();
        if (!surface) return 0;
        int slot = (int)(tile % NUI_LIST_TILE_SLOTS);
        tiles->ids[slot] = (int)tile;
        tiles->surfaces[slot] = surface;
        tiles->builds++;
        return 1;
    }
}

static BOOL nui_list_update_scrollbar(NaxListTiles *tiles) {
    const nu_list_frame_t *f = &tiles->frame, *old = &tiles->displayed;
    if (f->track_w == old->track_w && f->height == old->height &&
        f->track_rgb == old->track_rgb && f->thumb_rgb == old->thumb_rgb &&
        f->thumb_alpha == old->thumb_alpha && f->bg == old->bg &&
        f->thumb_y == old->thumb_y && f->thumb_h == old->thumb_h &&
        tiles->scale == tiles->displayed_scale) return YES;
    if (!nui_surface_alloc(&tiles->strip, f->track_w, f->height, tiles->scale)) return NO;
    CGRect clip = CGRectMake(0, 0, f->track_w, f->height);
    CGContextRef bitmap = tiles->strip.ctx;
    nui_fill_background(&tiles->strip, f->bg);
    nui_draw_background_rect(bitmap, (nu_background_rect_t){
        CGRectMake(0, 2, f->track_w, f->height - 4), clip, f->track_rgb, 255, f->track_w / 2});
    nui_draw_background_rect(bitmap, (nu_background_rect_t){
        CGRectMake(2, f->thumb_y, f->track_w - 4, f->thumb_h), clip, f->thumb_rgb,
        f->thumb_alpha, (f->track_w - 4) / 2});
    CGImageRef image = CGBitmapContextCreateImage(bitmap);
    if (!image) return NO;
    tiles->scrollbar_contents = CFBridgingRelease(image);
    tiles->scrollbar_changed = YES;
    return YES;
}

int nu_list_finish(void) {
    NaxUIWindowContext *ctx = nui_active_context();
    NaxListTiles *tiles = ctx.listTiles;
    if (!tiles) return 0;
    BOOL ready = nui_list_update_scrollbar(tiles);
    ctx.listPending = ready;
    return ready;
}

static int nui_list_present(void) {
    NaxUIWindowContext *ctx = nui_active_context();
    if (!ctx.listPending) return 0;
    ctx.listPending = NO;
    NaxListTiles *tiles = ctx.listTiles;
    const nu_list_frame_t *f = &tiles->frame;
    int tile_height = f->item_height * tiles->rows, width = f->width - f->track_w;
    int first = f->offset / tile_height, last = (f->offset + f->height - 1) / tile_height;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (tiles->displayed.width != f->width || tiles->displayed.height != f->height ||
        tiles->displayed.track_w != f->track_w || tiles->displayed_scale != tiles->scale) {
        tiles->root.frame = ctx.view.bounds;
        tiles->root.contentsScale = tiles->scale;
        tiles->viewport.frame = CGRectMake(0, 0, width, f->height);
        tiles->scrollbar.frame = CGRectMake(width, 0, f->track_w, f->height);
        tiles->scrollbar.contentsScale = tiles->scale;
        for (int slot = 0; slot < NUI_LIST_TILE_SLOTS; slot++) {
            tiles->shown[slot] = -1;
        }
    }
    for (int slot = 0; slot < NUI_LIST_TILE_SLOTS; slot++) {
        CALayer *layer = tiles->layers[slot];
        int tile = tiles->ids[slot];
        BOOL visible = tile >= first && tile <= last;
        if (layer.hidden == visible) layer.hidden = !visible;
        if (!visible && tile < 0) layer.contents = nil;
        if (!visible || tiles->shown[slot] == tile) continue;
        layer.contentsScale = tiles->scale;
        layer.frame = CGRectMake(0, f->height - (tile + 1) * tile_height, width, tile_height);
        layer.contents = tiles->surfaces[slot];
        tiles->shown[slot] = tile;
    }
    tiles->viewport.bounds = CGRectMake(0, -f->offset, width, f->height);
    if (tiles->scrollbar_changed) {
        tiles->scrollbar.contents = tiles->scrollbar_contents;
        tiles->scrollbar_changed = NO;
    }
    if (ctx.view.layer != tiles->root) {
        ctx.view.layer = tiles->root;
        ctx.view.wantsLayer = YES;
        tiles->root.geometryFlipped = NO;
        ctx.view.nuiImage = nil;
    }
    [CATransaction commit];
    tiles->displayed = *f;
    tiles->displayed_scale = tiles->scale;
    ctx->composed_frames++;
    ctx->present_frames++;
    ctx->present_backend = NU_PRESENT_COMPOSITION;
    ctx->present_reason[0] = 0;
    return 1;
}
