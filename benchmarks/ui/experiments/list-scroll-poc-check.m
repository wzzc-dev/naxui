#define NAXUI_MACOS_TEST_CONTROL 1
#include "../../../native/macos.m"
#import <IOSurface/IOSurface.h>
#include <assert.h>
#include <time.h>

enum {
    WIDTH = 800, HEIGHT = 600, SCALE = 2, ROWS = 100000, ROW_H = 40, OVERSCAN = 2,
    TRACK_W = 10, THUMB_H = 20, TILE_ROWS = 8, TILE_H = TILE_ROWS * ROW_H,
    SLOTS = 4, ANIMATION_SLOTS = 6,
    LIMIT = ROWS * ROW_H - HEIGHT, WARMUP = 20, FRAMES = 120,
};

static int bounded_offset(int offset) {
    return MAX(0, MIN(LIMIT, offset));
}

static int thumb_top(int offset) {
    return 2 + (int)((int64_t)offset * (HEIGHT - 4 - THUMB_H) / LIMIT);
}

static void queue_row(int index, int y) {
    const char *const words[] = {
        "window", "button", "layout", "render", "scroll", "update", "shadow", "cursor",
        "memory", "thread", "signal", "bitmap", "stroke", "column", "editor", "kernel",
        "packet", "vector", "syntax", "buffer", "format", "cipher", "socket", "module",
        "branch", "commit", "server", "client", "screen", "pointer", "display", "palette",
    };
    char item[24], description[64], value[8];
    snprintf(item, sizeof(item), "Item %d", index);
    char *out = description;
    uint32_t state = (uint32_t)index + 1;
    for (int i = 0; i < 6; ++i) {
        state = state * 1103515245u + 12345u;
        const char *word = words[(state >> 16) % 32];
        size_t length = strlen(word);
        if (i) *out++ = ' ';
        memcpy(out, word, length);
        out += length;
    }
    *out = '\0';
    unsigned cents = (unsigned)index * 7919u % 100000;
    snprintf(value, sizeof(value), "%u.%02u", cents / 100, cents % 100);
    nu_text(12, y + 3, item, 13, 0, 0x1f232b, 255);
    nu_text(12, y + 21, description, 11, 0, 0x68707e, 255);
    nu_text(WIDTH - 12 - nu_measure_text(value, 13, 0), y + 11, value, 13, 0, 0x1f232b, 255);
}

static void queue_reference(int offset) {
    nu_clear(WIDTH, HEIGHT, 0xf4f6fa);
    nu_rect(0, 0, WIDTH, HEIGHT, 0xffffff, 255, 0);
    nu_push_clip(0, 0, WIDTH - TRACK_W, HEIGHT);
    int first = MAX(0, offset / ROW_H - OVERSCAN);
    int last = MIN(ROWS - 1, (offset + HEIGHT - 1) / ROW_H + OVERSCAN);
    for (int row = first; row <= last; ++row) queue_row(row, row * ROW_H - offset);
    nu_pop_clip();
    nu_rect(WIDTH - TRACK_W, 2, TRACK_W, HEIGHT - 4, 0xe5e9f1, 255, 5);
    nu_rect(WIDTH - TRACK_W + 2, thumb_top(offset), TRACK_W - 4, THUMB_H, 0x68707e, 130, 3);
}

static id<MTLTexture> make_texture(MTLPixelFormat format, int w, int h, MTLTextureUsage usage) {
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                             width:w height:h mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = usage;
    id<MTLTexture> texture = [g_mtl_device newTextureWithDescriptor:desc];
    assert(texture);
    return texture;
}

