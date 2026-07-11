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
    struct idHashEntry   *next;     /* Next entry in chain */
} idHashEntry;

/* A single bucket: spinlock + list head */
typedef struct idHashBucket {
    int             lock;           /* Atomic spinlock (0 = unlocked), writers only */
    idHashEntry    *head;           /* Head of singly-linked list */
} idHashBucket;

/* The hash table */
typedef struct idHashTable {
    idHashBucket   *buckets;        /* Array of 2^bits buckets */
    unsigned int    bits;           /* Number of bits (log2 of bucket count) */
    size_t          obj_size;       /* Fixed object size in bytes */
} idHashTable;

/**
 * Initialize hash table with 2^bits buckets and fixed object size.
 * Also initializes the epoch-based reclamation subsystem.
 * Returns 0 on success, -1 if bits invalid, -2 if alloc fails.
 */
int idHashInit(idHashTable *ht, unsigned int bits, size_t obj_size);

/**
 * Insert a new entry for the given ID.
 * Returns pointer to new object, or NULL if duplicate/alloc failure.
 * Writers serialize per-bucket with spinlock.
 */
void *idHashInsert(idHashTable *ht, unsigned long id);

/**
 * Look up an entry by ID (lock-free reader path).
 * Caller must bracket with idHashReadLock/idHashReadUnlock.
 * Returned pointer valid only within the read-side critical section.
 */
void *idHashLookup(idHashTable *ht, unsigned long id);

/**
 * Remove an entry by ID. Defers freeing until grace period completes.
 * Returns 0 on success, -1 if not found.
 */
int idHashRemove(idHashTable *ht, unsigned long id);

/**
 * Destroy the hash table. Must not be called while readers active.
 */
void idHashDestroy(idHashTable *ht);

/**
 * Read-side lock/unlock (epoch-based, very cheap).
 */
void idHashReadLock(void);
void idHashReadUnlock(void);

/**
 * Thread registration (required before any hash table operation).
 */
void idHashThreadRegister(void);
void idHashThreadUnregister(void);

#endif /* IDHASHLOOKUP_H */
