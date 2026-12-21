// Deterministic asynchronous path-image test.
//
// Builds native/image.c directly under ASan/UBSan so queue ownership, worker
// completion and cancellation paths are exercised without a display or Nax.

#define _POSIX_C_SOURCE 200809L

#include "image.h"

#include <stdatomic.h>
#include <stdint.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TEST_PATH_CAP 512

static int g_failures;
static char g_dir[TEST_PATH_CAP] = "/tmp/naxui-image-async-XXXXXX";
static char g_paths[8][TEST_PATH_CAP];
static int g_path_count;
static _Atomic int g_wakeups;
static _Atomic uintptr_t g_wakeup_user;
static _Atomic int g_slow_entered;
static _Atomic int g_slow_exited;
static _Atomic int g_self_unregister_done;
static _Atomic int g_self_unregister_rc;
static _Atomic int g_self_wakeups;
static _Atomic uint64_t g_cancel_id;
static _Atomic int g_cancel_rc;

static void expect_int(const char *name, int got, int want) {
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %d want %d\n", name, got, want);
        g_failures += 1;
    }
}

static void expect_u64(const char *name, uint64_t got, uint64_t want) {
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %llu want %llu\n", name,
                (unsigned long long) got, (unsigned long long) want);
        g_failures += 1;
    }
}

static void sleep_ms(int ms) {
    struct timespec pause;
    pause.tv_sec = ms / 1000;
    pause.tv_nsec = (long) (ms % 1000) * 1000000L;
    nanosleep(&pause, NULL);
}

static void test_wakeup(void *user) {
    atomic_store_explicit(&g_wakeup_user, (uintptr_t) user,
                          memory_order_relaxed);
    atomic_fetch_add_explicit(&g_wakeups, 1, memory_order_release);
}

static void test_slow_wakeup(void *user) {
    atomic_store_explicit(&g_slow_entered, 1, memory_order_release);
    sleep_ms(150);
    *(int *) user += 1;
    atomic_store_explicit(&g_slow_exited, 1, memory_order_release);
}

static void test_self_unregister_wakeup(void *user) {
    int rc;
    (void) user;
    atomic_fetch_add_explicit(&g_self_wakeups, 1, memory_order_release);
    rc = naxui_image_async_set_wakeup(NULL, NULL);
    atomic_store_explicit(&g_self_unregister_rc, rc, memory_order_release);
    atomic_store_explicit(&g_self_unregister_done, 1, memory_order_release);
}

static void *test_cancel_thread(void *user) {
    (void) user;
    atomic_store_explicit(
        &g_cancel_rc,
        naxui_image_async_cancel(
            atomic_load_explicit(&g_cancel_id, memory_order_acquire)),
        memory_order_release);
    return NULL;
}

static int wakeup_count(void) {
    return atomic_load_explicit(&g_wakeups, memory_order_acquire);
}

static int wait_slow_entered(void) {
    for (int i = 0; i < 10000; ++i) {
        if (atomic_load_explicit(&g_slow_entered,
                                 memory_order_acquire)) return 1;
        sleep_ms(1);
    }
    return 0;
}

static void wait_wakeups(int want) {
    for (int i = 0; i < 10000; ++i) {
        if (wakeup_count() >= want) return;
        sleep_ms(1);
    }
}

static int wait_flag(_Atomic int *flag, int timeout_ms) {
    for (int i = 0; i < timeout_ms; ++i) {
        if (atomic_load_explicit(flag, memory_order_acquire)) return 1;
        sleep_ms(1);
    }
    return 0;
}

static void expect_wakeups(const char *name, int want) {
    expect_int(name, wakeup_count(), want);
}

static void expect_wakeup_user(const char *name, void *want) {
    uintptr_t got = atomic_load_explicit(&g_wakeup_user,
                                         memory_order_acquire);
    if (got != (uintptr_t) want) {
        fprintf(stderr, "FAIL %s: got user %p want %p\n", name,
                (void *) got, want);
        g_failures += 1;
    }
}

