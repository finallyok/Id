#ifndef EPOCH_RCU_H
#define EPOCH_RCU_H

/*
 * epoch_rcu.h — Lightweight epoch-based reclamation (no external dependencies).
 *
 * Provides RCU-like semantics:
 *   - Readers call epoch_read_lock/epoch_read_unlock (very cheap: single atomic store)
 *   - Writers call epoch_synchronize to wait for a grace period
 *   - Or use epoch_defer_free to queue deferred frees
 *
 * Threads must register before use and unregister before exit.
 * Maximum MAX_EPOCH_THREADS concurrent threads supported.
 */

#include <stddef.h>

#define MAX_EPOCH_THREADS 64

/**
 * Initialize the epoch subsystem. Call once before any other epoch_ function.
 */
void epoch_init(void);

/**
 * Register the calling thread. Returns a slot index (or -1 on failure).
 * Must be called once per thread before using epoch_read_lock.
 */
int epoch_thread_register(void);

/**
 * Unregister the calling thread. Must be called before thread exit.
 */
void epoch_thread_unregister(void);

/**
 * Enter a read-side critical section. Very cheap (one atomic store).
 * The returned pointer is valid until epoch_read_unlock.
 */
void epoch_read_lock(void);

/**
 * Leave a read-side critical section.
 */
void epoch_read_unlock(void);

/**
 * Wait until all readers that were active at the time of this call
 * have completed their read-side critical sections (grace period).
 * Called by writers after unlinking a node to safely free it.
 */
void epoch_synchronize(void);

#endif /* EPOCH_RCU_H */
