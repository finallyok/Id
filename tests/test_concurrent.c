/**
 * test_concurrent.c — Concurrent allocation tests for bitmap ID allocator.
 *
 * Spawns 8 threads allocating from normal/reserved ranges until exhaustion.
 * Verifies no duplicates and correct totals.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define NUM_THREADS 8
#define MAX_IDS 1024

typedef struct {
    idBitMap *alloc;
    int       isReserve;
    int       ids[MAX_IDS];
    int       count;
} thread_arg_t;

static void *alloc_thread(void *arg)
{
    thread_arg_t *ta = (thread_arg_t *)arg;
    ta->count = 0;

    while (1) {
        int id = idAlloc(ta->alloc, ta->isReserve);
        if (id == -1)
            break;
        assert(ta->count < MAX_IDS);
        ta->ids[ta->count++] = id;
    }

    return NULL;
}

static void test_concurrent_normal(void)
{
    idBitMap alloc;
    int N = 200, M = 20;
    int ret = idAllocInit(&alloc, N, M);
    assert(ret == 0);

    int expected_normal = N - M; /* IDs in [M+1, N] */

    pthread_t threads[NUM_THREADS];
    thread_arg_t args[NUM_THREADS];

    for (int i = 0; i < NUM_THREADS; i++) {
        args[i].alloc = &alloc;
        args[i].isReserve = 0;
        args[i].count = 0;
        pthread_create(&threads[i], NULL, alloc_thread, &args[i]);
    }

    for (int i = 0; i < NUM_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }

    /* Collect all IDs and verify no duplicates */
    int total = 0;
    unsigned char seen[201] = {0};
    for (int t = 0; t < NUM_THREADS; t++) {
        for (int j = 0; j < args[t].count; j++) {
            int id = args[t].ids[j];
            assert(id >= M + 1 && id <= N);
            assert(seen[id] == 0); /* No duplicate */
            seen[id] = 1;
            total++;
        }
    }

    assert(total == expected_normal);

    free(alloc.bitmap);
    printf("  PASS: concurrent normal allocation (%d IDs, no duplicates)\n", total);
}

static void test_concurrent_reserved(void)
{
    idBitMap alloc;
    int N = 200, M = 20;
    int ret = idAllocInit(&alloc, N, M);
    assert(ret == 0);

    int expected_reserved = M + 1; /* IDs in [0, M] */

    pthread_t threads[NUM_THREADS];
    thread_arg_t args[NUM_THREADS];

    for (int i = 0; i < NUM_THREADS; i++) {
        args[i].alloc = &alloc;
        args[i].isReserve = 1;
        args[i].count = 0;
        pthread_create(&threads[i], NULL, alloc_thread, &args[i]);
    }

    for (int i = 0; i < NUM_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }

    /* Collect all IDs and verify no duplicates */
    int total = 0;
    unsigned char seen[201] = {0};
    for (int t = 0; t < NUM_THREADS; t++) {
        for (int j = 0; j < args[t].count; j++) {
            int id = args[t].ids[j];
            assert(id >= 0 && id <= M);
            assert(seen[id] == 0); /* No duplicate */
            seen[id] = 1;
            total++;
        }
    }

    assert(total == expected_reserved);

    free(alloc.bitmap);
    printf("  PASS: concurrent reserved allocation (%d IDs, no duplicates)\n", total);
}

int main(void)
{
    printf("=== test_concurrent ===\n");
    test_concurrent_normal();
    test_concurrent_reserved();
    printf("=== ALL PASSED ===\n");
    return 0;
}