static int b64_value(unsigned char ch) {
    if (ch >= 'A' && ch <= 'Z') return (int) (ch - 'A');
    if (ch >= 'a' && ch <= 'z') return 26 + (int) (ch - 'a');
    if (ch >= '0' && ch <= '9') return 52 + (int) (ch - '0');
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

static size_t b64_decode(const char *source, unsigned char *out, size_t cap) {
    size_t used = 0;
    uint32_t accum = 0;
    int bits = 0;
    if (!source || !out) return 0;
    for (const unsigned char *p = (const unsigned char *) source; *p; ++p) {
        int value;
        if (*p == '=' || *p == '\n' || *p == '\r' || *p == ' ' || *p == '\t')
            continue;
        value = b64_value(*p);
        if (value < 0) return 0;
        accum = (accum << 6) | (uint32_t) value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (used >= cap) return 0;
            out[used++] = (unsigned char) ((accum >> bits) & 0xff);
            accum &= (bits == 0) ? 0 : ((1U << bits) - 1U);
        }
    }
    return used;
}

static const char kPng2x2[] =
    "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAGklEQVR42mNgYGD4"
    "L8jK+5+BWZb9v4iSyH8AIYcEkaUAzzkAAAAASUVORK5CYII=";
static const char kPng3x2[] =
    "iVBORw0KGgoAAAANSUhEUgAAAAMAAAACCAYAAACddGYaAAAAIklEQVR42mNgYGD4"
    "L8jK+1+JS+o/A7Ms+38RJZH/quqK/wFQ9wdC5D/CJgAAAABJRU5ErkJggg==";

static int write_bytes(const char *path, const unsigned char *data,
                       size_t length) {
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    if (fwrite(data, 1, length, file) != length) {
        fclose(file);
        return 0;
    }
    return fclose(file) == 0;
}

static int write_fixture(const char *base64, const char *path) {
    unsigned char data[4096];
    size_t length = b64_decode(base64, data, sizeof(data));
    return length != 0 && write_bytes(path, data, length);
}

static int make_path(const char *name, char *path) {
    if (g_path_count >= (int) (sizeof(g_paths) / sizeof(g_paths[0]))) return 0;
    if (snprintf(path, TEST_PATH_CAP, "%s/%s.png", g_dir, name) >=
        TEST_PATH_CAP) {
        return 0;
    }
    snprintf(g_paths[g_path_count], TEST_PATH_CAP, "%s", path);
    g_path_count += 1;
    return 1;
}

static void cleanup_fixtures(void) {
    for (int i = 0; i < g_path_count; ++i) unlink(g_paths[i]);
    if (g_dir[0]) rmdir(g_dir);
}

