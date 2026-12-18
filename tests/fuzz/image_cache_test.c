// Deterministic path-image cache lifecycle test.
//
// This links native/image.c directly, like the fuzz harness, so it runs under
// ASan/UBSan without a display or the pinned Nax toolchain.

#define _POSIX_C_SOURCE 200809L

#include "image.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TEST_PATH_CAP 512
#define TEST_FILE_CAP 1024

static int g_failures;
static char g_dir[TEST_PATH_CAP] = "/tmp/naxui-image-cache-XXXXXX";
static char g_paths[4][TEST_PATH_CAP];
static int g_path_count;

static void expect_int(const char *name, int got, int want) {
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %d want %d\n", name, got, want);
        g_failures += 1;
    }
}

static void expect_size(const char *name, size_t got, size_t want) {
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %zu want %zu\n", name, got, want);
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
static const char kPng4x4[] =
    "iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAT0lEQVR42gFEALv/"
    "AAAAAP8RBQ3/Igoa/zMPJ/8AAx0H/xQiFP8lJyH/Niwu/wAGOg7/Fz8b/yhEKP85"
    "STX/AAlXFf8aXCL/K2Ev/zxmPP+29hbhu9V+rQAAAABJRU5ErkJggg==";

static int write_fixture(const char *base64, const char *path) {
    unsigned char data[TEST_FILE_CAP];
    size_t length = b64_decode(base64, data, sizeof(data));
    FILE *file;
    if (length == 0) return 0;
    file = fopen(path, "wb");
    if (!file) return 0;
    if (fwrite(data, 1, length, file) != length) {
        fclose(file);
        return 0;
    }
    if (fclose(file) != 0) return 0;
    return 1;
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

static void check_stats(const char *label, unsigned long hits,
                        unsigned long misses, unsigned long evictions,
                        unsigned long failures, unsigned long transient,
                        int entries, size_t bytes) {
    naxui_image_cache_stats_t stats;
    char name[128];
    naxui_image_cache_stats(&stats);
    snprintf(name, sizeof(name), "%s hits", label);
    expect_size(name, (size_t) stats.hits, (size_t) hits);
    snprintf(name, sizeof(name), "%s misses", label);
    expect_size(name, (size_t) stats.misses, (size_t) misses);
    snprintf(name, sizeof(name), "%s evictions", label);
    expect_size(name, (size_t) stats.evictions, (size_t) evictions);
    snprintf(name, sizeof(name), "%s failures", label);
    expect_size(name, (size_t) stats.failures, (size_t) failures);
    snprintf(name, sizeof(name), "%s transient", label);
    expect_size(name, (size_t) stats.transient_decodes, (size_t) transient);
    snprintf(name, sizeof(name), "%s entries", label);
    expect_int(name, stats.entries, entries);
    snprintf(name, sizeof(name), "%s bytes", label);
    expect_size(name, stats.bytes, bytes);
}

static void decode_expect(const char *label, const char *path, int width,
                          int height, int owned) {
    naxui_image_t image;
    char name[128];
    snprintf(name, sizeof(name), "%s decode", label);
    expect_int(name, naxui_image_decode(path, &image), 1);
    snprintf(name, sizeof(name), "%s width", label);
    expect_int(name, image.width, width);
    snprintf(name, sizeof(name), "%s height", label);
    expect_int(name, image.height, height);
    snprintf(name, sizeof(name), "%s ownership", label);
    expect_int(name, image.owned, owned);
    naxui_image_release(&image);
}

int main(void) {
    char path_a[TEST_PATH_CAP];
    char path_b[TEST_PATH_CAP];
    char path_c[TEST_PATH_CAP];
    char path_bad[TEST_PATH_CAP];
    naxui_image_cache_stats_t stats;

    if (!mkdtemp(g_dir)) {
        fprintf(stderr, "image-cache-test: mkdtemp failed\n");
        return 2;
    }
    if (!make_path("a", path_a) || !make_path("b", path_b) ||
        !make_path("c", path_c) || !make_path("bad", path_bad)) {
        fprintf(stderr, "image-cache-test: fixture path creation failed\n");
        cleanup_fixtures();
        return 2;
    }
    if (!write_fixture(kPng2x2, path_a) ||
        !write_fixture(kPng3x2, path_b) ||
        !write_fixture(kPng4x4, path_c)) {
        fprintf(stderr, "image-cache-test: fixture write failed\n");
        cleanup_fixtures();
        return 2;
    }
    {
        FILE *bad = fopen(path_bad, "wb");
        int wrote = 0;
        if (bad) {
            wrote = fwrite("not a png", 1, 9, bad) == 9;
            if (fclose(bad) != 0) wrote = 0;
        }
        if (!wrote) {
            fprintf(stderr, "image-cache-test: invalid fixture write failed\n");
            cleanup_fixtures();
            return 2;
        }
    }

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(2, 1024);
    decode_expect("A", path_a, 2, 2, 0);
    check_stats("A first", 0, 1, 0, 0, 0, 1, 16);
    decode_expect("A hit", path_a, 2, 2, 0);
    check_stats("A hit", 1, 1, 0, 0, 0, 1, 16);
    decode_expect("B", path_b, 3, 2, 0);
    check_stats("B", 1, 2, 0, 0, 0, 2, 40);
    decode_expect("A recent", path_a, 2, 2, 0);
    check_stats("A recent", 2, 2, 0, 0, 0, 2, 40);
    decode_expect("C evicts B", path_c, 4, 4, 0);
    check_stats("C evicts B", 2, 3, 1, 0, 0, 2, 80);
    decode_expect("B was evicted", path_b, 3, 2, 0);
    check_stats("B was evicted", 2, 4, 2, 0, 0, 2, 88);

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(8, 96);
    decode_expect("budget A", path_a, 2, 2, 0);
    decode_expect("budget B", path_b, 3, 2, 0);
    decode_expect("budget C", path_c, 4, 4, 0);
    check_stats("budget C", 0, 3, 1, 0, 0, 2, 88);
    decode_expect("budget A second", path_a, 2, 2, 0);
    check_stats("budget A second", 0, 4, 2, 0, 0, 2, 80);
    decode_expect("budget B was evicted", path_b, 3, 2, 0);
    check_stats("budget B was evicted", 0, 5, 3, 0, 0, 2, 40);

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(8, 32);
    decode_expect("oversize", path_c, 4, 4, 1);
    check_stats("oversize", 0, 1, 0, 0, 1, 0, 0);
    decode_expect("small after oversize", path_a, 2, 2, 0);
    check_stats("small after oversize", 0, 2, 0, 0, 1, 1, 16);
    decode_expect("oversize again", path_c, 4, 4, 1);
    check_stats("oversize again", 0, 3, 0, 0, 2, 1, 16);

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(0, 1024);
    decode_expect("disabled cache", path_a, 2, 2, 1);
    check_stats("disabled cache", 0, 1, 0, 0, 1, 0, 0);
    naxui_image_cache_stats(&stats);
    expect_int("disabled max entries", stats.max_entries, 0);

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(2, 1024);
    decode_expect("failure baseline", path_a, 2, 2, 0);
    {
        naxui_image_t bad;
        expect_int("bad decode", naxui_image_decode(path_bad, &bad), 0);
        expect_int("bad decode width", bad.width, 0);
        expect_int("bad decode height", bad.height, 0);
        expect_int("bad decode rgba", bad.rgba == NULL, 1);
        expect_int("bad decode ownership", bad.owned, 0);
        naxui_image_release(&bad);
    }
    check_stats("failure", 0, 2, 0, 1, 0, 1, 16);
    decode_expect("failure kept A", path_a, 2, 2, 0);
    check_stats("failure kept A", 1, 2, 0, 1, 0, 1, 16);

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(2, 1024);
    {
        naxui_image_t pinned;
        naxui_image_t borrowed;
        const unsigned char *pinned_rgba;
        expect_int("pin A decode", naxui_image_decode(path_a, &pinned), 1);
        pinned_rgba = pinned.rgba;
        expect_int("pin A retain", naxui_image_retain(&pinned), 1);
        expect_int("pin A transient", pinned.owned, 0);
        decode_expect("pin B", path_b, 3, 2, 0);
        decode_expect("pin C avoids pinned A", path_c, 4, 4, 0);
        naxui_image_cache_stats(&stats);
        expect_int("pin entries", stats.entries, 2);
        expect_size("pin bytes", stats.bytes, 80);
        expect_int("pin pinned", stats.pinned_entries, 1);
        expect_int("pin evictions", (int) stats.evictions, 1);
        expect_int("pin A hit", naxui_image_decode(path_a, &borrowed), 1);
        expect_int("pin A hit pixels", borrowed.rgba == pinned_rgba, 1);
        naxui_image_release(&borrowed);

        naxui_image_cache_clear();
        naxui_image_cache_stats(&stats);
        expect_int("pin clear entries", stats.entries, 0);
        expect_size("pin clear bytes", stats.bytes, 0);
        expect_int("pin clear pinned", stats.pinned_entries, 0);
        expect_int("pin clear retired", stats.retired_entries, 1);
        expect_size("pin clear retired bytes", stats.retired_bytes, 16);
        {
            volatile unsigned char readable = pinned_rgba[0];
            (void) readable;
            expect_int("pin pixels readable after clear", 1, 1);
        }
        naxui_image_release(&pinned);
        naxui_image_cache_stats(&stats);
        expect_int("pin release retired", stats.retired_entries, 0);
        expect_size("pin release retired bytes", stats.retired_bytes, 0);
    }

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(1, 1024);
    {
        naxui_image_t pinned;
        naxui_image_t transient;
        expect_int("saturated A decode", naxui_image_decode(path_a, &pinned),
                   1);
        expect_int("saturated A retain", naxui_image_retain(&pinned), 1);
        expect_int("saturated B decode", naxui_image_decode(path_b,
                                                             &transient),
                   1);
        expect_int("saturated B transient", transient.owned, 1);
        naxui_image_cache_stats(&stats);
        expect_int("saturated entries", stats.entries, 1);
        expect_int("saturated pinned", stats.pinned_entries, 1);
        expect_int("saturated transient", (int) stats.transient_decodes, 1);
        naxui_image_release(&transient);
        naxui_image_release(&pinned);
    }

    naxui_image_cache_set_limits(99, 1024);
    naxui_image_cache_stats(&stats);
    expect_int("entry clamp", stats.max_entries, 8);
    naxui_image_cache_clear();
    naxui_image_cache_stats(&stats);
    expect_size("clear hits", (size_t) stats.hits, 0);
    expect_size("clear misses", (size_t) stats.misses, 0);
    expect_size("clear evictions", (size_t) stats.evictions, 0);
    expect_size("clear failures", (size_t) stats.failures, 0);
    expect_size("clear transient", (size_t) stats.transient_decodes, 0);
    expect_int("clear entries", stats.entries, 0);
    expect_size("clear bytes", stats.bytes, 0);
    expect_int("clear max entries", stats.max_entries, 8);
    expect_size("clear max bytes", stats.max_bytes, 1024);

    naxui_image_cache_clear();
    naxui_image_cache_set_limits(8, 4096);
    decode_expect("replace old A", path_a, 2, 2, 0);
    {
        uint64_t before = naxui_image_asset_version();
        if (!write_fixture(kPng3x2, path_a)) {
            fprintf(stderr, "image-cache-test: replacement write failed\n");
            cleanup_fixtures();
            return 2;
        }
        expect_int("replace asset check", naxui_image_cache_check(), 1);
        expect_int("replace asset version advanced",
                   naxui_image_asset_version() > before, 1);
    }
    decode_expect("replace new A", path_a, 3, 2, 0);

    cleanup_fixtures();
    if (g_failures != 0) {
        fprintf(stderr, "%d image cache check(s) failed\n", g_failures);
        return 1;
    }
    printf("image-cache-smoke: all checks passed\n");
    return 0;
}
