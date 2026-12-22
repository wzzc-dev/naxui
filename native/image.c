#define _POSIX_C_SOURCE 200809L

#include "image.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#endif
#include <limits.h>
#include <stdatomic.h>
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
#define NAXUI_IMAGE_PATH NAXUI_IMAGE_PATH_MAX
#define NAXUI_IMAGE_ASYNC_JOBS 16
#define NAXUI_IMAGE_ASYNC_RETRIES 3
#define NAXUI_IMAGE_ASYNC_RETRY_BASE_MS 250
#define NAXUI_IMAGE_ASYNC_RETRY_MAX_MS 4000
#define NAXUI_IMAGE_TRACKED_ASSETS 32
#define NAXUI_SVG_TRACKED_ASSETS 256

typedef struct {
    int used;
    char path[NAXUI_IMAGE_PATH];
    naxui_image_identity_t identity;
} image_asset_t;

static _Atomic uint64_t g_asset_revision;
static image_asset_t g_assets[NAXUI_IMAGE_TRACKED_ASSETS];
static int g_asset_next;

typedef struct {
    char *path;
    naxui_image_identity_t identity;
} svg_asset_t;

static _Atomic uint64_t g_svg_asset_revision;
static svg_asset_t g_svg_assets[NAXUI_SVG_TRACKED_ASSETS];
static int g_svg_asset_count;
static int g_svg_asset_overflow;

static void image_asset_bump(void) {
    atomic_fetch_add_explicit(&g_asset_revision, 1, memory_order_release);
}

uint64_t naxui_image_asset_version(void) {
    return atomic_load_explicit(&g_asset_revision, memory_order_acquire);
}

static void svg_asset_bump(void) {
    atomic_fetch_add_explicit(&g_svg_asset_revision, 1, memory_order_release);
}

uint64_t naxui_svg_asset_version(void) {
    return atomic_load_explicit(&g_svg_asset_revision, memory_order_acquire);
}

static int image_identity_read(const char *path,
                               naxui_image_identity_t *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0]) return 0;
#if defined(_WIN32)
    {
        int wide_len = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
        wchar_t *wide;
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (wide_len <= 0) return 0;
        wide = (wchar_t *) malloc((size_t) wide_len * sizeof(wchar_t));
        if (!wide) return 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, wide_len) ||
            !GetFileAttributesExW(wide, GetFileExInfoStandard, &data)) {
            free(wide);
            return 0;
        }
        free(wide);
        out->size = ((uint64_t) data.nFileSizeHigh << 32) |
                    (uint64_t) data.nFileSizeLow;
        out->mtime_ns =
            ((((uint64_t) data.ftLastWriteTime.dwHighDateTime) << 32) |
              (uint64_t) data.ftLastWriteTime.dwLowDateTime) * 100ULL;
        out->valid = 1;
        return 1;
    }
#else
    {
        struct stat st;
        if (stat(path, &st) != 0) return 0;
        out->dev = (uint64_t) st.st_dev;
        out->ino = (uint64_t) st.st_ino;
        out->size = (uint64_t) st.st_size;
#if defined(__APPLE__)
        out->mtime_ns = (uint64_t) st.st_mtime * 1000000000ULL +
                        (uint64_t) st.st_mtimensec;
#else
        out->mtime_ns = (uint64_t) st.st_mtim.tv_sec * 1000000000ULL +
                        (uint64_t) st.st_mtim.tv_nsec;
#endif
        out->valid = 1;
        return 1;
    }
#endif
}

int naxui_image_identity_read(const char *path,
                              naxui_image_identity_t *out) {
    return image_identity_read(path, out);
}

int naxui_image_identity_same(const naxui_image_identity_t *a,
                              const naxui_image_identity_t *b) {
    if (!a || !b) return 0;
    if (!a->valid || !b->valid) return a->valid == b->valid;
    return a->dev == b->dev && a->ino == b->ino && a->size == b->size &&
           a->mtime_ns == b->mtime_ns;
}

static char *svg_asset_copy_path(const char *path) {
    size_t length = strlen(path) + 1;
    char *copy = (char *) malloc(length);
    if (copy) memcpy(copy, path, length);
    return copy;
}

void naxui_svg_asset_track(const char *path) {
    naxui_image_identity_t now;
    size_t length;
    char *copy;
    if (!path || !path[0]) return;
    length = strlen(path);
    if (length >= NAXUI_IMAGE_PATH_MAX) {
        g_svg_asset_overflow = 1;
        return;
    }
    memset(&now, 0, sizeof(now));
    if (!image_identity_read(path, &now)) memset(&now, 0, sizeof(now));
    for (int i = 0; i < g_svg_asset_count; ++i) {
        if (strcmp(g_svg_assets[i].path, path) != 0) continue;
        if (!naxui_image_identity_same(&g_svg_assets[i].identity, &now)) {
            g_svg_assets[i].identity = now;
            svg_asset_bump();
        }
        return;
    }
    if (g_svg_asset_count >= NAXUI_SVG_TRACKED_ASSETS) {
        g_svg_asset_overflow = 1;
        return;
    }
    copy = svg_asset_copy_path(path);
    if (!copy) {
        g_svg_asset_overflow = 1;
        return;
    }
    g_svg_assets[g_svg_asset_count].path = copy;
    g_svg_assets[g_svg_asset_count].identity = now;
    g_svg_asset_count += 1;
}

int naxui_svg_asset_check(void) {
    int changed = 0;
    for (int i = 0; i < g_svg_asset_count; ++i) {
        svg_asset_t *asset = &g_svg_assets[i];
        naxui_image_identity_t now;
        memset(&now, 0, sizeof(now));
        if (!image_identity_read(asset->path, &now)) memset(&now, 0, sizeof(now));
        if (naxui_image_identity_same(&asset->identity, &now)) continue;
        asset->identity = now;
        svg_asset_bump();
        changed += 1;
    }
    if (g_svg_asset_overflow) {
        svg_asset_bump();
        changed += 1;
    }
    return changed;
}

