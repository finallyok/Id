#include "bitmap_id_allocator.h"

/*
 * Test-only spinlock implementation using __atomic builtins.
 * Replace with the production spinLock/spinUnlock when integrating
 * into the target system.
 */

void spinLock(int *lock)
{
    while (__atomic_test_and_set(lock, __ATOMIC_ACQUIRE)) {
        /* Spin until the lock is acquired */
    }
}

void spinUnlock(int *lock)
{
    __atomic_clear(lock, __ATOMIC_RELEASE);
}
