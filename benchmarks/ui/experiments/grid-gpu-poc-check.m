#define NAXUI_MACOS_TEST_CONTROL 1
#include "../../../native/macos.m"
#import <QuartzCore/CAMetalDisplayLink.h>
#include <assert.h>
#include <errno.h>
#include <time.h>

enum { WIDTH = 800, HEIGHT = 600, SCALE = 2, CELLS = 600, FONT_SIZE = 11 };
enum { WARMUP = 20, FRAMES = 120, EXTRA_FRAMES = 4, GLYPHS = 11 };
static const char symbols[] = "0123456789.";

typedef struct { float bounds[4], uv[4]; } grid_glyph_t;
typedef struct {
    grid_glyph_t glyphs[GLYPHS];
    float advances[GLYPHS], kerning[GLYPHS * GLYPHS], ascent;
} grid_font_t;
typedef struct {
    uint32_t index, use_values;
    float scale, width, height;
} grid_frame_t;

_Static_assert(sizeof(grid_glyph_t) == 32 && sizeof(grid_font_t) == 884 &&
               sizeof(grid_frame_t) == 20, "Metal layout");

static id<MTLBuffer> make_font_buffer(void) {
    CTFontRef font = nui_font_for(FONT_SIZE, 0, 0);
    assert(font);
    UniChar characters[GLYPHS];
    for (int i = 0; i < GLYPHS; ++i) characters[i] = symbols[i];
    CGGlyph glyphs[GLYPHS];
    assert(CTFontGetGlyphsForCharacters(font, characters, glyphs, GLYPHS));
    CGSize advances[GLYPHS];
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, glyphs, advances, GLYPHS);
    grid_font_t data = {.ascent = (float)CTFontGetAscent(font)};
    for (int i = 0; i < GLYPHS; ++i) {
        data.advances[i] = (float)advances[i].width;
        for (int j = 0; j < GLYPHS; ++j) {
            char pair[] = {symbols[i], symbols[j]};
            CTLineRef line = nui_shape_line(pair, sizeof(pair), FONT_SIZE, 0, 0);
            assert(line);
            double width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
            CFRelease(line);
            data.kerning[i * GLYPHS + j] = (float)(width - advances[i].width - advances[j].width);
        }
    }
    nu_glyph_atlas_entry_t entries[GLYPHS];
    for (int i = 0; i < GLYPHS; ++i) {
        nu_glyph_request_t request = {font, glyphs[i]};
        uint64_t key = nui_glyph_key(font, FONT_SIZE, 0, glyphs[i]);
        assert(nu_glyph_atlas_ensure(g_glyph_atlas, key, &request, nui_rasterize_glyph, &entries[i]));
    }
    assert(nui_metal_upload_atlas());
    float aw = nu_glyph_atlas_width(g_glyph_atlas), ah = nu_glyph_atlas_height(g_glyph_atlas);
    for (int i = 0; i < GLYPHS; ++i) {
        nu_glyph_atlas_entry_t g = entries[i];
        data.glyphs[i] = (grid_glyph_t){
            {g.quad_x, g.quad_y, g.quad_width, g.quad_height},
            {g.x / aw, g.y / ah, (g.x + g.width) / aw, (g.y + g.height) / ah},
        };
    }
    return [g_mtl_device newBufferWithBytes:&data length:sizeof(data)
                                   options:MTLResourceStorageModeShared];
}