static image_asset_t *image_asset_find(const char *path) {
    for (int i = 0; i < NAXUI_IMAGE_TRACKED_ASSETS; ++i) {
        if (g_assets[i].used && strcmp(g_assets[i].path, path) == 0)
            return &g_assets[i];
    }
    return NULL;
}

static void image_asset_remember(const char *path,
                                 const naxui_image_identity_t *identity) {
    image_asset_t *asset;
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH || !identity)
        return;
    asset = image_asset_find(path);
    if (!asset) {
        asset = &g_assets[g_asset_next];
        g_asset_next = (g_asset_next + 1) % NAXUI_IMAGE_TRACKED_ASSETS;
        memset(asset, 0, sizeof(*asset));
        asset->used = 1;
        snprintf(asset->path, sizeof(asset->path), "%s", path);
    } else if (!naxui_image_identity_same(&asset->identity, identity)) {
        image_asset_bump();
    }
    asset->identity = *identity;
}

typedef struct naxui_image_cache_entry_t {
    char path[NAXUI_IMAGE_PATH];
    naxui_image_identity_t identity;
    unsigned char *rgba;
    int width;
    int height;
    size_t bytes;
    unsigned long last_used;
    int refs;
    int active;
    int retired;
    struct naxui_image_cache_entry_t *next;
} naxui_image_cache_entry_t;

static naxui_image_cache_entry_t *g_entries;
static int g_cache_count;
static int g_retired_count;
static size_t g_cache_bytes;
static size_t g_retired_bytes;
static unsigned long g_cache_tick;
static int g_cache_limit_entries = NAXUI_IMAGE_CACHE_ENTRIES;
static size_t g_cache_limit_bytes = NAXUI_IMAGE_CACHE_BYTES;

static unsigned long g_cache_hits;
static unsigned long g_cache_misses;
static unsigned long g_cache_evictions;
static unsigned long g_cache_failures;
static unsigned long g_cache_transient;

enum {
    IMAGE_JOB_EMPTY = 0,
    IMAGE_JOB_QUEUED,
    IMAGE_JOB_RUNNING,
    IMAGE_JOB_READY,
    IMAGE_JOB_FAILED,
    IMAGE_JOB_CANCELLED,
};

typedef struct {
    int state;
    uint64_t id;
    unsigned long sequence;
    int priority;
    int attempts;
    uint64_t retry_after_ms;
    int notified;
    int cancel;
    int suppress;
    char path[NAXUI_IMAGE_PATH];
    naxui_image_identity_t identity;
    naxui_image_t result;
} image_job_t;

static image_job_t g_jobs[NAXUI_IMAGE_ASYNC_JOBS];
static int g_job_limit = NAXUI_IMAGE_ASYNC_JOBS;
static uint64_t g_next_request_id;
static unsigned long g_job_sequence;
static unsigned long g_jobs_queued;
static unsigned long g_jobs_running;
static unsigned long g_jobs_completed;
static unsigned long g_jobs_failed;
static unsigned long g_jobs_cancelled;
static unsigned long g_jobs_coalesced;
static _Atomic unsigned long g_jobs_rejected;
static int g_retry_limit = NAXUI_IMAGE_ASYNC_RETRIES;
static int g_retry_base_ms = NAXUI_IMAGE_ASYNC_RETRY_BASE_MS;

#if defined(_WIN32)
typedef CRITICAL_SECTION image_mutex_t;
typedef CONDITION_VARIABLE image_cond_t;
typedef HANDLE image_thread_t;
typedef DWORD image_thread_id_t;
static image_mutex_t g_job_lock;
static image_cond_t g_job_cond;
static image_thread_t g_worker_thread;
static SRWLOCK g_init_lock = SRWLOCK_INIT;
#else
typedef pthread_mutex_t image_mutex_t;
typedef pthread_cond_t image_cond_t;
typedef pthread_t image_thread_t;
typedef pthread_t image_thread_id_t;
static image_mutex_t g_job_lock;
static image_cond_t g_job_cond;
static image_thread_t g_worker_thread;
static pthread_mutex_t g_init_lock = PTHREAD_MUTEX_INITIALIZER;
#endif
static _Atomic int g_job_async_init;
static _Atomic int g_job_shutdown;
static int g_worker_started;
static int g_worker_stop;
static naxui_image_async_wakeup_fn g_wakeup_fn;
static void *g_wakeup_user;
static int g_wakeup_active;

typedef struct image_callback_frame_t {
    image_thread_id_t thread;
    struct image_callback_frame_t *next;
} image_callback_frame_t;

static image_callback_frame_t *g_callback_frames;

#ifdef NAXUI_IMAGE_TEST_HOOKS
static _Atomic int g_test_worker_creations;
static _Atomic int g_test_fail_init_remaining;
#endif

#if defined(_WIN32)
static DWORD WINAPI image_async_worker(LPVOID argument);
#else
static void *image_async_worker(void *argument);
#endif

static void image_job_lock(void) {
#if defined(_WIN32)
    EnterCriticalSection(&g_job_lock);
#else
    pthread_mutex_lock(&g_job_lock);
#endif
}

static void image_job_unlock(void) {
#if defined(_WIN32)
    LeaveCriticalSection(&g_job_lock);
#else
    pthread_mutex_unlock(&g_job_lock);
#endif
}

static void image_init_lock(void) {
#if defined(_WIN32)
    AcquireSRWLockExclusive(&g_init_lock);
#else
    pthread_mutex_lock(&g_init_lock);
#endif
}

static void image_init_unlock(void) {
#if defined(_WIN32)
    ReleaseSRWLockExclusive(&g_init_lock);
#else
    pthread_mutex_unlock(&g_init_lock);
#endif
}

static uint64_t image_now_ms(void) {
#if defined(_WIN32)
    return (uint64_t) GetTickCount64();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t) now.tv_sec * 1000U +
           (uint64_t) now.tv_nsec / 1000000U;
#endif
}

static image_thread_id_t image_current_thread_id(void) {
#if defined(_WIN32)
    return GetCurrentThreadId();
#else
    return pthread_self();
#endif
}

