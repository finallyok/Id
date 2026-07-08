# Design Document: Bitmap ID Allocator

## Overview

This document describes the design of a bitmap-based integer ID allocator implemented in C. The allocator manages a pool of IDs in the range [1, N] using a compact bitmap data structure. It provides O(N/word_size) allocation via sequential scanning with wrap-around, and O(1) deallocation. Thread safety is achieved through GCC/Clang `__atomic` builtins for bitmap manipulation and cursor advancement, with a spinlock fallback (`spinLock`) for compound operations that cannot be made atomic with builtins alone.

### Design Decisions

1. **Bitmap word size**: Use `unsigned long` (typically 64-bit) as the bitmap word type. This enables scanning 64 IDs per atomic load and leverages hardware word-width operations.

2. **1-indexed ID to 0-indexed bit mapping**: ID `k` maps to bit index `k - 1` in the bitmap. This avoids wasting bit 0 or introducing off-by-one complexity.

3. **Cursor as atomic integer**: The cursor is stored as an `unsigned int` accessed via `__atomic` builtins, tracking the next bit index (0-based) to scan. Advancement uses `__atomic_compare_exchange` (CAS) to handle concurrent updates without locks.

4. **Lock-free bitmap set/clear**: Individual bit set (allocate) and clear (free) operations use `__atomic_fetch_or` and `__atomic_fetch_and` respectively, which are single atomic read-modify-write operations.

5. **Spinlock for scan-then-claim atomicity**: The scan loop (finding a free bit and claiming it) uses atomic test-and-set per word. If contention is detected (CAS failure on the bit), the thread retries without a lock. The spinlock is reserved for cases where the full scan plus cursor wrap-around must be serialized to guarantee progress (e.g., near-exhaustion scenarios where CAS-only retry loops could livelock).

6. **Exhaustion detection**: A separate atomic counter tracks the number of currently allocated IDs. When `allocated_count == N`, return -1 immediately without scanning. This avoids the full-scan cost on exhausted pools.

7. **Trailing bit sentinels**: Bits beyond position N-1 in the last bitmap word are pre-set to 1 during initialization. This simplifies scanning logic by ensuring out-of-range bits are never mistaken for free IDs.

## Architecture

```mermaid
graph TD
    A[Caller Thread] -->|idAlloc / idFree| B[Public API Layer]
    B --> C{Operation Type}
    C -->|Allocate| D[Sequential Scanner]
    C -->|Free| E[Bitmap Clear]
    D --> F[Atomic Bitmap Operations]
    D --> G[Atomic Cursor CAS]
    D --> H[SpinLock - fallback]
    E --> F
    F --> I[Bitmap Array - unsigned long words]
    G --> J[Cursor - atomic unsigned int]
    H --> K[spinLock / spinUnlock]
```

### Component Interaction Flow (Allocation)

```mermaid
sequenceDiagram
    participant Caller
    participant API as idAlloc()
    participant Scanner as Sequential Scanner
    participant Bitmap as Atomic Bitmap
    participant Cursor as Atomic Cursor

    Caller->>API: idAlloc(allocator)
    API->>API: atomic_load(allocated_count)
    alt allocated_count == max_id
        API-->>Caller: return -1 (exhausted)
    end
    API->>Cursor: atomic_load(cursor)
    API->>Scanner: scan from cursor position
    loop For each word in bitmap (with wrap-around)
        Scanner->>Bitmap: atomic_load(word)
        alt Free bit found in word
            Scanner->>Bitmap: atomic_fetch_or(bit_mask)
            alt Bit was 0 (claim succeeded)
                Scanner->>Cursor: atomic_compare_exchange(old, new_pos)
                Scanner->>API: atomic_fetch_add(allocated_count, 1)
                Scanner-->>Caller: return ID (bit_idx + 1)
            else Bit was 1 (contention, already claimed)
                Scanner->>Scanner: retry next bit
            end
        end
    end
    alt Full wrap-around completed, no free bit
        API-->>Caller: return -1
    end
```

### Component Interaction Flow (Free)

```mermaid
sequenceDiagram
    participant Caller
    participant API as idFree()
    participant Bitmap as Atomic Bitmap

    Caller->>API: idFree(allocator, id)
    API->>API: validate id in [1, max_id]
    alt id out of range
        API-->>Caller: return -1 (invalid)
    end
    API->>Bitmap: atomic_load(word) & bit_mask
    alt Bit is 0 (already free)
        API-->>Caller: return -2 (double-free)
    end
    API->>Bitmap: atomic_fetch_and(~bit_mask)
    alt Bit was 1 (successfully cleared)
        API->>API: atomic_fetch_sub(allocated_count, 1)
        API-->>Caller: return 0 (success)
    else Bit was 0 (race: someone else freed it)
        API-->>Caller: return -2 (double-free)
    end
```

## Components and Interfaces