static uint32_t crc32_update(uint32_t crc, const unsigned char *data,
                             size_t length) {
    crc = ~crc;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            uint32_t mask = (uint32_t) -(int32_t) (crc & 1U);
            crc = (crc >> 1) ^ (0xedb88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t adler32_update(uint32_t adler, const unsigned char *data,
                               size_t length) {
    uint32_t a = adler & 0xffffU;
    uint32_t b = (adler >> 16) & 0xffffU;
    for (size_t i = 0; i < length; ++i) {
        a = (a + data[i]) % 65521U;
        b = (b + a) % 65521U;
    }
    return (b << 16) | a;
}

static int write_u32(FILE *file, uint32_t value) {
    unsigned char bytes[4];
    bytes[0] = (unsigned char) ((value >> 24) & 0xff);
    bytes[1] = (unsigned char) ((value >> 16) & 0xff);
    bytes[2] = (unsigned char) ((value >> 8) & 0xff);
    bytes[3] = (unsigned char) (value & 0xff);
    return fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes);
}

static int write_chunk(FILE *file, const char *type,
                       const unsigned char *data, size_t length) {
    uint32_t crc = crc32_update(0, (const unsigned char *) type, 4);
    if (length > 0xffffffffU || !write_u32(file, (uint32_t) length)) return 0;
    if (fwrite(type, 1, 4, file) != 4) return 0;
    if (length > 0 && fwrite(data, 1, length, file) != length) return 0;
    crc = crc32_update(crc, data, length);
    return write_u32(file, crc);
}

// Writes a valid RGBA PNG whose IDAT uses DEFLATE stored blocks. This keeps
// the fixture independent of zlib and gives the worker a measurable decode
// window for the RUNNING cancellation case.
static int write_large_png(const char *path, int width, int height) {
    const size_t row_size = 1U + (size_t) width * 4U;
    const size_t raw_size = row_size * (size_t) height;
    unsigned char *raw = (unsigned char *) malloc(raw_size);
    unsigned char *idat;
    size_t idat_size;
    size_t raw_offset = 0;
    size_t idat_offset = 2;
    uint32_t adler = 1;
    FILE *file;
    int ok = 0;

    if (!raw || width < 1 || height < 1) {
        free(raw);
        return 0;
    }
    for (int y = 0; y < height; ++y) {
        unsigned char *row = raw + (size_t) y * row_size;
        row[0] = 0;
        for (int x = 0; x < width; ++x) {
            unsigned char *px = row + 1 + (size_t) x * 4;
            px[0] = (unsigned char) (x ^ y);
            px[1] = (unsigned char) (x * 3 + y);
            px[2] = (unsigned char) (x + y * 5);
            px[3] = 255;
        }
    }

    idat_size = 2U;
    while (raw_offset < raw_size) {
        size_t block = raw_size - raw_offset;
        if (block > 65535U) block = 65535U;
        idat_size += 5U + block;
        raw_offset += block;
    }
    idat_size += 4; // zlib Adler-32 trailer
    idat = (unsigned char *) malloc(idat_size);
    if (!idat) {
        free(raw);
        return 0;
    }
    idat[0] = 0x78;
    idat[1] = 0x01;
    raw_offset = 0;
    while (raw_offset < raw_size) {
        size_t block = raw_size - raw_offset;
        if (block > 65535U) block = 65535U;
        idat[idat_offset++] = (unsigned char) (raw_offset + block >= raw_size);
        idat[idat_offset++] = (unsigned char) (block & 0xff);
        idat[idat_offset++] = (unsigned char) ((block >> 8) & 0xff);
        idat[idat_offset++] = (unsigned char) ((~block) & 0xff);
        idat[idat_offset++] = (unsigned char) (((~block) >> 8) & 0xff);
        memcpy(idat + idat_offset, raw + raw_offset, block);
        idat_offset += block;
        adler = adler32_update(adler, raw + raw_offset, block);
        raw_offset += block;
    }
    idat[idat_offset++] = (unsigned char) ((adler >> 24) & 0xff);
    idat[idat_offset++] = (unsigned char) ((adler >> 16) & 0xff);
    idat[idat_offset++] = (unsigned char) ((adler >> 8) & 0xff);
    idat[idat_offset++] = (unsigned char) (adler & 0xff);

    file = fopen(path, "wb");
    if (!file) {
        free(idat);
        free(raw);
        return 0;
    }
    static const unsigned char signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    unsigned char ihdr[13];
    ihdr[0] = (unsigned char) ((width >> 24) & 0xff);
    ihdr[1] = (unsigned char) ((width >> 16) & 0xff);
    ihdr[2] = (unsigned char) ((width >> 8) & 0xff);
    ihdr[3] = (unsigned char) (width & 0xff);
    ihdr[4] = (unsigned char) ((height >> 24) & 0xff);
    ihdr[5] = (unsigned char) ((height >> 16) & 0xff);
    ihdr[6] = (unsigned char) ((height >> 8) & 0xff);
    ihdr[7] = (unsigned char) (height & 0xff);
    ihdr[8] = 8;
    ihdr[9] = 6;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    ok = fwrite(signature, 1, sizeof(signature), file) == sizeof(signature);
    ok = ok && write_chunk(file, "IHDR", ihdr, sizeof(ihdr));
    ok = ok && write_chunk(file, "IDAT", idat, idat_offset);
    ok = ok && write_chunk(file, "IEND", NULL, 0);
    if (fclose(file) != 0) ok = 0;
    free(idat);
    free(raw);
    return ok;
}

static void wait_idle(void) {
    expect_int("async idle", naxui_image_async_wait_idle(5000), 1);
}

static void drain_events(void) {
    naxui_image_event_t event;
    while (naxui_image_poll(&event)) {
        (void) event;
    }
}

int main(void) {
    char path_a[TEST_PATH_CAP];
    char path_b[TEST_PATH_CAP];
    char path_bad[TEST_PATH_CAP];
    char path_large[TEST_PATH_CAP];
    char path_retry[TEST_PATH_CAP];
    naxui_image_async_stats_t stats;
    naxui_image_event_t event;
    uint64_t id;
    uint64_t duplicate;

    if (!mkdtemp(g_dir)) {
        fprintf(stderr, "image-async-test: mkdtemp failed\n");
        return 2;
    }
    if (!make_path("a", path_a) || !make_path("b", path_b) ||
        !make_path("bad", path_bad) || !make_path("large", path_large) ||
        !make_path("retry", path_retry)) {
        fprintf(stderr, "image-async-test: fixture path creation failed\n");
        cleanup_fixtures();
        return 2;
    }
    if (!write_fixture(kPng2x2, path_a) ||
        !write_fixture(kPng3x2, path_b) ||
        !write_bytes(path_bad, (const unsigned char *) "not a png", 9) ||
        !write_large_png(path_large, 4096, 4096)) {
        fprintf(stderr, "image-async-test: fixture write failed\n");
        cleanup_fixtures();
        return 2;
    }

    naxui_image_cache_clear();
    naxui_image_async_clear();
    naxui_image_async_set_limits(16);
    wait_idle();
    drain_events();

    // Real PNG decode through prefetch -> poll -> acquire.
    id = naxui_image_prefetch(path_a, 1);
    expect_int("prefetch valid id", id != 0, 1);
    duplicate = naxui_image_prefetch(path_a, 1);
    expect_u64("prefetch duplicate id", duplicate, id);
    wait_idle();
    naxui_image_async_stats(&stats);
    expect_int("duplicate coalesced", stats.coalesced >= 1, 1);
    expect_int("poll ready", naxui_image_poll(&event), 1);
    expect_u64("poll ready id", event.request_id, id);
    expect_int("poll ready status", event.status, NAXUI_IMAGE_EVENT_READY);
    expect_int("poll ready path", strcmp(event.path, path_a) == 0, 1);
    {
        naxui_image_t image;
        expect_int("acquire ready", naxui_image_acquire(path_a, &image), 1);
        expect_int("acquire ready width", image.width, 2);
        expect_int("acquire ready height", image.height, 2);
        expect_int("acquire ready ownership", image.owned, 0);
        naxui_image_release(&image);
    }
    expect_int("ready drained", naxui_image_poll(&event), 0);

    // Replacing the source file must reject the cached pixels and the stale
    // READY/queued identity; the next acquire decodes the new contents.
    if (!write_fixture(kPng3x2, path_a)) {
        fprintf(stderr, "FAIL replacement fixture write\n");
        g_failures += 1;
    } else {
        naxui_image_t image;
        expect_int("replace acquire loading",
                   naxui_image_acquire(path_a, &image), 0);
        wait_idle();
        expect_int("replace acquire new",
                   naxui_image_acquire(path_a, &image), 1);
        expect_int("replace acquire width", image.width, 3);
        expect_int("replace acquire height", image.height, 2);
        naxui_image_release(&image);
    }
    if (!write_fixture(kPng2x2, path_a)) {
        fprintf(stderr, "FAIL replacement restore\n");
        g_failures += 1;
    }
    naxui_image_cache_clear();

    // acquire() is the render-thread path: the first call requests work and
    // reports loading, then a later call consumes the decoded pixels and a
    // cache hit is usable without another decode.
    {
        naxui_image_t image;
        expect_int("acquire loading", naxui_image_acquire(path_b, &image), 0);
        wait_idle();
        expect_int("acquire after load", naxui_image_acquire(path_b, &image), 1);
        expect_int("acquire after load width", image.width, 3);
        expect_int("acquire after load height", image.height, 2);
        expect_int("acquire after load ownership", image.owned, 0);
        naxui_image_release(&image);

        expect_int("acquire cache hit", naxui_image_acquire(path_b, &image), 1);
        expect_int("acquire cache hit width", image.width, 3);
        expect_int("acquire cache hit height", image.height, 2);
        expect_int("acquire cache hit ownership", image.owned, 0);
        naxui_image_release(&image);
    }
    expect_int("acquire invalid path", naxui_image_acquire("", NULL), -1);
    expect_int("acquire missing output", naxui_image_acquire(path_a, NULL), -1);

    // A single worker makes the second request deterministic while the large
    // fixture occupies the first slot: cancel the queued request and verify
    // that poll still carries its id and path immediately.
    {
        uint64_t queued_id = 0;
        naxui_image_async_set_limits(2);
        id = naxui_image_prefetch(path_large, 1);
        expect_int("running prefetch id", id != 0, 1);
        queued_id = naxui_image_prefetch(path_b, 1);
        expect_int("queued prefetch id", queued_id != 0, 1);
        expect_int("queued prefetch differs from running",
                   queued_id != id, 1);
        {
            int observed = 0;
            for (int i = 0; i < 5000; ++i) {
                naxui_image_async_stats(&stats);
                if (stats.in_flight == 1 && stats.queued == 1) {
                    observed = 1;
                    break;
                }
                sleep_ms(1);
            }
            expect_int("running plus queued observed", observed, 1);
        }
        naxui_image_async_stats(&stats);
        expect_int("bounded max jobs", stats.max_jobs, 2);
        duplicate = naxui_image_prefetch(path_retry, 1);
        expect_u64("bounded third request", duplicate, 0);
        naxui_image_async_stats(&stats);
        expect_int("bounded rejected", stats.rejected >= 1, 1);
        expect_int("cancel queued", naxui_image_async_cancel(queued_id), 1);
        expect_int("poll cancelled queued", naxui_image_poll(&event), 1);
        expect_u64("cancelled queued id", event.request_id, queued_id);
        expect_int("cancelled queued status", event.status,
                   NAXUI_IMAGE_EVENT_CANCELLED);
        expect_int("cancelled queued path",
                   strcmp(event.path, path_b) == 0, 1);
        naxui_image_async_cancel(id);
    }
    wait_idle();
    naxui_image_async_set_limits(16);
    naxui_image_async_clear();

    // Cancelling a QUEUED request before poll must not resurrect its id:
    // a new prefetch for the same path gets a fresh request.
    id = naxui_image_prefetch(path_b, 1);
    expect_int("queued-before-poll prefetch id", id != 0, 1);
    expect_int("cancel queued before poll", naxui_image_async_cancel(id), 1);
    duplicate = naxui_image_prefetch(path_b, 1);
    expect_int("fresh id after queued cancel", duplicate != 0, 1);
    expect_int("fresh id differs after queued cancel", duplicate != id, 1);
    naxui_image_async_clear();
    drain_events();
    wait_idle();

    // Cancel a READY request before the render thread acquires it.
    id = naxui_image_prefetch(path_b, 1);
    wait_idle();
    expect_int("poll ready before cancel", naxui_image_poll(&event), 1);
    expect_int("ready before cancel status", event.status,
               NAXUI_IMAGE_EVENT_READY);
    expect_int("cancel ready", naxui_image_async_cancel(id), 1);
    expect_int("poll cancelled ready", naxui_image_poll(&event), 1);
    expect_u64("cancelled ready id", event.request_id, id);
    expect_int("cancelled ready status", event.status,
               NAXUI_IMAGE_EVENT_CANCELLED);
    expect_int("cancelled ready path", strcmp(event.path, path_b) == 0, 1);

    // Same rule for a READY event that has not been polled yet.
    id = naxui_image_prefetch(path_b, 1);
    wait_idle();
    expect_int("ready-before-poll prefetch id", id != 0, 1);
    expect_int("cancel ready before poll", naxui_image_async_cancel(id), 1);
    duplicate = naxui_image_prefetch(path_b, 1);
    expect_int("fresh id after ready cancel", duplicate != 0, 1);
    expect_int("fresh id differs after ready cancel", duplicate != id, 1);
    naxui_image_async_clear();
    drain_events();
    wait_idle();

    // Cancel RUNNING: the large fixture keeps the worker busy long enough to
    // observe in_flight deterministically under ASan.
    id = naxui_image_prefetch(path_large, 1);
    expect_int("running prefetch id", id != 0, 1);
    {
        int saw_running = 0;
        unsigned long cancelled_before;
        for (int i = 0; i < 5000; ++i) {
            naxui_image_async_stats(&stats);
            if (stats.in_flight > 0) {
                saw_running = 1;
                break;
            }
            if (stats.ready > 0 || stats.failed > 0) break;
            {
                struct timespec pause = {0, 1000000L};
                nanosleep(&pause, NULL);
            }
        }
        expect_int("running observed", saw_running, 1);
        naxui_image_async_stats(&stats);
        cancelled_before = stats.cancelled;
        expect_int("cancel running", naxui_image_async_cancel(id), 1);
        naxui_image_async_stats(&stats);
        expect_int("running cancel counted once", stats.cancelled,
                   (int) cancelled_before + 1);
        expect_int("repeated running cancel", naxui_image_async_cancel(id), 0);
        naxui_image_async_stats(&stats);
        expect_int("repeated running cancel counted once", stats.cancelled,
                   (int) cancelled_before + 1);
        duplicate = naxui_image_prefetch(path_large, 1);
        expect_int("fresh id after running cancel", duplicate != 0, 1);
        expect_int("fresh id differs after running cancel", duplicate != id, 1);
    }
    wait_idle();
    expect_int("poll cancelled running", naxui_image_poll(&event), 1);
    expect_u64("cancelled running id", event.request_id, id);
    expect_int("cancelled running status", event.status,
               NAXUI_IMAGE_EVENT_CANCELLED);
    expect_int("cancelled running path", strcmp(event.path, path_large) == 0, 1);
    naxui_image_async_clear();
    drain_events();
    wait_idle();

    // Invalid input and failed decode must not poison the queue.
    expect_u64("invalid empty path", naxui_image_prefetch("", 1), 0);
    expect_u64("invalid null path", naxui_image_prefetch(NULL, 1), 0);
    id = naxui_image_prefetch(path_bad, 1);
    expect_int("bad prefetch id", id != 0, 1);
    wait_idle();
    expect_int("poll failed", naxui_image_poll(&event), 1);
    expect_u64("failed id", event.request_id, id);
    expect_int("failed status", event.status, NAXUI_IMAGE_EVENT_FAILED);
    expect_int("failed path", strcmp(event.path, path_bad) == 0, 1);
    {
        naxui_image_t image;
        expect_int("failed acquire", naxui_image_acquire(path_bad, &image), -1);
    }

    // A transiently missing asset must not latch FAILED forever. The default
    // acquire/prefetch path re-queues failures after a bounded backoff; an
    // exhausted budget still has the explicit retry escape hatch.
    naxui_image_async_clear();
    drain_events();
    wait_idle();
    naxui_image_async_set_retry_policy(1, 50);
    id = naxui_image_prefetch(path_retry, 1);
    expect_int("retry missing prefetch id", id != 0, 1);
    wait_idle();
    expect_int("retry missing poll", naxui_image_poll(&event), 1);
    expect_u64("retry missing failed id", event.request_id, id);
    expect_int("retry missing failed status", event.status,
               NAXUI_IMAGE_EVENT_FAILED);
    if (!write_fixture(kPng2x2, path_retry)) {
        fprintf(stderr, "FAIL retry fixture write\n");
        g_failures += 1;
    } else {
        int recovered = 0;
        for (int i = 0; i < 5000; ++i) {
            naxui_image_t image;
            int status = naxui_image_acquire(path_retry, &image);
            if (status == 1) {
                expect_int("retry recovered width", image.width, 2);
                naxui_image_release(&image);
                recovered = 1;
                break;
            }
            if (status == 0) {
                wait_idle();
                status = naxui_image_acquire(path_retry, &image);
                if (status == 1) {
                    expect_int("retry recovered width after wait",
                               image.width, 2);
                    naxui_image_release(&image);
                    recovered = 1;
                    break;
                }
            }
            sleep_ms(1);
        }
        expect_int("failed asset recovered through acquire", recovered, 1);
    }
    naxui_image_cache_clear();
    naxui_image_async_clear();
    drain_events();
    wait_idle();

    naxui_image_async_set_retry_policy(1, 0);
    id = naxui_image_prefetch(path_bad, 1);
    expect_int("bounded retry initial id", id != 0, 1);
    wait_idle();
    expect_int("bounded retry first poll", naxui_image_poll(&event), 1);
    expect_int("bounded retry first status", event.status,
               NAXUI_IMAGE_EVENT_FAILED);
    duplicate = naxui_image_prefetch(path_bad, 1);
    expect_u64("automatic retry reuses request", duplicate, id);
    wait_idle();
    expect_int("bounded retry second poll", naxui_image_poll(&event), 1);
    expect_int("bounded retry second status", event.status,
               NAXUI_IMAGE_EVENT_FAILED);
    expect_u64("retry budget exhausted", naxui_image_prefetch(path_bad, 1), 0);
    id = naxui_image_async_retry(path_bad, 1);
    expect_int("explicit retry after exhaustion", id != 0, 1);
    wait_idle();
    expect_int("explicit retry poll", naxui_image_poll(&event), 1);
    expect_u64("explicit retry id", event.request_id, id);
    expect_int("explicit retry status", event.status,
               NAXUI_IMAGE_EVENT_FAILED);
    naxui_image_async_clear();
    drain_events();
    wait_idle();
    naxui_image_async_set_retry_policy(3, 250);

    // A completed request must not occupy the bounded request table forever.
    // Reclaim the oldest completed slot when a new path needs space.
    naxui_image_async_set_limits(2);
    id = naxui_image_prefetch(path_a, 1);
    expect_int("saturation first prefetch", id != 0, 1);
    duplicate = naxui_image_prefetch(path_b, 1);
    expect_int("saturation second prefetch", duplicate != 0, 1);
    wait_idle();
    naxui_image_async_stats(&stats);
    expect_int("saturation two ready", stats.ready, 2);
    drain_events();
    id = naxui_image_prefetch(path_large, 1);
    expect_int("saturation reclaims completed slot", id != 0, 1);
    naxui_image_async_cancel(id);
    naxui_image_async_set_limits(16);
    naxui_image_async_clear();
    drain_events();
    wait_idle();

    // Clear drops queued/ready bookkeeping and leaves the queue reusable.
    id = naxui_image_prefetch(path_a, 1);
    expect_int("clear prefetch id", id != 0, 1);
    naxui_image_async_clear();
    drain_events();
    wait_idle();
    naxui_image_async_stats(&stats);
    expect_int("clear queued", stats.queued, 0);
    id = naxui_image_prefetch(path_b, 1);
    expect_int("prefetch after clear", id != 0, 1);
    wait_idle();
    drain_events();

    // Completion wakeups: one callback per pollable request, delivered on the
    // worker thread with the registered user pointer. NULL unregisters it.
    {
        void *sentinel = (void *) (uintptr_t) 0x5a11c0deU;
        atomic_store_explicit(&g_wakeups, 0, memory_order_relaxed);
        atomic_store_explicit(&g_wakeup_user, 0, memory_order_relaxed);
        naxui_image_async_set_wakeup(test_wakeup, sentinel);

        id = naxui_image_prefetch(path_a, 1);
        expect_int("callback ready id", id != 0, 1);
        duplicate = naxui_image_prefetch(path_a, 1);
        expect_u64("callback ready duplicate", duplicate, id);
        wait_idle();
        wait_wakeups(1);
        sleep_ms(50);
        expect_wakeups("callback ready exactly once", 1);
        expect_wakeup_user("callback ready user", sentinel);
        naxui_image_async_clear();
        wait_idle();
        drain_events();

        id = naxui_image_prefetch(path_bad, 1);
        expect_int("callback failed id", id != 0, 1);
        wait_idle();
        wait_wakeups(2);
        sleep_ms(50);
        expect_wakeups("callback failed exactly once", 2);
        expect_wakeup_user("callback failed user", sentinel);
        naxui_image_async_clear();
        wait_idle();
        drain_events();

        id = naxui_image_prefetch(path_b, 1);
        expect_int("callback cancelled id", id != 0, 1);
        wait_idle();
        wait_wakeups(3);
        expect_int("callback ready event before cancel",
                   naxui_image_poll(&event), 1);
        expect_u64("callback ready event id before cancel",
                   event.request_id, id);
        expect_int("callback ready event status before cancel",
                   event.status, NAXUI_IMAGE_EVENT_READY);
        expect_int("callback cancel request",
                   naxui_image_async_cancel(id), 1);
        wait_wakeups(4);
        sleep_ms(50);
        expect_wakeups("callback cancelled exactly once", 4);
        expect_wakeup_user("callback cancelled user", sentinel);

        expect_int("unregister callback",
                   naxui_image_async_set_wakeup(NULL, NULL), 1);
        id = naxui_image_prefetch(path_b, 1);
        expect_int("callback NULL prefetch id", id != 0, 1);
        wait_idle();
        sleep_ms(100);
        expect_wakeups("callback NULL removes", 4);
    }

    // Unregister must wait for an in-flight callback before the caller frees
    // its user pointer. The callback intentionally dereferences user after a
    // delay so ASan catches the old use-after-free race.
    {
        int *slow_user = (int *) calloc(1, sizeof(*slow_user));
        uint64_t slow_id;
        expect_int("slow callback user allocated", slow_user != NULL, 1);
        atomic_store_explicit(&g_slow_entered, 0, memory_order_relaxed);
        atomic_store_explicit(&g_slow_exited, 0, memory_order_relaxed);
        expect_int("register slow callback",
                   naxui_image_async_set_wakeup(test_slow_wakeup,
                                                slow_user), 1);
        naxui_image_async_clear();
        drain_events();
        wait_idle();
        slow_id = naxui_image_prefetch(path_a, 1);
        expect_int("slow callback prefetch", slow_id != 0, 1);
        expect_int("slow callback entered", wait_slow_entered(), 1);
        expect_int("unregister waits for callback",
                   naxui_image_async_set_wakeup(NULL, NULL), 1);
        expect_int("slow callback exited before unregister returned",
                   atomic_load_explicit(&g_slow_exited,
                                        memory_order_acquire), 1);
        expect_int("slow callback used user once", *slow_user, 1);
        free(slow_user);
        wait_idle();
        drain_events();
    }

    // Unregistering from the callback thread must not wait on itself.
    {
        atomic_store_explicit(&g_self_unregister_done, 0, memory_order_relaxed);
        atomic_store_explicit(&g_self_unregister_rc, -1, memory_order_relaxed);
        atomic_store_explicit(&g_self_wakeups, 0, memory_order_relaxed);
        naxui_image_async_clear();
        drain_events();
        wait_idle();
        expect_int("register self-unregister callback",
                   naxui_image_async_set_wakeup(
                       test_self_unregister_wakeup, NULL), 1);
        id = naxui_image_prefetch(path_a, 1);
        expect_int("self-unregister prefetch", id != 0, 1);
        if (!wait_flag(&g_self_unregister_done, 5000)) {
            fprintf(stderr,
                    "FAIL callback-thread unregister deadlocked\n");
            _Exit(1);
        }
        expect_int("callback-thread unregister result",
                   atomic_load_explicit(&g_self_unregister_rc,
                                        memory_order_acquire), 1);
        expect_int("callback-thread wakeup count",
                   atomic_load_explicit(&g_self_wakeups,
                                        memory_order_acquire), 1);
        id = naxui_image_prefetch(path_b, 1);
        expect_int("prefetch after callback-thread unregister", id != 0, 1);
        wait_idle();
        sleep_ms(100);
        expect_int("callback-thread unregister removes hook",
                   atomic_load_explicit(&g_self_wakeups,
                                        memory_order_acquire), 1);
        naxui_image_async_clear();
        drain_events();
        wait_idle();
    }

    // Cancellation callbacks run on the cancelling thread. A concurrent
    // unregister must still wait before the user pointer is freed.
    {
        int *slow_user = (int *) calloc(1, sizeof(*slow_user));
        pthread_t cancel_thread;
        uint64_t ready_id;
        int cancel_started;
        expect_int("cancel callback user allocated", slow_user != NULL, 1);
        naxui_image_async_clear();
        drain_events();
        wait_idle();
        ready_id = naxui_image_prefetch(path_a, 1);
        expect_int("cancel callback ready prefetch", ready_id != 0, 1);
        wait_idle();
        atomic_store_explicit(&g_slow_entered, 0, memory_order_relaxed);
        atomic_store_explicit(&g_slow_exited, 0, memory_order_relaxed);
        expect_int("register cancel callback",
                   naxui_image_async_set_wakeup(test_slow_wakeup,
                                                slow_user), 1);
        atomic_store_explicit(&g_cancel_id, ready_id, memory_order_release);
        atomic_store_explicit(&g_cancel_rc, -1, memory_order_release);
        cancel_started =
            pthread_create(&cancel_thread, NULL, test_cancel_thread, NULL) == 0;
        expect_int("start cancel thread", cancel_started, 1);
        if (!cancel_started) {
            (void) naxui_image_async_set_wakeup(NULL, NULL);
            free(slow_user);
            naxui_image_async_clear();
            drain_events();
            wait_idle();
            goto cancel_callback_done;
        }
        expect_int("cancel callback entered", wait_slow_entered(), 1);
        expect_int("unregister waits for cancel callback",
                   naxui_image_async_set_wakeup(NULL, NULL), 1);
        expect_int("cancel callback exited before unregister returned",
                   atomic_load_explicit(&g_slow_exited,
                                        memory_order_acquire), 1);
        expect_int("cancel callback used user once", *slow_user, 1);
        expect_int("cancel thread result",
                   atomic_load_explicit(&g_cancel_rc,
                                        memory_order_acquire), 1);
        pthread_join(cancel_thread, NULL);
        free(slow_user);
        naxui_image_async_clear();
        drain_events();
        wait_idle();
    cancel_callback_done:;
    }

    naxui_image_async_clear();
    naxui_image_cache_clear();
    wait_idle();
    cleanup_fixtures();
    if (g_failures != 0) {
        fprintf(stderr, "%d image async check(s) failed\n", g_failures);
        return 1;
    }
    printf("image-async-smoke: all checks passed\n");
    return 0;
}
