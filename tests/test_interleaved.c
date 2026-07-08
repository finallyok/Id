/*
 * test_interleaved.c - Interleaved alloc/free concurrency test
 *
 * Spawns T threads, each performing a mixed sequence of alloc and free
 * operations. After all threads complete, verifies bitmap consistency:
 *   popcount(valid bitmap bits) == allocated_count == total IDs still held
 *
 * Requirements: 5.1, 5.2
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <pthread.h>
#include "../bitmap_id_allocator.h"

#define MAX_ID       200
#define NUM_THREADS  8
#define ITERATIONS   100

/* Per-thread state: tracks which IDs this thread currently holds */
typedef struct {
    BitmapIdAllocator *allocator;
    int held_ids[ITERATIONS];  /* IDs currently held (0 means slot is empty) */
    int held_count;            /* Number of IDs currently held */
    int thread_idx;
} ThreadArg;

static void *thread_func(void *arg)
{
    ThreadArg *ta = (ThreadArg *)arg;
    BitmapIdAllocator *alloc = ta->allocator;

    ta->held_count = 0;
    memset(ta->held_ids, 0, sizeof(ta->held_ids));

    for (int i = 0; i < ITERATIONS; i++) {
        /*
         * Deterministic pattern: free every 3rd iteration (when i % 3 == 2),
         * allocate otherwise. This gives roughly 2/3 allocs and 1/3 frees,
         * ensuring threads end up holding some IDs at the end.
         */
        if (i % 3 == 2) {
            /* Free the most recently held ID, if we have one */
            if (ta->held_count > 0) {
                int idx = ta->held_count - 1;
                int id = ta->held_ids[idx];
                int ret = idFree(alloc, id);
                /* Free should succeed since we own this ID */
                assert(ret == 0);
                ta->held_ids[idx] = 0;
                ta->held_count--;
            }
        } else {
            /* Allocate */
            int id = idAlloc(alloc);
            if (id > 0) {
                ta->held_ids[ta->held_count] = id;
                ta->held_count++;
            }
        }
    }

    return NULL;
}

/*
 * Count the number of set bits in the bitmap, restricted to valid
 * bit positions [0, max_id - 1]. Trailing sentinel bits are excluded.
 */
static unsigned int bitmap_popcount_valid(const BitmapIdAllocator *alloc)
{
    unsigned int count = 0;
    unsigned int max_id = alloc->max_id;
    unsigned int num_words = alloc->num_words;

    for (unsigned int w = 0; w < num_words; w++) {
        unsigned long word = alloc->bitmap[w];

        /* For the last word, mask out sentinel/trailing bits */
        if (w == num_words - 1) {
            unsigned int valid_bits_in_last = max_id % BITS_PER_WORD;
            if (valid_bits_in_last != 0) {
                /* Keep only bits [0, valid_bits_in_last - 1] */
                unsigned long valid_mask = (1UL << valid_bits_in_last) - 1;
                word &= valid_mask;
            }
            /* If valid_bits_in_last == 0, the entire last word is valid */
        }

        /* Use __builtin_popcountl for unsigned long */
        count += (unsigned int)__builtin_popcountl(word);
    }

    return count;
}

int main(void)
{
    BitmapIdAllocator allocator;
    int ret;

    ret = idAllocInit(&allocator, MAX_ID);
    assert(ret == 0);

    pthread_t threads[NUM_THREADS];
    ThreadArg args[NUM_THREADS];

    /* Launch threads */
    for (int t = 0; t < NUM_THREADS; t++) {
        args[t].allocator = &allocator;
        args[t].thread_idx = t;
        ret = pthread_create(&threads[t], NULL, thread_func, &args[t]);
        assert(ret == 0);
    }

    /* Wait for all threads to finish */
    for (int t = 0; t < NUM_THREADS; t++) {
        pthread_join(threads[t], NULL);
    }

    /* Verification: count IDs still held across all threads */
    int total_held = 0;
    for (int t = 0; t < NUM_THREADS; t++) {
        total_held += args[t].held_count;
    }

    /* Compute popcount of valid bits in the bitmap */
    unsigned int popcount = bitmap_popcount_valid(&allocator);

    /* Read allocated_count */
    unsigned int alloc_count;
    __atomic_load(&allocator.allocated_count, &alloc_count, __ATOMIC_SEQ_CST);

    printf("test_interleaved: total_held=%d, popcount=%u, allocated_count=%u\n",
           total_held, popcount, alloc_count);

    /* Verify consistency */
    assert(popcount == alloc_count);
    assert(popcount == (unsigned int)total_held);

    /* Additional sanity: all held IDs should be in valid range and marked allocated */
    for (int t = 0; t < NUM_THREADS; t++) {
        for (int i = 0; i < args[t].held_count; i++) {
            int id = args[t].held_ids[i];
            assert(id >= 1 && (unsigned int)id <= allocator.max_id);

            /* Verify the bit is set for this ID */
            unsigned int bit_idx = (unsigned int)(id - 1);
            unsigned int word_idx = bit_idx / BITS_PER_WORD;
            unsigned int bit_pos = bit_idx % BITS_PER_WORD;
            unsigned long mask = 1UL << bit_pos;
            assert(allocator.bitmap[word_idx] & mask);
        }
    }

    /* Cleanup */
    free(allocator.bitmap);

    printf("test_interleaved: PASS\n");
    return 0;
}