// Use the native Metal glyph pipeline for both viewport reference and cold tiles.
static void rasterize_list(id<MTLTexture> target, bool viewport) {
    int w = (int)target.width, h = (int)target.height;
    id<MTLTexture> background = nil;
    if (viewport) {
        nui_rasterize_background(&g_back);
        background = make_texture(MTLPixelFormatRGBA8Unorm, w, h, MTLTextureUsageShaderRead);
        [background replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0
                        withBytes:CGBitmapContextGetData(g_back.ctx)
                      bytesPerRow:CGBitmapContextGetBytesPerRow(g_back.ctx)];
    }
    assert(nui_build_glyph_quads() == 1 && g_color_quad_count == 0 && nui_metal_upload_atlas());
    assert(nui_metal_upload_vertices(&g_mtl_glyph_buffer, g_glyph_vertices, g_glyph_vertex_count));
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(1, 1, 1, 1);
    id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    assert(encoder);
    if (background) {
        [encoder setRenderPipelineState:g_mtl_pipeline];
        [encoder setFragmentTexture:background atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    }
    assert(nui_metal_draw_glyph_quads(encoder, w, h));
    [encoder endEncoding];
    [buffer commit];
    [buffer waitUntilCompleted];
    assert(buffer.status == MTLCommandBufferStatusCompleted);
    nui_clear_text_commands();
}

static void release_pixels(void *context, const void *bytes, size_t length) {
    free((void *)bytes);
}

static void draw_tile(id<MTLTexture> target, int tile) {
    nu_clear(WIDTH, TILE_H, 0xffffff);
    nu_push_clip(0, 0, WIDTH - TRACK_W, TILE_H);
    int first = tile * TILE_ROWS;
    for (int row = first; row < MIN(ROWS, first + TILE_ROWS); ++row) {
        queue_row(row, (row - first) * ROW_H);
    }
    nu_pop_clip();
    rasterize_list(target, false);
}

static CGImageRef copy_tile(id<MTLTexture> target, int tile) {
    draw_tile(target, tile);
    size_t w = target.width, h = target.height, stride = w * 4;
    void *bytes = malloc(stride * h);
    assert(bytes);
    [target getBytes:bytes bytesPerRow:stride fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, bytes, stride * h, release_pixels);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGImageRef image = CGImageCreate(w, h, 8, 32, stride, space,
                                    kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst,
                                    provider, NULL, false, kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(space);
    assert(image);
    return image;
}

static id surface_tile(int tile) {
    size_t w = WIDTH * SCALE, h = TILE_H * SCALE;
    NSDictionary *properties = @{
        (__bridge NSString *)kIOSurfaceWidth: @(w),
        (__bridge NSString *)kIOSurfaceHeight: @(h),
        (__bridge NSString *)kIOSurfaceBytesPerElement: @4,
        (__bridge NSString *)kIOSurfaceBytesPerRow: @(IOSurfaceAlignProperty(kIOSurfaceBytesPerRow, w * 4)),
        (__bridge NSString *)kIOSurfacePixelFormat: @0x42475241, // 'BGRA'
    };
    IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)properties);
    assert(surface);
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                             width:w height:h mipmapped:NO];
    desc.storageMode = MTLStorageModeShared;
    desc.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [g_mtl_device newTextureWithDescriptor:desc iosurface:surface plane:0];
    assert(target);
    draw_tile(target, tile);
    return CFBridgingRelease(surface);
}

static CGImageRef copy_scrollbar(int thumb) {
    nu_surface_t strip = {0};
    assert(nui_surface_alloc(&strip, TRACK_W, HEIGHT, SCALE));
    CGRect clip = CGRectMake(0, 0, TRACK_W, HEIGHT);
    nui_draw_background_rect(strip.ctx, (nu_background_rect_t){clip, clip, 0xffffff, 255, 0});
    nui_draw_background_rect(strip.ctx, (nu_background_rect_t){
        CGRectMake(0, 2, TRACK_W, HEIGHT - 4), clip, 0xe5e9f1, 255, 5});
    nui_draw_background_rect(strip.ctx, (nu_background_rect_t){
        CGRectMake(2, thumb, TRACK_W - 4, THUMB_H), clip, 0x68707e, 130, 3});
    CGImageRef image = CGBitmapContextCreateImage(strip.ctx);
    nui_surface_free(&strip);
    assert(image);
    return image;
}

@interface NaxListComposition : NSObject {
@public
    CALayer *root;
    CALayer *viewport;
    int offset, tile_builds;
    uint64_t tile_cpu_ns;
}
- (instancetype)initWithSurfaces:(bool)surfaces slots:(int)count;
- (void)scrollToOffset:(int)nextOffset;
- (int)visibleOffset;
@end

@implementation NaxListComposition {
    CALayer *scrollbar;
    NSArray<CALayer *> *layers;
    id<MTLTexture> tile_target;
    int tile_ids[ANIMATION_SLOTS];
    int displayed_thumb;
    bool use_surfaces;
}

