#ifndef BITMAP_ID_ALLOCATOR_H
#define BITMAP_ID_ALLOCATOR_H

#include <stdint.h>
#include <stddef.h>

#define BITS_PER_WORD (sizeof(unsigned long) * 8)
#define BITMAP_WORDS(n) (((n) + BITS_PER_WORD - 1) / BITS_PER_WORD)

typedef struct BitmapIdAllocator {
    unsigned long  *bitmap;          /* Bitmap array, each bit = one ID slot */
    unsigned int    max_id;          /* Maximum ID value (N) */
    unsigned int    num_words;       /* Number of unsigned long words in bitmap */
    unsigned int    cursor;          /* Next scan position (0-based bit index), accessed atomically */
    unsigned int    allocated_count; /* Number of currently allocated IDs, accessed atomically */
    int             lock;            /* Spinlock variable for fallback serialization */
} BitmapIdAllocator;

/* External spinlock interface (assumed provided by the environment) */
extern void spinLock(int *lock);
extern void spinUnlock(int *lock);

/**
 * Initialize an allocator for IDs in range [1, max_id].
 * Returns 0 on success, -1 on invalid max_id (zero or negative).
 * Caller must provide pre-allocated memory via the allocator pointer.
 */
int idAllocInit(BitmapIdAllocator *allocator, int max_id);

/**
 * Allocate the next available ID.
 * Returns the allocated ID (1..max_id) or -1 if all IDs are exhausted.
 * Thread-safe: may be called concurrently from multiple threads.
 */
int idAlloc(BitmapIdAllocator *allocator);

/**
 * Free a previously allocated ID, making it available for reuse.
 * Returns 0 on success.
 * Returns -1 if id is out of range [1, max_id].
 * Returns -2 if id is already free (double-free).
 * Thread-safe: may be called concurrently from multiple threads.
 */
int idFree(BitmapIdAllocator *allocator, int id);

/**
 * Return the configured max_id (capacity).
 */
int idAllocCapacity(const BitmapIdAllocator *allocator);

#endif /* BITMAP_ID_ALLOCATOR_H */
