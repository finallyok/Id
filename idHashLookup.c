/*
 * idHashLookup.c — Epoch-based RCU hash table (no external dependencies).
 *
 * Readers are lock-free using epoch_read_lock/epoch_read_unlock.
 * Writers serialize per-bucket with atomic spinlocks.
 * Deferred reclamation via epoch_synchronize (waits for grace period).
 */
#include "idHashLookup.h"
#include "epoch_rcu.h"
#include <string.h>

/* Track whether epoch subsystem has been initialized */
static int g_epoch_initialized = 0;

/*
 * hash_long: Linux kernel-style hash using golden ratio multiplication.
 */
static inline unsigned int hash_long(unsigned long id, unsigned int bits)
{
    return (unsigned int)((id * GOLDEN_RATIO) >> (WORD_BITS - bits));
}

/*
 * Per-bucket spinlock for writers only.
 */
static inline void bucket_lock(idHashBucket *b)
{
    while (__atomic_test_and_set(&b->lock, __ATOMIC_ACQUIRE))
        ; /* spin */
}

static inline void bucket_unlock(idHashBucket *b)
{
    __atomic_clear(&b->lock, __ATOMIC_RELEASE);
}

/* ------------------------------------------------------------------ */
/* Epoch/RCU wrappers                                                  */
/* ------------------------------------------------------------------ */

void idHashThreadRegister(void)
{
    if (!__atomic_load_n(&g_epoch_initialized, __ATOMIC_ACQUIRE)) {
        epoch_init();
        __atomic_store_n(&g_epoch_initialized, 1, __ATOMIC_RELEASE);
    }
    epoch_thread_register();
}

void idHashThreadUnregister(void)
{
    epoch_thread_unregister();
}

void idHashReadLock(void)
{
    epoch_read_lock();
}

void idHashReadUnlock(void)
{
    epoch_read_unlock();
}

/* ------------------------------------------------------------------ */
/* Init / Destroy                                                      */
/* ------------------------------------------------------------------ */

int idHashInit(idHashTable *ht, unsigned int bits, size_t obj_size)
{
    if (bits == 0 || bits > 30)
        return -1;

    ht->buckets = calloc((size_t)1 << bits, sizeof(idHashBucket));
    if (ht->buckets == NULL)
        return -2;

    ht->bits = bits;
    ht->obj_size = obj_size;
    return 0;
}

void idHashDestroy(idHashTable *ht)
{
    unsigned int num_buckets = 1U << ht->bits;
    unsigned int i;

    /* Wait for any in-flight readers */
    epoch_synchronize();

    for (i = 0; i < num_buckets; i++) {
        idHashEntry *cur = ht->buckets[i].head;
        while (cur != NULL) {
            idHashEntry *next = cur->next;
            free(cur->obj);
            free(cur);
            cur = next;
        }
    }

    free(ht->buckets);
    ht->buckets = NULL;
    ht->bits = 0;
}

/* ------------------------------------------------------------------ */
/* Insert (writer path)                                                */
/* ------------------------------------------------------------------ */

void *idHashInsert(idHashTable *ht, unsigned long id)
{
    unsigned int idx = hash_long(id, ht->bits);
    idHashBucket *bucket = &ht->buckets[idx];
    idHashEntry *cur;
    idHashEntry *entry;
    void *obj;

    /* Allocate before taking the lock */
    entry = malloc(sizeof(idHashEntry));
    obj = malloc(ht->obj_size);
    if (entry == NULL || obj == NULL) {
        free(entry);
        free(obj);
        return NULL;
    }

    bucket_lock(bucket);

    /* Check for duplicate */
    cur = bucket->head;
    while (cur != NULL) {
        if (cur->id == id) {
            bucket_unlock(bucket);
            free(entry);
            free(obj);
            return NULL;
        }
        cur = cur->next;
    }

    /* Prepare and publish entry */
    entry->id = id;
    entry->obj = obj;
    entry->next = bucket->head;

    /* Store with release so readers see fully initialized entry */
    __atomic_store_n(&bucket->head, entry, __ATOMIC_RELEASE);

    bucket_unlock(bucket);
    return obj;
}

/* ------------------------------------------------------------------ */
/* Lookup (reader path — lock-free)                                    */
/* ------------------------------------------------------------------ */

void *idHashLookup(idHashTable *ht, unsigned long id)
{
    unsigned int idx = hash_long(id, ht->bits);
    idHashBucket *bucket = &ht->buckets[idx];
    idHashEntry *cur;

    /* Must be within epoch_read_lock/epoch_read_unlock */
    cur = __atomic_load_n(&bucket->head, __ATOMIC_ACQUIRE);
    while (cur != NULL) {
        if (cur->id == id)
            return cur->obj;
        cur = __atomic_load_n(&cur->next, __ATOMIC_ACQUIRE);
    }

    return NULL;
}

/* ------------------------------------------------------------------ */
/* Remove (writer path — defer free until grace period)                */
/* ------------------------------------------------------------------ */

int idHashRemove(idHashTable *ht, unsigned long id)
{
    unsigned int idx = hash_long(id, ht->bits);
    idHashBucket *bucket = &ht->buckets[idx];
    idHashEntry *prev = NULL;
    idHashEntry *cur;

    bucket_lock(bucket);

    cur = bucket->head;
    while (cur != NULL) {
        if (cur->id == id) {
            /* Unlink with release store */
            if (prev == NULL)
                __atomic_store_n(&bucket->head, cur->next, __ATOMIC_RELEASE);
            else
                __atomic_store_n(&prev->next, cur->next, __ATOMIC_RELEASE);

            bucket_unlock(bucket);

            /* Wait for all readers who may still hold a reference */
            epoch_synchronize();

            free(cur->obj);
            free(cur);
            return 0;
        }
        prev = cur;
        cur = cur->next;
    }

    bucket_unlock(bucket);
    return -1;
}
