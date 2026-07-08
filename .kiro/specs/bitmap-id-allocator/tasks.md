# Implementation Plan: Bitmap ID Allocator

## Overview

Implement a bitmap-based integer ID allocator in C with lock-free atomic operations (`__atomic` builtins) for bitmap manipulation and cursor advancement, and a spinlock fallback for compound operations. The implementation follows the data model and correctness properties defined in the design document.

## Tasks

- [x] 1. Set up project structure, headers, and type definitions
  - [x] 1.1 Create header, source, and build files
    - Create `bitmap_id_allocator.h` with the public API declarations (`idAllocInit`, `idAlloc`, `idFree`, `idAllocCapacity`), the `BitmapIdAllocator` struct definition, and the `BITS_PER_WORD` / `BITMAP_WORDS` macros
    - Declare the external spinlock interface (`spinLock` / `spinUnlock`)
    - Create `bitmap_id_allocator.c` with includes and stub function bodies that return 0 or -1
    - Create a `Makefile` (or `CMakeLists.txt`) that compiles the library and the test executables with `-pthread` and the appropriate `-std=c11` flag
    - Create `tests/` directory with empty placeholder files matching the test layout in the design document
    - _Requirements: 1.1, 1.2, 1.3, 2.1, 4.1, 4.2, 4.3_

- [x] 2. Implement `idAllocInit`
  - [x] 2.1 Implement the initialization function
    - Validate `max_id > 0`; return -1 on invalid input
    - Set `num_words = BITMAP_WORDS(max_id)`, zero-initialize the bitmap array
    - Pre-set trailing sentinel bits in the last word (bit positions `max_id` through `num_words * BITS_PER_WORD - 1`) to 1
    - Initialize `cursor = 0`, `allocated_count = 0`, `lock = 0`
    - _Requirements: 1.1, 1.2, 1.3_

  - [x] 2.2 Write property test for Property 1 (Initialization Invariant)
    - **Property 1: Initialization Invariant** — after `idAllocInit(allocator, N)` all bits 0..N-1 are 0, trailing bits are 1, cursor is 0
    - **Validates: Requirements 1.1, 1.2**
    - Use random N in [1, 10000]; verify bitmap state bit-by-bit and cursor value
    - Tag: `/* Feature: bitmap-id-allocator, Property 1: Initialization Invariant */`

  - [x] 2.3 Write unit tests for `idAllocInit` in `tests/test_init.c`
    - Test N=1 (minimum valid), N=64 (exact word boundary), N=65 (one extra bit), N=128
    - Test N=0 returns -1; test N=-1 returns -1
    - Verify sentinel bits are set and valid bits are clear after each valid init
    - _Requirements: 1.1, 1.2, 1.3_

