/*
 * epoch_rcu.c — Lightweight epoch-based reclamation.
 *
 * Uses a 3-epoch rotation scheme:
 *   - Global epoch advances when all active readers have passed current epoch
 *   - Each thread stores its local observed epoch when entering read-side
 *   - A grace period = advancing the global epoch twice (ensures all prior
 *     readers have exited)
 *
 * Memory ordering:
 *   - Reader entry: atomic store with RELEASE (publishes epoch observation)
 *   - Reader exit: atomic store with RELEASE (publishes quiescent state)
 *   - Global epoch advance: atomic RMW with ACQ_REL
 *   - Epoch checks: atomic loads with ACQUIRE
 */
#include "epoch_rcu.h"
#include <stdint.h>
#include <sched.h>

/* Thread-local slot index */
static __thread int tl_slot = -1;

/* Per-thread state: observed epoch (or INACTIVE if not in read-side) */
#define EPOCH_INACTIVE UINT64_MAX

typedef struct {
    uint64_t epoch;       /* Thread's local epoch, or EPOCH_INACTIVE */
    int      active;      /* 1 if slot is in use */
    char     pad[48];     /* Avoid false sharing (fill to 64 bytes) */
} epoch_slot_t;

static epoch_slot_t g_slots[MAX_EPOCH_THREADS];
static uint64_t     g_epoch;  /* Global epoch counter */

void epoch_init(void)
{
    __atomic_store_n(&g_epoch, 0, __ATOMIC_RELAXED);
    for (int i = 0; i < MAX_EPOCH_THREADS; i++) {
        __atomic_store_n(&g_slots[i].epoch, EPOCH_INACTIVE, __ATOMIC_RELAXED);
        __atomic_store_n(&g_slots[i].active, 0, __ATOMIC_RELAXED);
    }
}

int epoch_thread_register(void)
{
    for (int i = 0; i < MAX_EPOCH_THREADS; i++) {
        int expected = 0;
        if (__atomic_compare_exchange_n(&g_slots[i].active, &expected, 1,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            __atomic_store_n(&g_slots[i].epoch, EPOCH_INACTIVE, __ATOMIC_RELEASE);
            tl_slot = i;
            return i;
        }
    }
    return -1; /* No slots available */
}

void epoch_thread_unregister(void)
{
    if (tl_slot >= 0) {
        __atomic_store_n(&g_slots[tl_slot].epoch, EPOCH_INACTIVE, __ATOMIC_RELEASE);
        __atomic_store_n(&g_slots[tl_slot].active, 0, __ATOMIC_RELEASE);
        tl_slot = -1;
    }
}

void epoch_read_lock(void)
{
    /* Observe and publish current global epoch */
    uint64_t e = __atomic_load_n(&g_epoch, __ATOMIC_ACQUIRE);
    __atomic_store_n(&g_slots[tl_slot].epoch, e, __ATOMIC_RELEASE);
}

void epoch_read_unlock(void)
{
    /* Mark as not in a read-side critical section */
    __atomic_store_n(&g_slots[tl_slot].epoch, EPOCH_INACTIVE, __ATOMIC_RELEASE);
}

/*
 * Try to advance the global epoch by one.
 * Succeeds only if all active threads have either:
 *   - Observed the current epoch (their local epoch >= current), or
 *   - Are not in a read-side critical section (EPOCH_INACTIVE)
 */
static int try_advance(void)
{
    uint64_t cur = __atomic_load_n(&g_epoch, __ATOMIC_ACQUIRE);

    for (int i = 0; i < MAX_EPOCH_THREADS; i++) {
        if (!__atomic_load_n(&g_slots[i].active, __ATOMIC_ACQUIRE))
            continue;

        uint64_t te = __atomic_load_n(&g_slots[i].epoch, __ATOMIC_ACQUIRE);
        if (te != EPOCH_INACTIVE && te < cur)
            return 0; /* This thread is still in an older epoch */
    }

    /* All active threads are either inactive or at current epoch — advance */
    __atomic_compare_exchange_n(&g_epoch, &cur, cur + 1,
                                0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    return 1;
}

void epoch_synchronize(void)
{
    /*
     * We need two epoch advances to guarantee a full grace period:
     * After advance 1: all new readers see the new epoch.
     * After advance 2: all readers from the old epoch have exited.
     */
    uint64_t start = __atomic_load_n(&g_epoch, __ATOMIC_ACQUIRE);
    uint64_t target = start + 2;

    while (__atomic_load_n(&g_epoch, __ATOMIC_ACQUIRE) < target) {
        if (!try_advance())
            sched_yield(); /* Back off if we can't advance yet */
    }
}