static int image_thread_ids_equal(image_thread_id_t left,
                                  image_thread_id_t right) {
#if defined(_WIN32)
    return left == right;
#else
    return pthread_equal(left, right) != 0;
#endif
}

static void image_callback_frame_push_locked(image_callback_frame_t *frame) {
    frame->thread = image_current_thread_id();
    frame->next = g_callback_frames;
    g_callback_frames = frame;
}

static void image_callback_frame_remove_locked(image_callback_frame_t *frame) {
    image_callback_frame_t **link = &g_callback_frames;
    while (*link && *link != frame) link = &(*link)->next;
    if (*link) *link = frame->next;
}

static int image_thread_is_callback_locked(void) {
    image_thread_id_t current = image_current_thread_id();
    for (image_callback_frame_t *frame = g_callback_frames; frame;
         frame = frame->next) {
        if (image_thread_ids_equal(frame->thread, current)) return 1;
    }
    return 0;
}

static void image_job_signal(void) {
#if defined(_WIN32)
    WakeAllConditionVariable(&g_job_cond);
#else
    pthread_cond_broadcast(&g_job_cond);
#endif
}

static int image_job_wait_locked(int timeout_ms) {
    if (timeout_ms < 0) {
#if defined(_WIN32)
        return SleepConditionVariableCS(&g_job_cond, &g_job_lock,
                                        INFINITE) != 0;
#else
        return pthread_cond_wait(&g_job_cond, &g_job_lock) == 0;
#endif
    }
    if (timeout_ms == 0) return 0;
#if defined(_WIN32)
    return SleepConditionVariableCS(&g_job_cond, &g_job_lock,
                                    (DWORD) timeout_ms) != 0;
#else
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += timeout_ms / 1000;
    deadline.tv_nsec += (long) (timeout_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += 1;
        deadline.tv_nsec -= 1000000000L;
    }
    for (;;) {
        int rc = pthread_cond_timedwait(&g_job_cond, &g_job_lock, &deadline);
        if (rc == 0) return 1;
        if (rc == EINTR) continue;
        return 0;
    }
#endif
}

static void image_job_notify_locked(naxui_image_async_wakeup_fn wakeup,
                                    void *wakeup_user) {
    image_callback_frame_t frame;
    if (!wakeup) return;
    g_wakeup_active += 1;
    image_callback_frame_push_locked(&frame);
    image_job_unlock();
    wakeup(wakeup_user);
    image_job_lock();
    image_callback_frame_remove_locked(&frame);
    g_wakeup_active -= 1;
    image_job_signal();
}

static int image_byte_size(int width, int height, size_t *out) {
    size_t row;
    if (!out || width < 1 || height < 1) return 0;
    row = (size_t) width * 4U;
    if (row == 0 || (size_t) height > SIZE_MAX / row) return 0;
    *out = row * (size_t) height;
    return 1;
}

static void image_job_clear_locked(image_job_t *job) {
    if (!job) return;
    if (job->result.rgba) stbi_image_free((void *) job->result.rgba);
    memset(job, 0, sizeof(*job));
}

// Discard a completed/ready pixel buffer without clearing the request
// metadata that poll() needs to report a cancellation.
static void image_job_drop_result_locked(image_job_t *job) {
    if (!job) return;
    if (job->result.rgba) stbi_image_free((void *) job->result.rgba);
    memset(&job->result, 0, sizeof(job->result));
    job->cancel = 0;
    job->suppress = 0;
}

static void image_job_mark_cancelled_locked(image_job_t *job) {
    if (!job) return;
    image_job_drop_result_locked(job);
    job->state = IMAGE_JOB_CANCELLED;
    job->notified = 0;
}

static image_job_t *image_job_find_path_locked(const char *path) {
    image_job_t *cancelled = NULL;
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_t *job = &g_jobs[i];
        if (job->state == IMAGE_JOB_EMPTY || strcmp(job->path, path) != 0)
            continue;
        if (!job->cancel) return job;
        if (!cancelled) cancelled = job;
    }
    return cancelled;
}

static image_job_t *image_job_find_id_locked(uint64_t id) {
    if (id == 0) return NULL;
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        if (g_jobs[i].state != IMAGE_JOB_EMPTY && g_jobs[i].id == id)
            return &g_jobs[i];
    }
    return NULL;
}

static image_job_t *image_job_empty_locked(void) {
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        if (g_jobs[i].state == IMAGE_JOB_EMPTY) return &g_jobs[i];
    }
    return NULL;
}

static int image_job_used_locked(void) {
    int used = 0;
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        if (g_jobs[i].state != IMAGE_JOB_EMPTY) used += 1;
    }
    return used;
}

static image_job_t *image_job_reclaim_completed_locked(void) {
    image_job_t *oldest = NULL;
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_t *job = &g_jobs[i];
        if (job->state != IMAGE_JOB_READY &&
            job->state != IMAGE_JOB_CANCELLED &&
            job->state != IMAGE_JOB_FAILED) {
            continue;
        }
        if (!oldest || job->sequence < oldest->sequence) oldest = job;
    }
    if (oldest) image_job_clear_locked(oldest);
    return oldest;
}

static uint64_t image_job_retry_delay_ms(int attempts) {
    uint64_t delay;
    int shift = attempts - 1;
    if (shift < 0) shift = 0;
    if (shift > 5) shift = 5;
    delay = (uint64_t) g_retry_base_ms << shift;
    if (delay > NAXUI_IMAGE_ASYNC_RETRY_MAX_MS)
        delay = NAXUI_IMAGE_ASYNC_RETRY_MAX_MS;
    return delay;
}

static int image_job_retry_failed_locked(image_job_t *job, uint64_t now_ms) {
    if (!job || job->state != IMAGE_JOB_FAILED ||
        job->attempts > g_retry_limit ||
        now_ms < job->retry_after_ms) {
        return 0;
    }
    job->state = IMAGE_JOB_QUEUED;
    job->attempts += 1;
    job->retry_after_ms = 0;
    job->notified = 0;
    job->cancel = 0;
    job->suppress = 0;
    job->sequence = ++g_job_sequence;
    g_jobs_queued += 1;
    image_job_signal();
    return 1;
}