- (instancetype)initWithSurfaces:(bool)surfaces slots:(int)count {
    self = [super init];
    if (!self) return nil;
    assert(count >= SLOTS && count <= ANIMATION_SLOTS);
    use_surfaces = surfaces;
    root = [CALayer layer];
    root.bounds = CGRectMake(0, 0, WIDTH, HEIGHT);
    root.contentsScale = SCALE;
    root.opaque = YES;
    viewport = [CALayer layer];
    viewport.frame = root.bounds;
    viewport.masksToBounds = YES;
    [root addSublayer:viewport];
    NSMutableArray<CALayer *> *tiles = [NSMutableArray arrayWithCapacity:count];
    for (int slot = 0; slot < count; ++slot) {
        CALayer *layer = [CALayer layer];
        layer.contentsScale = SCALE;
        layer.opaque = YES;
        layer.minificationFilter = kCAFilterNearest;
        layer.magnificationFilter = kCAFilterNearest;
        [viewport addSublayer:layer];
        [tiles addObject:layer];
        tile_ids[slot] = -1;
    }
    layers = [tiles copy];
    scrollbar = [CALayer layer];
    scrollbar.contentsScale = SCALE;
    scrollbar.opaque = YES;
    scrollbar.frame = CGRectMake(WIDTH - TRACK_W, 0, TRACK_W, HEIGHT);
    [root addSublayer:scrollbar];
    displayed_thumb = -1;
    if (!surfaces) {
        tile_target = make_texture(MTLPixelFormatBGRA8Unorm, WIDTH * SCALE, TILE_H * SCALE,
                                   MTLTextureUsageRenderTarget);
    }
    return self;
}

- (void)scrollToOffset:(int)nextOffset {
    offset = bounded_offset(nextOffset);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    int last = (offset + HEIGHT - 1) / TILE_H;
    for (int tile = offset / TILE_H; tile <= last; ++tile) {
        int slot = tile % (int)layers.count;
        if (tile_ids[slot] == tile) continue;
        uint64_t start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
        CALayer *layer = layers[slot];
        layer.frame = CGRectMake(0, HEIGHT - (tile + 1) * TILE_H, WIDTH, TILE_H);
        layer.contents = use_surfaces ? surface_tile(tile) : CFBridgingRelease(copy_tile(tile_target, tile));
        tile_ids[slot] = tile;
        ++tile_builds;
        tile_cpu_ns += clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - start;
    }
    viewport.bounds = CGRectMake(0, -offset, WIDTH, HEIGHT);
    int thumb = thumb_top(offset);
    if (thumb != displayed_thumb) {
        CGImageRef image = copy_scrollbar(thumb);
        scrollbar.contents = (__bridge id)image;
        CGImageRelease(image);
        displayed_thumb = thumb;
    }
    [CATransaction commit];
}

- (int)visibleOffset {
    CALayer *presentation = [viewport animationForKey:@"scroll"] ? viewport.presentationLayer : nil;
    return presentation ? bounded_offset((int)lround(-presentation.bounds.origin.y)) : offset;
}
@end

@interface NaxScrollAccessibilityRow : NSAccessibilityElement
@property(nonatomic, weak) NaxListComposition *list;
@property(nonatomic) int index;
@end

@implementation NaxScrollAccessibilityRow
- (NSRect)accessibilityFrame {
    NaxListComposition *list = self.list;
    if (!list) return NSZeroRect;
    NSRect row = NSMakeRect(0, self.index * ROW_H - list.visibleOffset, WIDTH - TRACK_W, ROW_H);
    return nui_a11y_screen_rect(g_view, NSIntersectionRect(row, g_view.bounds));
}
@end

@interface NaxScrollAccessibilityList : NSAccessibilityElement
@property(nonatomic, weak) NaxListComposition *list;
@end

@implementation NaxScrollAccessibilityList {
    NSArray<NaxScrollAccessibilityRow *> *visible_rows;
    int first_visible;
}

