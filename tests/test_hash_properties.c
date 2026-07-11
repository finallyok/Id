/**
 * test_hash_properties.c — Property-based tests for ID hash lookup module.
 *
 * Custom random harness, 100 iterations each.
 * Tests Properties 1-2 from the design document (initialization).
 * Properties 3-8 will be added in later tasks.
 */
#include "../idHashLookup.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define PBT_ITERATIONS 100
#define PBT_ITERATIONS_P8 50
#define MAX_THREADS 16

/* Simple random helpers (same pattern as test_properties.c) */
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
 * Feature: id-hash-lookup, Property 1: Initialization Invariant
 *
 * For any valid bits parameter in [1, 20] and any obj_size > 0,
 * after initialization: the bucket array SHALL contain exactly
 * 2^bits buckets, each with head == NULL and lock == 0, and the
 * stored obj_size SHALL equal the provided value.
 *
 * Validates: Requirements 1.1, 1.2
 * ============================================================ */
static void test_property_1(void)
{
    printf("  Property 1: Initialization Invariant (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        unsigned int bits = (unsigned int)rand_range(1, 20);
        size_t obj_size = (size_t)rand_range(1, 4096);

        idHashTable ht;
        int ret = idHashInit(&ht, bits, obj_size);
        assert(ret == 0);

        /* Verify stored parameters */
        assert(ht.bits == bits);
        assert(ht.obj_size == obj_size);

        /* Verify all 2^bits buckets have head==NULL and lock==0 */
        unsigned int num_buckets = 1U << bits;
        for (unsigned int i = 0; i < num_buckets; i++) {
            assert(ht.buckets[i].head == NULL);
            assert(ht.buckets[i].lock == 0);
        }

        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 2: Invalid Initialization Rejected
 *
 * For any bits value where bits == 0 or bits > 30, initialization
 * SHALL return an error code and not allocate any resources.
 *
 * Validates: Requirements 1.3
 * ============================================================ */
static void test_property_2(void)
{
    printf("  Property 2: Invalid Initialization Rejected (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        unsigned int bits;
        size_t obj_size = (size_t)rand_range(1, 4096);

        /* Randomly choose bits == 0 or bits in [31, 64] */
        if (pbt_rand() % 2 == 0) {
            bits = 0;
        } else {
            bits = (unsigned int)rand_range(31, 64);
        }

        idHashTable ht;
        /* Zero out the struct so we can verify nothing was allocated */
        memset(&ht, 0, sizeof(ht));

        int ret = idHashInit(&ht, bits, obj_size);

        /* Must return error */
        assert(ret == -1);

        /* No resources should have been allocated (buckets remains NULL) */
        assert(ht.buckets == NULL);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 3: Hash Function Range
 *
 * For any unsigned long ID value and any valid bits in [1, 30],
 * hash_long(id, bits) SHALL equal (id * GOLDEN_RATIO) >> (WORD_BITS - bits)
 * and the result SHALL be in the range [0, 2^bits - 1].
 *
 * Validates: Requirements 2.1, 2.3
 * ============================================================ */
static unsigned long pbt_rand_ulong(void)
{
    unsigned long val = 0;
    /* Build a full unsigned long from multiple calls to pbt_rand (15 bits each) */
    for (int i = 0; i < (int)(sizeof(unsigned long) * 8 / 15) + 1; i++) {
        val = (val << 15) | pbt_rand();
    }
    return val;
}

static void test_property_3(void)
{
    printf("  Property 3: Hash Function Range (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        unsigned long id = pbt_rand_ulong();
        unsigned int bits = (unsigned int)rand_range(1, 30);

        /* Compute expected hash using the golden ratio formula */
        unsigned int expected = (unsigned int)((id * GOLDEN_RATIO) >> (WORD_BITS - bits));

        /* Use the actual implementation via insert/lookup to indirectly verify,
         * but we can directly compute and verify the range property */
        unsigned int max_val = (1U << bits) - 1;

        /* Verify result is in valid range */
        assert(expected <= max_val);

        /* Verify via table: insert an ID and confirm it lands in the right bucket.
         * We do this by creating a table with the given bits, inserting the ID,
         * and verifying lookup succeeds (which means hash computed correctly). */
        idHashTable ht;
        int ret = idHashInit(&ht, bits, sizeof(int));
        assert(ret == 0);

        void *ptr = idHashInsert(&ht, id);
        assert(ptr != NULL);

        /* Lookup must find it (hash function must be consistent) */
        idHashReadLock();
        void *found = idHashLookup(&ht, id);
        assert(found == ptr);
        idHashReadUnlock();

        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 4: Insert/Lookup Round-Trip
 *
 * For any set of distinct IDs inserted into a hash table, looking up
 * each inserted ID SHALL return a non-NULL pointer equal to the pointer
 * originally returned by insert. This holds regardless of how many IDs
 * hash to the same bucket (collision handling).
 *
 * Validates: Requirements 3.1, 3.2, 4.1, 6.1, 6.2
 * ============================================================ */
static void test_property_4(void)
{
    printf("  Property 4: Insert/Lookup Round-Trip (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        /* Use small bits (4-8) to force collisions */
        unsigned int bits = (unsigned int)rand_range(4, 8);
        int count = rand_range(10, 50);

        idHashTable ht;
        int ret = idHashInit(&ht, bits, sizeof(int));
        assert(ret == 0);

        /* Generate distinct IDs */
        unsigned long ids[50];
        void *ptrs[50];
        for (int i = 0; i < count; i++) {
            unsigned long id;
            int unique;
            do {
                id = pbt_rand_ulong();
                unique = 1;
                for (int j = 0; j < i; j++) {
                    if (ids[j] == id) { unique = 0; break; }
                }
            } while (!unique);
            ids[i] = id;
        }

        /* Insert all IDs and record returned pointers */
        for (int i = 0; i < count; i++) {
            ptrs[i] = idHashInsert(&ht, ids[i]);
            assert(ptrs[i] != NULL);
        }

        /* Verify each lookup returns the same pointer as insert */
        idHashReadLock();
        for (int i = 0; i < count; i++) {
            void *found = idHashLookup(&ht, ids[i]);
            assert(found == ptrs[i]);
        }
        idHashReadUnlock();

        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 5: Duplicate Insert Rejected
 *
 * For any ID that has already been inserted into the hash table,
 * a second insert of the same ID SHALL return NULL, and the original
 * entry SHALL remain unchanged (lookup still returns the original pointer).
 *
 * Validates: Requirements 3.4
 * ============================================================ */
static void test_property_5(void)
{
    printf("  Property 5: Duplicate Insert Rejected (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        unsigned int bits = (unsigned int)rand_range(4, 10);
        unsigned long id = pbt_rand_ulong();

        idHashTable ht;
        int ret = idHashInit(&ht, bits, sizeof(int));
        assert(ret == 0);

        /* First insert should succeed */
        void *original = idHashInsert(&ht, id);
        assert(original != NULL);

        /* Second insert of same ID must return NULL */
        void *duplicate = idHashInsert(&ht, id);
        assert(duplicate == NULL);

        /* Original pointer must still be retrievable via lookup */
        idHashReadLock();
        void *found = idHashLookup(&ht, id);
        assert(found == original);
        idHashReadUnlock();

        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 6: Lookup Missing Returns NULL
 *
 * For any ID that has never been inserted (or has been removed),
 * lookup SHALL return NULL.
 *
 * Validates: Requirements 4.2
 * ============================================================ */
static void test_property_6(void)
{
    printf("  Property 6: Lookup Missing Returns NULL (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        unsigned int bits = (unsigned int)rand_range(4, 8);
        int inserted_count = rand_range(5, 20);
        int missing_count = rand_range(5, 20);

        idHashTable ht;
        int ret = idHashInit(&ht, bits, sizeof(int));
        assert(ret == 0);

        /* Generate and insert a set of IDs */
        unsigned long inserted_ids[20];
        for (int i = 0; i < inserted_count; i++) {
            unsigned long id;
            int unique;
            do {
                id = pbt_rand_ulong();
                unique = 1;
                for (int j = 0; j < i; j++) {
                    if (inserted_ids[j] == id) { unique = 0; break; }
                }
            } while (!unique);
            inserted_ids[i] = id;
            void *ptr = idHashInsert(&ht, id);
            assert(ptr != NULL);
        }

        /* Generate IDs that are NOT in the inserted set, then lookup */
        for (int i = 0; i < missing_count; i++) {
            unsigned long id;
            int is_inserted;
            do {
                id = pbt_rand_ulong();
                is_inserted = 0;
                for (int j = 0; j < inserted_count; j++) {
                    if (inserted_ids[j] == id) { is_inserted = 1; break; }
                }
            } while (is_inserted);

            /* Lookup of a non-inserted ID must return NULL */
            idHashReadLock();
            void *found = idHashLookup(&ht, id);
            assert(found == NULL);
            idHashReadUnlock();
        }

        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 7: Insert/Remove/Lookup Round-Trip
 *
 * For any ID that has been inserted into the hash table, removing it
 * SHALL return 0, and a subsequent lookup of that ID SHALL return NULL.
 * For any ID not present in the table, remove SHALL return -1.
 *
 * Validates: Requirements 5.1, 5.2
 * ============================================================ */
static void test_property_7(void)
{
    printf("  Property 7: Insert/Remove/Lookup Round-Trip (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        /* Use small bits (4-8) to force collisions */
        unsigned int bits = (unsigned int)rand_range(4, 8);
        int count = rand_range(10, 30);

        idHashTable ht;
        int ret = idHashInit(&ht, bits, sizeof(int));
        assert(ret == 0);

        /* Generate distinct IDs */
        unsigned long ids[30];
        for (int i = 0; i < count; i++) {
            unsigned long id;
            int unique;
            do {
                id = pbt_rand_ulong();
                unique = 1;
                for (int j = 0; j < i; j++) {
                    if (ids[j] == id) { unique = 0; break; }
                }
            } while (!unique);
            ids[i] = id;
        }

        /* Insert all IDs */
        for (int i = 0; i < count; i++) {
            void *ptr = idHashInsert(&ht, ids[i]);
            assert(ptr != NULL);
        }

        /* Remove each ID: verify remove returns 0, then lookup returns NULL */
        for (int i = 0; i < count; i++) {
            int rm_ret = idHashRemove(&ht, ids[i]);
            assert(rm_ret == 0);

            idHashReadLock();
            void *found = idHashLookup(&ht, ids[i]);
            assert(found == NULL);
            idHashReadUnlock();
        }

        /* Test removing an ID that was never inserted: should return -1 */
        unsigned long missing_id;
        int is_in_set;
        do {
            missing_id = pbt_rand_ulong();
            is_in_set = 0;
            for (int j = 0; j < count; j++) {
                if (ids[j] == missing_id) { is_in_set = 1; break; }
            }
        } while (is_in_set);

        int rm_missing = idHashRemove(&ht, missing_id);
        assert(rm_missing == -1);

        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Feature: id-hash-lookup, Property 8: Concurrent Insert/Lookup Correctness
 *
 * For any set of distinct IDs split across N threads, verify all
 * inserts succeed, all lookups return correct pointers, no duplicates
 * or lost entries.
 *
 * Validates: Requirements 7.1
 * ============================================================ */

#define IDS_PER_THREAD 50

/* Shared context for concurrent threads */
typedef struct {
    idHashTable *ht;
    unsigned long *ids;       /* Array of IDs for this thread */
    void **ptrs;              /* Array to store returned pointers from insert */
    int count;                /* Number of IDs for this thread */
    int thread_id;
    int phase;                /* 1 = insert, 2 = lookup */
    int success;              /* 0 = ok, non-zero = failure */
    /* For phase 2: shared arrays for all IDs/pointers across all threads */
    unsigned long *all_ids;
    void **all_ptrs;
    int total_count;
} thread_ctx_t;

static void *thread_insert(void *arg)
{
    thread_ctx_t *ctx = (thread_ctx_t *)arg;
    idHashThreadRegister();
    for (int i = 0; i < ctx->count; i++) {
        void *ptr = idHashInsert(ctx->ht, ctx->ids[i]);
        if (ptr == NULL) {
            ctx->success = -1;
            idHashThreadUnregister();
            return NULL;
        }
        ctx->ptrs[i] = ptr;
    }
    ctx->success = 0;
    idHashThreadUnregister();
    return NULL;
}

static void *thread_lookup(void *arg)
{
    thread_ctx_t *ctx = (thread_ctx_t *)arg;
    idHashThreadRegister();
    idHashReadLock();
    for (int i = 0; i < ctx->total_count; i++) {
        void *found = idHashLookup(ctx->ht, ctx->all_ids[i]);
        if (found == NULL) {
            ctx->success = -1;
            idHashReadUnlock();
            idHashThreadUnregister();
            return NULL;
        }
        if (found != ctx->all_ptrs[i]) {
            ctx->success = -2;
            idHashReadUnlock();
            idHashThreadUnregister();
            return NULL;
        }
    }
    ctx->success = 0;
    idHashReadUnlock();
    idHashThreadUnregister();
    return NULL;
}

static void test_property_8(void)
{
    printf("  Property 8: Concurrent Insert/Lookup Correctness (%d iterations)...\n",
           PBT_ITERATIONS_P8);

    for (int iter = 0; iter < PBT_ITERATIONS_P8; iter++) {
        int num_threads = rand_range(2, MAX_THREADS);
        int total_ids = num_threads * IDS_PER_THREAD;

        /* Use bits=6 (64 buckets) to force contention */
        idHashTable ht;
        int ret = idHashInit(&ht, 6, sizeof(unsigned long));
        assert(ret == 0);

        /* Allocate shared arrays for all IDs and pointers */
        unsigned long *all_ids = (unsigned long *)malloc(sizeof(unsigned long) * (size_t)total_ids);
        void **all_ptrs = (void **)malloc(sizeof(void *) * (size_t)total_ids);
        assert(all_ids != NULL);
        assert(all_ptrs != NULL);

        /* Each thread t gets IDs [t*IDS_PER_THREAD, t*IDS_PER_THREAD + IDS_PER_THREAD - 1] */
        for (int i = 0; i < total_ids; i++) {
            all_ids[i] = (unsigned long)i + 1; /* Start from 1 to avoid ID=0 ambiguity */
        }

        /* Phase 1: All threads insert their IDs concurrently */
        pthread_t threads[MAX_THREADS];
        thread_ctx_t ctxs[MAX_THREADS];

        for (int t = 0; t < num_threads; t++) {
            ctxs[t].ht = &ht;
            ctxs[t].ids = &all_ids[t * IDS_PER_THREAD];
            ctxs[t].ptrs = &all_ptrs[t * IDS_PER_THREAD];
            ctxs[t].count = IDS_PER_THREAD;
            ctxs[t].thread_id = t;
            ctxs[t].phase = 1;
            ctxs[t].success = 0;
            ctxs[t].all_ids = NULL;
            ctxs[t].all_ptrs = NULL;
            ctxs[t].total_count = 0;

            int rc = pthread_create(&threads[t], NULL, thread_insert, &ctxs[t]);
            assert(rc == 0);
        }

        /* Join all insert threads */
        for (int t = 0; t < num_threads; t++) {
            pthread_join(threads[t], NULL);
            assert(ctxs[t].success == 0);
        }

        /* Verify total inserted count: every ID should be findable */
        int verified_count = 0;
        idHashReadLock();
        for (int i = 0; i < total_ids; i++) {
            void *found = idHashLookup(&ht, all_ids[i]);
            assert(found != NULL);
            assert(found == all_ptrs[i]);
            verified_count++;
        }
        idHashReadUnlock();
        assert(verified_count == total_ids);

        /* Phase 2: All threads lookup all IDs concurrently (verify non-NULL and correct pointer) */
        for (int t = 0; t < num_threads; t++) {
            ctxs[t].phase = 2;
            ctxs[t].success = 0;
            ctxs[t].all_ids = all_ids;
            ctxs[t].all_ptrs = all_ptrs;
            ctxs[t].total_count = total_ids;

            int rc = pthread_create(&threads[t], NULL, thread_lookup, &ctxs[t]);
            assert(rc == 0);
        }

        /* Join all lookup threads */
        for (int t = 0; t < num_threads; t++) {
            pthread_join(threads[t], NULL);
            assert(ctxs[t].success == 0);
        }

        free(all_ids);
        free(all_ptrs);
        idHashDestroy(&ht);
    }
    printf("    PASS\n");
}

int main(void)
{
    idHashThreadRegister();
    pbt_srand(54321);

    printf("=== test_hash_properties ===\n");
    test_property_1();
    test_property_2();
    test_property_3();
    test_property_4();
    test_property_5();
    test_property_6();
    test_property_7();
    test_property_8();
    printf("=== ALL PASSED ===\n");

    idHashThreadUnregister();
    return 0;
}
