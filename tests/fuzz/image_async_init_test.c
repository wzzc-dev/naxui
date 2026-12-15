// Concurrent first-use regression test for the async image worker.
//
// The first ensure is forced to fail, then all threads race the retry through
// prefetch. A correct one-time init creates exactly one worker and queues every
// request; an unsynchronized implementation can double-initialize the mutex or
// create multiple workers.

#define _POSIX_C_SOURCE 200809L

#include "image.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define TEST_THREADS 12
#define TEST_PATH_CAP 512

static pthread_barrier_t g_barrier;
static _Atomic int g_errors;
static char g_paths[TEST_THREADS][TEST_PATH_CAP];

static void sleep_ms(int ms) {
    struct timespec pause;
    pause.tv_sec = ms / 1000;
    pause.tv_nsec = (long) (ms % 1000) * 1000000L;
    nanosleep(&pause, NULL);
}

static void fail(const char *message) {
    fprintf(stderr, "FAIL %s\n", message);
    atomic_fetch_add_explicit(&g_errors, 1, memory_order_relaxed);
}

static void *prefetch_thread(void *argument) {
    int index = (int) (intptr_t) argument;
    uint64_t id;
    pthread_barrier_wait(&g_barrier);
    id = naxui_image_prefetch(g_paths[index], 1);
    if (id == 0) fail("concurrent prefetch id");
    return NULL;
}

int main(void) {
    pthread_t threads[TEST_THREADS];
    naxui_image_async_stats_t stats;

    naxui_image_async_test_fail_next_init(1);
    if (naxui_image_prefetch("/tmp/naxui-init-retry-missing.png", 1) != 0)
        fail("forced init failure returned an id");
    if (naxui_image_async_test_worker_creations() != 0)
        fail("worker created after forced failure");

    for (int i = 0; i < TEST_THREADS; ++i) {
        snprintf(g_paths[i], sizeof(g_paths[i]),
                 "/tmp/naxui-init-race-%d-missing.png", i);
    }
    if (pthread_barrier_init(&g_barrier, NULL, TEST_THREADS) != 0) {
        fprintf(stderr, "image-async-init: barrier init failed\n");
        return 2;
    }
    for (int i = 0; i < TEST_THREADS; ++i) {
        if (pthread_create(&threads[i], NULL, prefetch_thread,
                           (void *) (intptr_t) i) != 0) {
            fprintf(stderr, "image-async-init: thread creation failed\n");
            return 2;
        }
    }
    for (int i = 0; i < TEST_THREADS; ++i) pthread_join(threads[i], NULL);
    pthread_barrier_destroy(&g_barrier);

    if (naxui_image_async_test_worker_creations() != 1)
        fail("worker initialized more than once");
    if (!naxui_image_async_wait_idle(5000))
        fail("async image queue did not drain");
    naxui_image_async_stats(&stats);
    if (stats.rejected < 1) fail("forced init failure was not counted");
    if (stats.max_jobs != 16) fail("unexpected request limit");
    if (!naxui_image_async_set_wakeup(NULL, NULL))
        fail("wakeup unregister after concurrent init");
    naxui_image_async_clear();
    while (!naxui_image_async_wait_idle(0)) sleep_ms(1);

    if (atomic_load_explicit(&g_errors, memory_order_relaxed) != 0) {
        fprintf(stderr, "%d image async init check(s) failed\n",
                atomic_load_explicit(&g_errors, memory_order_relaxed));
        return 1;
    }
    printf("image-async-init: all checks passed\n");
    return 0;
}
