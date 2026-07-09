/**
 * test_exhaustion.c — Exhaustion and recovery tests for bitmap ID allocator.
 *
 * Tests that ranges properly report exhaustion (-1) and recover after freeing.
 * Also tests idAllocCapacity.
 */
#include "../pidLib.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void test_exhaust_normal_and_recover(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 50, 10);
    assert(ret == 0);

    /* Normal range: [11, 50] = 40 IDs */
    int normal_count = 50 - 10;
    int last_id = -1;
    for (int i = 0; i < normal_count; i++) {
        last_id = idAlloc(&alloc, 0);
        assert(last_id >= 11 && last_id <= 50);
    }

    /* Exhausted */
    int id = idAlloc(&alloc, 0);
    assert(id == -1);

    /* Free one ID */
    ret = idFree(&alloc, last_id);
    assert(ret == 0);

    /* Should be able to allocate again */
    id = idAlloc(&alloc, 0);
    assert(id == last_id);
    assert(id >= 11 && id <= 50);

    free(alloc.bitmap);
    printf("  PASS: exhaust normal range, free one, recover\n");
}

static void test_exhaust_reserved_and_recover(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 50, 10);
    assert(ret == 0);

    /* Reserved range: [0, 10] = 11 IDs */
    int reserved_count = 10 + 1;
    int last_id = -1;
    for (int i = 0; i < reserved_count; i++) {
        last_id = idAlloc(&alloc, 1);
        assert(last_id >= 0 && last_id <= 10);
    }

    /* Exhausted */
    int id = idAlloc(&alloc, 1);
    assert(id == -1);

    /* Free one ID */
    ret = idFree(&alloc, last_id);
    assert(ret == 0);

    /* Should be able to allocate again */
    id = idAlloc(&alloc, 1);
    assert(id == last_id);
    assert(id >= 0 && id <= 10);

    free(alloc.bitmap);
    printf("  PASS: exhaust reserved range, free one, recover\n");
}

static void test_capacity(void)
{
    idBitMap alloc;
    int ret = idAllocInit(&alloc, 100, 10);
    assert(ret == 0);

    int cap = idAllocCapacity(&alloc);
    assert(cap == 101); /* max_id + 1 */

    free(alloc.bitmap);

    ret = idAllocInit(&alloc, 64, 0);
    assert(ret == 0);

    cap = idAllocCapacity(&alloc);
    assert(cap == 65);

    free(alloc.bitmap);
    printf("  PASS: idAllocCapacity returns max_id + 1\n");
}

int main(void)
{
    printf("=== test_exhaustion ===\n");
    test_exhaust_normal_and_recover();
    test_exhaust_reserved_and_recover();
    test_capacity();
    printf("=== ALL PASSED ===\n");
    return 0;
}
