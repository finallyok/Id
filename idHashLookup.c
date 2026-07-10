#include "idHashLookup.h"
#include <string.h>

/*
 * hash_long: Linux kernel-style hash using golden ratio multiplication.
 * Produces a bucket index in [0, 2^bits - 1] for any unsigned long ID.
 */
static inline unsigned int hash_long(unsigned long id, unsigned int bits)
{
    return (unsigned int)((id * GOLDEN_RATIO) >> (WORD_BITS - bits));
}

/*
 * Per-bucket spinlock using __atomic builtins.
 * Consistent with spinlock_stub.c style.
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

/*
 * idHashInit: Initialize hash table with 2^bits buckets and fixed object size.
 * Returns 0 on success, -1 for invalid bits, -2 for allocation failure.
 */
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

/*
 * idHashDestroy: Free all entries, objects, and the bucket array.
 * Invalidates the hash table structure to prevent use-after-destroy.
 */
void idHashDestroy(idHashTable *ht)
{
    unsigned int num_buckets = 1U << ht->bits;
    unsigned int i;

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

/*
 * idHashInsert: Insert a new entry for the given ID.
 * Allocates an Entry and an object of obj_size bytes.
 * Returns pointer to the new object, or NULL if duplicate or allocation failure.
 *
 * Allocation is performed BEFORE acquiring the bucket lock to avoid calling
 * malloc (which may block) while spinning other threads.
 */
void *idHashInsert(idHashTable *ht, unsigned long id)
{
    unsigned int idx = hash_long(id, ht->bits);
    idHashBucket *bucket = &ht->buckets[idx];
    idHashEntry *cur;
    idHashEntry *entry;
    void *obj;

    /* Allocate entry and object before taking the lock */
    entry = malloc(sizeof(idHashEntry));
    obj = malloc(ht->obj_size);
    if (entry == NULL || obj == NULL) {
        free(entry);
        free(obj);
        return NULL;
    }

    bucket_lock(bucket);

    /* Check for duplicate ID */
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

    /* Prepend entry to bucket list */
    entry->id = id;
    entry->obj = obj;
    entry->next = bucket->head;
    bucket->head = entry;

    bucket_unlock(bucket);
    return obj;
}

/*
 * idHashLookup: Look up an entry by ID.
 * Computes bucket via hash_long, locks the bucket, traverses the list
 * comparing IDs, and returns the associated object pointer or NULL.
 */
void *idHashLookup(idHashTable *ht, unsigned long id)
{
    unsigned int idx = hash_long(id, ht->bits);
    idHashBucket *bucket = &ht->buckets[idx];
    void *result = NULL;
    idHashEntry *cur;

    bucket_lock(bucket);

    cur = bucket->head;
    while (cur != NULL) {
        if (cur->id == id) {
            result = cur->obj;
            bucket_unlock(bucket);
            return result;
        }
        cur = cur->next;
    }

    bucket_unlock(bucket);
    return NULL;
}

/*
 * idHashRemove: Remove an entry by ID.
 * Computes bucket via hash_long, locks the bucket, traverses the list
 * with a prev pointer to locate the entry, unlinks it, unlocks the bucket,
 * frees the object and entry node.
 * Returns 0 on success, -1 if ID not found.
 */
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
            /* Unlink entry from list */
            if (prev == NULL)
                bucket->head = cur->next;
            else
                prev->next = cur->next;

            bucket_unlock(bucket);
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
