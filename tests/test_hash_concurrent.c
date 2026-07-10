/**
 * test_hash_concurrent.c — Concurrent stress tests for ID hash lookup.
 *
 * Property 8: Concurrent Insert/Lookup Correctness
 * Validates: Requirements 7.1, 7.2, 7.3, 7.4
 *
 * Runs 50 iterations with 2-16 threads (randomized thread count per iteration).
 * Verifies no lost entries, no duplicates, no data corruption.
 */
#include "../idHashLookup.h"
#include <pthread.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONCURRENT_ITERATIONS 50
#define MAX_THREADS           16
#define IDS_PER_THREAD        100

/* Simple random helpers (same as test_properties.c) */
static unsigned int g_seed;

static void pbt_srand(unsigned int seed) { g_seed = seed; }

static unsigned int pbt_rand(void)
{
    g_seed = g_seed * 1103515245 + 12345;
    return (g_seed >> 16) & 0x7fff;
}

static int rand_range(int lo, int hi)
{
    if (lo >= hi) return lo;
    return lo + (int)(pbt_rand() % (unsigned int)(hi - lo + 1));
}

/* ============================================================
 * Test 1: Concurrent insert/lookup
 *
 * Each thread inserts its own batch of unique IDs [t*100, t*100+99].
 * After all inserts complete (join), all threads look up all IDs.
 * Verify: every inserted ID is found, no NULL returns, pointer matches.
 * Uses bits=8 (256 buckets) and obj_size=sizeof(int).
 * ============================================================ */

typedef struct {
    idHashTable   *ht;
    int            thread_id;
    int            num_threads;
    void         **all_ptrs;    /* shared array: all_ptrs[id] = ptr from insert */
} insert_lookup_arg_t;

static void *insert_thread(void *arg)
{
    insert_lookup_arg_t *a = (insert_lookup_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        void *obj = idHashInsert(a->ht, id);
        assert(obj != NULL);
        /* Store the ID value into the object for later verification */
        *(int *)obj = (int)id;
        a->all_ptrs[id] = obj;
    }

    return NULL;
}

static void *lookup_thread(void *arg)
{
    insert_lookup_arg_t *a = (insert_lookup_arg_t *)arg;
    int total_ids = a->num_threads * IDS_PER_THREAD;

    for (int i = 0; i < total_ids; i++) {
        unsigned long id = (unsigned long)i;
        void *obj = idHashLookup(a->ht, id);
        assert(obj != NULL);
        /* Verify pointer matches original and data is intact */
        assert(obj == a->all_ptrs[id]);
        assert(*(int *)obj == (int)id);
    }

    return NULL;
}

