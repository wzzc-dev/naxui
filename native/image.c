#define _POSIX_C_SOURCE 200809L

#include "image.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <errno.h>
#include <pthread.h>
#include <time.h>
#endif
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
#define NAXUI_IMAGE_PATH NAXUI_IMAGE_PATH_MAX
#define NAXUI_IMAGE_ASYNC_JOBS 16

typedef struct naxui_image_cache_entry_t {
    char path[NAXUI_IMAGE_PATH];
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
    int notified;
    int cancel;
    int suppress;
    char path[NAXUI_IMAGE_PATH];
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
static unsigned long g_jobs_rejected;

#if defined(_WIN32)
typedef CRITICAL_SECTION image_mutex_t;
typedef CONDITION_VARIABLE image_cond_t;
typedef HANDLE image_thread_t;
static image_mutex_t g_job_lock;
static image_cond_t g_job_cond;
static image_thread_t g_worker_thread;
#else
typedef pthread_mutex_t image_mutex_t;
typedef pthread_cond_t image_cond_t;
typedef pthread_t image_thread_t;
static image_mutex_t g_job_lock;
static image_cond_t g_job_cond;
static image_thread_t g_worker_thread;
#endif
static int g_job_async_init;
static int g_worker_started;
static int g_worker_stop;
static naxui_image_async_wakeup_fn g_wakeup_fn;
static void *g_wakeup_user;
static int g_wakeup_active;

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
    if (!wakeup) return;
    g_wakeup_active += 1;
    image_job_unlock();
    wakeup(wakeup_user);
    image_job_lock();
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
    for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
        image_job_t *job = &g_jobs[i];
        if (job->state != IMAGE_JOB_EMPTY && strcmp(job->path, path) == 0)
            return job;
    }
    return NULL;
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
    if (!out || !path || !path[0]) return 0;
    memset(out, 0, sizeof(*out));
    pixels = stbi_load(path, &width, &height, &channels, 4);
    if (!pixels || width < 1 || height < 1 ||
        !image_byte_size(width, height, &bytes)) {
        stbi_image_free(pixels);
        return 0;
    }
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    out->owned = 1;
    return 1;
}

static void image_async_shutdown(void);

