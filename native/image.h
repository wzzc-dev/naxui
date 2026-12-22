#ifndef NAXUI_IMAGE_H
#define NAXUI_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#define NAXUI_IMAGE_PATH_MAX 512

typedef struct {
    int valid;
    uint64_t dev;
    uint64_t ino;
    uint64_t size;
    uint64_t mtime_ns;
} naxui_image_identity_t;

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
    /* Source-file identity captured when the pixels were decoded. */
    naxui_image_identity_t identity;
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
// never touch images or the cache. Registering first clears the previous hook
// under the queue lock, so no new callback starts after the swap.
//
// Passing NULL from a non-callback thread waits for every in-flight callback
// to return; user may be freed after this function returns. Calling this from
// a callback thread (including set_wakeup(NULL, NULL)) unregisters immediately
// without waiting for the current callback, which avoids a self-deadlock;
// user must stay valid until that callback returns. To free a callback user,
// unregister from a non-callback thread. Installing a new hook from a
// non-callback thread also waits for callbacks from the old registration.
// Returns 1 when the hook was installed or removed, or 0 when worker startup
// fails. user is not owned.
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

// Decodes a PNG/JPEG into a caller-owned, tightly packed premultiplied ARGB
// buffer and reports its dimensions. The copy is detached from the process
// image cache before returning, so the caller may hold it indefinitely; free
// it with naxui_soft_image_free(). Returns 1 on success and 0 on failure.
// Images whose pixel count exceeds NAXUI_SOFT_IMAGE_MAX_PIXELS are rejected.
#define NAXUI_SOFT_IMAGE_MAX_PIXELS 268435456U
int naxui_soft_image_load(const char *path, unsigned int **pixels,
                          int *width, int *height);
void naxui_soft_image_free(unsigned int *pixels);

// Requests a bounded background decode. Returns a non-zero request id, or 0
// when the path is invalid, the queue is full, the worker could not start, or
// a failed path has exhausted its retry budget or is waiting for backoff.
// Duplicate queued/running/ready paths reuse the existing request id and
// increment the coalesced counter instead of decoding twice. A FAILED path
// with retry budget available is re-queued under the same request id once its
// backoff has elapsed; the default policy allows three retries after the
// initial attempt with 250 ms exponential backoff, capped at 4 s. Use
// naxui_image_async_set_retry_policy() to tune that and
// naxui_image_async_retry() to retry immediately after fixing an asset.
// priority is a small integer; lower values are serviced first (FIFO within
// the same priority). When every slot is occupied, the oldest completed
// request (ready, failed or cancelled) is reclaimed for the new request;
// later acquisition of a reclaimed path starts a fresh decode.
// Request/poll/cancel/clear are safe to call from the owner/UI thread; the
// decode itself runs off-thread.
uint64_t naxui_image_prefetch(const char *path, int priority);

// Immediately clears a FAILED/CANCELLED record for path and queues a fresh
// decode, resetting its automatic retry budget. A live queued/running/ready
// request is coalesced and returned unchanged unless it has been cancelled; a
// cancelled running decode keeps its slot until the worker returns but does
// not capture the fresh request. Returns a request id or 0 on invalid input,
// queue exhaustion, or worker-start failure. This is the escape hatch for a
// retry-exhausted path after its asset becomes readable.
uint64_t naxui_image_async_retry(const char *path, int priority);

// Removes one completion event without blocking. Ready events keep their
// pixels pinned until naxui_image_acquire() consumes them. Returns 1 when an
// event was written, otherwise 0.
int naxui_image_poll(naxui_image_event_t *out);

// Render-thread acquisition for an asynchronously requested path. Returns 1
// with a valid image, 0 while loading (the request is coalesced, newly queued,
// or a failed request was re-queued for a bounded retry), or -1 when the
// background decode failed and no retry is currently due (including after the
// retry budget is exhausted). The returned image must be released with
// naxui_image_release(), exactly like naxui_image_decode().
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
// Sets the bounded automatic retry policy used after a decode failure.
// max_retries is the number of additional attempts (default 3, clamped to
// [0, 32]); base_delay_ms is the first backoff and doubles per attempt up to
// 4 s (default 250 ms, clamped to [0, 60000]). The policy applies to failures
// observed after this call. naxui_image_async_retry() ignores backoff and
// resets the budget.
void naxui_image_async_set_retry_policy(int max_retries, int base_delay_ms);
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

// Source identity for cache validation. `naxui_image_identity_read` returns 0
// when the path cannot be stat'ed. `naxui_image_identity_same` treats two
// invalid identities as equal and an invalid/valid pair as different.
int naxui_image_identity_read(const char *path, naxui_image_identity_t *out);
int naxui_image_identity_same(const naxui_image_identity_t *a,
                              const naxui_image_identity_t *b);
uint64_t naxui_svg_asset_version(void);
void naxui_svg_asset_track(const char *path);
int naxui_svg_asset_check(void);

// Monotonic revision advanced whenever an asset can have new pixels: a
// background decode completed, or a tracked source file changed on disk.
// Hosts publish this to the paint/present layers.
uint64_t naxui_image_asset_version(void);

// Stats every tracked source path (including paths whose pixels were evicted)
// and detaches stale cache entries. Returns the number of changed paths; any
// non-zero return also advances naxui_image_asset_version().
int naxui_image_cache_check(void);

#ifdef NAXUI_IMAGE_TEST_HOOKS
int naxui_image_async_test_worker_creations(void);
void naxui_image_async_test_fail_next_init(int count);
#endif

#endif
