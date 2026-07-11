/**
 * test_hash_concurrent.c — Concurrent stress tests for ID hash lookup (liburcu).
 *
 * Validates: Requirements 7.1, 7.2, 7.3, 7.4
 *
 * Runs 50 iterations with 2-16 threads (randomized thread count per iteration).
 * Verifies no lost entries, no duplicates, no data corruption.
 * All threads register/unregister with RCU; lookups use rcu_read_lock.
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

/* Simple random helpers */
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
 * ============================================================ */

typedef struct {
    idHashTable   *ht;
    int            thread_id;
    int            num_threads;
    void         **all_ptrs;
} insert_lookup_arg_t;

static void *insert_thread(void *arg)
{
    insert_lookup_arg_t *a = (insert_lookup_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    idHashThreadRegister();

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        void *obj = idHashInsert(a->ht, id);
        assert(obj != NULL);
        *(int *)obj = (int)id;
        a->all_ptrs[id] = obj;
    }

    idHashThreadUnregister();
    return NULL;
}

static void *lookup_thread(void *arg)
{
    insert_lookup_arg_t *a = (insert_lookup_arg_t *)arg;
    int total_ids = a->num_threads * IDS_PER_THREAD;

    idHashThreadRegister();
    idHashReadLock();

    for (int i = 0; i < total_ids; i++) {
        unsigned long id = (unsigned long)i;
        void *obj = idHashLookup(a->ht, id);
        assert(obj != NULL);
        assert(obj == a->all_ptrs[id]);
        assert(*(int *)obj == (int)id);
    }

    idHashReadUnlock();
    idHashThreadUnregister();
    return NULL;
}

static void test_concurrent_insert_lookup(void)
{
    printf("  Test 1: Concurrent insert/lookup (%d iterations, 2-%d threads)...\n",
           CONCURRENT_ITERATIONS, MAX_THREADS);

    for (int iter = 0; iter < CONCURRENT_ITERATIONS; iter++) {
        int num_threads = rand_range(2, MAX_THREADS);

        idHashTable ht;
        int ret = idHashInit(&ht, 8, sizeof(int));
        assert(ret == 0);

        int total_ids = num_threads * IDS_PER_THREAD;
        void **all_ptrs = (void **)calloc((size_t)total_ids, sizeof(void *));
        assert(all_ptrs != NULL);

        pthread_t threads[MAX_THREADS];
        insert_lookup_arg_t args[MAX_THREADS];

        /* Phase 1: All threads insert concurrently */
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

        /* Phase 2: All threads lookup concurrently */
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
 * ============================================================ */

typedef struct {
    idHashTable   *ht;
    int            thread_id;
    int            num_threads;
    void         **all_ptrs;
    int            should_remove;
} mixed_ops_arg_t;

static void *mixed_insert_thread(void *arg)
{
    mixed_ops_arg_t *a = (mixed_ops_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    idHashThreadRegister();

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        void *obj = idHashInsert(a->ht, id);
        assert(obj != NULL);
        *(int *)obj = (int)id;
        a->all_ptrs[id] = obj;
    }

    idHashThreadUnregister();
    return NULL;
}

static void *mixed_remove_thread(void *arg)
{
    mixed_ops_arg_t *a = (mixed_ops_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    idHashThreadRegister();

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        int ret = idHashRemove(a->ht, id);
        assert(ret == 0);
    }

    idHashThreadUnregister();
    return NULL;
}

static void *mixed_lookup_thread(void *arg)
{
    mixed_ops_arg_t *a = (mixed_ops_arg_t *)arg;
    int base = a->thread_id * IDS_PER_THREAD;

    idHashThreadRegister();
    idHashReadLock();

    for (int i = 0; i < IDS_PER_THREAD; i++) {
        unsigned long id = (unsigned long)(base + i);
        void *obj = idHashLookup(a->ht, id);
        assert(obj != NULL);
        assert(*(int *)obj == (int)id);
    }

    idHashReadUnlock();
    idHashThreadUnregister();
    return NULL;
}

static void test_concurrent_mixed_ops(void)
{
    printf("  Test 2: Concurrent mixed ops (%d iterations, 2-%d threads)...\n",
           CONCURRENT_ITERATIONS, MAX_THREADS);

    for (int iter = 0; iter < CONCURRENT_ITERATIONS; iter++) {
        int num_threads = rand_range(2, MAX_THREADS);
        if (num_threads < 2) num_threads = 2;

        idHashTable ht;
        int ret = idHashInit(&ht, 6, sizeof(int));
        assert(ret == 0);

        int total_ids = num_threads * IDS_PER_THREAD;
        void **all_ptrs = (void **)calloc((size_t)total_ids, sizeof(void *));
        assert(all_ptrs != NULL);

        pthread_t threads[MAX_THREADS];
        mixed_ops_arg_t args[MAX_THREADS];

        /* Phase 1: All threads insert concurrently */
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

        /* Phase 2: First half removes, second half looks up their own IDs */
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

        /* Final verification from main thread */
        idHashReadLock();
        for (int t = 0; t < num_threads; t++) {
            int base = t * IDS_PER_THREAD;
            for (int i = 0; i < IDS_PER_THREAD; i++) {
                unsigned long id = (unsigned long)(base + i);
                void *obj = idHashLookup(&ht, id);
                if (args[t].should_remove) {
                    assert(obj == NULL);
                } else {
                    assert(obj != NULL);
                    assert(*(int *)obj == (int)id);
                }
            }
        }
        idHashReadUnlock();

        free(all_ptrs);
        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

int main(void)
{
    idHashThreadRegister();
    pbt_srand(54321);

    printf("=== test_hash_concurrent ===\n");
    test_concurrent_insert_lookup();
    test_concurrent_mixed_ops();
    printf("=== ALL PASSED ===\n");

    idHashThreadUnregister();
    return 0;
}
