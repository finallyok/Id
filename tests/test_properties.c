/*
 * test_properties.c - Property-based tests for bitmap-id-allocator
 *
 * Uses a custom random harness (no external PBT library dependency).
 * Each property test runs at least 100 randomized iterations.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <assert.h>
#include <pthread.h>
#include "../bitmap_id_allocator.h"

/* ============================================================
 * Random harness utilities
 * ============================================================ */

static unsigned int test_seed;

/* Initialize the random seed (called once from main) */
static void pbt_init_seed(void)
{
    test_seed = (unsigned int)time(NULL);
    printf("  [seed: %u]\n", test_seed);
    srand(test_seed);
}

/* Generate a random integer in [lo, hi] inclusive */
static int pbt_rand_range(int lo, int hi)
{
    assert(lo <= hi);
    return lo + (int)(rand() % (hi - lo + 1));
}

/* Number of iterations per property test */
#define PBT_ITERATIONS 100

/* ============================================================
 * Property 1: Initialization Invariant
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 1: Initialization Invariant */
/*
 * For any valid N (N > 0), after calling idAllocInit(allocator, N):
 *   - All bits at positions 0 through N-1 in the bitmap are 0 (free)
 *   - All trailing bits in the last word are 1 (sentinel)
 *   - Cursor is at position 0 (corresponding to ID 1)
 *   - Allocated count is 0
 *
 * Validates: Requirements 1.1, 1.2
 */
static int test_property1_initialization_invariant(void)
{
    printf("  Property 1: Initialization Invariant\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 10000);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);

        /* Init must succeed for valid N */
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d, expected 0\n",
                   iter, N, ret);
            free(allocator.bitmap);
            return 1;
        }

        /* Check cursor is 0 */
        if (allocator.cursor != 0) {
            printf("    FAIL [iter %d, N=%d]: cursor = %u, expected 0\n",
                   iter, N, allocator.cursor);
            free(allocator.bitmap);
            return 1;
        }

        /* Check allocated_count is 0 */
        if (allocator.allocated_count != 0) {
            printf("    FAIL [iter %d, N=%d]: allocated_count = %u, expected 0\n",
                   iter, N, allocator.allocated_count);
            free(allocator.bitmap);
            return 1;
        }

        /* Check all bits 0..N-1 are 0 (free) */
        for (int bit_idx = 0; bit_idx < N; bit_idx++) {
            unsigned int word_idx = (unsigned int)bit_idx / BITS_PER_WORD;
            unsigned int bit_pos = (unsigned int)bit_idx % BITS_PER_WORD;
            unsigned long mask = 1UL << bit_pos;

            if (allocator.bitmap[word_idx] & mask) {
                printf("    FAIL [iter %d, N=%d]: bit %d is set (expected 0/free)\n",
                       iter, N, bit_idx);
                free(allocator.bitmap);
                return 1;
            }
        }

        /* Check trailing bits in the last word are 1 (sentinel) */
        unsigned int num_words = BITMAP_WORDS(N);
        unsigned int trailing_start = (unsigned int)N % BITS_PER_WORD;

        if (trailing_start != 0) {
            /* There are trailing bits in the last word */
            for (unsigned int bit_pos = trailing_start; bit_pos < BITS_PER_WORD; bit_pos++) {
                unsigned long mask = 1UL << bit_pos;
                if (!(allocator.bitmap[num_words - 1] & mask)) {
                    printf("    FAIL [iter %d, N=%d]: trailing bit %u in last word is 0 (expected 1/sentinel)\n",
                           iter, N, bit_pos);
                    free(allocator.bitmap);
                    return 1;
                }
            }
        }
        /* If N is word-aligned (trailing_start == 0), there are no trailing bits to check */

        /* Check num_words is correct */
        unsigned int expected_num_words = ((unsigned int)N + BITS_PER_WORD - 1) / BITS_PER_WORD;
        if (allocator.num_words != expected_num_words) {
            printf("    FAIL [iter %d, N=%d]: num_words = %u, expected %u\n",
                   iter, N, allocator.num_words, expected_num_words);
            free(allocator.bitmap);
            return 1;
        }

        /* Check max_id is correct */
        if (allocator.max_id != (unsigned int)N) {
            printf("    FAIL [iter %d, N=%d]: max_id = %u, expected %u\n",
                   iter, N, allocator.max_id, (unsigned int)N);
            free(allocator.bitmap);
            return 1;
        }

        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 2: Sequential Allocation with Wrap-Around
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 2: Sequential Allocation with Wrap-Around */
/*
 * For any allocator state where at least one ID is free, calling idAlloc()
 * returns the first free ID found by scanning sequentially from the current
 * cursor position, wrapping around to position 0 (ID 1) if the end of the
 * range is reached before finding a free bit. If no free ID exists, returns -1.
 *
 * Validates: Requirements 2.1, 3.1
 */