static void test_concurrent_insert_lookup(void)
{
    printf("  Test 1: Concurrent insert/lookup (%d iterations, 2-%d threads)...\n",
           CONCURRENT_ITERATIONS, MAX_THREADS);

    for (int iter = 0; iter < CONCURRENT_ITERATIONS; iter++) {
        int num_threads = rand_range(2, MAX_THREADS);

        idHashTable ht;
        int ret = idHashInit(&ht, 8, sizeof(int)); /* 256 buckets */
        assert(ret == 0);

        int total_ids = num_threads * IDS_PER_THREAD;
        void **all_ptrs = (void **)calloc((size_t)total_ids, sizeof(void *));
        assert(all_ptrs != NULL);

        pthread_t threads[MAX_THREADS];
        insert_lookup_arg_t args[MAX_THREADS];

        /* Phase 1: All threads insert their unique IDs concurrently */
        for (int t = 0; t < num_threads; t++) {
            args[t].ht = &ht;
            args[t].thread_id = t;
            args[t].num_threads = num_threads;
            args[t].all_ptrs = all_ptrs;
            pthread_create(&threads[t], NULL, insert_thread, &args[t]);
        }

        for (int t = 0; t < num_threads; t++) {
            pthread_join(threads[t], NULL);
        }

        /* Phase 2: All threads look up all IDs concurrently */
        for (int t = 0; t < num_threads; t++) {
            pthread_create(&threads[t], NULL, lookup_thread, &args[t]);
        }

        for (int t = 0; t < num_threads; t++) {
            pthread_join(threads[t], NULL);
        }

        free(all_ptrs);
        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Test 2: Concurrent mixed operations (insert/remove/lookup)
 *
 * Phase 1: All threads insert unique IDs concurrently.
 * Phase 2: Half the threads remove their IDs while other half looks them up.
 * After all operations: only un-removed IDs remain.
 * Uses bits=6 (64 buckets) to force more contention.
 * ============================================================ */

typedef struct {
    idHashTable   *ht;
    int            thread_id;
    int            num_threads;
    void         **all_ptrs;       /* shared: all_ptrs[id] = ptr from insert */
    int            should_remove;  /* 1 if this thread removes its IDs in phase 2 */
} mixed_ops_arg_t;

static void *mixed_insert_thread(void *arg)
{
    mixed_ops_arg_t *a = (mixed_ops_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        void *obj = idHashInsert(a->ht, id);
        assert(obj != NULL);
        *(int *)obj = (int)id;
        a->all_ptrs[id] = obj;
    }

    return NULL;
}

static void *mixed_remove_thread(void *arg)
{
    mixed_ops_arg_t *a = (mixed_ops_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        int ret = idHashRemove(a->ht, id);
        assert(ret == 0);
    }

    return NULL;
}

static void *mixed_lookup_thread(void *arg)
{
    mixed_ops_arg_t *a = (mixed_ops_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    /* Look up our own IDs — they should still be present (we're not removing) */
    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        void *obj = idHashLookup(a->ht, id);
        /* Our IDs should always be found since we're not removing them */
        assert(obj != NULL);
        assert(*(int *)obj == (int)id);
    }

    return NULL;
}

static void test_concurrent_mixed_ops(void)
{
    printf("  Test 2: Concurrent mixed ops (%d iterations, 2-%d threads)...\n",
           CONCURRENT_ITERATIONS, MAX_THREADS);

    for (int iter = 0; iter < CONCURRENT_ITERATIONS; iter++) {
        int num_threads = rand_range(2, MAX_THREADS);
        /* Ensure at least 2 threads so we have removers and lookers */
        if (num_threads < 2) num_threads = 2;

        idHashTable ht;
        int ret = idHashInit(&ht, 6, sizeof(int)); /* 64 buckets, more contention */
        assert(ret == 0);

        int total_ids = num_threads * IDS_PER_THREAD;
        void **all_ptrs = (void **)calloc((size_t)total_ids, sizeof(void *));
        assert(all_ptrs != NULL);

        pthread_t threads[MAX_THREADS];
        mixed_ops_arg_t args[MAX_THREADS];

        /* Phase 1: All threads insert their unique IDs concurrently */
        for (int t = 0; t < num_threads; t++) {
            args[t].ht = &ht;
            args[t].thread_id = t;
            args[t].num_threads = num_threads;
            args[t].all_ptrs = all_ptrs;
            args[t].should_remove = (t < num_threads / 2) ? 1 : 0;
            pthread_create(&threads[t], NULL, mixed_insert_thread, &args[t]);
        }

        for (int t = 0; t < num_threads; t++) {
            pthread_join(threads[t], NULL);
        }

        /* Phase 2: First half removes their IDs, second half looks up their own IDs */
        for (int t = 0; t < num_threads; t++) {
            if (args[t].should_remove) {
                pthread_create(&threads[t], NULL, mixed_remove_thread, &args[t]);
            } else {
                pthread_create(&threads[t], NULL, mixed_lookup_thread, &args[t]);
            }
        }

        for (int t = 0; t < num_threads; t++) {
            pthread_join(threads[t], NULL);
        }

        /* Verify: removed IDs should be gone, non-removed IDs should remain */
        for (int t = 0; t < num_threads; t++) {
            int base = t * IDS_PER_THREAD;
            for (int i = 0; i < IDS_PER_THREAD; i++) {
                unsigned long id = (unsigned long)(base + i);
                void *obj = idHashLookup(&ht, id);
                if (args[t].should_remove) {
                    /* This thread's IDs were removed */
                    assert(obj == NULL);
                } else {
                    /* This thread's IDs should still be present */
                    assert(obj != NULL);
                    assert(*(int *)obj == (int)id);
                }
            }
        }

        free(all_ptrs);
        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================ */

int main(void)
{
    pbt_srand(54321);

    printf("=== test_hash_concurrent ===\n");
    test_concurrent_insert_lookup();
    test_concurrent_mixed_ops();
    printf("=== ALL PASSED ===\n");
    return 0;
}
