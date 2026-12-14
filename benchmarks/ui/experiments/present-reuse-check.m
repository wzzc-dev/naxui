#include "../../../native/macos.m"
#include <errno.h>
#include <time.h>

enum { WARMUP_FRAMES = 20, MEASURED_FRAMES = 120, DISPLAY_HZ = 60 };

static int wait_for_frame(uint64_t deadline) {
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    while (now < deadline) {
        uint64_t remaining = deadline - now;
        struct timespec delay = {
            .tv_sec = (time_t)(remaining / NSEC_PER_SEC),
            .tv_nsec = (long)(remaining % NSEC_PER_SEC),
        };
        if (nanosleep(&delay, NULL) != 0 && errno != EINTR) return 0;
        now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    }
    return 1;
}

int main(void) {
    @autoreleasepool {
        if (!nu_open(800, 600, "NaxUI presentation reuse")) return 1;
        // Populate the backing surface once. The frame loop reuses its texture.
        nu_clear(800, 600, 0xfafafa);
        nu_rect(16, 16, 768, 568, 0x37435d, 255, 0);
        uint64_t previous = 0, started = 0, cpu_start = 0, max_interval = 0;
        uint64_t cadence_start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        for (int frame = 0; frame < WARMUP_FRAMES + MEASURED_FRAMES; ++frame) {
            uint64_t deadline = cadence_start + (uint64_t)frame * NSEC_PER_SEC / DISPLAY_HZ;
            if (!wait_for_frame(deadline)) return 1;
            @autoreleasepool {
                nu_poll();
                nu_present();
            }
            if (g_metal_frames != frame + 1 || g_present_backend != NU_PRESENT_METAL) {
                fprintf(stderr, "expected a completed Metal frame at index %d\n", frame);
                return 1;
            }
            uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
            if (frame == WARMUP_FRAMES - 1) {
                started = now;
                cpu_start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
            } else if (frame >= WARMUP_FRAMES) {
                if (now - previous > max_interval) max_interval = now - previous;
            }
            previous = now;
        }
        uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu_start;
        printf("PRESENT_REUSE frames=%d cpuMsPerFrame=%.6f wallMsPerFrame=%.6f maxIntervalMs=%.6f\n",
               MEASURED_FRAMES, cpu / (MEASURED_FRAMES * 1e6),
               (previous - started) / (MEASURED_FRAMES * 1e6), max_interval / 1e6);
        nu_close();
    }
    return 0;
}
