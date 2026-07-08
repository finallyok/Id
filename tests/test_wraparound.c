/*
 * test_wraparound.c - Wrap-around behavior tests
 *
 * Tests that the allocator correctly wraps around when the cursor
 * reaches the end of the bitmap and previously freed IDs are available
 * at the beginning.
 *
 * Requirements validated: 2.1, 2.3, 3.1, 3.2
 */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "../bitmap_id_allocator.h"

static void test_wraparound_basic(void)
{
    /*
     * N=10: allocate all 10, free ID 3, then allocate one more.
     * The allocator should wrap around and find the freed ID 3.
     */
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

    /* Free ID 3 using idFree */
    rc = idFree(&alloc, 3);
    assert(rc == 0 && "idFree(3) should succeed");

    /* Now allocate again — should wrap around and find ID 3 */
    id = idAlloc(&alloc);
    assert(id == 3 && "Wrap-around should find freed ID 3");

    free(alloc.bitmap);
    printf("  PASS: test_wraparound_basic\n");
}

static void test_wraparound_multiple_freed(void)
{
    /*
     * N=10: allocate all, free IDs 1 and 5, then allocate.
     * The cursor after full allocation is at position 0 (wrapped).
     * The allocator should find ID 1 first (closest to cursor).
     */
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate all 10 IDs */
    for (int i = 1; i <= 10; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Free ID 1 and ID 5 using idFree */
    rc = idFree(&alloc, 1);
    assert(rc == 0 && "idFree(1) should succeed");
    rc = idFree(&alloc, 5);
    assert(rc == 0 && "idFree(5) should succeed");

    /* Allocate — cursor is at 0 (after last alloc of ID 10, cursor = (9+1)%10 = 0) */
    int id = idAlloc(&alloc);
    assert(id == 1 && "Should find ID 1 first (at cursor position 0)");

    /* Next alloc should find ID 5 */
    id = idAlloc(&alloc);
    assert(id == 5 && "Should find ID 5 next");

    /* Now exhausted again */
    id = idAlloc(&alloc);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: test_wraparound_multiple_freed\n");
}

static void test_wraparound_cursor_mid_range(void)
{
    /*
     * N=10: allocate 7 IDs (cursor now at position 7, i.e., next is ID 8).
     * Free ID 2. Allocate next 3 IDs (8, 9, 10).
     * Then allocate one more — should wrap and find ID 2.
     *
     * This validates Req 3.1: wrap-around finds freed early ID.
     */
    BitmapIdAllocator alloc;
    int rc = idAllocInit(&alloc, 10);
    assert(rc == 0);

    /* Allocate 7 IDs (1..7) */
    for (int i = 1; i <= 7; i++) {
        int id = idAlloc(&alloc);
        assert(id == i);
    }

    /* Free ID 2 using idFree */
    rc = idFree(&alloc, 2);
    assert(rc == 0 && "idFree(2) should succeed");

    /* Allocate next 3: should get 8, 9, 10 (scan forward from cursor) */
    int id = idAlloc(&alloc);
    assert(id == 8);
    id = idAlloc(&alloc);
    assert(id == 9);
    id = idAlloc(&alloc);
    assert(id == 10);

    /* Now allocate one more — cursor is at 0, should wrap and find ID 2 */
    id = idAlloc(&alloc);
    assert(id == 2 && "After wrap, should find freed ID 2");

    /* Now exhausted */
    id = idAlloc(&alloc);
    assert(id == -1);

    free(alloc.bitmap);
    printf("  PASS: test_wraparound_cursor_mid_range\n");
}

static void test_wraparound_n65(void)
{
    /*
     * N=65 (crosses word boundary): allocate all, free ID 1,
     * then allocate should wrap and find it.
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

    /* Free ID 1 using idFree */
    rc = idFree(&alloc, 1);
    assert(rc == 0 && "idFree(1) should succeed");

    /* Allocate — should wrap and find ID 1 */
    id = idAlloc(&alloc);
    assert(id == 1 && "Wrap-around across word boundary should find freed ID 1");

    free(alloc.bitmap);
    printf("  PASS: test_wraparound_n65\n");
}

int main(void)
{
    printf("test_wraparound: Running wrap-around behavior tests...\n");
    test_wraparound_basic();
    test_wraparound_multiple_freed();
    test_wraparound_cursor_mid_range();
    test_wraparound_n65();
    printf("test_wraparound: ALL PASSED\n");
    return 0;
}