static image_job_t *image_job_next_queued_locked(void) {
    image_job_t *best = NULL;
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_t *job = &g_jobs[i];
        if (job->state != IMAGE_JOB_QUEUED) continue;
        if (!best || job->priority < best->priority ||
            (job->priority == best->priority &&
             job->sequence < best->sequence)) {
            best = job;
        }
    }
    return best;
}

static int image_decode_owned(const char *path, naxui_image_t *out) {
    int width = 0;
    int height = 0;
    int channels = 0;
    size_t bytes = 0;
    unsigned char *pixels;
    naxui_image_identity_t before;
    naxui_image_identity_t after;
    if (!out || !path || !path[0]) return 0;
    memset(out, 0, sizeof(*out));
    if (!image_identity_read(path, &before)) return 0;
    pixels = stbi_load(path, &width, &height, &channels, 4);
    if (!pixels || width < 1 || height < 1 ||
        !image_byte_size(width, height, &bytes)) {
        stbi_image_free(pixels);
        return 0;
    }
    if (!image_identity_read(path, &after) ||
        !naxui_image_identity_same(&before, &after)) {
        stbi_image_free(pixels);
        return 0;
    }
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    out->owned = 1;
    out->identity = after;
    return 1;
}

static void image_async_shutdown(void);

static int image_async_init_locked(void) {
    int ok = 0;
#if defined(_WIN32)
    InitializeCriticalSection(&g_job_lock);
    InitializeConditionVariable(&g_job_cond);
    g_worker_thread = CreateThread(NULL, 0, image_async_worker, NULL, 0, NULL);
    if (!g_worker_thread) {
        DeleteCriticalSection(&g_job_lock);
        return 0;
    }
#else
    if (pthread_mutex_init(&g_job_lock, NULL) != 0) return 0;
    if (pthread_cond_init(&g_job_cond, NULL) != 0) {
        pthread_mutex_destroy(&g_job_lock);
        return 0;
    }
    if (pthread_create(&g_worker_thread, NULL, image_async_worker, NULL) != 0) {
        pthread_cond_destroy(&g_job_cond);
        pthread_mutex_destroy(&g_job_lock);
        return 0;
    }
#endif
    ok = 1;
#ifdef NAXUI_IMAGE_TEST_HOOKS
    atomic_fetch_add_explicit(&g_test_worker_creations, 1,
                              memory_order_relaxed);
#endif
    g_worker_started = 1;
#if defined(_WIN32)
    atexit(image_async_shutdown);
#endif
    return ok;
}

static int image_async_ensure(void) {
    if (atomic_load_explicit(&g_job_async_init, memory_order_acquire)) return 1;
    image_init_lock();
    if (atomic_load_explicit(&g_job_shutdown, memory_order_acquire) ||
        atomic_load_explicit(&g_job_async_init, memory_order_acquire)) {
        int ready = atomic_load_explicit(&g_job_async_init,
                                         memory_order_relaxed);
        image_init_unlock();
        return ready;
    }
#ifdef NAXUI_IMAGE_TEST_HOOKS
    if (atomic_load_explicit(&g_test_fail_init_remaining,
                             memory_order_relaxed) > 0) {
        atomic_fetch_sub_explicit(&g_test_fail_init_remaining, 1,
                                  memory_order_relaxed);
        image_init_unlock();
        return 0;
    }
#endif
    {
        int ok = image_async_init_locked();
        atomic_store_explicit(&g_job_async_init, ok, memory_order_release);
        image_init_unlock();
        return ok;
    }
}