static int test_property2_sequential_allocation_wraparound(void)
{
    printf("  Property 2: Sequential Allocation with Wrap-Around\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 500);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d\n", iter, N, ret);
            return 1;
        }

        /* Build a random allocator state by performing random allocs and frees */
        int num_ops = pbt_rand_range(0, N * 2);
        for (int op = 0; op < num_ops; op++) {
            int action = pbt_rand_range(0, 1);
            if (action == 0) {
                /* Allocate */
                idAlloc(&allocator);
            } else {
                /* Free a random ID in [1, N] (may fail if not allocated, that's fine) */
                int id_to_free = pbt_rand_range(1, N);
                idFree(&allocator, id_to_free);
            }
        }

        /* Record the current cursor and determine which IDs are free */
        unsigned int cursor;
        __atomic_load(&allocator.cursor, &cursor, __ATOMIC_SEQ_CST);

        /* Find the expected next free ID by scanning from cursor, wrapping around */
        int expected_id = -1;
        for (unsigned int i = 0; i < (unsigned int)N; i++) {
            unsigned int bit_idx = (cursor + i) % (unsigned int)N;
            unsigned int word_idx = bit_idx / BITS_PER_WORD;
            unsigned int bit_pos = bit_idx % BITS_PER_WORD;
            unsigned long mask = 1UL << bit_pos;

            unsigned long word;
            __atomic_load(&allocator.bitmap[word_idx], &word, __ATOMIC_SEQ_CST);

            if ((word & mask) == 0) {
                /* This bit is free — this should be the next allocated ID */
                expected_id = (int)(bit_idx + 1);
                break;
            }
        }

        /* Now call idAlloc and verify it matches our expectation */
        int actual_id = idAlloc(&allocator);

        if (actual_id != expected_id) {
            printf("    FAIL [iter %d, N=%d, cursor=%u]: idAlloc returned %d, expected %d\n",
                   iter, N, cursor, actual_id, expected_id);
            free(allocator.bitmap);
            return 1;
        }

        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 3: Cursor Advancement
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 3: Cursor Advancement */
/*
 * For any successful allocation returning ID k, the cursor SHALL advance
 * to position (k - 1 + 1) % max_id == k % max_id.
 *
 * Validates: Requirements 2.3
 */
static int test_property3_cursor_advancement(void)
{
    printf("  Property 3: Cursor Advancement\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 500);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d\n",
                   iter, N, ret);
            return 1;
        }

        /* Allocate a random number of IDs (1 to N) and verify cursor after each */
        int num_allocs = pbt_rand_range(1, N);

        for (int a = 0; a < num_allocs; a++) {
            int id = idAlloc(&allocator);
            if (id < 0) {
                /* Should not happen since we allocate at most N IDs from a fresh allocator */
                printf("    FAIL [iter %d, N=%d, alloc %d]: idAlloc returned %d (unexpected exhaustion)\n",
                       iter, N, a, id);
                free(allocator.bitmap);
                return 1;
            }

            /* After allocating ID k, cursor should be k % max_id */
            unsigned int expected_cursor = (unsigned int)id % (unsigned int)N;
            unsigned int actual_cursor;
            __atomic_load(&allocator.cursor, &actual_cursor, __ATOMIC_SEQ_CST);

            if (actual_cursor != expected_cursor) {
                printf("    FAIL [iter %d, N=%d, alloc %d]: allocated ID=%d, cursor=%u, expected=%u\n",
                       iter, N, a, id, actual_cursor, expected_cursor);
                free(allocator.bitmap);
                return 1;
            }
        }

        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 4: Alloc/Free Round-Trip
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 4: Alloc/Free Round-Trip */
/*
 * Freeing an allocated ID clears its bit; subsequent allocation eventually
 * returns the same ID. For random N, allocate some IDs, free one, verify
 * its bit is 0, then exhaust remaining IDs and verify the freed ID is
 * reallocated.
 *
 * Validates: Requirements 2.2, 4.1
 */
