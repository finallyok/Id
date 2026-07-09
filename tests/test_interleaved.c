/**
 * test_interleaved.c — Interleaved alloc/free tests for bitmap ID allocator.
 *
 * Spawns threads doing mixed alloc/free on both ranges and verifies
 * that bitmap popcount matches allocated_count at the end.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define NUM_THREADS  8
#define OPS_PER_THREAD 500

typedef struct {
    idBitMap *alloc;
    unsigned int seed;
} thread_arg_t;

static void *interleaved_thread(void *arg)
{
    thread_arg_t *ta = (thread_arg_t *)arg;
    unsigned int seed = ta->seed;
    int held_ids[OPS_PER_THREAD];
    int held_count = 0;

    for (int i = 0; i < OPS_PER_THREAD; i++) {
        int action = rand_r(&seed) % 3; /* 0,1 = alloc, 2 = free */
        int isReserve = rand_r(&seed) % 2;

        if (action <= 1 || held_count == 0) {
            /* Allocate */
            int id = idAlloc(ta->alloc, isReserve);
            if (id != -1) {
                held_ids[held_count++] = id;
            }
        } else {
            /* Free a random held ID */
            int idx = rand_r(&seed) % held_count;
            int id = held_ids[idx];
            int ret = idFree(ta->alloc, id);
            assert(ret == 0);
            /* Remove from held list */
            held_ids[idx] = held_ids[--held_count];
        }
    }

    /* Free all remaining held IDs */
    for (int i = 0; i < held_count; i++) {
        int ret = idFree(ta->alloc, held_ids[i]);
        assert(ret == 0);
    }

    return NULL;
}

static unsigned int popcount_bitmap(const idBitMap *alloc)
{
    unsigned int count = 0;
    for (unsigned int i = 0; i <= alloc->max_id; i++) {
        unsigned int word_idx = i / BITS_PER_WORD;
        unsigned int bit_pos = i % BITS_PER_WORD;
        if (alloc->bitmap[word_idx] & (1UL << bit_pos))
            count++;
    }
    return count;
}

static void test_interleaved_consistency(void)
{
    idBitMap alloc;
    int N = 200, M = 50;
    int ret = idAllocInit(&alloc, N, M);
    assert(ret == 0);

    pthread_t threads[NUM_THREADS];
    thread_arg_t args[NUM_THREADS];

    for (int i = 0; i < NUM_THREADS; i++) {
        args[i].alloc = &alloc;
        args[i].seed = (unsigned int)(i * 12345 + 6789);
        pthread_create(&threads[i], NULL, interleaved_thread, &args[i]);
    }

    for (int i = 0; i < NUM_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }

    /* After all threads join and free their held IDs, everything should be free */
    unsigned int bitmap_set = popcount_bitmap(&alloc);
    unsigned int alloc_count = alloc.allocated_count;

    assert(bitmap_set == alloc_count);
    /* Since all threads freed their held IDs, both should be 0 */
    assert(bitmap_set == 0);
    assert(alloc_count == 0);

    free(alloc.bitmap);
    printf("  PASS: interleaved alloc/free — popcount == allocated_count == 0\n");
}

static void test_interleaved_partial(void)
{
    /*
     * Same as above but threads do NOT free their remaining IDs.
     * We just check popcount == allocated_count.
     */
    idBitMap alloc;
    int N = 200, M = 50;
    int ret = idAllocInit(&alloc, N, M);
    assert(ret == 0);

    /* Simpler version: use a single thread doing interleaved ops */
    unsigned int seed = 42;
    int held_ids[1024];
    int held_count = 0;

    for (int i = 0; i < 1000; i++) {
        int action = rand_r(&seed) % 3;
        int isReserve = rand_r(&seed) % 2;

        if (action <= 1 || held_count == 0) {
            int id = idAlloc(&alloc, isReserve);
            if (id != -1) {
                held_ids[held_count++] = id;
            }
        } else {
            int idx = rand_r(&seed) % held_count;
            int id = held_ids[idx];
            ret = idFree(&alloc, id);
            assert(ret == 0);
            held_ids[idx] = held_ids[--held_count];
        }
    }

    /* Verify popcount matches allocated_count */
    unsigned int bitmap_set = popcount_bitmap(&alloc);
    unsigned int alloc_count = alloc.allocated_count;
    assert(bitmap_set == alloc_count);

    /* Also verify popcount matches held_count */
    assert(bitmap_set == (unsigned int)held_count);

    /* Cleanup */
    for (int i = 0; i < held_count; i++) {
        idFree(&alloc, held_ids[i]);
    }

    free(alloc.bitmap);
    printf("  PASS: interleaved partial — popcount == allocated_count == held\n");
}

int main(void)
{
    printf("=== test_interleaved ===\n");
    test_interleaved_consistency();
    test_interleaved_partial();
    printf("=== ALL PASSED ===\n");
    return 0;
}