#if defined(_WIN32)
static DWORD WINAPI image_async_worker(LPVOID argument) {
#else
static void *image_async_worker(void *argument) {
#endif
    (void) argument;
    image_job_lock();
    for (;;) {
        image_job_t *job;
        naxui_image_t decoded;
        int ok;
        int wake = 0;
        naxui_image_async_wakeup_fn wakeup;
        void *wakeup_user;
        if (g_worker_stop) break;
        job = image_job_next_queued_locked();
        if (!job) {
            image_job_wait_locked(-1);
            continue;
        }
        job->state = IMAGE_JOB_RUNNING;
        if (g_jobs_queued > 0) g_jobs_queued -= 1;
        g_jobs_running += 1;
        image_job_unlock();

        ok = image_decode_owned(job->path, &decoded);
        image_job_lock();
        if (g_jobs_running > 0) g_jobs_running -= 1;
        if (g_worker_stop) {
            if (ok) naxui_image_release(&decoded);
            image_job_clear_locked(job);
            break;
        }
        if (job->cancel || job->suppress) {
            if (ok) naxui_image_release(&decoded);
            if (job->suppress) {
                image_job_clear_locked(job);
            } else {
                image_job_mark_cancelled_locked(job);
                wake = 1;
            }
        } else if (ok) {
            job->result = decoded;
            job->identity = decoded.identity;
            job->state = IMAGE_JOB_READY;
            g_jobs_completed += 1;
            image_asset_bump();
            wake = 1;
        } else {
            job->state = IMAGE_JOB_FAILED;
            g_jobs_failed += 1;
            job->retry_after_ms =
                image_now_ms() + image_job_retry_delay_ms(job->attempts);
            wake = 1;
        }
        image_job_signal();
        wakeup = g_wakeup_fn;
        wakeup_user = g_wakeup_user;
        if (wake) image_job_notify_locked(wakeup, wakeup_user);
    }
    image_job_unlock();
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

#if !defined(_WIN32)
__attribute__((destructor))
#endif
static void image_async_shutdown(void) {
    int initialized;
    image_init_lock();
    atomic_store_explicit(&g_job_shutdown, 1, memory_order_release);
    initialized = atomic_load_explicit(&g_job_async_init,
                                       memory_order_acquire);
    image_init_unlock();
    if (!initialized) return;
    image_job_lock();
    g_worker_stop = 1;
    image_job_signal();
    image_job_unlock();
    if (g_worker_started) {
#if defined(_WIN32)
        WaitForSingleObject(g_worker_thread, INFINITE);
        CloseHandle(g_worker_thread);
        g_worker_thread = NULL;
#else
        pthread_join(g_worker_thread, NULL);
#endif
        g_worker_started = 0;
    }
    image_job_lock();
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_clear_locked(&g_jobs[i]);
    }
    image_job_unlock();
#if defined(_WIN32)
    DeleteCriticalSection(&g_job_lock);
#else
    pthread_cond_destroy(&g_job_cond);
    pthread_mutex_destroy(&g_job_lock);
#endif
    atomic_store_explicit(&g_job_async_init, 0, memory_order_release);
}

static void image_cache_unlink(naxui_image_cache_entry_t *entry) {
    naxui_image_cache_entry_t **link = &g_entries;
    while (*link && *link != entry) link = &(*link)->next;
    if (*link) *link = entry->next;
}

static void image_cache_free_entry(naxui_image_cache_entry_t *entry) {
    if (!entry) return;
    image_cache_unlink(entry);
    stbi_image_free(entry->rgba);
    free(entry);
}

static void image_cache_detach(naxui_image_cache_entry_t *entry);

static naxui_image_cache_entry_t *image_cache_find(
        const char *path, const naxui_image_identity_t *identity) {
    naxui_image_cache_entry_t *stale = NULL;
    for (naxui_image_cache_entry_t *entry = g_entries; entry;
         entry = entry->next) {
        if (entry->active && strcmp(entry->path, path) == 0) {
            if (!identity ||
                naxui_image_identity_same(&entry->identity, identity)) {
                return entry;
            }
            stale = entry;
            break;
        }
    }
    if (stale) {
        image_cache_detach(stale);
        image_asset_bump();
    }
    return NULL;
}

static naxui_image_cache_entry_t *image_cache_lru_unreferenced(void) {
    naxui_image_cache_entry_t *best = NULL;
    for (naxui_image_cache_entry_t *entry = g_entries; entry;
         entry = entry->next) {
        if (!entry->active || entry->refs != 0) continue;
        if (!best || entry->last_used < best->last_used) best = entry;
    }
    return best;
}

static naxui_image_cache_entry_t *image_cache_lru_any(void) {
    naxui_image_cache_entry_t *best = NULL;
    for (naxui_image_cache_entry_t *entry = g_entries; entry;
         entry = entry->next) {
        if (!entry->active) continue;
        if (!best || entry->last_used < best->last_used) best = entry;
    }
    return best;
}

// Removes an entry from the active cache. Unreferenced pixels are freed;
// retained pixels become retired-but-live until their final release.
static void image_cache_detach(naxui_image_cache_entry_t *entry) {
    if (!entry) return;
    if (entry->active) {
        g_cache_bytes -= entry->bytes;
        g_cache_count -= 1;
        entry->active = 0;
        g_cache_evictions += 1;
    }
    if (entry->refs > 0) {
        if (!entry->retired) {
            entry->retired = 1;
            g_retired_count += 1;
            g_retired_bytes += entry->bytes;
        }
        return;
    }
    if (entry->retired) {
        g_retired_count -= 1;
        g_retired_bytes -= entry->bytes;
        entry->retired = 0;
    }
    image_cache_free_entry(entry);
}

static void image_cache_trim(size_t incoming_bytes) {
    while (g_cache_count > 0 &&
           (g_cache_count >= g_cache_limit_entries ||
            g_cache_bytes > g_cache_limit_bytes ||
            incoming_bytes > g_cache_limit_bytes - g_cache_bytes)) {
        naxui_image_cache_entry_t *entry = image_cache_lru_unreferenced();
        if (!entry) break;
        image_cache_detach(entry);
    }
}

static int image_cache_store(const char *path,
                             const naxui_image_identity_t *identity,
                             unsigned char *pixels,
                             int width, int height, size_t bytes) {
    naxui_image_cache_entry_t *entry;
    naxui_image_cache_entry_t *existing;
    if (g_cache_limit_entries <= 0 || bytes > g_cache_limit_bytes) return 0;
    existing = image_cache_find(path, NULL);
    if (existing) image_cache_detach(existing);
    image_cache_trim(bytes);
    if (g_cache_count >= g_cache_limit_entries ||
        g_cache_bytes > g_cache_limit_bytes ||
        bytes > g_cache_limit_bytes - g_cache_bytes) {
        return 0;
    }
    entry = (naxui_image_cache_entry_t *) calloc(1, sizeof(*entry));
    if (!entry) return 0;
    snprintf(entry->path, sizeof(entry->path), "%s", path);
    if (identity) entry->identity = *identity;
    entry->rgba = pixels;
    entry->width = width;
    entry->height = height;
    entry->bytes = bytes;
    entry->last_used = ++g_cache_tick;
    entry->active = 1;
    entry->next = g_entries;
    g_entries = entry;
    g_cache_count += 1;
    g_cache_bytes += bytes;
    return 1;
}

static int image_cache_borrow(const char *path,
                              const naxui_image_identity_t *identity,
                              naxui_image_t *out) {
    naxui_image_cache_entry_t *entry;
    if (!out || !path) return 0;
    entry = image_cache_find(path, identity);
    if (!entry) return 0;
    entry->last_used = ++g_cache_tick;
    memset(out, 0, sizeof(*out));
    out->width = entry->width;
    out->height = entry->height;
    out->rgba = entry->rgba;
    out->owned = 0;
    out->cache_entry = entry;
    out->identity = entry->identity;
    g_cache_hits += 1;
    return 1;
}

static int image_cache_adopt(const char *path,
                             const naxui_image_identity_t *identity,
                             unsigned char *pixels,
                             int width, int height, naxui_image_t *out) {
    size_t bytes = 0;
    if (!out || !pixels || !image_byte_size(width, height, &bytes)) return 0;
    memset(out, 0, sizeof(*out));
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    if (identity) out->identity = *identity;
    if (image_cache_store(path, identity, pixels, width, height, bytes)) {
        out->owned = 0;
        out->cache_entry = image_cache_find(path, identity);
    } else {
        out->owned = 1;
    }
    return 1;
}

uint64_t naxui_image_prefetch(const char *path, int priority) {
    image_job_t *job;
    uint64_t id;
    naxui_image_identity_t identity;
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return 0;
    if (!image_identity_read(path, &identity)) {
        memset(&identity, 0, sizeof(identity));
    }
    if (!image_async_ensure()) {
        atomic_fetch_add_explicit(&g_jobs_rejected, 1, memory_order_relaxed);
        return 0;
    }
    image_asset_remember(path, &identity);
    image_job_lock();
    job = image_job_find_path_locked(path);
    if (job) {
        if (job->state == IMAGE_JOB_CANCELLED) {
            image_job_clear_locked(job);
            job = NULL;
        } else if (!naxui_image_identity_same(&job->identity, &identity)) {
            if (job->state == IMAGE_JOB_RUNNING) {
                job->cancel = 1;
                job->suppress = 1;
            } else {
                image_job_clear_locked(job);
            }
            job = NULL;
        } else if (job->state == IMAGE_JOB_FAILED) {
            if (!image_job_retry_failed_locked(job, image_now_ms())) {
                image_job_unlock();
                return 0;
            }
            id = job->id;
            image_job_unlock();
            return id;
        } else if (job->cancel) {
            // A cancelled running decode still owns its slot until the
            // worker returns, but a new prefetch must not coalesce onto the
            // cancelled request and resurrect its id. Leave suppress clear so
            // the worker still publishes the CANCELLED event.
            job = NULL;
        } else {
            g_jobs_coalesced += 1;
            id = job->id;
            image_job_unlock();
            return id;
        }
    }
    if (g_job_limit <= 0 || image_job_used_locked() >= g_job_limit) {
        if (g_job_limit > 0) image_job_reclaim_completed_locked();
        if (g_job_limit <= 0 || image_job_used_locked() >= g_job_limit) {
            atomic_fetch_add_explicit(&g_jobs_rejected, 1,
                                      memory_order_relaxed);
            image_job_unlock();
            return 0;
        }
    }
    job = image_job_empty_locked();
    if (!job) {
        atomic_fetch_add_explicit(&g_jobs_rejected, 1, memory_order_relaxed);
        image_job_unlock();
        return 0;
    }
    g_next_request_id += 1;
    if (g_next_request_id == 0) g_next_request_id = 1;
    id = g_next_request_id;
    job->state = IMAGE_JOB_QUEUED;
    job->id = id;
    job->sequence = ++g_job_sequence;
    job->priority = priority;
    job->attempts = 1;
    job->retry_after_ms = 0;
    job->notified = 0;
    job->cancel = 0;
    job->suppress = 0;
    snprintf(job->path, sizeof(job->path), "%s", path);
    job->identity = identity;
    g_jobs_queued += 1;
    image_job_signal();
    image_job_unlock();
    return id;
}

uint64_t naxui_image_async_retry(const char *path, int priority) {
    image_job_t *job;
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return 0;
    if (!image_async_ensure()) {
        atomic_fetch_add_explicit(&g_jobs_rejected, 1, memory_order_relaxed);
        return 0;
    }
    image_job_lock();
    job = image_job_find_path_locked(path);
    if (job && !job->cancel && job->state != IMAGE_JOB_FAILED &&
        job->state != IMAGE_JOB_CANCELLED) {
        g_jobs_coalesced += 1;
        uint64_t id = job->id;
        image_job_unlock();
        return id;
    }
    if (job && job->state != IMAGE_JOB_RUNNING) image_job_clear_locked(job);
    image_job_unlock();
    return naxui_image_prefetch(path, priority);
}

void naxui_image_async_set_retry_policy(int max_retries, int base_delay_ms) {
    if (max_retries < 0) max_retries = 0;
    if (max_retries > 32) max_retries = 32;
    if (base_delay_ms < 0) base_delay_ms = 0;
    if (base_delay_ms > 60000) base_delay_ms = 60000;
    if (!image_async_ensure()) return;
    image_job_lock();
    g_retry_limit = max_retries;
    g_retry_base_ms = base_delay_ms;
    image_job_unlock();
}

int naxui_image_async_set_wakeup(naxui_image_async_wakeup_fn fn, void *user) {
    if (!image_async_ensure()) return 0;
    image_job_lock();
    g_wakeup_fn = NULL;
    g_wakeup_user = NULL;
    if (!image_thread_is_callback_locked()) {
        while (g_wakeup_active > 0) {
            if (!image_job_wait_locked(-1)) break;
        }
    }
    g_wakeup_fn = fn;
    g_wakeup_user = user;
    image_job_unlock();
    return 1;
}

int naxui_image_poll(naxui_image_event_t *out) {
    image_job_t *event = NULL;
    int status = 0;
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!image_async_ensure()) return 0;
    image_job_lock();
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_t *job = &g_jobs[i];
        int candidate = 0;
        if (job->state == IMAGE_JOB_READY && !job->notified) {
            candidate = NAXUI_IMAGE_EVENT_READY;
        } else if (job->state == IMAGE_JOB_FAILED && !job->notified) {
            candidate = NAXUI_IMAGE_EVENT_FAILED;
        } else if (job->state == IMAGE_JOB_CANCELLED && !job->notified) {
            candidate = NAXUI_IMAGE_EVENT_CANCELLED;
        }
        if (!candidate) continue;
        if (!event || job->sequence < event->sequence) {
            event = job;
            status = candidate;
        }
    }
    if (!event) {
        image_job_unlock();
        return 0;
    }
    out->request_id = event->id;
    out->status = status;
    snprintf(out->path, sizeof(out->path), "%s", event->path);
    if (event->state == IMAGE_JOB_CANCELLED) {
        image_job_clear_locked(event);
    } else {
        event->notified = 1;
    }
    image_job_unlock();
    return 1;
}