- (NSArray *)accessibilityChildren {
    NaxListComposition *list = self.list;
    if (!list) return @[];
    int offset = list.visibleOffset;
    int first = offset / ROW_H;
    int last = (offset + HEIGHT - 1) / ROW_H;
    if (first == first_visible && visible_rows.count == last - first + 1) return visible_rows;
    NSMutableArray<NaxScrollAccessibilityRow *> *next = [NSMutableArray arrayWithCapacity:last - first + 1];
    for (int row = first; row <= last; ++row) {
        int previous = row - first_visible;
        if (previous >= 0 && previous < visible_rows.count) {
            [next addObject:visible_rows[previous]];
            continue;
        }
        NaxScrollAccessibilityRow *element = [NaxScrollAccessibilityRow new];
        element.list = list;
        element.index = row;
        element.accessibilityParent = self;
        element.accessibilityRole = NSAccessibilityRowRole;
        element.accessibilityLabel = [NSString stringWithFormat:@"Item %d", row];
        [next addObject:element];
    }
    first_visible = first;
    visible_rows = [next copy];
    return visible_rows;
}
@end

static NaxScrollAccessibilityList *attach_list_accessibility(NaxListComposition *list) {
    NaxScrollAccessibilityList *element = [NaxScrollAccessibilityList new];
    element.list = list;
    element.accessibilityParent = g_view;
    element.accessibilityRole = NSAccessibilityListRole;
    element.accessibilityLabel = @"100000 rows";
    element.accessibilityFrame = nui_a11y_screen_rect(g_view, g_view.bounds);
    nui_active_context().a11yChildren = @[element];
    return element;
}

static void check_pixels(CALayer *root, id<MTLTexture> expected, CGContextRef rendered,
                         uint32_t *pixels, int scroll) {
    CGContextClearRect(rendered, CGRectMake(0, 0, WIDTH, HEIGHT));
    [root renderInContext:rendered];
    int w = WIDTH * SCALE, h = HEIGHT * SCALE;
    [expected getBytes:pixels bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    const uint32_t *actual = CGBitmapContextGetData(rendered);
    if (memcmp(actual, pixels, (size_t)w * h * 4) == 0) return;
    size_t first = 0, differences = 0;
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        if (actual[i] != pixels[i] && differences++ == 0) first = i;
    }
    fprintf(stderr, "LIST_PIXELS offset=%d differences=%zu first=(%zu,%zu) expected=%08x actual=%08x\n",
            scroll, differences, first % w, first / w, pixels[first], actual[first]);
    exit(1);
}

static void verify_frame(NaxListComposition *list, id<MTLTexture> expected, CGContextRef rendered,
                         uint32_t *pixels, int scroll) {
    queue_reference(bounded_offset(scroll));
    if (scroll == (WARMUP + FRAMES - 1) * 8) {
        g_frame_text_signature = g_queued_text_signature;
        unsigned long long signature = nui_frame_hash();
        printf("LIST_REFERENCE signature=%016llx\n", signature);
        assert(signature == 0xbab78c63235b06dcULL);
    }
    rasterize_list(expected, true);
    [list scrollToOffset:scroll];
    check_pixels(list->root, expected, rendered, pixels, scroll);
}

static void verify_input(NaxListComposition *list) {
    enum { EVENT_CLICK = 1, EVENT_SCROLL = 5, X = 24, Y = 12 };
    [list scrollToOffset:8100];
    NaxScrollAccessibilityList *accessibility = attach_list_accessibility(list);
    NaxScrollAccessibilityRow *before = accessibility.accessibilityChildren[1];
    NSRect before_frame = before.accessibilityFrame;
    CGEventRef cg = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 1, -10);
    assert(cg);
    [g_view scrollWheel:[NSEvent eventWithCGEvent:cg]];
    CFRelease(cg);
    bool scrolled = false;
    for (int event; !scrolled && (event = nu_poll());) {
        if (event != EVENT_SCROLL) continue;
        int delta = nu_event_scroll();
        assert(delta < 0);
        [list scrollToOffset:list->offset - delta];
        scrolled = true;
    }
    assert(scrolled && list->offset > 8100);
    nui_test_post_mouse_click(X, Y);
    int picked = -1;
    for (int event; picked < 0 && (event = nu_poll());) {
        if (event != EVENT_CLICK || nu_event_x() != X || nu_event_y() != Y) continue;
        picked = (list->offset + nu_event_y()) / ROW_H;
    }
    assert(picked == (list->offset + Y) / ROW_H && picked > 202);
    NSArray *visible = accessibility.accessibilityChildren;
    NaxScrollAccessibilityRow *element = visible[picked - list->offset / ROW_H];
    int top = picked * ROW_H - list->offset;
    NSString *label = [NSString stringWithFormat:@"Item %d", picked];
    assert(element == before && element.index == picked && [element.accessibilityLabel isEqualToString:label]);
    NSRect frame = element.accessibilityFrame;
    NSPoint click = [g_window convertPointToScreen:[g_view convertPoint:NSMakePoint(X, Y) toView:nil]];
    assert(!NSEqualRects(before_frame, frame) && NSPointInRect(click, frame));
    printf("LIST_INPUT offset=%d wheel=1 clickRow=%d accessibilityRow=%d accessibilityTop=%d visibleRows=%zu\n",
           list->offset, picked, element.index, top, visible.count);
}

