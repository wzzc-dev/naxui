#include "../../../native/macos.m"
#include <assert.h>
#include <errno.h>
#include <time.h>

enum { WARMUP = 20, FRAMES = 120, HZ = 60, IN_FLIGHT = 2 };
enum present_mode { CURRENT, RETAINED_SYNC, RETAINED_ASYNC };

static uint64_t now_ns(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

static void wait_for_frame(uint64_t deadline) {
    uint64_t now = now_ns();
    while (now < deadline) {
        uint64_t remaining = deadline - now;
        struct timespec delay = {
            .tv_sec = (time_t)(remaining / NSEC_PER_SEC),
            .tv_nsec = (long)(remaining % NSEC_PER_SEC),
        };
        int result = nanosleep(&delay, NULL);
        assert(result == 0 || errno == EINTR);
        now = now_ns();
    }
}

static id<MTLCommandBuffer> encode_texture(MTLRenderPassDescriptor *pass,
                                           id<MTLTexture> target) {
    id<MTLCommandBuffer> buffer = [g_mtl_queue commandBuffer];
    assert(buffer && target);
    pass.colorAttachments[0].texture = target;
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    assert(encoder);
    [encoder setRenderPipelineState:g_mtl_pipeline];
    [encoder setFragmentTexture:g_mtl_texture atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [encoder endEncoding];
    pass.colorAttachments[0].texture = nil;
    return buffer;
}

static void check_pixels(MTLRenderPassDescriptor *pass) {
    size_t width = g_mtl_texture.width, height = g_mtl_texture.height;
    MTLTextureDescriptor *description = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
        width:width height:height mipmapped:NO];
    description.storageMode = MTLStorageModeShared;
    description.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> target = [g_mtl_device newTextureWithDescriptor:description];
    id<MTLCommandBuffer> buffer = encode_texture(pass, target);
    [buffer commit];
    [buffer waitUntilCompleted];
    assert(buffer.status == MTLCommandBufferStatusCompleted);

    const uint8_t *expected = CGBitmapContextGetData(g_back.ctx);
    size_t stride = CGBitmapContextGetBytesPerRow(g_back.ctx);
    uint8_t *pixels = malloc(width * height * 4);
    assert(expected && pixels);
    [target getBytes:pixels bytesPerRow:width * 4
          fromRegion:MTLRegionMake2D(0, 0, width, height) mipmapLevel:0];
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            const uint8_t *a = expected + y * stride + x * 4;
            const uint8_t *b = pixels + (y * width + x) * 4;
            assert(a[0] == b[2] && a[1] == b[1] && a[2] == b[0] && a[3] == b[3]);
        }
    }
    free(pixels);
    printf("PIXELS matched=%zux%zu\n", width, height);
}

static void present_frames(enum present_mode mode, MTLRenderPassDescriptor *pass,
                           dispatch_semaphore_t slots, uint64_t start,
                           uint64_t *finished, int first, int end) {
    for (int frame = first; frame < end; ++frame) {
        wait_for_frame(start + (uint64_t)frame * NSEC_PER_SEC / HZ);
        @autoreleasepool {
            nu_poll();
            if (mode == CURRENT) {
                int previous = g_metal_frames;
                nu_present();
                assert(g_metal_frames == previous + 1);
                finished[frame] = now_ns();
                continue;
            }
            dispatch_semaphore_wait(slots, DISPATCH_TIME_FOREVER);
            id<CAMetalDrawable> drawable = [g_mtl_layer nextDrawable];
            id<MTLCommandBuffer> buffer = encode_texture(pass, drawable.texture);
            [buffer presentDrawable:drawable];
            [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
                assert(completed.status == MTLCommandBufferStatusCompleted);
                finished[frame] = now_ns();
                dispatch_semaphore_signal(slots);
            }];
            [buffer commit];
            if (mode == RETAINED_SYNC) [buffer waitUntilCompleted];
        }
    }
    // Drain both slots before reading timestamps or ending the CPU interval.
    for (int i = 0; i < IN_FLIGHT; ++i) dispatch_semaphore_wait(slots, DISPATCH_TIME_FOREVER);
    for (int i = 0; i < IN_FLIGHT; ++i) dispatch_semaphore_signal(slots);
}

static int compare_ns(const void *left, const void *right) {
    uint64_t a = *(const uint64_t *)left, b = *(const uint64_t *)right;
    return (a > b) - (a < b);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *name = argv[1];
    enum present_mode mode = CURRENT;
    if (strcmp(name, "retained-sync") == 0) mode = RETAINED_SYNC;
    else if (strcmp(name, "retained-async") == 0) mode = RETAINED_ASYNC;
    else assert(strcmp(name, "current") == 0);

    @autoreleasepool {
        assert(nu_open(800, 600, "NaxUI Metal presentation POC"));
        nu_clear(800, 600, 0xfafafa);
        nu_rect(16, 16, 768, 568, 0x37435d, 255, 0);
        nu_present();
        assert(g_metal_frames == 1 && g_mtl_texture.width == 1600 && g_mtl_texture.height == 1200);

        MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        check_pixels(pass);

        uint64_t times[WARMUP + FRAMES] = {0};
        dispatch_semaphore_t slots = dispatch_semaphore_create(IN_FLIGHT);
        uint64_t start = now_ns();
        present_frames(mode, pass, slots, start, times, 0, WARMUP);
        uint64_t cpu_start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
        present_frames(mode, pass, slots, start, times, WARMUP, WARMUP + FRAMES);
        uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu_start;
        uint64_t intervals[FRAMES];
        for (int i = 0; i < FRAMES; ++i) {
            int frame = WARMUP + i;
            assert(times[frame - 1] && times[frame] > times[frame - 1]);
            intervals[i] = times[frame] - times[frame - 1];
        }
        qsort(intervals, FRAMES, sizeof(*intervals), compare_ns);
        printf("PRESENT_POC variant=%s frames=%d cpuMsPerFrame=%.6f p99Ms=%.6f wallMsPerFrame=%.6f\n",
               name, FRAMES, cpu / (FRAMES * 1e6), intervals[FRAMES * 99 / 100] / 1e6,
               (times[WARMUP + FRAMES - 1] - times[WARMUP - 1]) / (FRAMES * 1e6));
        nu_close();
    }
    return 0;
}
