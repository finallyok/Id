# Design Document: Bitmap ID Allocator with Reserved Range

## Overview

This design extends the existing bitmap-based ID allocator to support two distinct allocation ranges sharing a single bitmap: a **reserved range** [0, M] and a **normal range** [M+1, N]. The key changes from the current implementation are:

1. **0-indexed IDs** — IDs are returned directly as bit indices [0, N], replacing the previous 1-indexed [1, N] scheme.
2. **Dual cursors** — Separate cursor variables for the reserved and normal ranges, each wrapping independently within its own bounds.
3. **`isReserve` parameter** — A new parameter on the allocation function selects which range to allocate from.
4. **Retain lock-free atomics** — Continue using `__atomic` builtins (no spinlocks) for thread safety.

The bitmap representation remains unchanged: bit 0 = free, bit 1 = allocated, with sentinel bits set beyond position N in the last word.

## Architecture

```mermaid
graph TD
    A[Caller] -->|idAlloc\(alloc, isReserve\)| B{isReserve?}
    B -->|!= 0| C[Scan reserved range: 0..M]
    B -->|== 0| D[Scan normal range: M+1..N]
    C --> E[Atomic fetch_or to claim bit]
    D --> E
    E --> F[Advance respective cursor via CAS]
    F --> G[Return allocated ID]

    A -->|idFree\(alloc, id\)| H{id in 0..N?}
    H -->|Yes| I[Atomic fetch_and to clear bit]
    H -->|No| J[Return error]
    I --> K[Return success or double-free error]
```

The allocator is a single `idBitMap` struct containing one shared bitmap array and two independent cursors. The `idAlloc` function accepts an `isReserve` flag that determines which sub-range and cursor to use.

## Components and Interfaces

### Modified Struct: `idBitMap`

```c
typedef struct idBitMap {
    unsigned long  *bitmap;           /* Bitmap array, each bit = one ID slot */
    unsigned int    max_id;           /* Maximum ID value (N); valid IDs are [0, N] */
    unsigned int    reserved_end;     /* Boundary M; reserved range is [0, M] */
    unsigned int    num_words;        /* Number of unsigned long words in bitmap */
    unsigned int    normal_cursor;    /* Next scan position for normal range [M+1, N] */
    unsigned int    reserved_cursor;  /* Next scan position for reserved range [0, M] */
    unsigned int    allocated_count;  /* Total currently allocated IDs (both ranges) */
    int             lock;             /* Spinlock variable (retained for API compat, unused) */
} idBitMap;
```

Key changes from current struct:
- `last` → split into `normal_cursor` and `reserved_cursor`
- Added `reserved_end` field (stores M)
- `max_id` semantics change: now represents N where valid IDs are [0, N] (total of N+1 IDs)

### API Functions

```c
/**
 * Initialize allocator for IDs in range [0, N] with reserved boundary M.
 * Reserved range: [0, M], Normal range: [M+1, N].
 * Returns 0 on success, -1 on invalid parameters (N<=0, M<0, M>=N).
 */
int idAllocInit(idBitMap *allocator, int max_id, int reserved_end);

/**
 * Allocate an ID from the specified range.
 * isReserve != 0: allocate from [0, M]
 * isReserve == 0: allocate from [M+1, N]
 * Returns allocated ID (0..N) or -1 if range is exhausted.
 * Thread-safe via atomic operations.
 */
int idAlloc(idBitMap *allocator, int isReserve);

/**
 * Free a previously allocated ID.
 * Returns 0 on success, -1 if id out of [0, N], -2 if double-free.
 * Thread-safe via atomic operations.
 */
int idFree(idBitMap *allocator, int id);

/**
 * Return the total capacity (N+1 total IDs: 0 through N).
 */
int idAllocCapacity(const idBitMap *allocator);
```

### Internal Scan Algorithm (for both ranges)

The scan logic is parameterized by `(range_start, range_end, cursor_ptr)`:

```
scan_and_alloc(allocator, range_start, range_end, cursor_ptr):
    1. Load *cursor_ptr atomically → cur
    2. Compute range_size = range_end - range_start + 1
    3. For i in 0..range_size-1:
         bit_idx = range_start + ((cur - range_start + i) % range_size)
         word_idx = bit_idx / BITS_PER_WORD
         bit_pos  = bit_idx % BITS_PER_WORD
         mask     = 1UL << bit_pos
         
         Load bitmap[word_idx] atomically → word
         If word is all-ones, skip to next word boundary
         If (word & mask) != 0, continue  // bit already set
         
         old = atomic_fetch_or(&bitmap[word_idx], mask)
         If (old & mask) != 0, continue   // lost race
         
         // Success: advance cursor
         new_cursor = (bit_idx + 1 > range_end) ? range_start : bit_idx + 1
         atomic_compare_exchange(cursor_ptr, &cur, new_cursor)
         atomic_fetch_add(&allocated_count, 1)
         return bit_idx
    4. Return -1  // range exhausted
```

## Data Models

### Bitmap Layout

```
Bit index:  0   1   2   ...  M   M+1  M+2  ...  N   N+1 ... (word boundary)
            |--- reserved ---|   |---- normal ----|   |-- sentinel bits --|
```

- Total bits needed: N + 1 (IDs 0 through N)
- Number of words: `BITMAP_WORDS(N + 1)` = `((N + 1) + BITS_PER_WORD - 1) / BITS_PER_WORD`
- Sentinel bits: positions N+1 through end of last word are set to 1

### Cursor Semantics

