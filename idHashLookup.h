#ifndef IDHASHLOOKUP_H
#define IDHASHLOOKUP_H

#include <stddef.h>
#include <stdlib.h>

/* Golden ratio constants for hash_long (Linux kernel style) */
#if __SIZEOF_LONG__ == 8
  #define GOLDEN_RATIO 0x61C8864680B583EBUL
  #define WORD_BITS    64
#else
  #define GOLDEN_RATIO 0x61C88647UL
  #define WORD_BITS    32
#endif

/* Entry node in a bucket's singly-linked list */
typedef struct idHashEntry {
    unsigned long         id;       /* The ID key */
    void                 *obj;      /* Pointer to malloc'd object of obj_size bytes */
    struct idHashEntry   *next;     /* Next entry in chain (RCU-protected) */
} idHashEntry;

/* A single bucket: spinlock + list head */
typedef struct idHashBucket {
    int             lock;           /* Atomic spinlock (0 = unlocked), writers only */
    idHashEntry    *head;           /* Head of singly-linked list (RCU-protected) */
} idHashBucket;

/* The hash table */
typedef struct idHashTable {
    idHashBucket   *buckets;        /* Array of 2^bits buckets */
    unsigned int    bits;           /* Number of bits (log2 of bucket count) */
    size_t          obj_size;       /* Fixed object size in bytes */
} idHashTable;

/**
 * Initialize hash table with 2^bits buckets and fixed object size.
 * Returns 0 on success.
 * Returns -1 if bits is 0 or > 30.
 * Returns -2 if memory allocation fails.
 */
int idHashInit(idHashTable *ht, unsigned int bits, size_t obj_size);

/**
 * Insert a new entry for the given ID.
 * Allocates an Entry and an object of obj_size bytes.
 * Returns pointer to the new object (caller populates contents).
 * Returns NULL if ID already exists or allocation fails.
 *
 * Writers serialize via per-bucket spinlock. Publication uses rcu_assign_pointer.
 */
void *idHashInsert(idHashTable *ht, unsigned long id);

/**
 * Look up an entry by ID.
 * Returns pointer to the associated object, or NULL if not found.
 *
 * Lock-free: uses rcu_read_lock/rcu_read_unlock (no spinlock).
 * Caller must call idHashReadLock() before and idHashReadUnlock() after.
 * The returned pointer is valid only within the RCU read-side critical section.
 */
void *idHashLookup(idHashTable *ht, unsigned long id);

/**
 * Remove an entry by ID.
 * Frees the object and the Entry node after an RCU grace period.
 * Returns 0 on success, -1 if ID not found.
 */
int idHashRemove(idHashTable *ht, unsigned long id);

/**
 * Destroy the hash table: free all entries, objects, and the bucket array.
 * After this call, the idHashTable structure is invalid.
 * Must not be called while readers are active.
 */
void idHashDestroy(idHashTable *ht);

/**
 * RCU read-side lock/unlock wrappers.
 * Callers must bracket idHashLookup with these.
 * These are very cheap (no memory barriers on most architectures).
 */
void idHashReadLock(void);
void idHashReadUnlock(void);

/**
 * Register/unregister the calling thread with the RCU subsystem.
 * Every thread that calls idHashLookup, idHashInsert, or idHashRemove
 * must call idHashThreadRegister() once at startup and
 * idHashThreadUnregister() before exiting.
 */
void idHashThreadRegister(void);
void idHashThreadUnregister(void);

#endif /* IDHASHLOOKUP_H */
