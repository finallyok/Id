/**
 * test_hash_ops.c — Unit tests for idHashLookup insert/lookup/remove operations.
 *
 * Tests basic operations, duplicate handling, boundary values, and collision chains.
 */
#include "../idHashLookup.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static void test_insert_lookup(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    void *obj = idHashInsert(&ht, 42);
    assert(obj != NULL);

    void *found = idHashLookup(&ht, 42);
    assert(found == obj);

    idHashDestroy(&ht);
    printf("  PASS: test_insert_lookup\n");
}

static void test_duplicate_insert(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    void *obj1 = idHashInsert(&ht, 42);
    assert(obj1 != NULL);

    /* Second insert of same ID should return NULL */
    void *obj2 = idHashInsert(&ht, 42);
    assert(obj2 == NULL);

    /* Original entry should still be accessible */
    void *found = idHashLookup(&ht, 42);
    assert(found == obj1);

    idHashDestroy(&ht);
    printf("  PASS: test_duplicate_insert\n");
}

static void test_lookup_missing(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    /* Lookup on empty table should return NULL */
    void *found = idHashLookup(&ht, 999);
    assert(found == NULL);

    idHashDestroy(&ht);
    printf("  PASS: test_lookup_missing\n");
}

static void test_remove_success(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    void *obj = idHashInsert(&ht, 42);
    assert(obj != NULL);

    /* Remove should succeed */
    int rc = idHashRemove(&ht, 42);
    assert(rc == 0);

    /* Lookup after remove should return NULL */
    void *found = idHashLookup(&ht, 42);
    assert(found == NULL);

    idHashDestroy(&ht);
    printf("  PASS: test_remove_success\n");
}

static void test_remove_not_found(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    /* Remove on empty table should return -1 */
    int rc = idHashRemove(&ht, 999);
    assert(rc == -1);

    idHashDestroy(&ht);
    printf("  PASS: test_remove_not_found\n");
}

static void test_boundary_id_zero(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    /* Insert with ID=0 */
    void *obj = idHashInsert(&ht, 0);
    assert(obj != NULL);

    /* Lookup with ID=0 */
    void *found = idHashLookup(&ht, 0);
    assert(found == obj);

    /* Remove with ID=0 */
    int rc = idHashRemove(&ht, 0);
    assert(rc == 0);

    /* Verify removal */
    found = idHashLookup(&ht, 0);
    assert(found == NULL);

    idHashDestroy(&ht);
    printf("  PASS: test_boundary_id_zero\n");
}

static void test_boundary_id_max(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    /* Insert with ID=ULONG_MAX */
    void *obj = idHashInsert(&ht, ULONG_MAX);
    assert(obj != NULL);

    /* Lookup with ID=ULONG_MAX */
    void *found = idHashLookup(&ht, ULONG_MAX);
    assert(found == obj);

    /* Remove with ID=ULONG_MAX */
    int rc = idHashRemove(&ht, ULONG_MAX);
    assert(rc == 0);

    /* Verify removal */
    found = idHashLookup(&ht, ULONG_MAX);
    assert(found == NULL);

    idHashDestroy(&ht);
    printf("  PASS: test_boundary_id_max\n");
}

static void test_collision_chain(void)
{
    idHashTable ht;
    /* bits=1 gives 2 buckets — many IDs will collide into the same bucket */
    int ret = idHashInit(&ht, 1, sizeof(int));
    assert(ret == 0);

    /* Insert several IDs that will hash to the same bucket.
     * With bits=1, bucket = (id * GOLDEN_RATIO) >> (WORD_BITS - 1),
     * so we just insert a bunch and verify all are retrievable. */
    unsigned long ids[] = {1, 3, 5, 7, 9, 11, 13, 15};
    void *ptrs[8];
    int count = (int)(sizeof(ids) / sizeof(ids[0]));

    for (int i = 0; i < count; i++) {
        ptrs[i] = idHashInsert(&ht, ids[i]);
        assert(ptrs[i] != NULL);
    }

    /* Verify all can be looked up and return correct pointer */
    for (int i = 0; i < count; i++) {
        void *found = idHashLookup(&ht, ids[i]);
        assert(found == ptrs[i]);
    }

    /* Remove all and verify */
    for (int i = 0; i < count; i++) {
        int rc = idHashRemove(&ht, ids[i]);
        assert(rc == 0);
    }

    /* Verify all removed */
    for (int i = 0; i < count; i++) {
        void *found = idHashLookup(&ht, ids[i]);
        assert(found == NULL);
    }

    idHashDestroy(&ht);
    printf("  PASS: test_collision_chain\n");
}

int main(void)
{
    printf("=== test_hash_ops ===\n");
    test_insert_lookup();
    test_duplicate_insert();
    test_lookup_missing();
    test_remove_success();
    test_remove_not_found();
    test_boundary_id_zero();
    test_boundary_id_max();
    test_collision_chain();
    printf("=== ALL PASSED ===\n");
    return 0;
}
