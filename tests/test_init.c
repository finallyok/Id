/*
 * test_init.c - Initialization and invalid-config tests
 *
 * Tests idAllocInit with various N values:
 *   - N=1 (minimum valid)
 *   - N=64 (exact word boundary)
 *   - N=65 (one extra bit into second word)
 *   - N=128 (two full words)
 *   - N=0 (invalid, returns -1)
 *   - N=-1 (invalid, returns -1)
 * Verifies sentinel bits and valid bits after each valid init.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "../bitmap_id_allocator.h"

/* Helper: verify that bits 0..max_id-1 are all 0 (free) and trailing bits are 1 (sentinel) */
static void verify_bitmap_state(BitmapIdAllocator *alloc, int max_id)
{
    unsigned int num_words = alloc->num_words;

    /* Check each valid bit is 0 */
    for (int i = 0; i < max_id; i++) {
        unsigned int word_idx = (unsigned int)i / BITS_PER_WORD;
        unsigned int bit_pos = (unsigned int)i % BITS_PER_WORD;
        unsigned long mask = 1UL << bit_pos;
        assert((alloc->bitmap[word_idx] & mask) == 0 &&
               "Valid bit should be 0 (free) after init");
    }

    /* Check trailing sentinel bits in the last word are 1 */
    unsigned int trailing_start = (unsigned int)max_id % BITS_PER_WORD;
    if (trailing_start != 0) {
        unsigned int last_word_idx = num_words - 1;
        for (unsigned int bit_pos = trailing_start; bit_pos < BITS_PER_WORD; bit_pos++) {
            unsigned long mask = 1UL << bit_pos;
            assert((alloc->bitmap[last_word_idx] & mask) != 0 &&
                   "Trailing sentinel bit should be 1 after init");
        }
    }
}

static void test_init_n1(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 1);
    assert(rc == 0 && "Init with N=1 should succeed");
    assert(alloc.max_id == 1);
    assert(alloc.num_words == 1);
    assert(alloc.cursor == 0);
    assert(alloc.allocated_count == 0);
    verify_bitmap_state(&alloc, 1);
    free(alloc.bitmap);
    printf("  PASS: test_init_n1\n");
}

static void test_init_n64(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 64);
    assert(rc == 0 && "Init with N=64 should succeed");
    assert(alloc.max_id == 64);
    assert(alloc.num_words == 1);
    assert(alloc.cursor == 0);
    assert(alloc.allocated_count == 0);
    /* N=64 is exactly one word, no trailing sentinels */
    assert(alloc.bitmap[0] == 0UL && "Full word should be all zeros for N=64");
    free(alloc.bitmap);
    printf("  PASS: test_init_n64\n");
}

static void test_init_n65(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 65);
    assert(rc == 0 && "Init with N=65 should succeed");
    assert(alloc.max_id == 65);
    assert(alloc.num_words == 2);
    assert(alloc.cursor == 0);
    assert(alloc.allocated_count == 0);
    verify_bitmap_state(&alloc, 65);
    /* First word should be all zeros (64 valid bits) */
    assert(alloc.bitmap[0] == 0UL);
    /* Second word: bit 0 is valid (free=0), bits 1..63 are sentinels (=1) */
    unsigned long expected_last = ~((1UL << 1) - 1); /* bits 1..63 set */
    assert(alloc.bitmap[1] == expected_last);
    free(alloc.bitmap);
    printf("  PASS: test_init_n65\n");
}

static void test_init_n128(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 128);
    assert(rc == 0 && "Init with N=128 should succeed");
    assert(alloc.max_id == 128);
    assert(alloc.num_words == 2);
    assert(alloc.cursor == 0);
    assert(alloc.allocated_count == 0);
    /* Both words exactly full, no trailing sentinels */
    assert(alloc.bitmap[0] == 0UL);
    assert(alloc.bitmap[1] == 0UL);
    free(alloc.bitmap);
    printf("  PASS: test_init_n128\n");
}

static void test_init_n0_invalid(void)
{
    BitmapIdAllocator alloc;
    memset(&alloc, 0xAA, sizeof(alloc)); /* Fill with garbage */
    int rc = idAllocInit(&alloc, 0);
    assert(rc == -1 && "Init with N=0 should return -1");
    printf("  PASS: test_init_n0_invalid\n");
}

static void test_init_negative_invalid(void)
{
    BitmapIdAllocator alloc;
    memset(&alloc, 0xAA, sizeof(alloc)); /* Fill with garbage */
    int rc = idAllocInit(&alloc, -1);
    assert(rc == -1 && "Init with N=-1 should return -1");
    printf("  PASS: test_init_negative_invalid\n");
}

int main(void)
{
    printf("test_init: Running initialization tests...\n");
    test_init_n1();
    test_init_n64();
    test_init_n65();
    test_init_n128();
    test_init_n0_invalid();
    test_init_negative_invalid();
    printf("test_init: ALL PASSED\n");
    return 0;
}
