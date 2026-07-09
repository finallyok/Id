/**
 * test_properties.c — Property-based tests for bitmap ID allocator.
 *
 * Custom random harness, 100 iterations each (50 for concurrent property).
 * Tests Properties 1, 3-11 from the design document.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define PBT_ITERATIONS    100
#define PBT_ITERATIONS_P11 50
#define MAX_THREADS        16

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
 * Property 1: Initialization Invariant
 * For any valid (N, M): bits [0..N] are 0, sentinels beyond N are 1,
 * reserved_cursor == 0, normal_cursor == M+1, allocated_count == 0.
 * ============================================================ */
static void test_property_1(void)
{
    printf("  Property 1: Init invariant (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 1000);
        int M = rand_range(0, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        /* All bits [0..N] should be 0 */
        for (int i = 0; i <= N; i++) {
            unsigned int word_idx = (unsigned int)i / BITS_PER_WORD;
            unsigned int bit_pos = (unsigned int)i % BITS_PER_WORD;
            assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) == 0);
        }

        /* Sentinel bits beyond N should be 1 */
        unsigned int total_ids = (unsigned int)N + 1;
        unsigned int trailing = total_ids % BITS_PER_WORD;
        if (trailing != 0) {
            for (unsigned int i = trailing; i < BITS_PER_WORD; i++) {
                assert((alloc.bitmap[alloc.num_words - 1] & (1UL << i)) != 0);
            }
        }

        assert(alloc.reserved_cursor == 0);
        assert(alloc.normal_cursor == (unsigned int)M + 1);
        assert(alloc.allocated_count == 0);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 3: Sequential normal allocation with wrap-around
 * Allocating from normal range yields IDs in [M+1, N].
 * After exhaustion + free + re-alloc, still in [M+1, N].
 * ============================================================ */
static void test_property_3(void)
{
    printf("  Property 3: Sequential normal allocation with wrap (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 200);
        int M = rand_range(0, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        int normal_count = N - M;

        /* Allocate all normal IDs sequentially */
        for (int i = 0; i < normal_count; i++) {
            int id = idAlloc(&alloc, 0);
            assert(id >= M + 1 && id <= N);
            assert(id == M + 1 + i);
        }

        /* Exhaustion */
        assert(idAlloc(&alloc, 0) == -1);

        /* Free one and re-alloc — should wrap and still be in range */
        int free_idx = rand_range(M + 1, N);
        ret = idFree(&alloc, free_idx);
        assert(ret == 0);

        int id = idAlloc(&alloc, 0);
        assert(id == free_idx);
        assert(id >= M + 1 && id <= N);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 4: Sequential reserved allocation with wrap-around
 * ============================================================ */
static void test_property_4(void)
{
    printf("  Property 4: Sequential reserved allocation with wrap (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 200);
        int M = rand_range(0, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        int reserved_count = M + 1;

        /* Allocate all reserved IDs sequentially */
        for (int i = 0; i < reserved_count; i++) {
            int id = idAlloc(&alloc, 1);
            assert(id >= 0 && id <= M);
            assert(id == i);
        }

        /* Exhaustion */
        assert(idAlloc(&alloc, 1) == -1);

        /* Free one and re-alloc */
        int free_idx = rand_range(0, M);
        ret = idFree(&alloc, free_idx);
        assert(ret == 0);

        int id = idAlloc(&alloc, 1);
        assert(id == free_idx);
        assert(id >= 0 && id <= M);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 5: Normal cursor advancement
 * After allocating ID k from normal range, cursor == (k==N ? M+1 : k+1)
 * ============================================================ */
static void test_property_5(void)
{
    printf("  Property 5: Normal cursor advancement (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 200);
        int M = rand_range(0, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        /* Allocate a random number of normal IDs */
        int num_allocs = rand_range(1, N - M);
        int last_id = -1;
        for (int i = 0; i < num_allocs; i++) {
            last_id = idAlloc(&alloc, 0);
            assert(last_id >= M + 1 && last_id <= N);
        }

        /* Verify cursor position */
        unsigned int expected_cursor = (last_id == N)
            ? (unsigned int)(M + 1)
            : (unsigned int)(last_id + 1);
        assert(alloc.normal_cursor == expected_cursor);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 6: Reserved cursor advancement
 * After allocating ID k from reserved range, cursor == (k==M ? 0 : k+1)
 * ============================================================ */
static void test_property_6(void)
{
    printf("  Property 6: Reserved cursor advancement (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 200);
        int M = rand_range(1, N - 1); /* Need M>=1 for meaningful test */

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        /* Allocate a random number of reserved IDs */
        int num_allocs = rand_range(1, M + 1);
        int last_id = -1;
        for (int i = 0; i < num_allocs; i++) {
            last_id = idAlloc(&alloc, 1);
            assert(last_id >= 0 && last_id <= M);
        }

        /* Verify cursor position */
        unsigned int expected_cursor = (last_id == M)
            ? 0
            : (unsigned int)(last_id + 1);
        assert(alloc.reserved_cursor == expected_cursor);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 7: Alloc/free round-trip
 * After alloc, bit is set; after free, bit is cleared.
 * ============================================================ */
static void test_property_7(void)
{
    printf("  Property 7: Alloc/free round-trip (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 500);
        int M = rand_range(0, N - 1);
        int isReserve = pbt_rand() % 2;

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        int id = idAlloc(&alloc, isReserve);
        assert(id != -1);

        /* Bit should be set */
        unsigned int word_idx = (unsigned int)id / BITS_PER_WORD;
        unsigned int bit_pos = (unsigned int)id % BITS_PER_WORD;
        assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) != 0);

        /* Free it */
        ret = idFree(&alloc, id);
        assert(ret == 0);

        /* Bit should be cleared */
        assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) == 0);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 8: Double-free detection
 * ============================================================ */
static void test_property_8(void)
{
    printf("  Property 8: Double-free detection (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 500);
        int M = rand_range(0, N - 1);
        int isReserve = pbt_rand() % 2;

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        int id = idAlloc(&alloc, isReserve);
        assert(id != -1);

        /* First free succeeds */
        ret = idFree(&alloc, id);
        assert(ret == 0);

        /* Double-free returns -2 */
        ret = idFree(&alloc, id);
        assert(ret == -2);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 9: Out-of-range free rejected
 * ============================================================ */
static void test_property_9(void)
{
    printf("  Property 9: Out-of-range free rejected (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 500);
        int M = rand_range(0, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        unsigned int count_before = alloc.allocated_count;

        /* Try freeing id = -1 */
        ret = idFree(&alloc, -1);
        assert(ret == -1);

        /* Try freeing id = N+1 */
        ret = idFree(&alloc, N + 1);
        assert(ret == -1);

        /* Try freeing a large value */
        ret = idFree(&alloc, N + 100);
        assert(ret == -1);

        /* allocated_count unchanged */
        assert(alloc.allocated_count == count_before);

        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 10: Recovery after exhaustion
 * ============================================================ */
static void test_property_10(void)
{
    printf("  Property 10: Recovery after exhaustion (%d iterations)...\n", PBT_ITERATIONS);
    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = rand_range(2, 200);
        int M = rand_range(0, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        /* Test normal range recovery */
        int normal_count = N - M;
        int *normal_ids = (int *)malloc(sizeof(int) * (size_t)normal_count);
        for (int i = 0; i < normal_count; i++) {
            normal_ids[i] = idAlloc(&alloc, 0);
            assert(normal_ids[i] != -1);
        }
        assert(idAlloc(&alloc, 0) == -1);

        /* Free a random one */
        int idx = rand_range(0, normal_count - 1);
        int freed_id = normal_ids[idx];
        ret = idFree(&alloc, freed_id);
        assert(ret == 0);

        /* Recovery */
        int recovered = idAlloc(&alloc, 0);
        assert(recovered == freed_id);

        free(normal_ids);

        /* Test reserved range recovery */
        int reserved_count = M + 1;
        int *reserved_ids = (int *)malloc(sizeof(int) * (size_t)reserved_count);
        for (int i = 0; i < reserved_count; i++) {
            reserved_ids[i] = idAlloc(&alloc, 1);
            assert(reserved_ids[i] != -1);
        }
        assert(idAlloc(&alloc, 1) == -1);

        /* Free a random one */
        idx = rand_range(0, reserved_count - 1);
        freed_id = reserved_ids[idx];
        ret = idFree(&alloc, freed_id);
        assert(ret == 0);

        /* Recovery */
        recovered = idAlloc(&alloc, 1);
        assert(recovered == freed_id);

        free(reserved_ids);
        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

/* ============================================================
 * Property 11: Concurrent uniqueness
 * ============================================================ */
typedef struct {
    idBitMap *alloc;
    int       isReserve;
    int      *ids;
    int       count;
    int       max_ids;
} p11_arg_t;

static void *p11_thread(void *arg)
{
    p11_arg_t *ta = (p11_arg_t *)arg;
    ta->count = 0;

    while (1) {
        int id = idAlloc(ta->alloc, ta->isReserve);
        if (id == -1)
            break;
        assert(ta->count < ta->max_ids);
        ta->ids[ta->count++] = id;
    }

    return NULL;
}

static void test_property_11(void)
{
    printf("  Property 11: Concurrent uniqueness (%d iterations, 2-16 threads)...\n",
           PBT_ITERATIONS_P11);

    for (int iter = 0; iter < PBT_ITERATIONS_P11; iter++) {
        int num_threads = rand_range(2, MAX_THREADS);
        int N = rand_range(50, 500);
        int M = rand_range(1, N - 1);

        idBitMap alloc;
        int ret = idAllocInit(&alloc, N, M);
        assert(ret == 0);

        int expected_normal = N - M;

        pthread_t threads[MAX_THREADS];
        p11_arg_t args[MAX_THREADS];

        for (int i = 0; i < num_threads; i++) {
            args[i].alloc = &alloc;
            args[i].isReserve = 0;
            args[i].max_ids = expected_normal;
            args[i].ids = (int *)malloc(sizeof(int) * (size_t)expected_normal);
            args[i].count = 0;
            pthread_create(&threads[i], NULL, p11_thread, &args[i]);
        }

        for (int i = 0; i < num_threads; i++) {
            pthread_join(threads[i], NULL);
        }

        /* Verify uniqueness */
        unsigned char *seen = (unsigned char *)calloc((size_t)(N + 1), 1);
        int total = 0;
        for (int t = 0; t < num_threads; t++) {
            for (int j = 0; j < args[t].count; j++) {
                int id = args[t].ids[j];
                assert(id >= M + 1 && id <= N);
                assert(seen[id] == 0);
                seen[id] = 1;
                total++;
            }
            free(args[t].ids);
        }

        assert(total == expected_normal);
        free(seen);
        free(alloc.bitmap);
    }
    printf("    PASS\n");
}

int main(void)
{
    pbt_srand(12345);

    printf("=== test_properties ===\n");
    test_property_1();
    test_property_3();
    test_property_4();
    test_property_5();
    test_property_6();
    test_property_7();
    test_property_8();
    test_property_9();
    test_property_10();
    test_property_11();
    printf("=== ALL PASSED ===\n");
    return 0;
}