int naxui_image_acquire(const char *path, naxui_image_t *out) {
    image_job_t *job;
    naxui_image_t ready;
    naxui_image_identity_t identity;
    uint64_t request_id;
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return -1;
    if (!image_identity_read(path, &identity)) {
        memset(&identity, 0, sizeof(identity));
    }
    image_asset_remember(path, &identity);
    if (image_async_ensure()) {
        image_job_lock();
        for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
            job = &g_jobs[i];
            if (strcmp(job->path, path) != 0) continue;
            int same =
                naxui_image_identity_same(&job->identity, &identity);
            if (job->state == IMAGE_JOB_READY &&
                same) {
                ready = job->result;
                memset(&job->result, 0, sizeof(job->result));
                image_job_clear_locked(job);
                image_job_unlock();
                if (image_cache_adopt(path, &identity,
                                      (unsigned char *) ready.rgba,
                                      ready.width, ready.height, out)) {
                    return 1;
                }
                naxui_image_release(&ready);
                return -1;
            }
            if (job->state == IMAGE_JOB_READY && !same) {
                image_job_clear_locked(job);
                continue;
            }
            if (job->state == IMAGE_JOB_FAILED && same) {
                if (image_job_retry_failed_locked(job, image_now_ms())) {
                    image_job_unlock();
                    return 0;
                }
                image_job_unlock();
                return -1;
            }
            if (job->state == IMAGE_JOB_FAILED && !same) {
                image_job_clear_locked(job);
                continue;
            }
            if (job->state == IMAGE_JOB_CANCELLED) {
                image_job_clear_locked(job);
                continue;
            }
            if ((job->state == IMAGE_JOB_QUEUED ||
                 job->state == IMAGE_JOB_RUNNING) && same) {
                image_job_unlock();
                return 0;
            }
            if (job->state == IMAGE_JOB_RUNNING && !same) {
                job->cancel = 1;
                job->suppress = 1;
                continue;
            }
            if (job->state == IMAGE_JOB_QUEUED && !same) {
                image_job_clear_locked(job);
                continue;
            }
        }
        image_job_unlock();
    }
    if (image_cache_borrow(path, &identity, out)) return 1;
    g_cache_misses += 1;
    request_id = naxui_image_prefetch(path, 1);
    return request_id == 0 ? -1 : 0;
}