static int test_property4_alloc_free_roundtrip(void)
{
    printf("  Property 4: Alloc/Free Round-Trip\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 200);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d\n", iter, N, ret);
            return 1;
        }

        /* Step 1: Allocate a random number of IDs (at least 1, at most N) */
        int num_initial_allocs = pbt_rand_range(1, N);
        int *allocated_ids = (int *)malloc((size_t)num_initial_allocs * sizeof(int));
        if (!allocated_ids) {
            printf("    FAIL [iter %d, N=%d]: malloc failed\n", iter, N);
            free(allocator.bitmap);
            return 1;
        }

        for (int i = 0; i < num_initial_allocs; i++) {
            int id = idAlloc(&allocator);
            if (id < 1 || id > N) {
                printf("    FAIL [iter %d, N=%d]: allocation %d returned %d\n",
                       iter, N, i, id);
                free(allocated_ids);
                free(allocator.bitmap);
                return 1;
            }
            allocated_ids[i] = id;
        }

        /* Step 2: Pick one of the allocated IDs at random and free it */
        int pick_idx = pbt_rand_range(0, num_initial_allocs - 1);
        int freed_id = allocated_ids[pick_idx];

        ret = idFree(&allocator, freed_id);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idFree(%d) returned %d, expected 0\n",
                   iter, N, freed_id, ret);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        /* Step 3: Verify the bit for the freed ID is 0 */
        unsigned int bit_idx = (unsigned int)(freed_id - 1);
        unsigned int word_idx = bit_idx / BITS_PER_WORD;
        unsigned int bit_pos = bit_idx % BITS_PER_WORD;
        unsigned long mask = 1UL << bit_pos;

        unsigned long word;
        __atomic_load(&allocator.bitmap[word_idx], &word, __ATOMIC_SEQ_CST);

        if (word & mask) {
            printf("    FAIL [iter %d, N=%d]: bit for freed ID %d is still set (expected 0)\n",
                   iter, N, freed_id);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        /* Step 4: Allocate remaining IDs until exhaustion.
         * We had num_initial_allocs allocated, freed 1, so N - (num_initial_allocs - 1)
         * IDs remain available. */
        int remaining = N - (num_initial_allocs - 1);
        int found_freed_id = 0;

        for (int i = 0; i < remaining; i++) {
            int id = idAlloc(&allocator);
            if (id < 1 || id > N) {
                printf("    FAIL [iter %d, N=%d]: remaining allocation %d returned %d\n",
                       iter, N, i, id);
                free(allocated_ids);
                free(allocator.bitmap);
                return 1;
            }
            if (id == freed_id) {
                found_freed_id = 1;
            }
        }

        /* Step 5: Verify that the freed ID was reallocated during the remaining allocations */
        if (!found_freed_id) {
            printf("    FAIL [iter %d, N=%d]: freed ID %d was not reallocated after exhausting remaining IDs\n",
                   iter, N, freed_id);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        /* Verify allocator is now exhausted */
        int extra = idAlloc(&allocator);
        if (extra != -1) {
            printf("    FAIL [iter %d, N=%d]: allocator not exhausted after all IDs allocated (got %d)\n",
                   iter, N, extra);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        free(allocated_ids);
        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 5: Exhaustion Returns -1
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 5: Exhaustion Returns -1 */
/*
 * For any allocator with max_id = N, after exactly N successful allocations
 * with no intervening frees, the next call to idAlloc() SHALL return -1.
 *
 * Validates: Requirements 3.2, 7.1
 */
static int test_property5_exhaustion_returns_minus1(void)
{
    printf("  Property 5: Exhaustion Returns -1\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 500);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d, expected 0\n",
                   iter, N, ret);
            return 1;
        }

        /* Track allocated IDs to verify uniqueness and coverage */
        int *seen = (int *)calloc((size_t)N + 1, sizeof(int)); /* seen[1..N] */
        if (!seen) {
            printf("    FAIL [iter %d, N=%d]: failed to allocate seen array\n", iter, N);
            free(allocator.bitmap);
            return 1;
        }

        /* Allocate exactly N times — all must succeed with valid IDs in [1, N] */
        int failed = 0;
        for (int i = 0; i < N; i++) {
            int id = idAlloc(&allocator);
            if (id < 1 || id > N) {
                printf("    FAIL [iter %d, N=%d]: allocation %d returned %d, expected ID in [1, %d]\n",
                       iter, N, i + 1, id, N);
                failed = 1;
                break;
            }
            if (seen[id]) {
                printf("    FAIL [iter %d, N=%d]: allocation %d returned duplicate ID %d\n",
                       iter, N, i + 1, id);
                failed = 1;
                break;
            }
            seen[id] = 1;
        }

        if (failed) {
            free(seen);
            free(allocator.bitmap);
            return 1;
        }

        /* Verify all IDs in [1, N] were allocated (complete coverage) */
        for (int id = 1; id <= N; id++) {
            if (!seen[id]) {
                printf("    FAIL [iter %d, N=%d]: ID %d was never allocated (incomplete coverage)\n",
                       iter, N, id);
                free(seen);
                free(allocator.bitmap);
                return 1;
            }
        }

        /* The (N+1)-th allocation must return -1 (exhaustion) */
        int exhausted = idAlloc(&allocator);
        if (exhausted != -1) {
            printf("    FAIL [iter %d, N=%d]: (N+1)-th allocation returned %d, expected -1\n",
                   iter, N, exhausted);
            free(seen);
            free(allocator.bitmap);
            return 1;
        }

        free(seen);
        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 6: Recovery After Exhaustion
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 6: Recovery After Exhaustion */
/*
 * After full exhaustion, freeing any ID allows the next idAlloc to succeed.
 * For random N in [1, 200], exhaust allocator, free a random ID k, verify
 * next alloc != -1 and state is consistent.
 *
 * Validates: Requirements 7.2
 */
static int test_property6_recovery_after_exhaustion(void)
{
    printf("  Property 6: Recovery After Exhaustion\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 200);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d, expected 0\n",
                   iter, N, ret);
            return 1;
        }

        /* Step 1: Allocate all N IDs to exhaust the allocator */
        for (int i = 0; i < N; i++) {
            int id = idAlloc(&allocator);
            if (id < 1 || id > N) {
                printf("    FAIL [iter %d, N=%d]: allocation %d returned %d, expected ID in [1, %d]\n",
                       iter, N, i + 1, id, N);
                free(allocator.bitmap);
                return 1;
            }
        }

        /* Step 2: Verify next alloc returns -1 (exhausted) */
        int exhausted = idAlloc(&allocator);
        if (exhausted != -1) {
            printf("    FAIL [iter %d, N=%d]: post-exhaustion alloc returned %d, expected -1\n",
                   iter, N, exhausted);
            free(allocator.bitmap);
            return 1;
        }

        /* Step 3: Free a random ID k in [1, N] */
        int k = pbt_rand_range(1, N);
        int free_ret = idFree(&allocator, k);
        if (free_ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idFree(%d) returned %d, expected 0\n",
                   iter, N, k, free_ret);
            free(allocator.bitmap);
            return 1;
        }

        /* Step 4: Call idAlloc() — verify it returns a valid ID (not -1) */
        int recovered_id = idAlloc(&allocator);
        if (recovered_id < 1 || recovered_id > N) {
            printf("    FAIL [iter %d, N=%d]: post-recovery alloc returned %d, expected valid ID in [1, %d]\n",
                   iter, N, recovered_id, N);
            free(allocator.bitmap);
            return 1;
        }

        /* Step 5: Verify allocated_count == N (back to full) */
        unsigned int alloc_count;
        __atomic_load(&allocator.allocated_count, &alloc_count, __ATOMIC_SEQ_CST);
        if (alloc_count != (unsigned int)N) {
            printf("    FAIL [iter %d, N=%d]: allocated_count = %u, expected %d (back to full)\n",
                   iter, N, alloc_count, N);
            free(allocator.bitmap);
            return 1;
        }

        /* Step 6: Verify bitmap consistency — popcount of valid bits == allocated_count */
        unsigned int popcount = 0;
        for (int bit_idx = 0; bit_idx < N; bit_idx++) {
            unsigned int word_idx = (unsigned int)bit_idx / BITS_PER_WORD;
            unsigned int bit_pos = (unsigned int)bit_idx % BITS_PER_WORD;
            unsigned long mask = 1UL << bit_pos;

            unsigned long word;
            __atomic_load(&allocator.bitmap[word_idx], &word, __ATOMIC_SEQ_CST);

            if (word & mask)
                popcount++;
        }

        if (popcount != alloc_count) {
            printf("    FAIL [iter %d, N=%d]: bitmap popcount = %u, allocated_count = %u (inconsistent)\n",
                   iter, N, popcount, alloc_count);
            free(allocator.bitmap);
            return 1;
        }

        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 7: Double-Free Detection
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 7: Double-Free Detection */
/*
 * For any allocator state with known free IDs, calling idFree on a free ID
 * SHALL return -2 (double-free error) and the bitmap SHALL remain unchanged.
 *
 * Validates: Requirements 4.3
 */
static int test_property7_double_free_detection(void)
{
    printf("  Property 7: Double-Free Detection\n");

    for (int iter = 0; iter < PBT_ITERATIONS; iter++) {
        int N = pbt_rand_range(1, 500);

        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d\n", iter, N, ret);
            return 1;
        }

        /* Allocate a random subset of IDs */
        int num_allocs = pbt_rand_range(1, N);
        int *allocated_ids = (int *)calloc((size_t)num_allocs, sizeof(int));
        if (!allocated_ids) {
            printf("    FAIL [iter %d, N=%d]: failed to allocate tracking array\n", iter, N);
            free(allocator.bitmap);
            return 1;
        }

        int actual_allocs = 0;
        for (int i = 0; i < num_allocs; i++) {
            int id = idAlloc(&allocator);
            if (id < 0) break;
            allocated_ids[actual_allocs++] = id;
        }

        /* Free some of the allocated IDs to create known-free IDs */
        int num_to_free = pbt_rand_range(1, actual_allocs > 0 ? actual_allocs : 1);
        int *freed_ids = (int *)calloc((size_t)num_to_free, sizeof(int));
        if (!freed_ids) {
            printf("    FAIL [iter %d, N=%d]: failed to allocate freed_ids array\n", iter, N);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        int actual_freed = 0;
        for (int i = 0; i < num_to_free && i < actual_allocs; i++) {
            int free_ret = idFree(&allocator, allocated_ids[i]);
            if (free_ret == 0) {
                freed_ids[actual_freed++] = allocated_ids[i];
            }
        }

        /* We need at least one known-free ID to test double-free */
        if (actual_freed == 0) {
            /* If no IDs were freed, skip this iteration (edge case with N=1 and alloc failed) */
            free(freed_ids);
            free(allocated_ids);
            free(allocator.bitmap);
            continue;
        }

        /* Save the bitmap state (full copy) */
        unsigned int num_words = allocator.num_words;
        unsigned long *bitmap_copy = (unsigned long *)malloc(num_words * sizeof(unsigned long));
        if (!bitmap_copy) {
            printf("    FAIL [iter %d, N=%d]: failed to allocate bitmap copy\n", iter, N);
            free(freed_ids);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }
        memcpy(bitmap_copy, allocator.bitmap, num_words * sizeof(unsigned long));

        /* Save the allocated_count */
        unsigned int saved_count = allocator.allocated_count;

        /* Pick one of the known-free IDs and call idFree on it (double-free) */
        int pick_idx = pbt_rand_range(0, actual_freed - 1);
        int double_free_id = freed_ids[pick_idx];

        int df_ret = idFree(&allocator, double_free_id);

        /* Verify return value is -2 */
        if (df_ret != -2) {
            printf("    FAIL [iter %d, N=%d]: idFree(%d) on free ID returned %d, expected -2\n",
                   iter, N, double_free_id, df_ret);
            free(bitmap_copy);
            free(freed_ids);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        /* Verify bitmap is unchanged */
        if (memcmp(allocator.bitmap, bitmap_copy, num_words * sizeof(unsigned long)) != 0) {
            printf("    FAIL [iter %d, N=%d]: bitmap was modified after double-free of ID %d\n",
                   iter, N, double_free_id);
            free(bitmap_copy);
            free(freed_ids);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        /* Verify allocated_count is unchanged */
        if (allocator.allocated_count != saved_count) {
            printf("    FAIL [iter %d, N=%d]: allocated_count changed from %u to %u after double-free\n",
                   iter, N, saved_count, allocator.allocated_count);
            free(bitmap_copy);
            free(freed_ids);
            free(allocated_ids);
            free(allocator.bitmap);
            return 1;
        }

        free(bitmap_copy);
        free(freed_ids);
        free(allocated_ids);
        free(allocator.bitmap);
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS);
    return 0;
}

/* ============================================================
 * Property 8: Concurrent Uniqueness
 * ============================================================ */

/* Feature: bitmap-id-allocator, Property 8: Concurrent Uniqueness */
/*
 * Concurrent idAlloc calls return no duplicate IDs. For random N in [10, 500]
 * and random thread count in [2, 16], run parallel allocation and verify no
 * duplicates among returned IDs, total == N, and all IDs in [1, N].
 *
 * Validates: Requirements 5.3
 */

/* Reduced iterations for this test due to threading overhead */
#define PBT_ITERATIONS_P8 50

/* Per-thread context for Property 8 */
typedef struct {
    BitmapIdAllocator *allocator;
    int *ids;       /* Per-thread array to collect allocated IDs */
    int  count;     /* Number of IDs this thread allocated */
    int  capacity;  /* Max capacity of ids array */
} P8ThreadCtx;

static void *p8_alloc_worker(void *arg)
{
    P8ThreadCtx *ctx = (P8ThreadCtx *)arg;
    ctx->count = 0;

    while (1) {
        int id = idAlloc(ctx->allocator);
        if (id == -1)
            break;
        if (ctx->count < ctx->capacity) {
            ctx->ids[ctx->count++] = id;
        }
    }

    return NULL;
}

static int test_property8_concurrent_uniqueness(void)
{
    printf("  Property 8: Concurrent Uniqueness\n");

    for (int iter = 0; iter < PBT_ITERATIONS_P8; iter++) {
        int N = pbt_rand_range(10, 500);
        int thread_count = pbt_rand_range(2, 16);

        /* Initialize allocator */
        BitmapIdAllocator allocator;
        int ret = idAllocInit(&allocator, N);
        if (ret != 0) {
            printf("    FAIL [iter %d, N=%d]: idAllocInit returned %d\n", iter, N, ret);
            return 1;
        }

        /* Allocate per-thread contexts */
        P8ThreadCtx *ctxs = (P8ThreadCtx *)calloc((size_t)thread_count, sizeof(P8ThreadCtx));
        if (!ctxs) {
            printf("    FAIL [iter %d]: failed to allocate thread contexts\n", iter);
            free(allocator.bitmap);
            return 1;
        }

        pthread_t *threads = (pthread_t *)malloc((size_t)thread_count * sizeof(pthread_t));
        if (!threads) {
            printf("    FAIL [iter %d]: failed to allocate thread handles\n", iter);
            free(ctxs);
            free(allocator.bitmap);
            return 1;
        }

        for (int t = 0; t < thread_count; t++) {
            ctxs[t].allocator = &allocator;
            ctxs[t].capacity = N; /* Worst case: one thread gets all IDs */
            ctxs[t].ids = (int *)malloc((size_t)N * sizeof(int));
            if (!ctxs[t].ids) {
                printf("    FAIL [iter %d]: failed to allocate per-thread ID array\n", iter);
                for (int j = 0; j < t; j++) free(ctxs[j].ids);
                free(threads);
                free(ctxs);
                free(allocator.bitmap);
                return 1;
            }
            ctxs[t].count = 0;
        }

        /* Spawn threads */
        for (int t = 0; t < thread_count; t++) {
            int rc = pthread_create(&threads[t], NULL, p8_alloc_worker, &ctxs[t]);
            if (rc != 0) {
                printf("    FAIL [iter %d]: pthread_create failed for thread %d\n", iter, t);
                /* Join already-created threads before cleanup */
                for (int j = 0; j < t; j++) pthread_join(threads[j], NULL);
                for (int j = 0; j < thread_count; j++) free(ctxs[j].ids);
                free(threads);
                free(ctxs);
                free(allocator.bitmap);
                return 1;
            }
        }

        /* Wait for all threads to finish */
        for (int t = 0; t < thread_count; t++) {
            pthread_join(threads[t], NULL);
        }

        /* Merge results and verify */
        int total = 0;
        for (int t = 0; t < thread_count; t++)
            total += ctxs[t].count;

        /* Verify total IDs == N */
        if (total != N) {
            printf("    FAIL [iter %d, N=%d, threads=%d]: total allocs = %d, expected %d\n",
                   iter, N, thread_count, total, N);
            for (int t = 0; t < thread_count; t++) free(ctxs[t].ids);
            free(threads);
            free(ctxs);
            free(allocator.bitmap);
            return 1;
        }

        /* Verify no duplicates and all IDs in [1, N] using a seen array */
        int *seen = (int *)calloc((size_t)N + 1, sizeof(int));
        if (!seen) {
            printf("    FAIL [iter %d]: failed to allocate seen array\n", iter);
            for (int t = 0; t < thread_count; t++) free(ctxs[t].ids);
            free(threads);
            free(ctxs);
            free(allocator.bitmap);
            return 1;
        }

        int failed = 0;
        for (int t = 0; t < thread_count && !failed; t++) {
            for (int i = 0; i < ctxs[t].count && !failed; i++) {
                int id = ctxs[t].ids[i];

                /* Range check */
                if (id < 1 || id > N) {
                    printf("    FAIL [iter %d, N=%d, threads=%d]: ID %d out of range [1, %d]\n",
                           iter, N, thread_count, id, N);
                    failed = 1;
                    break;
                }

                /* Duplicate check */
                if (seen[id]) {
                    printf("    FAIL [iter %d, N=%d, threads=%d]: duplicate ID %d\n",
                           iter, N, thread_count, id);
                    failed = 1;
                    break;
                }
                seen[id] = 1;
            }
        }

        free(seen);
        for (int t = 0; t < thread_count; t++) free(ctxs[t].ids);
        free(threads);
        free(ctxs);
        free(allocator.bitmap);

        if (failed) return 1;
    }

    printf("    PASS (%d iterations)\n", PBT_ITERATIONS_P8);
    return 0;
}

/* ============================================================
 * Test runner
 * ============================================================ */

int main(void)
{
    int failures = 0;

    printf("test_properties: property-based tests\n");
    pbt_init_seed();

    /* Property 1 */
    failures += test_property1_initialization_invariant();

    /* Property 2 */
    failures += test_property2_sequential_allocation_wraparound();

    /* Property 3 */
    failures += test_property3_cursor_advancement();

    /* Property 4 */
    failures += test_property4_alloc_free_roundtrip();

    /* Property 5 */
    failures += test_property5_exhaustion_returns_minus1();

    /* Property 6 */
    failures += test_property6_recovery_after_exhaustion();

    /* Property 7 */
    failures += test_property7_double_free_detection();

    /* Property 8 */
    failures += test_property8_concurrent_uniqueness();

    /* Summary */
    printf("\n");
    if (failures == 0) {
        printf("All property tests PASSED.\n");
    } else {
        printf("%d property test(s) FAILED.\n", failures);
    }

    return failures == 0 ? 0 : 1;
}
