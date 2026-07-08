/*
 * test_alloc.c - Sequential allocation tests
 *
 * Tests:
 *   - N=1: single alloc returns 1, second alloc returns -1
 *   - Sequential alloc of all N IDs returns exactly 1..N in order
 *   - Exhaustion: after allocating all N IDs, next call returns -1
 */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "../bitmap_id_allocator.h"

static void test_alloc_n1(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 1);
    assert(rc == 0);

    int id = idAlloc(&alloc);
    assert(id == 1 && "First alloc with N=1 should return 1");

    int id2 = idAlloc(&alloc);
    assert(id2 == -1 && "Second alloc with N=1 should return -1 (exhausted)");

    free(alloc.bitmap);
    printf("  PASS: test_alloc_n1\n");
}

static void test_alloc_sequential_n64(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 64);
    assert(rc == 0);

    for (int i = 1; i <= 64; i++) {
        int id = idAlloc(&alloc);
        assert(id == i && "Sequential alloc should return IDs 1..N in order");
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1 && "After allocating all 64 IDs, next should return -1");

    free(alloc.bitmap);
    printf("  PASS: test_alloc_sequential_n64\n");
}

static void test_alloc_sequential_n65(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 65);
    assert(rc == 0);

    for (int i = 1; i <= 65; i++) {
        int id = idAlloc(&alloc);
        assert(id == i && "Sequential alloc should return IDs 1..N in order");
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1 && "After allocating all 65 IDs, next should return -1");

    free(alloc.bitmap);
    printf("  PASS: test_alloc_sequential_n65\n");
}

static void test_alloc_sequential_n128(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 128);
    assert(rc == 0);

    for (int i = 1; i <= 128; i++) {
        int id = idAlloc(&alloc);
        assert(id == i && "Sequential alloc should return IDs 1..N in order");
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1 && "After allocating all 128 IDs, next should return -1");

    free(alloc.bitmap);
    printf("  PASS: test_alloc_sequential_n128\n");
}

static void test_alloc_sequential_n100(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 100);
    assert(rc == 0);

    for (int i = 1; i <= 100; i++) {
        int id = idAlloc(&alloc);
        assert(id == i && "Sequential alloc should return IDs 1..N in order");
    }

    /* Verify exhaustion */
    int id = idAlloc(&alloc);
    assert(id == -1 && "After allocating all 100 IDs, next should return -1");

    free(alloc.bitmap);
    printf("  PASS: test_alloc_sequential_n100\n");
}

static void test_alloc_exhaustion_returns_minus1(void)
{
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate all 10 */
    for (int i = 1; i <= 10; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Multiple calls after exhaustion should all return -1 */
    for (int i = 0; i < 5; i++) {
        int id = idAlloc(&alloc);
        assert(id == -1 && "Exhausted allocator should consistently return -1");
    }

    free(alloc.bitmap);
    printf("  PASS: test_alloc_exhaustion_returns_minus1\n");
}

int main(void)
{
    printf("test_alloc: Running sequential allocation tests...\n");
    test_alloc_n1();
    test_alloc_sequential_n64();
    test_alloc_sequential_n65();
    test_alloc_sequential_n128();
    test_alloc_sequential_n100();
    test_alloc_exhaustion_returns_minus1();
    printf("test_alloc: ALL PASSED\n");
    return 0;
}