### Public API

```c
#include <stdint.h>

/* Opaque allocator handle */
typedef struct BitmapIdAllocator BitmapIdAllocator;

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
```

### Internal Components

```c
/* External spinlock interface (assumed provided) */
extern void spinLock(int *lock);
extern void spinUnlock(int *lock);
```

| Component | Responsibility |
|-----------|---------------|
| `BitmapIdAllocator` struct | Holds bitmap array, cursor, config, lock, and allocated count |
| Sequential Scanner | Scans bitmap words starting from cursor, wraps around to find free bit |
| Atomic Bitmap Ops | `__atomic_fetch_or` for set, `__atomic_fetch_and` for clear, `__atomic_load` for read |
| Cursor Advancement | `__atomic_compare_exchange` for lock-free cursor update |
| Allocated Counter | `__atomic_fetch_add` / `__atomic_fetch_sub` for fast exhaustion check |
| SpinLock Guard | Serializes compound operations when lock-free approach cannot guarantee progress |

## Data Models

### BitmapIdAllocator Structure

```c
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
```

### Bit Mapping

| Concept | Formula |
|---------|---------|
| ID to bit index | `bit_idx = id - 1` |
| Bit index to word index | `word_idx = bit_idx / BITS_PER_WORD` |
| Bit index to bit position within word | `bit_pos = bit_idx % BITS_PER_WORD` |
| Bit mask for a position | `mask = 1UL << bit_pos` |
| ID from bit index | `id = bit_idx + 1` |

### State Invariants

- `bitmap[word_idx] & (1UL << bit_pos)` is nonzero ⟺ ID `bit_idx + 1` is allocated
- `0 <= cursor < max_id` always holds
- `allocated_count <= max_id` always holds
- `allocated_count` equals the popcount of all bitmap words (restricted to valid bit positions 0..max_id-1)
- Trailing bits in the last word (positions ≥ max_id % BITS_PER_WORD) are always set to 1

### Memory Layout

The bitmap array is allocated as part of initialization. For `N` IDs:
- Bitmap size: `BITMAP_WORDS(N)` words × `sizeof(unsigned long)` bytes
- For 64-bit `unsigned long`: `ceil(N / 64) * 8` bytes
- Total struct overhead: ~32 bytes + bitmap size
- Trailing bits in the last word (bit positions ≥ N mod BITS_PER_WORD, if N is not word-aligned) are pre-set to 1 to act as sentinels, preventing false allocation of non-existent IDs

## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system—essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

### Property 1: Initialization Invariant

*For any* valid N (N > 0), after calling `idAllocInit(allocator, N)`, all bits at positions 0 through N-1 in the bitmap SHALL be 0 (free), all trailing bits in the last word SHALL be 1 (sentinel), the cursor SHALL be at position 0 (corresponding to ID 1), and the allocated count SHALL be 0.

**Validates: Requirements 1.1, 1.2**

### Property 2: Invalid Initialization Rejection

*For any* integer N where N ≤ 0, calling `idAllocInit(allocator, N)` SHALL return an error code (-1) and leave the allocator in a non-functional state.

**Validates: Requirements 1.3**

### Property 3: Sequential Allocation with Wrap-Around

*For any* allocator state where at least one ID is free, calling `idAlloc()` SHALL return the first free ID found by scanning sequentially from the current cursor position, wrapping around to position 0 (ID 1) if the end of the range is reached before finding a free bit.

**Validates: Requirements 2.1, 3.1**

### Property 4: Cursor Advancement

*For any* successful allocation returning ID `k`, the cursor SHALL advance to position `(k - 1 + 1) % max_id` (i.e., the bit index immediately after the allocated ID, wrapping to 0 at the end of the range).

**Validates: Requirements 2.3**

### Property 5: Alloc/Free Round-Trip

*For any* allocator and any ID `k` returned by `idAlloc()`, the bit at position `k-1` SHALL be set (1) immediately after allocation. After calling `idFree(allocator, k)`, the bit at position `k-1` SHALL be clear (0).

**Validates: Requirements 2.2, 4.1**

### Property 6: Exhaustion Returns -1

*For any* allocator with max_id = N, after exactly N successful allocations with no intervening frees, the next call to `idAlloc()` SHALL return -1.

**Validates: Requirements 3.2, 7.1**

### Property 7: Recovery After Exhaustion

*For any* exhausted allocator (all N IDs allocated), after freeing any single ID `k` (where 1 ≤ k ≤ N), the next call to `idAlloc()` SHALL return a valid ID (not -1), and the allocator SHALL remain in a consistent state.

**Validates: Requirements 7.2**

### Property 8: Out-of-Range Free Rejection

*For any* allocator with max_id = N and any integer `id` where `id < 1` or `id > N`, calling `idFree(allocator, id)` SHALL return -1 (invalid ID error) and the bitmap SHALL remain unchanged.

