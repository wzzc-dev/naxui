#ifndef NAXUI_IMAGE_H
#define NAXUI_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#define NAXUI_IMAGE_PATH_MAX 512

typedef struct {
    int width;
    int height;
    const unsigned char *rgba;
    /* Non-zero when rgba is caller-owned transient pixels. Cached path
     * decodes set this to zero; naxui_image_release() is safe on both. */
    int owned;
    /* Internal bookkeeping for naxui_image_retain()/release(). Do not copy
     * or inspect these fields; use the API instead. */
    int retained;
    void *cache_entry;
} naxui_image_t;

typedef struct {
    unsigned long hits;
    unsigned long misses;
    unsigned long evictions;
    unsigned long failures;
    unsigned long transient_decodes;
    int entries;
    size_t bytes;
    int max_entries;
    size_t max_bytes;
    int pinned_entries;
    int retired_entries;
    size_t retired_bytes;
} naxui_image_cache_stats_t;

typedef struct {
    uint64_t request_id;
    char path[NAXUI_IMAGE_PATH_MAX];
    /* NAXUI_IMAGE_EVENT_READY / FAILED / CANCELLED. */
    int status;
} naxui_image_event_t;

enum {
    NAXUI_IMAGE_EVENT_READY = 1,
    NAXUI_IMAGE_EVENT_FAILED = 2,
    NAXUI_IMAGE_EVENT_CANCELLED = 3,
};

typedef struct {
    unsigned long queued;
    unsigned long in_flight;
    unsigned long ready;
    unsigned long completed;
    unsigned long failed;
    unsigned long cancelled;
    unsigned long coalesced;
    unsigned long rejected;
    int max_jobs;
} naxui_image_async_stats_t;

// Optional completion notification, called once after a request becomes
// pollable (READY, FAILED, or CANCELLED). Running decodes notify on the worker
// thread; cancelling a queued or ready request notifies on the cancelling
// thread. The callback must only signal the UI thread or post a wake event,
// never touch images or the cache. Passing NULL removes a previous callback
// and waits for any in-flight callback to return, so user can be freed after
// this function returns. Do not call this function from a callback. Returns 1
// when the hook was installed or removed, or 0 when worker startup fails.
// user is not owned.
typedef void (*naxui_image_async_wakeup_fn)(void *user);
int naxui_image_async_set_wakeup(naxui_image_async_wakeup_fn fn, void *user);

// Decodes a PNG/JPEG into tightly packed RGBA. The buffer normally belongs to
// a bounded process-wide LRU cache; consume it before any further path decode,
// because a miss may evict and free the least-recently-used entry. Images that
// exceed the configured byte budget are returned as caller-owned transient
// pixels instead of being inserted into the cache.
//
// Always call naxui_image_release() when done. It frees transient pixels and
// releases any retain() on cache-owned pixels. Plain cache-owned images are
// borrowed and must be consumed before the next path decode or clear.
int naxui_image_decode(const char *path, naxui_image_t *out);

// Requests a bounded background decode. Returns a non-zero request id, or 0
// when the path is invalid, the queue is full, the path already failed, or the
// worker could not start. Duplicate queued/running/ready paths reuse the
// existing request id and increment the coalesced counter instead of decoding
// twice. priority is a small integer; lower values are serviced first (FIFO
// within the same priority). When every slot is occupied, the oldest
// completed request (ready, failed or cancelled) is reclaimed for the new
// request; later acquisition of a reclaimed path starts a fresh decode.
// Request/poll/cancel/clear are safe to call from the owner/UI thread; the
// decode itself runs off-thread.
uint64_t naxui_image_prefetch(const char *path, int priority);

// Removes one completion event without blocking. Ready events keep their
// pixels pinned until naxui_image_acquire() consumes them. Returns 1 when an
// event was written, otherwise 0.
int naxui_image_poll(naxui_image_event_t *out);

// Render-thread acquisition for an asynchronously requested path. Returns 1
// with a valid image, 0 while loading (the request is coalesced or newly
// queued), or -1 when the background decode failed. The returned image must
// be released with naxui_image_release(), exactly like naxui_image_decode().
int naxui_image_acquire(const char *path, naxui_image_t *out);

// Cancels a queued or completed request. A running decode cannot be
// interrupted, but its result is discarded and reported as cancelled.
// Returns 1 when a live request was cancelled, otherwise 0.
int naxui_image_async_cancel(uint64_t request_id);

// Drops all queued, ready, failed and cancelled bookkeeping. Running decodes
// are asked to discard their result; this function does not block.
void naxui_image_async_clear(void);

// Waits until there is no queued/in-flight work or timeout_ms elapses.
// Returns 1 for idle, 0 for timeout. Intended for diagnostics and tests.
int naxui_image_async_wait_idle(int timeout_ms);

// Clamps the number of live request slots. The hard cap is 16; zero disables
// new prefetch requests while still allowing already-finished work to drain.
void naxui_image_async_set_limits(int max_jobs);
void naxui_image_async_stats(naxui_image_async_stats_t *out);

// Pins a cache-owned image so later decodes, evictions and cache clears
// cannot free its pixels. Returns 1 and increments the entry's reference
// count, or 0 for transient/memory images (already caller-owned) and invalid
// handles. Every successful retain must be balanced by naxui_image_release().
int naxui_image_retain(naxui_image_t *image);

// Decodes an in-memory PNG/JPEG through the same STB configuration as
// naxui_image_decode(). These pixels are always caller-owned; release them
// with naxui_image_release() or naxui_image_decode_memory_free(). Fuzz
// harnesses use this entry point so malformed bytes exercise the production
// decoder without touching the path cache.
int naxui_image_decode_memory(const unsigned char *data, size_t length,
                              naxui_image_t *out);
void naxui_image_release(naxui_image_t *image);
void naxui_image_decode_memory_free(naxui_image_t *image);

// Path-cache diagnostics/configuration. All functions are process-wide and
// must be called from the render/owner thread. Async decode workers never
// mutate this cache; completed pixels enter it only when the render thread
// calls naxui_image_acquire(). Setting either limit
// to zero disables path caching; max_entries is clamped to the compile-time
// hard cap (8). Limits are preserved by naxui_image_cache_clear(), which
// detaches pinned entries as retired so retained pixels stay valid until
// their final release.
void naxui_image_cache_set_limits(int max_entries, size_t max_bytes);
void naxui_image_cache_clear(void);
void naxui_image_cache_stats(naxui_image_cache_stats_t *out);

#endif