int naxui_image_async_cancel(uint64_t request_id) {
    image_job_t *job;
    naxui_image_async_wakeup_fn wakeup = NULL;
    void *wakeup_user = NULL;
    if (!image_async_ensure()) return 0;
    image_job_lock();
    job = image_job_find_id_locked(request_id);
    if (!job) {
        image_job_unlock();
        return 0;
    }
    if (job->state == IMAGE_JOB_QUEUED || job->state == IMAGE_JOB_READY) {
        if (job->state == IMAGE_JOB_QUEUED && g_jobs_queued > 0)
            g_jobs_queued -= 1;
        image_job_mark_cancelled_locked(job);
        g_jobs_cancelled += 1;
        image_job_signal();
        wakeup = g_wakeup_fn;
        wakeup_user = g_wakeup_user;
        image_job_notify_locked(wakeup, wakeup_user);
        image_job_unlock();
        return 1;
    }
    if (job->state == IMAGE_JOB_RUNNING) {
        if (job->cancel) {
            image_job_unlock();
            return 0;
        }
        job->cancel = 1;
        job->suppress = 0;
        g_jobs_cancelled += 1;
        image_job_unlock();
        return 1;
    }
    image_job_unlock();
    return 0;
}

void naxui_image_async_clear(void) {
    if (!image_async_ensure()) return;
    image_job_lock();
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_t *job = &g_jobs[i];
        if (job->state == IMAGE_JOB_QUEUED || job->state == IMAGE_JOB_READY) {
            g_jobs_cancelled += 1;
            image_job_clear_locked(job);
        } else if (job->state == IMAGE_JOB_RUNNING) {
            if (!job->cancel && !job->suppress) g_jobs_cancelled += 1;
            job->cancel = 1;
            job->suppress = 1;
        } else if (job->state == IMAGE_JOB_FAILED ||
                   job->state == IMAGE_JOB_CANCELLED) {
            image_job_clear_locked(job);
        }
    }
    g_jobs_queued = 0;
    image_job_signal();
    image_job_unlock();
}

int naxui_image_async_wait_idle(int timeout_ms) {
    int idle = 0;
    if (!image_async_ensure()) return 1;
    image_job_lock();
    for (;;) {
        if (g_jobs_queued == 0 && g_jobs_running == 0) {
            idle = 1;
            break;
        }
        if (!image_job_wait_locked(timeout_ms)) break;
    }
    image_job_unlock();
    return idle;
}

void naxui_image_async_set_limits(int max_jobs) {
    if (max_jobs < 0) max_jobs = 0;
    if (max_jobs > NAXUI_IMAGE_ASYNC_JOBS) max_jobs = NAXUI_IMAGE_ASYNC_JOBS;
    if (!image_async_ensure()) return;
    image_job_lock();
    g_job_limit = max_jobs;
    image_job_unlock();
}

void naxui_image_async_stats(naxui_image_async_stats_t *out) {
    int ready = 0;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!image_async_ensure()) return;
    image_job_lock();
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        if (g_jobs[i].state == IMAGE_JOB_READY) ready += 1;
    }
    out->queued = g_jobs_queued;
    out->in_flight = g_jobs_running;
    out->ready = (unsigned long) ready;
    out->completed = g_jobs_completed;
    out->failed = g_jobs_failed;
    out->cancelled = g_jobs_cancelled;
    out->coalesced = g_jobs_coalesced;
    out->rejected = atomic_load_explicit(&g_jobs_rejected,
                                         memory_order_relaxed);
    out->max_jobs = g_job_limit;
    image_job_unlock();
}