**Validates: Requirements 4.2**

### Property 9: Double-Free Detection

*For any* allocator and any ID in the range [1, N] that is currently free (not allocated), calling `idFree(allocator, id)` SHALL return -2 (double-free error) and the bitmap SHALL remain unchanged.

**Validates: Requirements 4.3**

### Property 10: Concurrent Uniqueness

*For any* allocator with max_id = N and any set of concurrent `idAlloc()` calls from multiple threads, the set of successfully returned IDs (excluding -1 results) SHALL contain no duplicates—each ID is allocated to at most one caller.

**Validates: Requirements 5.3**

## Error Handling

| Error Condition | Function | Return Value | Behavior |
|----------------|----------|-------------|----------|
| Invalid N (≤ 0) | `idAllocInit` | -1 | No state modification, allocator unusable |
| Pool exhausted | `idAlloc` | -1 | Bitmap and cursor unchanged, allocator ready for recovery after a free |
| ID out of range | `idFree` | -1 | No state modification |
| Double-free | `idFree` | -2 | No state modification, bitmap unchanged |

### Error Handling Strategy

1. **Fail-fast validation**: Range checks and state checks execute before any atomic modification to avoid partial state changes.
2. **No exceptions**: Pure C with integer return codes. Callers check return values.
3. **No undefined behavior**: All atomic operations use appropriate memory ordering (`__ATOMIC_ACQUIRE` for loads, `__ATOMIC_RELEASE` for stores, `__ATOMIC_ACQ_REL` for read-modify-write, `__ATOMIC_SEQ_CST` for cursor CAS).
4. **No runtime dynamic allocation**: The bitmap is allocated once at init time. If the caller provides a pre-allocated struct with sufficient space, no dynamic allocation occurs in alloc/free paths.
5. **Atomic double-free detection**: The `idFree` path uses `__atomic_fetch_and` and inspects the old value. If the bit was already 0, return -2 without corrupting state. This ensures correctness even under concurrent free attempts on the same ID.

## Testing Strategy

### Property-Based Testing

This feature is well-suited for property-based testing because:
- The allocator has clear input/output behavior (allocate returns an ID or -1, free returns a status code)
- Universal properties hold across a wide range of inputs (any valid N, any allocation/free sequence)
- The input space is large (N can be 1 to thousands, allocation/free orderings are combinatorial)
- Core logic is pure computation (bitmap manipulation) testable independently from concurrency

**PBT Library**: [theft](https://github.com/silentbicycle/theft) (C property-based testing library)

**Configuration**: Each property test runs a minimum of 100 iterations with randomized inputs.

**Tag format**: Each test is tagged with:
```c
/* Feature: bitmap-id-allocator, Property N: <property title> */
```

### Unit Tests (Example-Based)

| Test Case | Validates |
|-----------|-----------|
| Init with N=1, allocate, verify ID=1 returned | Req 1.1, 2.1 |
| Init with N=64 (word boundary), allocate all, verify sequential IDs | Req 2.1 |
| Init with N=0, verify error return -1 | Req 1.3 |
| Init with N=-5, verify error return -1 | Req 1.3 |
| Allocate all N IDs sequentially, verify 1..N returned in order | Req 2.1, 2.3 |
| Allocate all N, then allocate one more, verify -1 | Req 3.2, 7.1 |
| Allocate half, free first, allocate remaining, verify wrap-around finds freed ID | Req 3.1 |
| Free ID 0 (out of range low), verify -1 | Req 4.2 |
| Free ID N+1 (out of range high), verify -1 | Req 4.2 |
| Free ID INT_MIN (extreme negative), verify -1 | Req 4.2 |
| Allocate ID, free it, free again, verify -2 | Req 4.3 |
| Allocate all, free one, allocate, verify recovery returns valid ID | Req 7.2 |

### Concurrency Tests

| Test Case | Validates |
|-----------|-----------|
| Spawn T threads each calling `idAlloc()`, total calls = N, verify no duplicate IDs | Req 5.3 |
| Spawn T threads interleaving alloc/free randomly, verify bitmap popcount matches allocated_count | Req 5.1, 5.2 |
| Stress test: many threads allocating until exhaustion, verify exactly N total successes | Req 5.3, 7.1 |
| Concurrent free of same ID from two threads, verify exactly one gets success (0) and one gets double-free (-2) | Req 4.3, 5.1 |

### Test Organization

```
tests/
├── test_init.c          # Initialization and invalid-config tests
├── test_alloc.c         # Sequential allocation tests
├── test_free.c          # Deallocation and error handling tests
├── test_wraparound.c    # Wrap-around behavior tests
├── test_exhaustion.c    # Exhaustion and recovery tests
├── test_concurrent.c    # Multi-threaded correctness tests
└── test_properties.c    # Property-based tests (all 10 properties)
```
