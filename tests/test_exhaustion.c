/*
 * test_exhaustion.c - Exhaustion and recovery tests
 *
 * Tests:
 *   - Exhaust all IDs then alloc returns -1
 *   - Exhaust then free one then alloc succeeds (recovery)
 *   - idAllocCapacity returns the correct value
 */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "../bitmap_id_allocator.h"

static void test_exhaust_all_returns_minus1(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 20);
    assert(rc == 0);

    /* Allocate all 20 IDs */
    for (int i = 1; i <= 20; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Next alloc should return -1 */
    int id = idAlloc(&alloc);
    assert(id == -1 && "Alloc after exhaustion should return -1");

    /* Repeated calls should also return -1 */
    id = idAlloc(&alloc);
    assert(id == -1 && "Repeated alloc after exhaustion should return -1");

    id = idAlloc(&alloc);
    assert(id == -1 && "Repeated alloc after exhaustion should return -1");

    free(alloc.bitmap);
    printf("  PASS: test_exhaust_all_returns_minus1\n");
}

static void test_exhaust_then_free_one_recovers(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 20);
    assert(rc == 0);

    /* Allocate all 20 IDs */
    for (int i = 1; i <= 20; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1);

    /* Free ID 7 */
    rc = idFree(&alloc, 7);
    assert(rc == 0 && "Free of allocated ID should succeed");

    /* Now alloc should recover and return ID 7 */
    id = idAlloc(&alloc);
    assert(id == 7 && "After freeing ID 7, alloc should recover and return 7");

    /* Exhausted again */
    id = idAlloc(&alloc);
    assert(id == -1 && "After re-exhaustion, alloc should return -1");

    free(alloc.bitmap);
    printf("  PASS: test_exhaust_then_free_one_recovers\n");
}

static void test_exhaust_then_free_multiple_recovers(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate all 10 IDs */
    for (int i = 1; i <= 10; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1);

    /* Free IDs 3, 7, 1 (in non-sequential order) */
    rc = idFree(&alloc, 3);
    assert(rc == 0);
    rc = idFree(&alloc, 7);
    assert(rc == 0);
    rc = idFree(&alloc, 1);
    assert(rc == 0);

    /* Alloc should find freed IDs. Cursor was at 0 after wrapping,
     * so it should find ID 1 first, then 3, then 7. */
    id = idAlloc(&alloc);
    assert(id == 1 && "Recovery should find ID 1 first");

    id = idAlloc(&alloc);
    assert(id == 3 && "Recovery should find ID 3 second");

    id = idAlloc(&alloc);
    assert(id == 7 && "Recovery should find ID 7 third");

    /* Exhausted again */
    id = idAlloc(&alloc);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: test_exhaust_then_free_multiple_recovers\n");
}

static void test_capacity_returns_correct_value(void)
{
    BitmapIdAllocator alloc;

    /* Test with N=10 */
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);
    assert(idAllocCapacity(&alloc) == 10 && "Capacity should be 10");
    free(alloc.bitmap);

    /* Test with N=64 */
    rc = idAllocInit(&alloc, 64);
    assert(rc == 0);
    assert(idAllocCapacity(&alloc) == 64 && "Capacity should be 64");
    free(alloc.bitmap);

    /* Test with N=65 */
    rc = idAllocInit(&alloc, 65);
    assert(rc == 0);
    assert(idAllocCapacity(&alloc) == 65 && "Capacity should be 65");
    free(alloc.bitmap);

    /* Test with N=1000 */
    rc = idAllocInit(&alloc, 1000);
    assert(rc == 0);
    assert(idAllocCapacity(&alloc) == 1000 && "Capacity should be 1000");
    free(alloc.bitmap);

    printf("  PASS: test_capacity_returns_correct_value\n");
}

static void test_exhaust_cross_word_boundary(void)
{
    /*
     * N=65 (crosses word boundary): exhaust all, free ID 65 (in second word),
     * then alloc should recover it.
     */
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 65);
    assert(rc == 0);

    /* Allocate all 65 IDs */
    for (int i = 1; i <= 65; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1);

    /* Free ID 65 (bit_idx = 64, word 1, bit 0) */
    rc = idFree(&alloc, 65);
    assert(rc == 0);

    /* Alloc should recover ID 65 */
    id = idAlloc(&alloc);
    assert(id == 65 && "Recovery should find freed ID 65 across word boundary");

    /* Exhausted again */
    id = idAlloc(&alloc);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: test_exhaust_cross_word_boundary\n");
}

int main(void)
{
    printf("test_exhaustion: Running exhaustion and recovery tests...\n");
    test_exhaust_all_returns_minus1();
    test_exhaust_then_free_one_recovers();
    test_exhaust_then_free_multiple_recovers();
    test_capacity_returns_correct_value();
    test_exhaust_cross_word_boundary();
    printf("test_exhaustion: ALL PASSED\n");
    return 0;
}
