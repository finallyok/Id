/**
 * test_wraparound.c — Wrap-around tests for bitmap ID allocator with reserved range.
 *
 * Tests that cursors wrap correctly within their respective ranges and
 * do not leak into the other range.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void test_normal_wraparound(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 20, 5);
    assert(ret == 0);

    /* Normal range: [6, 20] = 15 IDs */
    int normal_count = 20 - 5; /* 15 IDs */

    /* Allocate all normal IDs */
    int ids[15];
    for (int i = 0; i < normal_count; i++) {
        ids[i] = idAlloc(&alloc, 0);
        assert(ids[i] >= 6 && ids[i] <= 20);
    }

    /* Free one ID in the middle */
    int freed_id = ids[7]; /* Some ID in the range */
    ret = idFree(&alloc, freed_id);
    assert(ret == 0);

    /* Allocate again — should wrap and find the freed ID */
    int new_id = idAlloc(&alloc, 0);
    assert(new_id == freed_id);

    /* Must still be in normal range */
    assert(new_id >= 6 && new_id <= 20);

    free(alloc.bitmap);
    printf("  PASS: normal range wrap-around within [M+1, N]\n");
}

static void test_reserved_wraparound(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 20, 5);
    assert(ret == 0);

    /* Reserved range: [0, 5] = 6 IDs */
    int reserved_count = 5 + 1; /* 6 IDs */

    /* Allocate all reserved IDs */
    int ids[6];
    for (int i = 0; i < reserved_count; i++) {
        ids[i] = idAlloc(&alloc, 1);
        assert(ids[i] >= 0 && ids[i] <= 5);
    }

    /* Free one ID */
    int freed_id = ids[3];
    ret = idFree(&alloc, freed_id);
    assert(ret == 0);

    /* Allocate again — should wrap and find the freed ID */
    int new_id = idAlloc(&alloc, 1);
    assert(new_id == freed_id);

    /* Must still be in reserved range */
    assert(new_id >= 0 && new_id <= 5);

    free(alloc.bitmap);
    printf("  PASS: reserved range wrap-around within [0, M]\n");
}

static void test_wrap_does_not_leak(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 20, 5);
    assert(ret == 0);

    /* Exhaust all normal IDs */
    int normal_count = 20 - 5;
    for (int i = 0; i < normal_count; i++) {
        int id = idAlloc(&alloc, 0);
        assert(id >= 6 && id <= 20);
    }

    /* Normal is exhausted — should not return reserved IDs */
    int id = idAlloc(&alloc, 0);
    assert(id == -1);

    /* Reserved should still be available */
    id = idAlloc(&alloc, 1);
    assert(id >= 0 && id <= 5);

    /* Exhaust reserved */
    for (int i = 1; i <= 5; i++) {
        int rid = idAlloc(&alloc, 1);
        assert(rid >= 0 && rid <= 5);
    }

    /* Reserved exhausted — should not return normal IDs */
    id = idAlloc(&alloc, 1);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: wrap does not leak into other range\n");
}

int main(void)
{
    printf("=== test_wraparound ===\n");
    test_normal_wraparound();
    test_reserved_wraparound();
    test_wrap_does_not_leak();
    printf("=== ALL PASSED ===\n");
    return 0;
}
