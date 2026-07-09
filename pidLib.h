#ifndef PIDLIB_H
#define PIDLIB_H

#include <stdint.h>
#include <stddef.h>

#define BITS_PER_WORD (sizeof(unsigned long) * 8)
#define BITMAP_WORDS(n) (((n) + BITS_PER_WORD - 1) / BITS_PER_WORD)

typedef struct idBitMap {
    unsigned long  *bitmap;           /* Bitmap array, each bit = one ID slot */
    unsigned int    max_id;           /* Maximum ID value (N); valid IDs are [0, N] */
    unsigned int    reserved_end;     /* Boundary M; reserved range is [0, M] */
    unsigned int    num_words;        /* Number of unsigned long words in bitmap */
    unsigned int    normal_cursor;    /* Next scan position for normal range [M+1, N] */
    unsigned int    reserved_cursor;  /* Next scan position for reserved range [0, M] */
    unsigned int    allocated_count;  /* Total currently allocated IDs (both ranges) */
    int             lock;             /* Retained for API compat, unused */
} idBitMap;

/* External spinlock interface (assumed provided by the environment) */
extern void spinLock(int *lock);
extern void spinUnlock(int *lock);

/**
 * Initialize allocator for IDs in range [0, max_id] with reserved boundary.
 * Reserved range: [0, reserved_end], Normal range: [reserved_end+1, max_id].
 * Returns 0 on success, -1 on invalid parameters (max_id<=0, reserved_end<0,
 * reserved_end>=max_id).
 */
int idAllocInit(idBitMap *allocator, int max_id, int reserved_end);

/**
 * Allocate an ID from the specified range.
 * isReserve != 0: allocate from reserved range [0, M]
 * isReserve == 0: allocate from normal range [M+1, N]
 * Returns allocated ID (0..max_id) or -1 if range is exhausted.
 * Thread-safe via atomic operations.
 */
int idAlloc(idBitMap *allocator, int isReserve);

/**
 * Free a previously allocated ID.
 * Returns 0 on success.
 * Returns -1 if id is out of range [0, max_id].
 * Returns -2 if id is already free (double-free).
 * Thread-safe via atomic operations.
 */
int idFree(idBitMap *allocator, int id);

/**
 * Return the total capacity (max_id + 1 total IDs: 0 through max_id).
 */
int idAllocCapacity(const idBitMap *allocator);

#endif /* PIDLIB_H */
