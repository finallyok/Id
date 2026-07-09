/**
 * test_free.c — Free tests for bitmap ID allocator with reserved range.
 *
 * Tests valid free, out-of-range, double-free, and never-allocated scenarios.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void test_free_valid_allocated(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    int id = idAlloc(&alloc, 0);
    assert(id >= 11 && id <= 100);

    ret = idFree(&alloc, id);
    assert(ret == 0);

    free(alloc.bitmap);
    printf("  PASS: free valid allocated ID returns 0\n");
}

static void test_free_negative_id(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    ret = idFree(&alloc, -1);
    assert(ret == -1);

    free(alloc.bitmap);
    printf("  PASS: free ID -1 returns -1 (out of range)\n");
}

static void test_free_beyond_max(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    ret = idFree(&alloc, 101);
    assert(ret == -1);

    free(alloc.bitmap);
    printf("  PASS: free ID max_id+1 returns -1 (out of range)\n");
}

static void test_double_free(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    int id = idAlloc(&alloc, 0);
    assert(id >= 11 && id <= 100);

    ret = idFree(&alloc, id);
    assert(ret == 0);

    /* Double-free */
    ret = idFree(&alloc, id);
    assert(ret == -2);

    free(alloc.bitmap);
    printf("  PASS: double-free returns -2\n");
}

static void test_free_never_allocated(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    /* ID 50 was never allocated, its bit should be 0 → double-free code path */
    ret = idFree(&alloc, 50);
    assert(ret == -2);

    free(alloc.bitmap);
    printf("  PASS: free of never-allocated ID returns -2\n");
}

int main(void)
{
    printf("=== test_free ===\n");
    test_free_valid_allocated();
    test_free_negative_id();
    test_free_beyond_max();
    test_double_free();
    test_free_never_allocated();
    printf("=== ALL PASSED ===\n");
    return 0;
}
