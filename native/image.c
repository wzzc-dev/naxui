#include "image.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_GIF
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_THREAD_LOCALS
#include "../third_party/stb_image.h"

#define NAXUI_IMAGE_CACHE_ENTRIES 8
#define NAXUI_IMAGE_CACHE_BYTES ((size_t) 64U * 1024U * 1024U)
#define NAXUI_IMAGE_PATH 512

typedef struct {
    char path[NAXUI_IMAGE_PATH];
    unsigned char *rgba;
    int width;
    int height;
    size_t bytes;
    unsigned long last_used;
} naxui_image_cache_t;

static naxui_image_cache_t g_cache[NAXUI_IMAGE_CACHE_ENTRIES];
static int g_cache_count;
static size_t g_cache_bytes;
static unsigned long g_cache_tick;
static int g_cache_limit_entries = NAXUI_IMAGE_CACHE_ENTRIES;
static size_t g_cache_limit_bytes = NAXUI_IMAGE_CACHE_BYTES;

static unsigned long g_cache_hits;
static unsigned long g_cache_misses;
static unsigned long g_cache_evictions;
static unsigned long g_cache_failures;
static unsigned long g_cache_transient;

static int image_byte_size(int width, int height, size_t *out) {
    size_t row;
    if (!out || width < 1 || height < 1) return 0;
    row = (size_t) width * 4U;
    if (row == 0 || (size_t) height > SIZE_MAX / row) return 0;
    *out = row * (size_t) height;
    return 1;
}

static int image_cache_find(const char *path) {
    for (int i = 0; i < g_cache_count; ++i) {
        if (strcmp(g_cache[i].path, path) == 0) return i;
    }
    return -1;
}

static int image_cache_lru(void) {
    int oldest = 0;
    for (int i = 1; i < g_cache_count; ++i) {
        if (g_cache[i].last_used < g_cache[oldest].last_used) oldest = i;
    }
    return oldest;
}

static void image_cache_evict_at(int index) {
    if (index < 0 || index >= g_cache_count) return;
    stbi_image_free(g_cache[index].rgba);
    g_cache_bytes -= g_cache[index].bytes;
    for (int i = index; i + 1 < g_cache_count; ++i) {
        g_cache[i] = g_cache[i + 1];
    }
    g_cache_count -= 1;
    memset(&g_cache[g_cache_count], 0, sizeof(g_cache[g_cache_count]));
    g_cache_evictions += 1;
}

static void image_cache_trim(size_t incoming_bytes) {
    while (g_cache_count > 0 &&
           (g_cache_count >= g_cache_limit_entries ||
            incoming_bytes > g_cache_limit_bytes - g_cache_bytes)) {
        image_cache_evict_at(image_cache_lru());
    }
}

static int image_cache_store(const char *path, unsigned char *pixels,
                             int width, int height, size_t bytes) {
    naxui_image_cache_t *entry;
    if (g_cache_limit_entries <= 0 || bytes > g_cache_limit_bytes) return 0;
    image_cache_trim(bytes);
    entry = &g_cache[g_cache_count++];
    snprintf(entry->path, sizeof(entry->path), "%s", path);
    entry->rgba = pixels;
    entry->width = width;
    entry->height = height;
    entry->bytes = bytes;
    entry->last_used = ++g_cache_tick;
    g_cache_bytes += bytes;
    return 1;
}

int naxui_image_decode(const char *path, naxui_image_t *out) {
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char *pixels;

    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return 0;

    int cached = image_cache_find(path);
    if (cached >= 0) {
        naxui_image_cache_t *entry = &g_cache[cached];
        entry->last_used = ++g_cache_tick;
        out->width = entry->width;
        out->height = entry->height;
        out->rgba = entry->rgba;
        out->owned = 0;
        g_cache_hits += 1;
        return 1;
    }
    g_cache_misses += 1;

    pixels = stbi_load(path, &width, &height, &channels, 4);
    if (!pixels || width < 1 || height < 1) {
        stbi_image_free(pixels);
        g_cache_failures += 1;
        return 0;
    }

    size_t bytes = 0;
    if (!image_byte_size(width, height, &bytes)) {
        stbi_image_free(pixels);
        g_cache_failures += 1;
        return 0;
    }

    if (!image_cache_store(path, pixels, width, height, bytes)) {
        g_cache_transient += 1;
        out->owned = 1;
    } else {
        out->owned = 0;
    }
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    return 1;
}

int naxui_image_decode_memory(const unsigned char *data, size_t length,
                              naxui_image_t *out) {
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char *pixels;

    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!data || length == 0 || length > (size_t) INT_MAX) return 0;

    pixels = stbi_load_from_memory(data, (int) length, &width, &height,
                                   &channels, 4);
    if (!pixels || width < 1 || height < 1) {
        stbi_image_free(pixels);
        return 0;
    }
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    out->owned = 1;
    return 1;
}

void naxui_image_release(naxui_image_t *image) {
    if (!image) return;
    if (image->owned && image->rgba) stbi_image_free((void *) image->rgba);
    memset(image, 0, sizeof(*image));
}

void naxui_image_decode_memory_free(naxui_image_t *image) {
    naxui_image_release(image);
}

void naxui_image_cache_set_limits(int max_entries, size_t max_bytes) {
    if (max_entries < 0) max_entries = 0;
    if (max_entries > NAXUI_IMAGE_CACHE_ENTRIES)
        max_entries = NAXUI_IMAGE_CACHE_ENTRIES;
    g_cache_limit_entries = max_entries;
    g_cache_limit_bytes = max_bytes;
    while (g_cache_count > 0 &&
           (g_cache_count > g_cache_limit_entries ||
            g_cache_bytes > g_cache_limit_bytes)) {
        image_cache_evict_at(image_cache_lru());
    }
}

void naxui_image_cache_clear(void) {
    for (int i = 0; i < g_cache_count; ++i) {
        stbi_image_free(g_cache[i].rgba);
        memset(&g_cache[i], 0, sizeof(g_cache[i]));
    }
    g_cache_count = 0;
    g_cache_bytes = 0;
    g_cache_tick = 0;
    g_cache_hits = 0;
    g_cache_misses = 0;
    g_cache_evictions = 0;
    g_cache_failures = 0;
    g_cache_transient = 0;
}

void naxui_image_cache_stats(naxui_image_cache_stats_t *out) {
    if (!out) return;
    out->hits = g_cache_hits;
    out->misses = g_cache_misses;
    out->evictions = g_cache_evictions;
    out->failures = g_cache_failures;
    out->transient_decodes = g_cache_transient;
    out->entries = g_cache_count;
    out->bytes = g_cache_bytes;
    out->max_entries = g_cache_limit_entries;
    out->max_bytes = g_cache_limit_bytes;
}
