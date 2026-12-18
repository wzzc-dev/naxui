// Build the normal macOS backend with a benchmark-only presentation wrapper.
#define nu_present naxui_bench_platform_present
#define nu_present_region naxui_bench_platform_present_region
#include "../../native/macos.m"
#undef nu_present_region
#undef nu_present
#include <libproc.h>

#ifdef NAXUI_BENCH_RETAINED_VERIFY
#include "experiments/retained-pixels.inc"
#endif

#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
static void document_direct_present(void);
#ifdef NAXUI_BENCH_RETAINED_VERIFY
static uint64_t document_direct_pixels(NaxUIWindowContext *ctx);
#endif
#endif

static int warmup_frames;
static int measured_frames;
static uint64_t *intervals;
static uint64_t last_frame_ns;
static uint64_t started_ns;
static uint64_t started_cpu_ns;
static int started_tiles, started_composed, started_decimal;
static bool report_cpu;

void naxui_bench_configure(int warmup, int frames) {
    warmup_frames = warmup;
    measured_frames = frames;
    report_cpu = getenv("NAXUI_BENCH_RETAINED_REPORT") != NULL;
    if (frames > 0) {
        intervals = calloc((size_t)frames, sizeof(*intervals));
        if (!intervals) {
            fputs("benchmark could not allocate frame samples\n", stderr);
            exit(1);
        }
    }
}

int naxui_bench_frame_index(void) {
    int last = warmup_frames + measured_frames - 1;
    int frame = g_metal_frames + nui_active_context()->composed_frames;
    return frame < last ? frame : last;
}

int naxui_bench_has_next_frame(void) {
    return g_metal_frames + nui_active_context()->composed_frames + 1 < warmup_frames + measured_frames;
}

static int compare_intervals(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static uint64_t bench_capture_pixels(NaxUIWindowContext *ctx, BOOL *composing) {
#ifdef NAXUI_BENCH_RETAINED_VERIFY
    uint64_t pixels;
    @autoreleasepool {
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
        pixels = document_direct_pixels(ctx);
#else
        pixels = bench_metal_pixels(ctx);
#endif
    }
    *composing = ctx.listPending;
    return pixels;
#else
    (void)ctx;
    *composing = NO;
    return 0;
#endif
}

static void bench_finish_present(NaxUIWindowContext *ctx, int previous,
                                 uint64_t pixels, BOOL composing) {
    (void)pixels;
    (void)composing;
    int frame = ctx->metal_frames + ctx->composed_frames;
    if (frame == previous) {
#ifdef NAXUI_MACOS_TEST_CONTROL
        if (getenv("NAXUI_BENCH_VERIFY_INPUT") && g_present_backend == NU_PRESENT_COREGRAPHICS) return;
#endif
        fprintf(stderr, "benchmark expected a completed Metal frame: %s\n",
                nu_present_backend_reason());
        exit(1);
    }
#ifdef NAXUI_BENCH_RETAINED_VERIFY
    @autoreleasepool {
        if (composing) pixels = bench_composition_pixels(ctx);
    }
    printf("PIXELS frame=%d hash=%016llx\n", frame, (unsigned long long)pixels);
    fflush(stdout);
#endif
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (frame == 1) {
        if (ctx->composed_frames) puts("RENDER backend=metal-composition first-frame=1");
        if (ctx->decimal_frames) puts("RENDER backend=metal first-frame=1 decimal-batch=1");
        puts("ready");
        fflush(stdout);
    }
    if (!measured_frames) {
        puts("idle-frame");
        fflush(stdout);
        return;
    }
    if (frame > warmup_frames + measured_frames) return;
    if (frame == warmup_frames) {
        started_ns = now;
        if (report_cpu) {
            started_cpu_ns = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
            started_composed = ctx->composed_frames;
            started_decimal = ctx->decimal_frames;
            started_tiles = ctx.listTiles ? ctx.listTiles->builds : 0;
        }
        puts("start");
        fflush(stdout);
    } else if (frame > warmup_frames) {
        intervals[frame - warmup_frames - 1] = now - last_frame_ns;
        if (frame == warmup_frames + measured_frames) {
            if (report_cpu) {
                uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - started_cpu_ns;
                struct rusage_info_v4 usage = {0};
                proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&usage);
                printf("RETAINED {\"cpuNs\":%llu,\"peakBytes\":%llu,\"composed\":%d,\"decimal\":%d,\"tiles\":%d}\n",
                       (unsigned long long)cpu, (unsigned long long)usage.ri_lifetime_max_phys_footprint,
                       ctx->composed_frames - started_composed, ctx->decimal_frames - started_decimal,
                       ctx.listTiles ? ctx.listTiles->builds - started_tiles : 0);
            }
            qsort(intervals, (size_t)measured_frames, sizeof(*intervals), compare_intervals);
            printf("done {\"frames\":%d,\"wallUs\":%llu,\"p50Us\":%llu,\"p95Us\":%llu,"
                   "\"p99Us\":%llu,\"maxUs\":%llu}\n",
                   measured_frames, (unsigned long long)((now - started_ns) / 1000),
                   (unsigned long long)(intervals[measured_frames / 2] / 1000),
                   (unsigned long long)(intervals[(size_t)measured_frames * 95 / 100] / 1000),
                   (unsigned long long)(intervals[(size_t)measured_frames * 99 / 100] / 1000),
                   (unsigned long long)(intervals[measured_frames - 1] / 1000));
            fflush(stdout);
            if (report_cpu) exit(0);
        }
    }
    last_frame_ns = now;
}

int nu_present(void) {
    NaxUIWindowContext *ctx = nui_active_context();
    int previous = ctx->metal_frames + ctx->composed_frames;
    BOOL composing = NO;
    uint64_t pixels = bench_capture_pixels(ctx, &composing);
    int presented;
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
    document_direct_present();
    presented = 1;
#else
    presented = naxui_bench_platform_present();
#endif
    bench_finish_present(ctx, previous, pixels, composing);
    return presented;
}

int nu_present_region(const nu_present_rect_t *rects, int64_t count) {
    NaxUIWindowContext *ctx = nui_active_context();
    int previous = ctx->metal_frames + ctx->composed_frames;
    BOOL composing = NO;
    uint64_t pixels = bench_capture_pixels(ctx, &composing);
    int presented;
#ifdef NAXUI_BENCH_DOCUMENT_DIRECT
    (void)rects;
    (void)count;
    document_direct_present();
    presented = 1;
#else
    presented = naxui_bench_platform_present_region(rects, count);
#endif
    bench_finish_present(ctx, previous, pixels, composing);
    return presented;
}
