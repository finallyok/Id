/**
 * test_hash_ops.c — Unit tests for idHashLookup insert/lookup/remove operations.
 *
 * Tests basic operations, duplicate handling, boundary values, and collision chains.
 * Uses liburcu: all lookups bracketed by idHashReadLock/idHashReadUnlock.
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

    idHashReadLock();
    void *found = idHashLookup(&ht, 42);
    assert(found == obj);
    idHashReadUnlock();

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

    void *obj2 = idHashInsert(&ht, 42);
    assert(obj2 == NULL);

    idHashReadLock();
    void *found = idHashLookup(&ht, 42);
    assert(found == obj1);
    idHashReadUnlock();

    idHashDestroy(&ht);
    printf("  PASS: test_duplicate_insert\n");
}

static void test_lookup_missing(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    idHashReadLock();
    void *found = idHashLookup(&ht, 999);
    assert(found == NULL);
    idHashReadUnlock();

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

    int rc = idHashRemove(&ht, 42);
    assert(rc == 0);

    idHashReadLock();
    void *found = idHashLookup(&ht, 42);
    assert(found == NULL);
    idHashReadUnlock();

    idHashDestroy(&ht);
    printf("  PASS: test_remove_success\n");
}

static void test_remove_not_found(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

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

    void *obj = idHashInsert(&ht, 0);
    assert(obj != NULL);

    idHashReadLock();
    void *found = idHashLookup(&ht, 0);
    assert(found == obj);
    idHashReadUnlock();

    int rc = idHashRemove(&ht, 0);
    assert(rc == 0);

    idHashReadLock();
    found = idHashLookup(&ht, 0);
    assert(found == NULL);
    idHashReadUnlock();

    idHashDestroy(&ht);
    printf("  PASS: test_boundary_id_zero\n");
}

static void test_boundary_id_max(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, sizeof(int));
    assert(ret == 0);

    void *obj = idHashInsert(&ht, ULONG_MAX);
    assert(obj != NULL);

    idHashReadLock();
    void *found = idHashLookup(&ht, ULONG_MAX);
    assert(found == obj);
    idHashReadUnlock();

    int rc = idHashRemove(&ht, ULONG_MAX);
    assert(rc == 0);

    idHashReadLock();
    found = idHashLookup(&ht, ULONG_MAX);
    assert(found == NULL);
    idHashReadUnlock();

    idHashDestroy(&ht);
    printf("  PASS: test_boundary_id_max\n");
}

static void test_collision_chain(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 1, sizeof(int));
    assert(ret == 0);

    unsigned long ids[] = {1, 3, 5, 7, 9, 11, 13, 15};
    void *ptrs[8];
    int count = (int)(sizeof(ids) / sizeof(ids[0]));

    for (int i = 0; i < count; i++) {
        ptrs[i] = idHashInsert(&ht, ids[i]);
        assert(ptrs[i] != NULL);
    }

    idHashReadLock();
    for (int i = 0; i < count; i++) {
        void *found = idHashLookup(&ht, ids[i]);
        assert(found == ptrs[i]);
    }
    idHashReadUnlock();

    for (int i = 0; i < count; i++) {
        int rc = idHashRemove(&ht, ids[i]);
        assert(rc == 0);
    }

    idHashReadLock();
    for (int i = 0; i < count; i++) {
        void *found = idHashLookup(&ht, ids[i]);
        assert(found == NULL);
    }
    idHashReadUnlock();

    idHashDestroy(&ht);
    printf("  PASS: test_collision_chain\n");
}

int main(void)
{
    idHashThreadRegister();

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

    idHashThreadUnregister();
    return 0;
}