static id<MTLRenderPipelineState> make_pipeline(const char *path) {
    NSError *error = nil;
    NSString *source = [NSString stringWithContentsOfFile:@(path) encoding:NSUTF8StringEncoding
                                                   error:&error];
    if (!source) {
        fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
        return nil;
    }
    id<MTLLibrary> library = [g_mtl_device newLibraryWithSource:source options:nil error:&error];
    if (!library) {
        fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
        return nil;
    }
    MTLRenderPipelineDescriptor *desc = [[MTLRenderPipelineDescriptor alloc] init];
    desc.vertexFunction = [library newFunctionWithName:@"grid_vertex"];
    desc.fragmentFunction = [library newFunctionWithName:@"grid_fragment"];
    MTLRenderPipelineColorAttachmentDescriptor *color = desc.colorAttachments[0];
    color.pixelFormat = MTLPixelFormatBGRA8Unorm;
    color.blendingEnabled = YES;
    color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    color.sourceAlphaBlendFactor = MTLBlendFactorOne;
    color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    id<MTLRenderPipelineState> result = [g_mtl_device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (!result) fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
    return result;
}

static void fill_grid_values(uint32_t *values, uint32_t frame) {
    for (uint32_t cell = 0; cell < CELLS; ++cell) {
        values[cell] = (cell * 7919 + frame * 31) % 100000;
    }
}

static void fill_extra_values(uint32_t *values, uint32_t frame) {
    const uint32_t edges[] = {0, 1, 99, 100, 999, 1000, 9999, 10000,
                              33299, 33300, 66599, 66600, 99999};
    uint32_t state = frame;
    for (int cell = 0; cell < CELLS; ++cell) {
        state = state * 1664525u + 1013904223u;
        values[cell] = state % 100000;
    }
    memcpy(values + (frame - WARMUP - FRAMES) * 97, edges, sizeof(edges));
}

static void queue_reference(const uint32_t *values) {
    nu_clear(WIDTH, HEIGHT, 0xffffff);
    for (uint32_t cell = 0; cell < CELLS; ++cell) {
        uint32_t cents = values[cell];
        int rgb = cents < 33300 ? 0xf6c9c4 : (cents < 66600 ? 0xf4e8b8 : 0xc6e9c8);
        int x = (cell % 20) * 40, y = (cell / 20) * 20;
        nu_rect(x, y, 40, 20, rgb, 255, 0);
        char text[7];
        int length = snprintf(text, sizeof(text), "%u.%02u", cents / 100, cents % 100);
        int width = nu_fitting_text_width(text, length, FONT_SIZE, 0, 40);
        assert(width > 0 && width <= 40);
        nu_text(x + (40 - width) / 2, y, text, FONT_SIZE, 0, 0x101010, 255);
    }
}

static void encode_grid(id<MTLRenderCommandEncoder> encoder, id<MTLRenderPipelineState> pipeline,
                        id<MTLBuffer> font, id<MTLBuffer> values, uint32_t index, bool use_values) {
    grid_frame_t frame = {index, use_values, SCALE, WIDTH * SCALE, HEIGHT * SCALE};
    [encoder setRenderPipelineState:pipeline];
    [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:0];
    [encoder setVertexBuffer:font offset:0 atIndex:1];
    [encoder setVertexBuffer:values offset:0 atIndex:2];
    [encoder setFragmentTexture:g_mtl_atlas_texture atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6
              instanceCount:CELLS * 7];
}

static id<MTLRenderCommandEncoder> begin_pass(id<MTLCommandBuffer> buffer,
                                             MTLRenderPassDescriptor *pass,
                                             id<MTLTexture> target) {
    assert(buffer && target);
    pass.colorAttachments[0].texture = target;
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    assert(encoder);
    return encoder;
}

static id<MTLTexture> make_target(MTLStorageMode storage) {
    MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                     width:WIDTH * SCALE height:HEIGHT * SCALE mipmapped:NO];
    desc.storageMode = storage;
    desc.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [g_mtl_device newTextureWithDescriptor:desc];
    assert(target);
    return target;
}

static void check_pixels(id<MTLTexture> actual, const uint32_t *expected, uint32_t *readback,
                         int frame, const char *variant) {
    const int w = WIDTH * SCALE, h = HEIGHT * SCALE;
    [actual getBytes:readback bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    if (memcmp(expected, readback, (size_t)w * h * sizeof(*expected)) == 0) return;
    size_t differences = 0, first = 0;
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        if (expected[i] == readback[i]) continue;
        if (differences++ == 0) first = i;
    }
    fprintf(stderr, "PIXELS variant=%s frame=%d differences=%zu first=(%zu,%zu) expected=%08x actual=%08x\n",
            variant, frame, differences, first % w, first / w, expected[first], readback[first]);
    exit(1);
}