static CGContextRef make_comparison_context(void) {
    int w = WIDTH * SCALE, h = HEIGHT * SCALE;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef rendered = CGBitmapContextCreate(NULL, w, h, 8, w * 4, space,
                                      kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
    CGColorSpaceRelease(space);
    assert(rendered);
    CGContextScaleCTM(rendered, SCALE, SCALE);
    CGContextSetInterpolationQuality(rendered, kCGInterpolationNone);
    return rendered;
}

static void verify_list(bool surfaces) {
    int w = WIDTH * SCALE, h = HEIGHT * SCALE;
    id<MTLTexture> expected = make_texture(MTLPixelFormatBGRA8Unorm, w, h, MTLTextureUsageRenderTarget);
    CGContextRef rendered = make_comparison_context();
    uint32_t *pixels = malloc((size_t)w * h * 4);
    assert(pixels);
    NaxListComposition *list = [[NaxListComposition alloc] initWithSurfaces:surfaces slots:SLOTS];
    for (int frame = 0; frame < WARMUP + FRAMES; ++frame) {
        @autoreleasepool { verify_frame(list, expected, rendered, pixels, frame * 8); }
    }
    const int jumps[] = {-8, 319, 320, 1, 784011, 2041589, LIMIT + 500, LIMIT - 27, 8};
    for (int i = 0; i < sizeof(jumps) / sizeof(jumps[0]); ++i) {
        @autoreleasepool { verify_frame(list, expected, rendered, pixels, jumps[i]); }
    }
    printf("LIST_PIXELS mode=%s sequence=%d jumps=%zu matched=%dx%d rows=%d\n",
           surfaces ? "surfaces" : "images", WARMUP + FRAMES, sizeof(jumps) / sizeof(jumps[0]), w, h, ROWS);
    verify_input(list);
    CGContextRelease(rendered);
    free(pixels);
}

static int compare_ns(const void *a, const void *b) {
    uint64_t left = *(const uint64_t *)a, right = *(const uint64_t *)b;
    return (left > right) - (left < right);
}

typedef struct {
    uint64_t cpu, start, last, tile_cpu;
    uint64_t intervals[FRAMES];
    int first_builds;
} list_timing_t;

static void stop_appkit(void) {
    [g_app stop:nil];
    nu_post_wake();
}

static void attach_composition(NaxListComposition *list) {
    [g_view setLayer:list->root];
    [g_view setWantsLayer:YES];
    // Tile positions are defined in the layer tree's bottom-up coordinates.
    list->root.geometryFlipped = NO;
    attach_list_accessibility(list);
}

static void verify_live_list(void) {
    int w = WIDTH * SCALE, h = HEIGHT * SCALE;
    id<MTLTexture> expected = make_texture(MTLPixelFormatBGRA8Unorm, w, h, MTLTextureUsageRenderTarget);
    CGContextRef rendered = make_comparison_context();
    uint32_t *pixels = malloc((size_t)w * h * 4);
    assert(pixels);
    NaxListComposition *list = [[NaxListComposition alloc] initWithSurfaces:true slots:SLOTS];
    attach_composition(list);
    static const int offsets[] = {8, 319, 784011, LIMIT - 27, 2041589, 0};
    [list scrollToOffset:offsets[0]];
    __block int step = 0;
    NSTimer *timer = [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *tick) {
        @autoreleasepool {
            CALayer *root = list->root.presentationLayer;
            CALayer *viewport = list->viewport.presentationLayer;
            int offset = offsets[step];
            assert(g_window.isVisible && root && viewport && viewport.bounds.origin.y == -offset);
            printf("LIST_PRESENTATION_CHECK offset=%d rootFlipped=%d viewportFlipped=%d\n",
                   offset, root.geometryFlipped, viewport.geometryFlipped);
            queue_reference(offset);
            rasterize_list(expected, true);
            check_pixels(root, expected, rendered, pixels, offset);
            if (++step == sizeof(offsets) / sizeof(offsets[0])) {
                [tick invalidate];
                stop_appkit();
                return;
            }
            [list scrollToOffset:offsets[step]];
        }
    }];
    NSTimer *timeout = [NSTimer scheduledTimerWithTimeInterval:5 repeats:NO block:^(NSTimer *deadline) {
        stop_appkit();
    }];
    [g_app run];
    [timer invalidate];
    [timeout invalidate];
    assert(step == sizeof(offsets) / sizeof(offsets[0]));
    printf("LIST_PRESENTATION snapshots=%d matched=%dx%d\n", step, w, h);
    CGContextRelease(rendered);
    free(pixels);
}

