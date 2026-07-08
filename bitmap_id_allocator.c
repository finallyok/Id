#include "bitmap_id_allocator.h"
#include <stdlib.h>
#include <string.h>

int idAllocInit(BitmapIdAllocator *allocator, int max_id)
{
    if (max_id <= 0)
        return -1;

    unsigned int num_words = BITMAP_WORDS(max_id);

    /* Allocate and zero-initialize the bitmap array */
    unsigned long *bitmap = (unsigned long *)calloc(num_words, sizeof(unsigned long));
    if (!bitmap)
        return -1;

    allocator->bitmap = bitmap;
    allocator->max_id = (unsigned int)max_id;
    allocator->num_words = num_words;
    allocator->cursor = 0;
    allocator->allocated_count = 0;
    allocator->lock = 0;

    /* Pre-set trailing sentinel bits in the last word.
     * If max_id is not word-aligned, bits at positions max_id%BITS_PER_WORD
     * through BITS_PER_WORD-1 in the last word must be set to 1.
     */
    unsigned int trailing_bits = (unsigned int)max_id % BITS_PER_WORD;
    if (trailing_bits != 0) {
        /* Create a mask with bits [trailing_bits .. BITS_PER_WORD-1] set to 1 */
        unsigned long sentinel_mask = ~((1UL << trailing_bits) - 1);
        allocator->bitmap[num_words - 1] = sentinel_mask;
    }

    return 0;
}

int idAlloc(BitmapIdAllocator *allocator)
{
    /* Fast-path exhaustion check: if allocated_count == max_id, no scan needed */
    unsigned int count;
    __atomic_load(&allocator->allocated_count, &count, __ATOMIC_SEQ_CST);
    if (count >= allocator->max_id)
        return -1;

    /* Load the current cursor position atomically (0-based bit index) */
    unsigned int cur;
    __atomic_load(&allocator->cursor, &cur, __ATOMIC_SEQ_CST);

    unsigned int max_id = allocator->max_id;
    unsigned int num_words = allocator->num_words;

    /* Determine starting word and bit position from cursor */
    unsigned int start_word = cur / BITS_PER_WORD;
    unsigned int start_bit_pos = cur % BITS_PER_WORD;

    /* Phase 1: Scan from the cursor's word through the end of the bitmap */
    for (unsigned int w = start_word; w < num_words; w++) {
        unsigned long word;
        __atomic_load(&allocator->bitmap[w], &word, __ATOMIC_SEQ_CST);

        /* If word is fully allocated, skip to next word */
        if (word == ~0UL)
            continue;

        /* Determine the starting bit position within this word */
        unsigned int bit_start = (w == start_word) ? start_bit_pos : 0;

        for (unsigned int bit_pos = bit_start; bit_pos < BITS_PER_WORD; bit_pos++) {
            unsigned long mask = 1UL << bit_pos;

            /* Check if this bit position corresponds to a valid ID */
            unsigned int bit_idx = w * BITS_PER_WORD + bit_pos;
            if (bit_idx >= max_id)
                break; /* Past valid range, move to wrap-around phase */

            /* Check if bit appears free in our loaded word */
            if (word & mask)
                continue; /* Bit is set (allocated), try next */

            /* Attempt to claim this bit atomically */
            unsigned long old = __atomic_fetch_or(&allocator->bitmap[w], mask, __ATOMIC_SEQ_CST);

            if (old & mask) {
                /* Bit was already set by another thread (contention), try next bit */
                continue;
            }

            /* Successfully claimed the bit. Increment allocated_count. */
            __atomic_fetch_add(&allocator->allocated_count, 1, __ATOMIC_SEQ_CST);

            /* Advance cursor to the next position (wrap around to 0 at max_id).
             * Use CAS — if it fails, another thread already advanced it, which is fine. */
            unsigned int new_cursor = (bit_idx + 1) % max_id;
            __atomic_compare_exchange_n(&allocator->cursor, &cur, new_cursor,
                                        0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);

            /* Return the allocated ID (1-indexed) */
            return (int)(bit_idx + 1);
        }
    }

    /* Phase 2: Wrap-around — acquire spinlock, reset cursor to 0, release spinlock */
    spinLock(&allocator->lock);
    __atomic_store_n(&allocator->cursor, 0, __ATOMIC_SEQ_CST);
    spinUnlock(&allocator->lock);

    /* Re-check exhaustion after wrap (another thread may have exhausted the pool) */
    __atomic_load(&allocator->allocated_count, &count, __ATOMIC_SEQ_CST);
    if (count >= max_id)
        return -1;

    /* Scan from word 0 up to and including the original start_word */
    unsigned int wrap_end_word = start_word;
    /* Include the start_word since we may have started mid-word originally */
    for (unsigned int w = 0; w <= wrap_end_word && w < num_words; w++) {
        unsigned long word;
        __atomic_load(&allocator->bitmap[w], &word, __ATOMIC_SEQ_CST);

        /* If word is fully allocated, skip to next word */
        if (word == ~0UL)
            continue;

        /* For the last word in the wrap scan (the original start_word),
         * scan all bits up to and including the original start_bit_pos
         * to cover any bits we may have skipped in phase 1. Actually,
         * scan the entire word — if we find a free bit anywhere in the
         * start_word that we missed, we should claim it. */
        unsigned int bit_end = BITS_PER_WORD;
        if (w == wrap_end_word) {
            /* Scan up to (but not past) the start_bit_pos we originally began at,
             * since bits at and after start_bit_pos were already scanned in phase 1.
             * However, if start_bit_pos is 0, we already scanned from the beginning
             * of this word in phase 1, so skip it entirely. */
            if (start_bit_pos == 0 && w == start_word)
                break;
            bit_end = start_bit_pos;
        }

        for (unsigned int bit_pos = 0; bit_pos < bit_end; bit_pos++) {
            unsigned long mask = 1UL << bit_pos;

            /* Check if this bit position corresponds to a valid ID */
            unsigned int bit_idx = w * BITS_PER_WORD + bit_pos;
            if (bit_idx >= max_id)
                return -1; /* Past valid range */

            /* Check if bit appears free in our loaded word */
            if (word & mask)
                continue; /* Bit is set (allocated), try next */

            /* Attempt to claim this bit atomically */
            unsigned long old = __atomic_fetch_or(&allocator->bitmap[w], mask, __ATOMIC_SEQ_CST);

            if (old & mask) {
                /* Bit was already set by another thread (contention), try next bit */
                continue;
            }

            /* Successfully claimed the bit. Increment allocated_count. */
            __atomic_fetch_add(&allocator->allocated_count, 1, __ATOMIC_SEQ_CST);

            /* Advance cursor to the next position.
             * Use CAS — if it fails, another thread already advanced it. */
            unsigned int new_cursor = (bit_idx + 1) % max_id;
            unsigned int expected = 0;
            __atomic_compare_exchange_n(&allocator->cursor, &expected, new_cursor,
                                        0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);

            /* Return the allocated ID (1-indexed) */
            return (int)(bit_idx + 1);
        }
    }

    /* Full wrap-around scan completed, no free bit found */
    return -1;
}

