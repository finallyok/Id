/**
 * test_hash_init.c — Initialization and destruction tests for ID hash lookup.
 *
 * Tests idHashInit() with various valid/invalid bits values and verifies
 * bucket allocation, post-destroy state, and memory cleanup.
 *
 * Validates: Requirements 1.1, 1.2, 1.3, 1.4, 8.1, 8.2
 */
#include "../idHashLookup.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_init_bits_1(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 1, 64);
    assert(ret == 0);
    assert(ht.bits == 1);
    assert(ht.obj_size == 64);
    assert(ht.buckets != NULL);

    /* 2^1 = 2 buckets, all empty */
    unsigned int num_buckets = 1U << 1;
    assert(num_buckets == 2);
    for (unsigned int i = 0; i < num_buckets; i++) {
        assert(ht.buckets[i].head == NULL);
        assert(ht.buckets[i].lock == 0);
    }

    idHashDestroy(&ht);
    printf("  PASS: test_init_bits_1\n");
}

static void test_init_bits_6(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 6, 128);
    assert(ret == 0);
    assert(ht.bits == 6);
    assert(ht.obj_size == 128);
    assert(ht.buckets != NULL);

    /* 2^6 = 64 buckets, all empty */
    unsigned int num_buckets = 1U << 6;
    assert(num_buckets == 64);
    for (unsigned int i = 0; i < num_buckets; i++) {
        assert(ht.buckets[i].head == NULL);
        assert(ht.buckets[i].lock == 0);
    }

    idHashDestroy(&ht);
    printf("  PASS: test_init_bits_6\n");
}

static void test_init_bits_20(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 20, 32);
    assert(ret == 0);
    assert(ht.bits == 20);
    assert(ht.obj_size == 32);
    assert(ht.buckets != NULL);

    /* 2^20 = 1048576 buckets — spot-check first and last are empty */
    unsigned int num_buckets = 1U << 20;
    assert(num_buckets == 1048576);
    assert(ht.buckets[0].head == NULL);
    assert(ht.buckets[0].lock == 0);
    assert(ht.buckets[num_buckets - 1].head == NULL);
    assert(ht.buckets[num_buckets - 1].lock == 0);

    idHashDestroy(&ht);
    printf("  PASS: test_init_bits_20\n");
}

static void test_init_invalid_zero(void)
{
    idHashTable ht;
    memset(&ht, 0, sizeof(ht));
    int ret = idHashInit(&ht, 0, 64);
    assert(ret == -1);
    printf("  PASS: test_init_invalid_zero\n");
}

static void test_init_invalid_31(void)
{
    idHashTable ht;
    memset(&ht, 0, sizeof(ht));
    int ret = idHashInit(&ht, 31, 64);
    assert(ret == -1);
    printf("  PASS: test_init_invalid_31\n");
}

static void test_destroy_frees_entries(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 4, sizeof(int));
    assert(ret == 0);

    /* Insert several IDs so there are entries to free */
    for (unsigned long id = 0; id < 20; id++) {
        void *obj = idHashInsert(&ht, id);
        assert(obj != NULL);
    }

    /* Destroy should free all entries without crashing.
     * Run under ASan/valgrind to verify no leaks. */
    idHashDestroy(&ht);
    printf("  PASS: test_destroy_frees_entries\n");
}

static void test_destroy_state(void)
{
    idHashTable ht;
    int ret = idHashInit(&ht, 4, sizeof(int));
    assert(ret == 0);

    /* Insert a few entries */
    for (unsigned long id = 0; id < 5; id++) {
        void *obj = idHashInsert(&ht, id);
        assert(obj != NULL);
    }

    idHashDestroy(&ht);

    /* After destroy, buckets is NULL and bits is 0 */
    assert(ht.buckets == NULL);
    assert(ht.bits == 0);
    printf("  PASS: test_destroy_state\n");
}

int main(void)
{
    idHashThreadRegister();

    printf("=== test_hash_init ===\n");
    test_init_bits_1();
    test_init_bits_6();
    test_init_bits_20();
    test_init_invalid_zero();
    test_init_invalid_31();
    test_destroy_frees_entries();
    test_destroy_state();
    printf("=== ALL PASSED ===\n");

    idHashThreadUnregister();
    return 0;
}