| Cursor | Initial Value | Range | Wrap Target |
|--------|--------------|-------|-------------|
| `reserved_cursor` | 0 | [0, M] | 0 (wraps after M) |
| `normal_cursor` | M+1 | [M+1, N] | M+1 (wraps after N) |

Each cursor stores the next bit index to attempt. After successfully allocating bit_idx `k`:
- If `k == range_end`: cursor wraps to `range_start`
- Otherwise: cursor advances to `k + 1`

### Error Codes

| Return Value | Meaning |
|-------------|---------|
| >= 0 | Successfully allocated ID |
| -1 | Range exhausted (idAlloc) or invalid ID (idFree) |
| -2 | Double-free detected (idFree) |

## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system — essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

### Property 1: Initialization Invariant

*For any* valid (N, M) pair where 0 <= M < N, after initialization: all bits in positions [0, N] are 0 (free), all trailing sentinel bits beyond N are 1, the reserved cursor is 0, the normal cursor is M+1, and allocated_count is 0.

**Validates: Requirements 1.1, 1.2**

### Property 2: Invalid Initialization Rejected

*For any* (N, M) pair where N <= 0, M < 0, or M >= N, initialization SHALL return -1 and not modify the allocator state.

**Validates: Requirements 1.3**

### Property 3: Sequential Normal Allocation with Wrap-Around

*For any* allocator state where at least one ID in [M+1, N] is free, calling `idAlloc(alloc, 0)` SHALL return the first free ID found by scanning sequentially from the normal cursor, wrapping from N back to M+1 if the end is reached before finding a free bit. If the entire normal range is exhausted, it SHALL return -1.

**Validates: Requirements 2.1, 4.1, 7.1**

### Property 4: Sequential Reserved Allocation with Wrap-Around

*For any* allocator state where at least one ID in [0, M] is free, calling `idAlloc(alloc, 1)` SHALL return the first free ID found by scanning sequentially from the reserved cursor, wrapping from M back to 0 if the end is reached before finding a free bit. If the entire reserved range is exhausted, it SHALL return -1.

**Validates: Requirements 3.1, 4.2, 7.2**

### Property 5: Normal Cursor Advancement

*For any* successful normal allocation returning ID k, the normal cursor SHALL advance to `(k == N) ? M+1 : k+1`.

**Validates: Requirements 2.3**

### Property 6: Reserved Cursor Advancement

*For any* successful reserved allocation returning ID k, the reserved cursor SHALL advance to `(k == M) ? 0 : k+1`.

**Validates: Requirements 3.2**

### Property 7: Alloc/Free Round-Trip (Bit State)

*For any* successfully allocated ID k, the bitmap bit at position k SHALL be 1; after freeing that ID, the bitmap bit at position k SHALL be 0.

**Validates: Requirements 2.2, 5.1**

### Property 8: Double-Free Detection

*For any* allocator state and any ID that is currently free (bit == 0), calling `idFree(alloc, id)` SHALL return -2 and leave the bitmap unchanged.

**Validates: Requirements 5.3**

### Property 9: Out-of-Range Free Rejected

*For any* ID outside the range [0, N], calling `idFree(alloc, id)` SHALL return -1 and leave the bitmap and allocated_count unchanged.

**Validates: Requirements 5.2**

### Property 10: Recovery After Exhaustion

*For any* range (normal or reserved) that is fully exhausted, freeing one ID within that range and then allocating from that range SHALL succeed (return a valid ID) and leave the allocator in a consistent state.

**Validates: Requirements 7.3**

### Property 11: Concurrent Uniqueness

*For any* allocator with N+1 total IDs and any number of concurrent threads calling `idAlloc`, no two threads SHALL receive the same ID, and the total number of successful allocations SHALL not exceed N+1.

**Validates: Requirements 6.3**

## Error Handling

| Scenario | Function | Behavior |
|----------|----------|----------|
| Invalid init params (N<=0, M<0, M>=N) | `idAllocInit` | Return -1, do not allocate memory |
| Memory allocation failure | `idAllocInit` | Return -1 |
| Range exhausted | `idAlloc` | Return -1, state remains consistent |
| ID out of range [0, N] | `idFree` | Return -1, no state change |
| Double-free (bit already 0) | `idFree` | Return -2, no state change |
| NULL allocator pointer | All functions | Undefined behavior (caller responsibility) |

## Testing Strategy

### Dual Testing Approach

**Property-Based Tests** (custom random harness, consistent with existing `test_properties.c` pattern):
- Each property test runs minimum 100 randomized iterations
- Random (N, M) pairs generated per iteration
- Random allocator states constructed via random alloc/free sequences
- Tests tagged with property number and requirements reference
- Library: Custom harness (no external PBT dependency, matching existing project style)

**Unit Tests** (example-based):
- Specific edge cases: M=0 (single reserved ID), M=N-1 (single normal ID)
- Boundary conditions: word-aligned boundaries, N+1 exactly fills words
- Concrete allocation sequences verifying specific ID returns
- Integration: mixed reserved/normal allocations on same bitmap

**Concurrent Tests**:
- Multi-threaded allocation stress test (Property 11)
- Mixed alloc/free from multiple threads
- Verify no duplicate IDs and consistent allocated_count

### Test Configuration

- Minimum 100 iterations per property test (PBT_ITERATIONS = 100)
- Concurrent tests: 50 iterations with 2-16 threads (PBT_ITERATIONS_P8 = 50)
- Tag format: `/* Feature: bitmap-id-allocator, Property N: [title] */`
- Build: Extend existing Makefile with new test targets
