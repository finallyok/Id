/**
 * test_init.c — Initialization tests for bitmap ID allocator with reserved range.
 *
 * Tests idAllocInit() with various valid/invalid (N, M) pairs and verifies
 * bitmap state, cursor positions, and sentinel bits.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_valid_init_100_10(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);
    assert(alloc.max_id == 100);
    assert(alloc.reserved_end == 10);
    assert(alloc.reserved_cursor == 0);
    assert(alloc.normal_cursor == 11);
    assert(alloc.allocated_count == 0);

    /* All bits [0..100] should be 0 (free) */
    for (unsigned int i = 0; i <= 100; i++) {
        unsigned int word_idx = i / BITS_PER_WORD;
        unsigned int bit_pos = i % BITS_PER_WORD;
        assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) == 0);
    }

    /* Sentinel bits beyond 100 in last word should be 1 */
    unsigned int total_ids = 101;
    unsigned int trailing = total_ids % BITS_PER_WORD;
    if (trailing != 0) {
        for (unsigned int i = trailing; i < BITS_PER_WORD; i++) {
            assert((alloc.bitmap[alloc.num_words - 1] & (1UL << i)) != 0);
        }
    }

    free(alloc.bitmap);
    printf("  PASS: valid init (100, 10)\n");
}

static void test_valid_init_64_0(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 64, 0);
    assert(ret == 0);
    assert(alloc.max_id == 64);
    assert(alloc.reserved_end == 0);
    assert(alloc.reserved_cursor == 0);
    assert(alloc.normal_cursor == 1);
    assert(alloc.allocated_count == 0);

    /* All bits [0..64] should be 0 */
    for (unsigned int i = 0; i <= 64; i++) {
        unsigned int word_idx = i / BITS_PER_WORD;
        unsigned int bit_pos = i % BITS_PER_WORD;
        assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) == 0);
    }

    /* Sentinel bits beyond 64 */
    unsigned int total_ids = 65;
    unsigned int trailing = total_ids % BITS_PER_WORD;
    if (trailing != 0) {
        for (unsigned int i = trailing; i < BITS_PER_WORD; i++) {
            assert((alloc.bitmap[alloc.num_words - 1] & (1UL << i)) != 0);
        }
    }

    free(alloc.bitmap);
    printf("  PASS: valid init (64, 0)\n");
}

static void test_valid_init_65_63(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 65, 63);
    assert(ret == 0);
    assert(alloc.max_id == 65);
    assert(alloc.reserved_end == 63);
    assert(alloc.reserved_cursor == 0);
    assert(alloc.normal_cursor == 64);
    assert(alloc.allocated_count == 0);

    /* All bits [0..65] should be 0 */
    for (unsigned int i = 0; i <= 65; i++) {
        unsigned int word_idx = i / BITS_PER_WORD;
        unsigned int bit_pos = i % BITS_PER_WORD;
        assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) == 0);
    }

    free(alloc.bitmap);
    printf("  PASS: valid init (65, 63)\n");
}

static void test_valid_init_128_64(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 128, 64);
    assert(ret == 0);
    assert(alloc.max_id == 128);
    assert(alloc.reserved_end == 64);
    assert(alloc.reserved_cursor == 0);
    assert(alloc.normal_cursor == 65);
    assert(alloc.allocated_count == 0);

    /* All bits [0..128] should be 0 */
    for (unsigned int i = 0; i <= 128; i++) {
        unsigned int word_idx = i / BITS_PER_WORD;
        unsigned int bit_pos = i % BITS_PER_WORD;
        assert((alloc.bitmap[word_idx] & (1UL << bit_pos)) == 0);
    }

    /* Sentinel bits beyond 128 */
    unsigned int total_ids = 129;
    unsigned int trailing = total_ids % BITS_PER_WORD;
    if (trailing != 0) {
        for (unsigned int i = trailing; i < BITS_PER_WORD; i++) {
            assert((alloc.bitmap[alloc.num_words - 1] & (1UL << i)) != 0);
        }
    }

    free(alloc.bitmap);
    printf("  PASS: valid init (128, 64)\n");
}

static void test_invalid_max_id_zero(void)
{
    idBitMap alloc;
    memset(&alloc, 0, sizeof(alloc));
    int ret = idAllocInit(&alloc, 0, 0);
    assert(ret == -1);
    printf("  PASS: invalid max_id=0 rejected\n");
}

static void test_invalid_max_id_negative(void)
{
    idBitMap alloc;
    memset(&alloc, 0, sizeof(alloc));
    int ret = idAllocInit(&alloc, -1, 0);
    assert(ret == -1);
    printf("  PASS: invalid max_id=-1 rejected\n");
}

static void test_invalid_reserved_end_negative(void)
{
    idBitMap alloc;
    memset(&alloc, 0, sizeof(alloc));
    int ret = idAllocInit(&alloc, 100, -1);
    assert(ret == -1);
    printf("  PASS: invalid reserved_end=-1 rejected\n");
}

static void test_invalid_reserved_end_ge_max_id(void)
{
    idBitMap alloc;
    memset(&alloc, 0, sizeof(alloc));
    int ret = idAllocInit(&alloc, 100, 100);
    assert(ret == -1);

    ret = idAllocInit(&alloc, 100, 150);
    assert(ret == -1);
    printf("  PASS: invalid reserved_end >= max_id rejected\n");
}

int main(void)
{
    printf("=== test_init ===\n");
    test_valid_init_100_10();
    test_valid_init_64_0();
    test_valid_init_65_63();
    test_valid_init_128_64();
    test_invalid_max_id_zero();
    test_invalid_max_id_negative();
    test_invalid_reserved_end_negative();
    test_invalid_reserved_end_ge_max_id();
    printf("=== ALL PASSED ===\n");
    return 0;
}
