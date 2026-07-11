/*
 * idHashLookup.c — RCU-based ID-to-object hash table (liburcu implementation).
 *
 * Readers are lock-free using rcu_read_lock/rcu_read_unlock.
 * Writers serialize per-bucket with atomic spinlocks and publish updates
 * via rcu_assign_pointer. Deferred reclamation uses synchronize_rcu().
 */
#define _LGPL_SOURCE  /* Enable LGPL-optimized inlined RCU fast paths */
#include <urcu.h>
#include "idHashLookup.h"
#include <string.h>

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
/* RCU thread registration wrappers                                    */
/* ------------------------------------------------------------------ */

void idHashThreadRegister(void)
{
    rcu_register_thread();
}

void idHashThreadUnregister(void)
{
    rcu_unregister_thread();
}

void idHashReadLock(void)
{
    rcu_read_lock();
}

void idHashReadUnlock(void)
{
    rcu_read_unlock();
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

    /* Wait for any in-flight readers to finish */
    synchronize_rcu();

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
/* Insert (writer path — holds bucket spinlock, publishes via RCU)     */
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

    /* Check for duplicate — walk list under lock */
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

    /* Prepare entry */
    entry->id = id;
    entry->obj = obj;
    entry->next = bucket->head;

    /* Publish: store with release semantics so readers see consistent entry */
    rcu_assign_pointer(bucket->head, entry);

    bucket_unlock(bucket);
    return obj;
}

/* ------------------------------------------------------------------ */
/* Lookup (reader path — lock-free, RCU read-side critical section)    */
/* ------------------------------------------------------------------ */

void *idHashLookup(idHashTable *ht, unsigned long id)
{
    unsigned int idx = hash_long(id, ht->bits);
    idHashBucket *bucket = &ht->buckets[idx];
    idHashEntry *cur;

    /* Caller must be within rcu_read_lock/rcu_read_unlock */
    cur = rcu_dereference(bucket->head);
    while (cur != NULL) {
        if (cur->id == id)
            return cur->obj;
        cur = rcu_dereference(cur->next);
    }

    return NULL;
}

/* ------------------------------------------------------------------ */
/* Remove (writer path — unlink under lock, defer free after grace)    */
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
            /* Unlink from list */
            if (prev == NULL)
                rcu_assign_pointer(bucket->head, cur->next);
            else
                rcu_assign_pointer(prev->next, cur->next);

            bucket_unlock(bucket);

            /* Wait for all readers who may still reference this entry */
            synchronize_rcu();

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