- [x] 3. Implement `idAlloc` — core allocation path
  - [x] 3.1 Implement the sequential scanner with atomic bitmap operations
    - Load cursor atomically (`__atomic_load`)
    - For each word starting at the cursor's word, do `__atomic_load` on the word; if the word is all-ones (fully allocated) skip to the next
    - For each free bit in the word, attempt to claim it with `__atomic_fetch_or` and verify the bit was actually 0 before the operation (re-read with `__atomic_load` if needed); on success, compute and return the ID
    - Increment `allocated_count` atomically (`__atomic_fetch_add`) after a successful claim
    - _Requirements: 2.1, 2.2, 5.1_

  - [x] 3.2 Implement cursor advancement after successful allocation
    - After claiming a bit at `bit_idx`, compute `new_cursor = (bit_idx + 1) % max_id`
    - Advance the cursor using `__atomic_compare_exchange` (CAS); if CAS fails, accept the current cursor value (another thread has already advanced it) — do not retry the CAS
    - _Requirements: 2.3, 5.2_

  - [x] 3.3 Implement wrap-around and exhaustion detection
    - If the scan reaches the end of the bitmap without finding a free bit, wrap to word 0 and continue until the original starting word is revisited
    - Before the full scan, perform a fast-path check: if `allocated_count == max_id` return -1 immediately (no scan)
    - If wrap-around scan also finds no free bit, return -1
    - Acquire `spinLock` when the cursor must be reset to 0 during a wrap (compound CAS + reset) and release immediately after
    - _Requirements: 3.1, 3.2, 6.1, 6.2, 7.1, 7.2_

  - [x] 3.4 Write property test for Property 2 (Sequential Allocation with Wrap-Around)
    - **Property 2: Sequential Allocation with Wrap-Around** — allocation returns the first free ID from cursor, wrapping if needed
    - **Validates: Requirements 2.1, 3.1**
    - Generate random allocator state (partial alloc/free sequence) and verify next alloc returns the correct next-free ID
    - Tag: `/* Feature: bitmap-id-allocator, Property 2: Sequential Allocation with Wrap-Around */`

  - [x] 3.5 Write property test for Property 3 (Cursor Advancement)
    - **Property 3: Cursor Advancement** — after allocating ID k, cursor = (k-1+1) % max_id
    - **Validates: Requirements 2.3**
    - For random N and random allocation sequences, verify cursor position after each alloc
    - Tag: `/* Feature: bitmap-id-allocator, Property 3: Cursor Advancement */`

  - [x] 3.6 Write property test for Property 5 (Exhaustion Returns -1)
    - **Property 5: Exhaustion Returns -1** — after exactly N successful allocations, the next idAlloc returns -1
    - **Validates: Requirements 3.2, 7.1**
    - For random N in [1, 500], allocate N times and verify all succeed, then verify the (N+1)-th call returns -1
    - Tag: `/* Feature: bitmap-id-allocator, Property 5: Exhaustion Returns -1 */`

  - [x] 3.7 Write unit tests for `idAlloc` in `tests/test_alloc.c` and `tests/test_wraparound.c`
    - Test N=1: single alloc returns 1; second alloc returns -1
    - Test sequential alloc of all N IDs returns exactly 1..N in order from a fresh allocator
    - Test wrap-around: alloc until near end, free an early ID, then verify next alloc wraps and returns that freed ID
    - _Requirements: 2.1, 2.3, 3.1, 3.2_

- [x] 4. Checkpoint — Ensure all init and alloc tests pass
  - Ensure all tests pass, ask the user if questions arise.

- [x] 5. Implement `idFree` and `idAllocCapacity`
  - [x] 5.1 Implement `idFree`
    - Validate `id` is in [1, max_id]; return -1 on out-of-range
    - Compute `bit_idx = id - 1`, `word_idx`, `mask`
    - Read the current word with `__atomic_load`; if the bit is already 0, return -2 (double-free) without modifying state
    - Clear the bit with `__atomic_fetch_and(~mask)`; decrement `allocated_count` atomically (`__atomic_fetch_sub`)
    - _Requirements: 4.1, 4.2, 4.3, 5.1_

  - [x] 5.2 Implement `idAllocCapacity`
    - Return `allocator->max_id` (read-only, no synchronization needed)
    - _Requirements: 1.1_

  - [x] 5.3 Write property test for Property 4 (Alloc/Free Round-Trip)
    - **Property 4: Alloc/Free Round-Trip** — freeing an allocated ID clears its bit; subsequent allocation eventually returns the same ID
    - **Validates: Requirements 2.2, 4.1**
    - For random N, allocate random ID, free it, exhaust remaining IDs, verify the freed ID is reallocated
    - Tag: `/* Feature: bitmap-id-allocator, Property 4: Alloc/Free Round-Trip */`

  - [x] 5.4 Write property test for Property 6 (Recovery After Exhaustion)
    - **Property 6: Recovery After Exhaustion** — after full exhaustion, freeing any ID allows the next idAlloc to succeed
    - **Validates: Requirements 7.2**
    - For random N in [1, 200], exhaust allocator, free a random ID k, verify next alloc != -1 and state is consistent
    - Tag: `/* Feature: bitmap-id-allocator, Property 6: Recovery After Exhaustion */`

  - [x] 5.5 Write property test for Property 7 (Double-Free Detection)
    - **Property 7: Double-Free Detection** — calling idFree on an already-free ID returns -2 and does not modify the bitmap
    - **Validates: Requirements 4.3**
    - For random allocator state with known free IDs, call idFree on a free ID and verify return -2 and bitmap unchanged
    - Tag: `/* Feature: bitmap-id-allocator, Property 7: Double-Free Detection */`

  - [x] 5.6 Write unit tests for `idFree` in `tests/test_free.c` and `tests/test_exhaustion.c`
    - Test free of valid allocated ID returns 0 and clears the bit
    - Test free of ID 0 returns -1; test free of ID N+1 returns -1
    - Test double-free returns -2 and bitmap is unchanged
    - Test exhaust then free one then alloc succeeds (recovery)
    - _Requirements: 4.1, 4.2, 4.3, 7.2_

