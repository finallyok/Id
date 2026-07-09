#include "pidLib.h"
#include <stdlib.h>
#include <string.h>

/**
 * Internal helper: scan a contiguous range [range_start, range_end] of the bitmap
 * starting from *cursor_ptr, wrapping within the range. Returns the allocated bit
 * index on success, or -1 if the entire range is exhausted.
 */
static int scan_and_alloc(idBitMap *alloc,
                          unsigned int range_start,
                          unsigned int range_end,
                          unsigned int *cursor_ptr)
{
    unsigned int cur;
    __atomic_load(cursor_ptr, &cur, __ATOMIC_SEQ_CST);

    unsigned int range_size = range_end - range_start + 1;

    for (unsigned int i = 0; i < range_size; i++) {
        unsigned int bit_idx = range_start + ((cur - range_start + i) % range_size);
        unsigned int word_idx = bit_idx / BITS_PER_WORD;
        unsigned int bit_pos = bit_idx % BITS_PER_WORD;
        unsigned long mask = 1UL << bit_pos;

        /* Load the word atomically */
        unsigned long word;
        __atomic_load(&alloc->bitmap[word_idx], &word, __ATOMIC_SEQ_CST);

        /* If the entire word is fully allocated, skip remaining bits in this word */
        if (word == ~0UL) {
            /* Advance i to skip past the remaining bits in this word that fall
             * within our range. Calculate next bit_idx at the start of next word. */
            unsigned int next_word_start = (word_idx + 1) * BITS_PER_WORD;
            if (next_word_start <= range_end) {
                /* How many positions to skip: from current bit_idx to next_word_start - 1 */
                unsigned int skip = next_word_start - bit_idx - 1;
                i += skip;
            }
            continue;
        }

        /* Check if this specific bit is free */
        if (word & mask)
            continue; /* Bit is set (allocated), try next */

        /* Attempt to claim this bit atomically */
        unsigned long old = __atomic_fetch_or(&alloc->bitmap[word_idx], mask, __ATOMIC_SEQ_CST);

        if (old & mask) {
            /* Lost the race — another thread claimed it first */
            continue;
        }

        /* Success: advance cursor via CAS */
        unsigned int new_cursor = (bit_idx >= range_end) ? range_start : bit_idx + 1;
        __atomic_compare_exchange_n(cursor_ptr, &cur, new_cursor,
                                    0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);

        /* Increment allocated_count */
        __atomic_fetch_add(&alloc->allocated_count, 1, __ATOMIC_SEQ_CST);

        return (int)bit_idx;
    }

    /* Full range scanned, no free bit found */
    return -1;
}

int idAllocInit(idBitMap *allocator, int max_id, int reserved_end)
{
    /* Validate parameters */
    if (max_id <= 0 || reserved_end < 0 || reserved_end >= max_id)
        return -1;

    /* Total IDs = max_id + 1 (IDs 0 through max_id) */
    unsigned int total_ids = (unsigned int)max_id + 1;
    unsigned int num_words = BITMAP_WORDS(total_ids);

    /* Allocate and zero-initialize the bitmap array */
    unsigned long *bitmap = (unsigned long *)calloc(num_words, sizeof(unsigned long));
    if (!bitmap)
        return -1;

    allocator->bitmap = bitmap;
    allocator->max_id = (unsigned int)max_id;
    allocator->reserved_end = (unsigned int)reserved_end;
    allocator->num_words = num_words;
    allocator->reserved_cursor = 0;
    allocator->normal_cursor = (unsigned int)reserved_end + 1;
    allocator->allocated_count = 0;
    allocator->lock = 0;

    /* Set sentinel bits for positions beyond max_id in the last word */
    unsigned int trailing_bits = total_ids % BITS_PER_WORD;
    if (trailing_bits != 0) {
        /* Create a mask with bits [trailing_bits .. BITS_PER_WORD-1] set to 1 */
        unsigned long sentinel_mask = ~((1UL << trailing_bits) - 1);
        allocator->bitmap[num_words - 1] = sentinel_mask;
    }

    return 0;
}

int idAlloc(idBitMap *allocator, int isReserve)
{
    if (isReserve != 0) {
        return scan_and_alloc(allocator, 0, allocator->reserved_end,
                              &allocator->reserved_cursor);
    } else {
        return scan_and_alloc(allocator, allocator->reserved_end + 1,
                              allocator->max_id, &allocator->normal_cursor);
    }
}

int idFree(idBitMap *allocator, int id)
{
    /* Validate id is in [0, max_id] */
    if (id < 0 || (unsigned int)id > allocator->max_id)
        return -1;

    /* Compute bit index (direct, 0-indexed) */
    unsigned int bit_idx = (unsigned int)id;
    unsigned int word_idx = bit_idx / BITS_PER_WORD;
    unsigned int bit_pos = bit_idx % BITS_PER_WORD;
    unsigned long mask = 1UL << bit_pos;

    /* Load word atomically; if bit is already 0, it's a double-free */
    unsigned long word;
    __atomic_load(&allocator->bitmap[word_idx], &word, __ATOMIC_SEQ_CST);
    if ((word & mask) == 0)
        return -2;

    /* Clear the bit atomically */
    unsigned long old = __atomic_fetch_and(&allocator->bitmap[word_idx], ~mask, __ATOMIC_SEQ_CST);
    if ((old & mask) == 0) {
        /* Bit was already 0 when we performed the fetch_and — race condition */
        return -2;
    }

    /* Successfully freed. Decrement allocated_count atomically. */
    __atomic_fetch_sub(&allocator->allocated_count, 1, __ATOMIC_SEQ_CST);

    return 0;
}

int idAllocCapacity(const idBitMap *allocator)
{
    return (int)allocator->max_id + 1;
}