static int image_async_ensure(void) {
    if (g_job_async_init) return 1;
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
    g_job_async_init = 1;
    g_worker_started = 1;
#if defined(_WIN32)
    atexit(image_async_shutdown);
#endif
    return 1;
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
            job->state = IMAGE_JOB_READY;
            g_jobs_completed += 1;
            wake = 1;
        } else {
            job->state = IMAGE_JOB_FAILED;
            g_jobs_failed += 1;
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
    if (!g_job_async_init) return;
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
    g_job_async_init = 0;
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

static naxui_image_cache_entry_t *image_cache_find(const char *path) {
    for (naxui_image_cache_entry_t *entry = g_entries; entry;
         entry = entry->next) {
        if (entry->active && strcmp(entry->path, path) == 0) return entry;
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

static int image_cache_store(const char *path, unsigned char *pixels,
                             int width, int height, size_t bytes) {
    naxui_image_cache_entry_t *entry;
    if (g_cache_limit_entries <= 0 || bytes > g_cache_limit_bytes) return 0;
    image_cache_trim(bytes);
    if (g_cache_count >= g_cache_limit_entries ||
        g_cache_bytes > g_cache_limit_bytes ||
        bytes > g_cache_limit_bytes - g_cache_bytes) {
        return 0;
    }
    entry = (naxui_image_cache_entry_t *) calloc(1, sizeof(*entry));
    if (!entry) return 0;
    snprintf(entry->path, sizeof(entry->path), "%s", path);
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

static int image_cache_borrow(const char *path, naxui_image_t *out) {
    naxui_image_cache_entry_t *entry;
    if (!out || !path) return 0;
    entry = image_cache_find(path);
    if (!entry) return 0;
    entry->last_used = ++g_cache_tick;
    memset(out, 0, sizeof(*out));
    out->width = entry->width;
    out->height = entry->height;
    out->rgba = entry->rgba;
    out->owned = 0;
    out->cache_entry = entry;
    g_cache_hits += 1;
    return 1;
}

static int image_cache_adopt(const char *path, unsigned char *pixels,
                             int width, int height, naxui_image_t *out) {
    size_t bytes = 0;
    if (!out || !pixels || !image_byte_size(width, height, &bytes)) return 0;
    memset(out, 0, sizeof(*out));
    out->width = width;
    out->height = height;
    out->rgba = pixels;
    if (image_cache_store(path, pixels, width, height, bytes)) {
        out->owned = 0;
        out->cache_entry = image_cache_find(path);
    } else {
        out->owned = 1;
    }
    return 1;
}

uint64_t naxui_image_prefetch(const char *path, int priority) {
    image_job_t *job;
    uint64_t id;
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return 0;
    if (!image_async_ensure()) {
        g_jobs_rejected += 1;
        return 0;
    }
    image_job_lock();
    job = image_job_find_path_locked(path);
    if (job) {
        if (job->state == IMAGE_JOB_CANCELLED) {
            image_job_clear_locked(job);
            job = NULL;
        } else if (job->state == IMAGE_JOB_FAILED) {
            image_job_unlock();
            return 0;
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
            g_jobs_rejected += 1;
            image_job_unlock();
            return 0;
        }
    }
    job = image_job_empty_locked();
    if (!job) {
        g_jobs_rejected += 1;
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
    job->notified = 0;
    job->cancel = 0;
    job->suppress = 0;
    snprintf(job->path, sizeof(job->path), "%s", path);
    g_jobs_queued += 1;
    image_job_signal();
    image_job_unlock();
    return id;
}

int naxui_image_async_set_wakeup(naxui_image_async_wakeup_fn fn, void *user) {
    if (!image_async_ensure()) return 0;
    image_job_lock();
    g_wakeup_fn = NULL;
    g_wakeup_user = NULL;
    while (g_wakeup_active > 0) {
        if (!image_job_wait_locked(-1)) break;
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
    uint64_t request_id;
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return -1;
    if (image_async_ensure()) {
        image_job_lock();
        for (int i = 0; i < NAXUI_IMAGE_ASYNC_JOBS; ++i) {
            job = &g_jobs[i];
            if (job->state == IMAGE_JOB_READY &&
                strcmp(job->path, path) == 0) {
                ready = job->result;
                memset(&job->result, 0, sizeof(job->result));
                image_job_clear_locked(job);
                image_job_unlock();
                if (image_cache_adopt(path, (unsigned char *) ready.rgba,
                                      ready.width, ready.height, out)) {
                    return 1;
                }
                naxui_image_release(&ready);
                return -1;
            }
            if (job->state == IMAGE_JOB_FAILED &&
                strcmp(job->path, path) == 0) {
                image_job_unlock();
                return -1;
            }
            if (job->state == IMAGE_JOB_CANCELLED &&
                strcmp(job->path, path) == 0) {
                image_job_clear_locked(job);
                continue;
            }
            if ((job->state == IMAGE_JOB_QUEUED ||
                 job->state == IMAGE_JOB_RUNNING) &&
                strcmp(job->path, path) == 0) {
                image_job_unlock();
                return 0;
            }
        }
        image_job_unlock();
    }
    if (image_cache_borrow(path, out)) return 1;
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
    out->rejected = g_jobs_rejected;
    out->max_jobs = g_job_limit;
    image_job_unlock();
}

int naxui_image_decode(const char *path, naxui_image_t *out) {
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char *pixels;

    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!path || !path[0] || strlen(path) >= NAXUI_IMAGE_PATH) return 0;

    naxui_image_cache_entry_t *cached = image_cache_find(path);
    if (cached) {
        cached->last_used = ++g_cache_tick;
        out->width = cached->width;
        out->height = cached->height;
        out->rgba = cached->rgba;
        out->owned = 0;
        out->cache_entry = cached;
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
        out->cache_entry = image_cache_find(path);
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