#ifdef NAXUI_IMAGE_TEST_HOOKS
int naxui_image_async_test_worker_creations(void) {
    return atomic_load_explicit(&g_test_worker_creations,
                                memory_order_relaxed);
}

void naxui_image_async_test_fail_next_init(int count) {
    if (count < 0) count = 0;
    atomic_store_explicit(&g_test_fail_init_remaining, count,
                          memory_order_relaxed);
}
#endif

int naxui_image_decode(const char *path, naxui_image_t *out) {
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char *pixels;
    naxui_image_identity_t identity;
    naxui_image_identity_t after;

    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return 0;
    if (!image_identity_read(path, &identity)) return 0;
    image_asset_remember(path, &identity);

    naxui_image_cache_entry_t *cached =
        image_cache_find(path, &identity);
    if (cached) {
        cached->last_used = ++g_cache_tick;
        out->width = cached->width;
        out->height = cached->height;
        out->rgba = cached->rgba;
        out->owned = 0;
        out->cache_entry = cached;
        out->identity = cached->identity;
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
    if (!image_identity_read(path, &after) ||
        !naxui_image_identity_same(&identity, &after)) {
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

    if (!image_cache_store(path, &after, pixels, width, height, bytes)) {
        g_cache_transient += 1;
        out->owned = 1;
    } else {
        out->owned = 0;
        out->cache_entry = image_cache_find(path, &after);
    }
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    out->identity = after;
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

int naxui_soft_image_load(const char *path, unsigned int **pixels,
                          int *width, int *height) {
    naxui_image_t decoded;
    size_t count;
    size_t i;
    unsigned int *copy;

    if (!pixels || !width || !height) return 0;
    *pixels = NULL;
    *width = 0;
    *height = 0;
    if (!path || !path[0]) return 0;
    if (!naxui_image_decode(path, &decoded)) return 0;
    if (decoded.width <= 0 || decoded.height <= 0 || !decoded.rgba) {
        naxui_image_release(&decoded);
        return 0;
    }
    count = (size_t) decoded.width * (size_t) decoded.height;
    if (count == 0 || count > NAXUI_SOFT_IMAGE_MAX_PIXELS ||
        count > (SIZE_MAX / sizeof(unsigned int))) {
        naxui_image_release(&decoded);
        return 0;
    }
    copy = (unsigned int *) malloc(count * sizeof(unsigned int));
    if (!copy) {
        naxui_image_release(&decoded);
        return 0;
    }
    for (i = 0; i < count; ++i) {
        unsigned int a = decoded.rgba[i * 4 + 3];
        unsigned int r = (unsigned int) decoded.rgba[i * 4 + 0] * a / 255U;
        unsigned int g = (unsigned int) decoded.rgba[i * 4 + 1] * a / 255U;
        unsigned int b = (unsigned int) decoded.rgba[i * 4 + 2] * a / 255U;
        copy[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
    *pixels = copy;
    *width = decoded.width;
    *height = decoded.height;
    naxui_image_release(&decoded);
    return 1;
}

void naxui_soft_image_free(unsigned int *pixels) {
    free(pixels);
}

int naxui_image_retain(naxui_image_t *image) {
    naxui_image_cache_entry_t *entry;
    if (!image || image->owned || !image->rgba || !image->cache_entry) return 0;
    entry = (naxui_image_cache_entry_t *) image->cache_entry;
    entry->refs += 1;
    image->retained += 1;
    return 1;
}

void naxui_image_release(naxui_image_t *image) {
    if (!image) return;
    if (image->owned) {
        if (image->rgba) stbi_image_free((void *) image->rgba);
    } else if (image->cache_entry && image->retained > 0) {
        naxui_image_cache_entry_t *entry =
            (naxui_image_cache_entry_t *) image->cache_entry;
        int held = image->retained;
        if (held > entry->refs) held = entry->refs;
        entry->refs -= held;
        image->retained = 0;
        if (entry->refs == 0) {
            if (!entry->active) {
                image_cache_detach(entry);
            } else {
                image_cache_trim(0);
            }
        }
    }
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
        naxui_image_cache_entry_t *entry = image_cache_lru_unreferenced();
        if (!entry) entry = image_cache_lru_any();
        if (!entry) break;
        image_cache_detach(entry);
    }
}

void naxui_image_cache_clear(void) {
    for (;;) {
        naxui_image_cache_entry_t *entry = image_cache_lru_any();
        if (!entry) break;
        image_cache_detach(entry);
    }
    g_cache_tick = 0;
    g_cache_hits = 0;
    g_cache_misses = 0;
    g_cache_evictions = 0;
    g_cache_failures = 0;
    g_cache_transient = 0;
}

int naxui_image_cache_check(void) {
    int changed = 0;
    for (int i = 0; i < NAXUI_IMAGE_TRACKED_ASSETS; ++i) {
        image_asset_t *asset = &g_assets[i];
        naxui_image_identity_t now;
        if (!asset->used) continue;
        if (!image_identity_read(asset->path, &now)) {
            memset(&now, 0, sizeof(now));
        }
        if (naxui_image_identity_same(&asset->identity, &now)) continue;
        (void) image_cache_find(asset->path, &now);
        asset->identity = now;
        image_asset_bump();
        changed += 1;
    }
    return changed;
}

void naxui_image_cache_stats(naxui_image_cache_stats_t *out) {
    int pinned = 0;
    if (!out) return;
    for (naxui_image_cache_entry_t *entry = g_entries; entry;
         entry = entry->next) {
        if (entry->active && entry->refs > 0) pinned += 1;
    }
    out->hits = g_cache_hits;
    out->misses = g_cache_misses;
    out->evictions = g_cache_evictions;
    out->failures = g_cache_failures;
    out->transient_decodes = g_cache_transient;
    out->entries = g_cache_count;
    out->bytes = g_cache_bytes;
    out->max_entries = g_cache_limit_entries;
    out->max_bytes = g_cache_limit_bytes;
    out->pinned_entries = pinned;
    out->retired_entries = g_retired_count;
    out->retired_bytes = g_retired_bytes;
}
