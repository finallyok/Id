/*
 * test_free.c - Deallocation and error handling tests
 *
 * Tests:
 *   - Free of a valid allocated ID returns 0 and clears the bit
 *   - Free of ID 0 returns -1 (out of range)
 *   - Free of ID N+1 returns -1 (out of range)
 *   - Double-free returns -2 and bitmap is unchanged
 */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "../bitmap_id_allocator.h"

static void test_free_valid_id(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate an ID */
    int id = idAlloc(&alloc);
    assert(id == 1);

    /* Verify the bit is set (allocated) */
    unsigned int bit_idx = (unsigned int)(id - 1);
    unsigned int word_idx = bit_idx / BITS_PER_WORD;
    unsigned long mask = 1UL << (bit_idx % BITS_PER_WORD);
    assert((alloc.bitmap[word_idx] & mask) != 0 && "Bit should be set after alloc");

    /* Free it */
    rc = idFree(&alloc, id);
    assert(rc == 0 && "Free of valid allocated ID should return 0");

    /* Verify the bit is cleared */
    assert((alloc.bitmap[word_idx] & mask) == 0 && "Bit should be cleared after free");

    /* Verify allocated_count decremented */
    assert(alloc.allocated_count == 0 && "allocated_count should be 0 after freeing the only ID");

    free(alloc.bitmap);
    printf("  PASS: test_free_valid_id\n");
}

static void test_free_multiple_ids(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate 5 IDs */
    for (int i = 1; i <= 5; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }
    assert(alloc.allocated_count == 5);

    /* Free ID 3 */
    rc = idFree(&alloc, 3);
    assert(rc == 0);
    assert(alloc.allocated_count == 4);

    /* Free ID 1 */
    rc = idFree(&alloc, 1);
    assert(rc == 0);
    assert(alloc.allocated_count == 3);

    /* Free ID 5 */
    rc = idFree(&alloc, 5);
    assert(rc == 0);
    assert(alloc.allocated_count == 2);

    /* Verify bits are cleared for freed IDs */
    unsigned long mask;
    mask = 1UL << 0; /* ID 1, bit 0 */
    assert((alloc.bitmap[0] & mask) == 0);
    mask = 1UL << 2; /* ID 3, bit 2 */
    assert((alloc.bitmap[0] & mask) == 0);
    mask = 1UL << 4; /* ID 5, bit 4 */
    assert((alloc.bitmap[0] & mask) == 0);

    /* Verify bits still set for non-freed IDs */
    mask = 1UL << 1; /* ID 2, bit 1 */
    assert((alloc.bitmap[0] & mask) != 0);
    mask = 1UL << 3; /* ID 4, bit 3 */
    assert((alloc.bitmap[0] & mask) != 0);

    free(alloc.bitmap);
    printf("  PASS: test_free_multiple_ids\n");
}

static void test_free_id_zero_invalid(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Save bitmap state before invalid free */
    unsigned long bitmap_before = alloc.bitmap[0];

    /* Free ID 0 — out of range [1, max_id] */
    rc = idFree(&alloc, 0);
    assert(rc == -1 && "Free of ID 0 should return -1");

    /* Bitmap should be unchanged */
    assert(alloc.bitmap[0] == bitmap_before && "Bitmap should be unchanged after invalid free");
    assert(alloc.allocated_count == 0 && "allocated_count should be unchanged");

    free(alloc.bitmap);
    printf("  PASS: test_free_id_zero_invalid\n");
}

static void test_free_id_beyond_max_invalid(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Free ID N+1 = 11 — out of range */
    rc = idFree(&alloc, 11);
    assert(rc == -1 && "Free of ID N+1 should return -1");

    /* Free a very large ID */
    rc = idFree(&alloc, 1000);
    assert(rc == -1 && "Free of ID 1000 should return -1");

    /* Free a negative ID */
    rc = idFree(&alloc, -5);
    assert(rc == -1 && "Free of negative ID should return -1");

    assert(alloc.allocated_count == 0 && "allocated_count should be unchanged");

    free(alloc.bitmap);
    printf("  PASS: test_free_id_beyond_max_invalid\n");
}

static void test_free_double_free(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate an ID */
    int id = idAlloc(&alloc);
    assert(id == 1);
    assert(alloc.allocated_count == 1);

    /* Free it once — should succeed */
    rc = idFree(&alloc, id);
    assert(rc == 0 && "First free should return 0");
    assert(alloc.allocated_count == 0);

    /* Save bitmap state */
    unsigned long bitmap_before = alloc.bitmap[0];

    /* Double free — should return -2 */
    rc = idFree(&alloc, id);
    assert(rc == -2 && "Double free should return -2");

    /* Bitmap should be unchanged after double-free */
    assert(alloc.bitmap[0] == bitmap_before && "Bitmap should be unchanged after double-free");
    assert(alloc.allocated_count == 0 && "allocated_count should be unchanged after double-free");

    free(alloc.bitmap);
    printf("  PASS: test_free_double_free\n");
}

static void test_free_never_allocated(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Try to free ID 5 without ever allocating it — bit is 0, so double-free logic applies */
    rc = idFree(&alloc, 5);
    assert(rc == -2 && "Free of never-allocated ID should return -2");

    assert(alloc.allocated_count == 0 && "allocated_count should be unchanged");

    free(alloc.bitmap);
    printf("  PASS: test_free_never_allocated\n");
}

int main(void)
{
    printf("test_free: Running deallocation tests...\n");
    test_free_valid_id();
    test_free_multiple_ids();
    test_free_id_zero_invalid();
    test_free_id_beyond_max_invalid();
    test_free_double_free();
    test_free_never_allocated();
    printf("test_free: ALL PASSED\n");
    return 0;
}