- [x] 6. Checkpoint — Ensure all alloc, free, and property tests pass
  - Ensure all tests pass, ask the user if questions arise.

- [x] 7. Implement concurrency and stress tests
  - [x] 7.1 Write concurrent uniqueness test in `tests/test_concurrent.c`
    - Spawn T threads (e.g., T=8 and T=32), each calling `idAlloc` in a loop until -1 is returned
    - Collect all returned IDs into a shared results array protected by a mutex (or use per-thread arrays and merge)
    - After all threads complete, verify: total successful allocs == max_id, no duplicate IDs, all IDs in [1, max_id]
    - _Requirements: 5.3_

  - [x] 7.2 Write property test for Property 8 (Concurrent Uniqueness)
    - **Property 8: Concurrent Uniqueness** — concurrent idAlloc calls return no duplicate IDs
    - **Validates: Requirements 5.3**
    - For random N in [10, 500] and random thread count in [2, 16], run parallel allocation and verify no duplicates among returned IDs
    - Tag: `/* Feature: bitmap-id-allocator, Property 8: Concurrent Uniqueness */`

  - [x] 7.3 Write interleaved alloc/free concurrency test
    - Spawn T threads that each perform a mixed sequence of alloc and free operations
    - After completion, verify bitmap consistency: `popcount(all bitmap words restricted to valid bits) == allocated_count`
    - _Requirements: 5.1, 5.2_

- [x] 8. Integrate all test files and verify full build
  - [x] 8.1 Wire all test files into the build system and ensure they compile and link against `bitmap_id_allocator.c`
    - Update `Makefile` / `CMakeLists.txt` to include all test targets
    - Provide a spinlock stub (`spinlock_stub.c`) exporting `spinLock`/`spinUnlock` as test-only implementations (e.g., using `__atomic_test_and_set` / `__atomic_clear`)
    - Verify all test binaries build without warnings under `-Wall -Wextra`
    - _Requirements: 5.1, 6.1_

  - [x] 8.2 Write integration tests covering end-to-end flows in `tests/test_properties.c`
    - Combine all 8 property-based test functions into a single runner
    - Each test runs ≥ 100 randomized iterations
    - _Requirements: 1.1, 2.1, 2.3, 3.1, 3.2, 4.1, 4.3, 5.3, 7.1, 7.2_

- [x] 9. Final checkpoint — Ensure all tests pass
  - Ensure all tests pass, ask the user if questions arise.

## Notes

- Tasks marked with `*` are optional and can be skipped for a faster MVP
- Each task references specific requirements for traceability
- Property tests use the [theft](https://github.com/silentbicycle/theft) library or a custom random harness; each test runs ≥ 100 iterations
- The spinlock stub used in tests must be replaced with the production `spinLock`/`spinUnlock` when integrating into the target system
- Trailing sentinel bits in the last bitmap word prevent accidental allocation of IDs > max_id without requiring bounds checks in the hot path
- All atomic operations use `__ATOMIC_SEQ_CST` ordering unless a weaker ordering is explicitly justified in code comments

## Task Dependency Graph

```json
{
  "waves": [
    { "id": 0, "tasks": ["1.1"] },
    { "id": 1, "tasks": ["2.1"] },
    { "id": 2, "tasks": ["2.2", "2.3", "3.1"] },
    { "id": 3, "tasks": ["3.2", "3.7"] },
    { "id": 4, "tasks": ["3.3", "3.4", "3.5", "3.6"] },
    { "id": 5, "tasks": ["5.1", "5.2"] },
    { "id": 6, "tasks": ["5.3", "5.4", "5.5", "5.6"] },
    { "id": 7, "tasks": ["7.1", "7.3"] },
    { "id": 8, "tasks": ["7.2", "8.1"] },
    { "id": 9, "tasks": ["8.2"] }
  ]
}
```
