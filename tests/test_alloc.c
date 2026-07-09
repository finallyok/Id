/**
 * test_alloc.c — Basic allocation tests for bitmap ID allocator with reserved range.
 *
 * Tests normal and reserved allocation, sequential ordering, and exhaustion.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void test_normal_alloc_range(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* Normal allocation should return IDs in [11, 100] */
    for (int i = 0; i < 10; i++) {
        int id = idAlloc(&alloc, 0);
        assert(id >= 11 && id <= 100);
    }

    free(alloc.bitmap);
    printf("  PASS: normal alloc returns IDs in [11, 100]\n");
}

static void test_reserved_alloc_range(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* Reserved allocation should return IDs in [0, 10] */
    for (int i = 0; i < 5; i++) {
        int id = idAlloc(&alloc, 1);
        assert(id >= 0 && id <= 10);
    }

    free(alloc.bitmap);
    printf("  PASS: reserved alloc returns IDs in [0, 10]\n");
}

static void test_sequential_normal(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* Allocate all normal IDs — should come in order 11, 12, ..., 100 */
    int normal_count = 100 - 10; /* 90 IDs */
    for (int i = 0; i < normal_count; i++) {
        int id = idAlloc(&alloc, 0);
        assert(id == 11 + i);
    }

    free(alloc.bitmap);
    printf("  PASS: sequential normal allocation in order\n");
}

static void test_sequential_reserved(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* Allocate all reserved IDs — should come in order 0, 1, ..., 10 */
    int reserved_count = 10 + 1; /* 11 IDs */
    for (int i = 0; i < reserved_count; i++) {
        int id = idAlloc(&alloc, 1);
        assert(id == i);
    }

    free(alloc.bitmap);
    printf("  PASS: sequential reserved allocation in order\n");
}

static void test_exhaustion_normal(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* Exhaust normal range */
    int normal_count = 100 - 10; /* 90 IDs: [11..100] */
    for (int i = 0; i < normal_count; i++) {
        int id = idAlloc(&alloc, 0);
        assert(id != -1);
    }

    /* Next normal alloc should return -1 */
    int id = idAlloc(&alloc, 0);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: normal range exhaustion returns -1\n");
}

static void test_exhaustion_reserved(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* Exhaust reserved range */
    int reserved_count = 10 + 1; /* 11 IDs: [0..10] */
    for (int i = 0; i < reserved_count; i++) {
        int id = idAlloc(&alloc, 1);
        assert(id != -1);
    }

    /* Next reserved alloc should return -1 */
    int id = idAlloc(&alloc, 1);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: reserved range exhaustion returns -1\n");
}

int main(void)
{
    printf("=== test_alloc ===\n");
    test_normal_alloc_range();
    test_reserved_alloc_range();
    test_sequential_normal();
    test_sequential_reserved();
    test_exhaustion_normal();
    test_exhaustion_reserved();
    printf("=== ALL PASSED ===\n");
    return 0;
}