static void prewarm_sequence(NaxListComposition *list) {
    int last = (WARMUP + FRAMES - 1) * 8;
    for (int offset = 0; offset < last; offset += TILE_H) [list scrollToOffset:offset];
    [list scrollToOffset:last];
    [list scrollToOffset:0];
    assert(list->tile_builds == ANIMATION_SLOTS);
}

static void time_list(const char *mode) {
    bool reference = strcmp(mode, "reference") == 0 || strcmp(mode, "reference-jumps") == 0;
    bool surfaces = strcmp(mode, "surfaces") == 0 || strcmp(mode, "surfaces-jumps") == 0;
    bool jumps = strcmp(mode, "tiles-jumps") == 0 || strcmp(mode, "surfaces-jumps") == 0 ||
                 strcmp(mode, "reference-jumps") == 0;
    bool prewarmed = strcmp(mode, "tiles-warm") == 0;
    assert(reference || jumps || surfaces || prewarmed || strcmp(mode, "tiles") == 0);
    int slots = prewarmed ? ANIMATION_SLOTS : SLOTS;
    NaxListComposition *list = reference ? nil : [[NaxListComposition alloc] initWithSurfaces:surfaces slots:slots];
    if (list) attach_composition(list);
    if (prewarmed) prewarm_sequence(list);
    __block int frame = 0;
    __block list_timing_t stats = {0};
    NSTimer *timer = [NSTimer timerWithTimeInterval:1.0 / 60 repeats:YES block:^(NSTimer *tick) {
        @autoreleasepool {
            while (g_queue_count > 0) nu_poll();
            int offset = frame * 8;
            if (jumps) {
                const int bases[] = {0, 784011, 2041589, LIMIT - 240, 8};
                offset = bases[frame / 30] + (frame % 30) * 8;
            }
            if (reference) {
                int previous = g_metal_frames;
                queue_reference(offset);
                nu_present();
                assert(g_metal_frames == previous + 1);
            } else {
                [list scrollToOffset:offset];
            }
        }
        uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
        if (frame == WARMUP - 1) {
            stats.start = now;
            stats.cpu = cpu;
            stats.first_builds = list ? list->tile_builds : 0;
            stats.tile_cpu = list ? list->tile_cpu_ns : 0;
        } else if (frame >= WARMUP) {
            stats.intervals[frame - WARMUP] = now - stats.last;
        }
        stats.last = now;
        if (++frame == WARMUP + FRAMES) {
            stats.cpu = cpu - stats.cpu;
            [tick invalidate];
            stop_appkit();
        }
    }];
    NSTimer *timeout = [NSTimer scheduledTimerWithTimeInterval:10 repeats:NO block:^(NSTimer *deadline) {
        stop_appkit();
    }];
    [[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
    [g_app run];
    [timer invalidate];
    [timeout invalidate];
    assert(frame == WARMUP + FRAMES);
    qsort(stats.intervals, FRAMES, sizeof(stats.intervals[0]), compare_ns);
    int built = list ? list->tile_builds - stats.first_builds : 0;
    uint64_t tile_cpu = list ? list->tile_cpu_ns - stats.tile_cpu : 0;
    printf("LIST_SCROLL_POC variant=%s updates=%d metalFrames=%d cpuMsPerUpdate=%.6f "
           "p99Ms=%.6f wallMsPerUpdate=%.6f tileBuilds=%d tileCpuMs=%.6f\n",
           mode, FRAMES, reference ? FRAMES : 0, stats.cpu / (FRAMES * 1e6),
           stats.intervals[FRAMES * 99 / 100] / 1e6, (stats.last - stats.start) / (FRAMES * 1e6),
           built, tile_cpu / 1e6);
}

static void time_animation(void) {
    const int total = WARMUP + FRAMES;
    uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    NaxListComposition *list = [[NaxListComposition alloc] initWithSurfaces:false slots:ANIMATION_SLOTS];
    attach_composition(list);
    prewarm_sequence(list);
    NSMutableArray<NSNumber *> *values = [NSMutableArray arrayWithCapacity:total + 1];
    for (int frame = 0; frame <= total; ++frame) [values addObject:@(-MIN(frame, total - 1) * 8)];
    CAKeyframeAnimation *animation = [CAKeyframeAnimation animationWithKeyPath:@"bounds.origin.y"];
    animation.values = values;
    animation.calculationMode = kCAAnimationDiscrete;
    animation.duration = total / 60.0;
    animation.fillMode = kCAFillModeBoth;
    animation.removedOnCompletion = NO;
    const double lead = 0.15;
    animation.beginTime = [list->viewport convertTime:CACurrentMediaTime() + lead fromLayer:nil];
    [list->viewport addAnimation:animation forKey:@"scroll"];
    [CATransaction flush];
    double prep_ms = (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) / 1e6;
    double prep_cpu_ms = (clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu) / 1e6;

    __block uint64_t started, cpu_started;
    __block int begin_offset, middle_offset, end_offset;
    __block double elapsed, cpu_per_slot;
    [NSTimer scheduledTimerWithTimeInterval:lead + WARMUP / 60.0 repeats:NO block:^(NSTimer *timer) {
        started = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        cpu_started = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
        CALayer *presentation = list->viewport.presentationLayer;
        begin_offset = (int)-presentation.bounds.origin.y;
    }];
    [NSTimer scheduledTimerWithTimeInterval:lead + (WARMUP + FRAMES / 2) / 60.0 repeats:NO block:^(NSTimer *timer) {
        CALayer *presentation = list->viewport.presentationLayer;
        middle_offset = (int)-presentation.bounds.origin.y;
    }];
    [NSTimer scheduledTimerWithTimeInterval:lead + total / 60.0 repeats:NO block:^(NSTimer *timer) {
        CALayer *presentation = list->viewport.presentationLayer;
        end_offset = (int)-presentation.bounds.origin.y;
        elapsed = (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - started) / 1e6;
        cpu_per_slot = (clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu_started) / (FRAMES * 1e6);
        stop_appkit();
    }];
    [g_app run];
    printf("LIST_ANIMATION slots=%d cpuMsPerSlot=%.6f elapsedMs=%.3f "
           "prepCpuMs=%.3f prepWallMs=%.3f tiles=%d offsets=%d,%d,%d\n",
           FRAMES, cpu_per_slot, elapsed, prep_cpu_ms, prep_ms, list->tile_builds,
           begin_offset, middle_offset, end_offset);
    assert(abs(begin_offset - WARMUP * 8) <= 32 &&
           abs(middle_offset - (WARMUP + FRAMES / 2) * 8) <= 32 &&
           abs(end_offset - (total - 1) * 8) <= 32);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    @autoreleasepool {
        assert(nu_open(WIDTH, HEIGHT, "NaxUI list scrolling POC"));
        nu_clear(WIDTH, HEIGHT, 0xffffff);
        nu_present();
        assert(g_metal_frames == 1 && g_pixel_scale == SCALE);
        if (strcmp(argv[1], "verify") == 0) verify_list(false);
        else if (strcmp(argv[1], "verify-surfaces") == 0) verify_list(true);
        else if (strcmp(argv[1], "verify-live") == 0) verify_live_list();
        else if (strcmp(argv[1], "animation") == 0) time_animation();
        else time_list(argv[1]);
        nu_close();
    }
    return 0;
}