static void verify_grid(MTLRenderPassDescriptor *pass, id<MTLRenderPipelineState> pipeline,
                        id<MTLBuffer> font, id<MTLBuffer> values) {
    const int w = WIDTH * SCALE, h = HEIGHT * SCALE;
    const size_t bytes = (size_t)w * h * 4;
    MTLRegion region = MTLRegionMake2D(0, 0, w, h);
    id<MTLTexture> expected = make_target(MTLStorageModeShared);
    id<MTLTexture> formula = make_target(MTLStorageModeShared);
    id<MTLTexture> buffered = make_target(MTLStorageModeShared);
    uint32_t *a = malloc(bytes), *b = malloc(bytes);
    assert(a && b);
    for (int frame = 0; frame < WARMUP + FRAMES + EXTRA_FRAMES; ++frame) {
        @autoreleasepool {
            bool extra = frame >= WARMUP + FRAMES;
            uint32_t *input = values.contents;
            if (extra) fill_extra_values(input, frame);
            else fill_grid_values(input, frame);
            queue_reference(input);
            nui_rasterize_background(&g_back);
            if (frame == WARMUP + FRAMES - 1) {
                g_frame_text_signature = g_queued_text_signature;
                unsigned long long signature = nui_frame_hash();
                printf("REFERENCE signature=%016llx\n", signature);
                assert(signature == 0xe0e5826a105cdd34ULL);
            }
            [g_mtl_texture replaceRegion:region mipmapLevel:0 withBytes:CGBitmapContextGetData(g_back.ctx)
                             bytesPerRow:CGBitmapContextGetBytesPerRow(g_back.ctx)];
            assert(nui_build_glyph_quads() == 1 && g_color_quad_count == 0);
            assert(nui_metal_upload_vertices(&g_mtl_glyph_buffer, g_glyph_vertices, g_glyph_vertex_count));

            id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
            id<MTLRenderCommandEncoder> encoder = begin_pass(buffer, pass, expected);
            [encoder setRenderPipelineState:g_mtl_pipeline];
            [encoder setFragmentTexture:g_mtl_texture atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
            assert(nui_metal_draw_glyph_quads(encoder, w, h));
            [encoder endEncoding];
            if (!extra) {
                encoder = begin_pass(buffer, pass, formula);
                encode_grid(encoder, pipeline, font, values, frame, false);
                [encoder endEncoding];
            }
            encoder = begin_pass(buffer, pass, buffered);
            encode_grid(encoder, pipeline, font, values, frame, true);
            [encoder endEncoding];
            [buffer commit];
            [buffer waitUntilCompleted];
            assert(buffer.status == MTLCommandBufferStatusCompleted);
            nui_clear_text_commands();

            [expected getBytes:a bytesPerRow:w * 4 fromRegion:region mipmapLevel:0];
            if (!extra) check_pixels(formula, a, b, frame, "gpu");
            check_pixels(buffered, a, b, frame, "buffered");
        }
    }
    free(a);
    free(b);
    printf("PIXELS variant=gpu frames=%d matched=%dx%d cells=%d\n", WARMUP + FRAMES, w, h, CELLS);
    printf("PIXELS variant=buffered frames=%d extraFrames=%d matched=%dx%d cells=%d\n",
           WARMUP + FRAMES + EXTRA_FRAMES, EXTRA_FRAMES, w, h, CELLS);
}

static uint64_t now_ns(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static void wait_until(uint64_t deadline) {
    uint64_t now = now_ns();
    while (now < deadline) {
        uint64_t remaining = deadline - now;
        struct timespec delay = {(time_t)(remaining / NSEC_PER_SEC), (long)(remaining % NSEC_PER_SEC)};
        int result = nanosleep(&delay, NULL);
        assert(result == 0 || errno == EINTR);
        now = now_ns();
    }
}

static int compare_ns(const void *left, const void *right) {
    uint64_t a = *(const uint64_t *)left, b = *(const uint64_t *)right;
    return (a > b) - (a < b);
}

typedef struct {
    uint64_t previous, started, cpu_start, cpu_end;
    uint64_t intervals[FRAMES];
    double gpu_seconds;
} timing_t;

static void record_frame(timing_t *timing, int frame, double gpu_seconds) {
    uint64_t now = now_ns();
    if (frame == WARMUP - 1) {
        timing->started = now;
        timing->cpu_start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    } else if (frame >= WARMUP) {
        timing->intervals[frame - WARMUP] = now - timing->previous;
        timing->gpu_seconds += gpu_seconds;
    }
    if (frame == WARMUP + FRAMES - 1) {
        timing->cpu_end = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    }
    timing->previous = now;
}

static void print_timing(const char *name, timing_t *timing) {
    qsort(timing->intervals, FRAMES, sizeof(timing->intervals[0]), compare_ns);
    printf("GRID_GPU_POC variant=%s frames=%d cpuMsPerFrame=%.6f p99Ms=%.6f wallMsPerFrame=%.6f\n",
           name, FRAMES, (timing->cpu_end - timing->cpu_start) / (FRAMES * 1e6),
           timing->intervals[FRAMES * 99 / 100] / 1e6,
           (timing->previous - timing->started) / (FRAMES * 1e6));
    if (timing->gpu_seconds > 0) {
        printf("GPU_EXECUTION variant=%s meanMs=%.6f\n", name, timing->gpu_seconds * 1000 / FRAMES);
    }
}

static id<MTLCommandBuffer> encode_frame(MTLRenderPassDescriptor *pass, id<MTLTexture> target,
                                        id<MTLRenderPipelineState> pipeline, id<MTLBuffer> font,
                                        id<MTLBuffer> values, int frame, bool use_values) {
    id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = begin_pass(buffer, pass, target);
    encode_grid(encoder, pipeline, font, values, frame, use_values);
    [encoder endEncoding];
    pass.colorAttachments[0].texture = nil;
    return buffer;
}

static double gpu_duration(id<MTLCommandBuffer> buffer) {
    [buffer waitUntilCompleted];
    assert(buffer.status == MTLCommandBufferStatusCompleted &&
           buffer.GPUStartTime > 0 && buffer.GPUEndTime > buffer.GPUStartTime);
    return buffer.GPUEndTime - buffer.GPUStartTime;
}

static void time_grid(const char *name, MTLRenderPassDescriptor *pass,
                      id<MTLRenderPipelineState> pipeline, id<MTLBuffer> font, id<MTLBuffer> values) {
    const bool reference = strcmp(name, "reference") == 0;
    const bool offscreen = strcmp(name, "buffered-offscreen") == 0;
    const bool no_poll = strcmp(name, "buffered-no-poll") == 0;
    const bool use_values = offscreen || no_poll || strcmp(name, "buffered") == 0;
    assert(reference || use_values || strcmp(name, "gpu") == 0);
    id<MTLTexture> target = offscreen ? make_target(MTLStorageModePrivate) : nil;
    uint32_t *input = values.contents;
    uint64_t cadence = now_ns();
    timing_t timing = {0};
    for (int frame = 0; frame < WARMUP + FRAMES; ++frame) {
        wait_until(cadence + (uint64_t)frame * NSEC_PER_SEC / 60);
        double gpu_seconds = 0;
        @autoreleasepool {
            if (!no_poll) nu_poll();
            if (reference) {
                fill_grid_values(input, frame);
                queue_reference(input);
                nu_present();
                assert(g_metal_frames == frame + 2);
            } else {
                // The previous command buffer has completed before we reuse this storage.
                if (use_values) fill_grid_values(input, frame);
                id<CAMetalDrawable> drawable = offscreen ? nil : [g_mtl_layer nextDrawable];
                id<MTLCommandBuffer> buffer = encode_frame(pass, offscreen ? target : drawable.texture,
                                                          pipeline, font, values, frame, use_values);
                if (drawable) [buffer presentDrawable:drawable];
                [buffer commit];
                gpu_seconds = gpu_duration(buffer);
            }
        }
        record_frame(&timing, frame, gpu_seconds);
    }
    print_timing(name, &timing);
}

@interface NaxGridDisplayDriver : NSObject <CAMetalDisplayLinkDelegate> {
@public
    MTLRenderPassDescriptor *pass;
    id<MTLRenderPipelineState> pipeline;
    id<MTLBuffer> font;
    id<MTLBuffer> values;
    timing_t timing;
    int frame;
}
@end

@implementation NaxGridDisplayDriver
- (void)metalDisplayLink:(CAMetalDisplayLink *)link needsUpdate:(CAMetalDisplayLinkUpdate *)update {
    double gpu_seconds;
    @autoreleasepool {
        nu_poll();
        id<CAMetalDrawable> drawable = update.drawable;
        id<MTLCommandBuffer> buffer = encode_frame(pass, drawable.texture, pipeline, font, values, frame, false);
        [buffer commit];
        [drawable present];
        gpu_seconds = gpu_duration(buffer);
    }
    record_frame(&timing, frame++, gpu_seconds);
    if (frame == WARMUP + FRAMES) {
        link.paused = YES;
        CFRunLoopStop(CFRunLoopGetCurrent());
    }
}
@end

static void time_display_link(MTLRenderPassDescriptor *pass, id<MTLRenderPipelineState> pipeline,
                              id<MTLBuffer> font, id<MTLBuffer> values) {
    NaxGridDisplayDriver *driver = [NaxGridDisplayDriver new];
    driver->pass = pass;
    driver->pipeline = pipeline;
    driver->font = font;
    driver->values = values;
    CAMetalDisplayLink *link = [[CAMetalDisplayLink alloc] initWithMetalLayer:g_mtl_layer];
    link.delegate = driver;
    link.preferredFrameRateRange = CAFrameRateRangeMake(60, 60, 60);
    link.preferredFrameLatency = 1.0;
    link.paused = NO;
    [link addToRunLoop:[NSRunLoop currentRunLoop] forMode:NSRunLoopCommonModes];
    [CATransaction flush];
    NSTimer *timeout = [NSTimer scheduledTimerWithTimeInterval:8 repeats:NO block:^(NSTimer *timer) {
        CFRunLoopStop(CFRunLoopGetCurrent());
    }];
    SInt32 result = CFRunLoopRunInMode(kCFRunLoopDefaultMode, 9, false);
    [timeout invalidate];
    [link invalidate];
    if (driver->frame != WARMUP + FRAMES) {
        fprintf(stderr, "DISPLAY_LINK frames=%d runloop=%d\n", driver->frame, result);
        exit(2);
    }
    print_timing("display-link", &driver->timing);
}

static void stop_appkit(void) {
    [g_app stop:nil];
    nu_post_wake();
}

@interface NaxGridAccessibilityCell : NSAccessibilityElement {
@public
    id<MTLBuffer> values;
    int index;
}
@end

@implementation NaxGridAccessibilityCell
- (id)accessibilityValue {
    uint32_t cents = ((const uint32_t *)values.contents)[index];
    return [NSString stringWithFormat:@"%u.%02u", cents / 100, cents % 100];
}
@end

static NSArray<NaxGridAccessibilityCell *> *install_grid_accessibility(id<MTLBuffer> values) {
    NSMutableArray<NaxGridAccessibilityCell *> *cells = [NSMutableArray arrayWithCapacity:CELLS];
    for (int i = 0; i < CELLS; ++i) {
        int column = i % 20, row = i / 20;
        NSRect frame = NSMakeRect(column * 40, row * 20, 40, 20);
        NaxGridAccessibilityCell *cell = [NaxGridAccessibilityCell new];
        cell->index = i;
        cell->values = values;
        cell.accessibilityParent = g_view;
        cell.accessibilityRole = NSAccessibilityStaticTextRole;
        cell.accessibilityLabel = [NSString stringWithFormat:@"Row %d, column %d", row + 1, column + 1];
        cell.accessibilityFrameInParentSpace = NSMakeRect(frame.origin.x, HEIGHT - NSMaxY(frame), 40, 20);
        cell.accessibilityFrame = nui_a11y_screen_rect(g_view, frame);
        [cells addObject:cell];
    }
    NSArray<NaxGridAccessibilityCell *> *result = [cells copy];
    nui_active_context().a11yChildren = result;
    return result;
}

static void time_appkit(MTLRenderPassDescriptor *pass, id<MTLRenderPipelineState> pipeline,
                        id<MTLBuffer> font, id<MTLBuffer> values, bool interaction) {
    enum { EVENT_CLICK = 1, EVENT_KEY = 3, KEY_ENTER = 13, APPKIT_ENTER = 36 };
    uint32_t *input = values.contents;
    NSArray<NaxGridAccessibilityCell *> *cells = interaction ? install_grid_accessibility(values) : nil;
    __block timing_t timing = {0};
    __block int frame = 0;
    __block bool input_received = false;
    __block int selected = -1, clicks = 0, ax_queries = 0;
    NSTimer *timer = [NSTimer timerWithTimeInterval:1.0 / 60 repeats:YES block:^(NSTimer *tick) {
        if (frame == 4) {
            nu_window_focus(0);
            NSEvent *key = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                                      modifierFlags:NSEventModifierFlagShift
                                          timestamp:NSProcessInfo.processInfo.systemUptime
                                       windowNumber:g_window.windowNumber context:nil characters:@"\r"
                        charactersIgnoringModifiers:@"\r" isARepeat:NO keyCode:APPKIT_ENTER];
            [g_app postEvent:key atStart:YES];
        }
        bool test_click = interaction && (frame == 12 || (frame > WARMUP && frame % 30 == 0));
        int click_column = frame / 2 % 20, click_row = frame / 3 % 30;
        if (test_click) nui_test_post_mouse_click(click_column * 40 + 19, click_row * 20 + 9);
        int clicked = -1;
        while (g_queue_count > 0) {
            int event = nu_poll();
            if (event == EVENT_KEY && nu_event_shift() && nu_event_key() == KEY_ENTER) {
                input_received = true;
            }
            if (interaction && event == EVENT_CLICK) {
                int x = nu_event_x(), y = nu_event_y();
                if (x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT) clicked = y / 20 * 20 + x / 40;
            }
        }
        if (test_click) assert(clicked == click_row * 20 + click_column);
        double gpu_seconds;
        @autoreleasepool {
            fill_grid_values(input, frame);
            if (clicked >= 0) {
                selected = clicked;
                nui_active_context().a11yFocusedElement = cells[selected];
                ++clicks;
            }
            if (selected >= 0) input[selected] = 88888;
            if (clicked >= 0) {
                NSAccessibilityPostNotification(cells[clicked], NSAccessibilityValueChangedNotification);
                NSAccessibilityPostNotification(cells[clicked], NSAccessibilityFocusedUIElementChangedNotification);
            }
            if (interaction && frame >= WARMUP && frame % 6 == 0) {
                assert(selected >= 0 && g_view.accessibilityChildren.count == CELLS);
                assert(g_view.accessibilityFocusedUIElement == cells[selected]);
                assert([cells[selected].accessibilityValue isEqual:@"888.88"]);
                NSRect box = NSMakeRect(selected % 20 * 40, selected / 20 * 20, 40, 20);
                assert(NSEqualRects(cells[selected].accessibilityFrame, nui_a11y_screen_rect(g_view, box)));
                ++ax_queries;
            }
            id<CAMetalDrawable> drawable = [g_mtl_layer nextDrawable];
            id<MTLCommandBuffer> buffer = encode_frame(pass, drawable.texture, pipeline, font, values, frame, true);
            [buffer presentDrawable:drawable];
            [buffer commit];
            gpu_seconds = gpu_duration(buffer);
        }
        record_frame(&timing, frame++, gpu_seconds);
        if (frame == WARMUP + FRAMES) {
            [tick invalidate];
            stop_appkit();
        }
    }];
    NSTimer *timeout = [NSTimer scheduledTimerWithTimeInterval:8 repeats:NO block:^(NSTimer *deadline) {
        stop_appkit();
    }];
    [[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
    [g_app run];
    [timer invalidate];
    [timeout invalidate];
    printf("APPKIT frames=%d inputReceived=%d\n", frame, input_received);
    if (frame != WARMUP + FRAMES || !input_received) exit(2);
    if (interaction) {
        assert(clicks >= 5 && ax_queries == FRAMES / 6);
        printf("GRID_INTERACTION clicks=%d axCells=%zu axQueries=%d\n", clicks, cells.count, ax_queries);
    }
    print_timing(interaction ? "buffered-interactive" : "buffered-appkit", &timing);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    @autoreleasepool {
        assert(nu_open(WIDTH, HEIGHT, "NaxUI GPU grid POC"));
        nu_clear(WIDTH, HEIGHT, 0xffffff);
        nu_present();
        assert(g_metal_frames == 1 && g_pixel_scale == SCALE);
        id<MTLRenderPipelineState> pipeline = make_pipeline(argv[1]);
        id<MTLBuffer> font = make_font_buffer();
        id<MTLBuffer> values = [g_mtl_device newBufferWithLength:CELLS * sizeof(uint32_t)
                                                       options:MTLResourceStorageModeShared];
        assert(pipeline && font && values.contents);
        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        if (strcmp(argv[2], "verify") == 0) {
            verify_grid(pass, pipeline, font, values);
        } else if (strcmp(argv[2], "display-link") == 0) {
            time_display_link(pass, pipeline, font, values);
        } else if (strcmp(argv[2], "buffered-appkit") == 0 || strcmp(argv[2], "buffered-interactive") == 0) {
            time_appkit(pass, pipeline, font, values, strcmp(argv[2], "buffered-interactive") == 0);
        } else {
            time_grid(argv[2], pass, pipeline, font, values);
        }
        nu_close();
    }
    return 0;
}
