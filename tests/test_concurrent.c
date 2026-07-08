/*
 * test_concurrent.c - Multi-threaded correctness tests for bitmap ID allocator
 *
 * Validates Requirement 5.3: concurrent idAlloc calls guarantee each ID
 * is allocated to at most one caller (no duplicates).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <pthread.h>
#include "../bitmap_id_allocator.h"

/* Per-thread context: each thread collects its allocated IDs locally */
typedef struct {
    BitmapIdAllocator *allocator;
    int  *ids;       /* Array to store allocated IDs */
    int   count;     /* Number of IDs actually allocated */
    int   capacity;  /* Max IDs this thread could allocate */
} ThreadCtx;

static void *alloc_worker(void *arg)
{
    ThreadCtx *ctx = (ThreadCtx *)arg;
    ctx->count = 0;

    while (1) {
        int id = idAlloc(ctx->allocator);
        if (id == -1)
            break;
        assert(ctx->count < ctx->capacity);
        ctx->ids[ctx->count++] = id;
    }

    return NULL;
}

/*
 * Verify merged results from all threads:
 * 1. Total successful allocations == max_id
 * 2. No duplicate IDs
 * 3. All IDs in range [1, max_id]
 */
static int verify_results(ThreadCtx *ctxs, int num_threads, int max_id)
{
    /* Count total allocations */
    int total = 0;
    for (int t = 0; t < num_threads; t++)
        total += ctxs[t].count;

    if (total != max_id) {
        fprintf(stderr, "  FAIL: total allocs = %d, expected %d\n", total, max_id);
        return -1;
    }

    /* Use a seen-array to detect duplicates and range violations */
    char *seen = (char *)calloc(max_id + 1, sizeof(char));
    assert(seen != NULL);

    for (int t = 0; t < num_threads; t++) {
        for (int i = 0; i < ctxs[t].count; i++) {
            int id = ctxs[t].ids[i];

            /* Range check */
            if (id < 1 || id > max_id) {
                fprintf(stderr, "  FAIL: ID %d out of range [1, %d]\n", id, max_id);
                free(seen);
                return -1;
            }

            /* Duplicate check */
            if (seen[id]) {
                fprintf(stderr, "  FAIL: duplicate ID %d\n", id);
                free(seen);
                return -1;
            }
            seen[id] = 1;
        }
    }

    free(seen);
    return 0;
}

/*
 * Run one concurrent allocation scenario.
 * Returns 0 on success, -1 on failure.
 */
static int run_scenario(int max_id, int num_threads, const char *label)
{
    printf("  Scenario: %s (N=%d, T=%d) ... ", label, max_id, num_threads);
    fflush(stdout);

    /* Initialize allocator */
    BitmapIdAllocator allocator;
    int rc = idAllocInit(&allocator, max_id);
    assert(rc == 0);

    /* Allocate per-thread contexts */
    ThreadCtx *ctxs = (ThreadCtx *)calloc(num_threads, sizeof(ThreadCtx));
    assert(ctxs != NULL);

    pthread_t *threads = (pthread_t *)malloc(num_threads * sizeof(pthread_t));
    assert(threads != NULL);

    for (int t = 0; t < num_threads; t++) {
        ctxs[t].allocator = &allocator;
        ctxs[t].capacity = max_id; /* Worst case: one thread gets all IDs */
        ctxs[t].ids = (int *)malloc(max_id * sizeof(int));
        assert(ctxs[t].ids != NULL);
        ctxs[t].count = 0;
    }

    /* Spawn threads */
    for (int t = 0; t < num_threads; t++) {
        rc = pthread_create(&threads[t], NULL, alloc_worker, &ctxs[t]);
        assert(rc == 0);
    }

    /* Wait for all threads to finish */
    for (int t = 0; t < num_threads; t++) {
        rc = pthread_join(threads[t], NULL);
        assert(rc == 0);
    }

    /* Verify results */
    int result = verify_results(ctxs, num_threads, max_id);

    /* Cleanup */
    for (int t = 0; t < num_threads; t++)
        free(ctxs[t].ids);
    free(ctxs);
    free(threads);
    free(allocator.bitmap);

    if (result == 0)
        printf("PASS\n");
    else
        printf("FAIL\n");

    return result;
}

int main(void)
{
    int failures = 0;

    printf("test_concurrent: concurrent uniqueness tests\n");

    /* Scenario 1: N=100, T=8 threads */
    if (run_scenario(100, 8, "moderate pool, 8 threads") != 0)
        failures++;

    /* Scenario 2: N=500, T=32 threads (high contention) */
    if (run_scenario(500, 32, "medium pool, 32 threads") != 0)
        failures++;

    /* Scenario 3: N=1000, T=8 threads (larger pool, moderate contention) */
    if (run_scenario(1000, 8, "large pool, 8 threads") != 0)
        failures++;

    if (failures == 0)
        printf("test_concurrent: ALL PASSED\n");
    else
        printf("test_concurrent: %d scenario(s) FAILED\n", failures);

    return failures == 0 ? 0 : 1;
}