int idFree(BitmapIdAllocator *allocator, int id)
{
    /* Validate id is in [1, max_id]; return -1 on out-of-range */
    if (id < 1 || (unsigned int)id > allocator->max_id)
        return -1;

    /* Compute bit index, word index, and mask */
    unsigned int bit_idx = (unsigned int)(id - 1);
    unsigned int word_idx = bit_idx / BITS_PER_WORD;
    unsigned int bit_pos = bit_idx % BITS_PER_WORD;
    unsigned long mask = 1UL << bit_pos;

    /* Read the current word atomically; if bit is already 0, it's a double-free */
    unsigned long word;
    __atomic_load(&allocator->bitmap[word_idx], &word, __ATOMIC_SEQ_CST);
    if ((word & mask) == 0)
        return -2;

    /* Clear the bit atomically. The old value tells us if we actually cleared it
     * or if another thread beat us to it (concurrent double-free). */
    unsigned long old = __atomic_fetch_and(&allocator->bitmap[word_idx], ~mask, __ATOMIC_SEQ_CST);
    if ((old & mask) == 0) {
        /* Bit was already 0 when we performed the fetch_and — another thread freed it first */
        return -2;
    }

    /* Successfully freed. Decrement allocated_count atomically. */
    __atomic_fetch_sub(&allocator->allocated_count, 1, __ATOMIC_SEQ_CST);

    return 0;
}

int idAllocCapacity(const BitmapIdAllocator *allocator)
{
    return (int)allocator->max_id;
}
