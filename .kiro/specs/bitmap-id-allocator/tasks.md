# Implementation Plan: Bitmap ID Allocator with Reserved Range

## Overview

Refactor the existing bitmap ID allocator (`pidLib.c` / `pidLib.h`) to support 0-indexed IDs [0, N], dual-range allocation (reserved [0, M] and normal [M+1, N]), dual cursors, and an `isReserve` parameter. The implementation retains the lock-free atomic approach and extends the existing test suite.

## Tasks

- [ ] 1. Update struct and header definitions
  - [ ] 1.1 Modify `idBitMap` struct in `pidLib.h`
    - Replace `last` field with `normal_cursor` and `reserved_cursor` (both `unsigned int`)
    - Add `reserved_end` field (stores M)
    - Update `max_id` comment to reflect 0-indexed semantics: valid IDs are [0, max_id]
    - Keep `bitmap`, `num_words`, `allocated_count`, `lock` fields
    - _Requirements: 1.1, 1.2_

  - [ ] 1.2 Update function prototypes in `pidLib.h`
    - Change `idAllocInit` signature to `int idAllocInit(idBitMap *allocator, int max_id, int reserved_end)`
    - Change `idAlloc` signature to `int idAlloc(idBitMap *allocator, int isReserve)`
    - Keep `idFree` signature as `int idFree(idBitMap *allocator, int id)` (but ID range changes to [0, N])
    - Keep `idAllocCapacity` signature unchanged
    - Update doc comments to reflect new semantics
    - _Requirements: 1.1, 1.2, 1.3, 2.1, 3.1, 5.1, 5.2, 5.3_

- [ ] 2. Implement `idAllocInit` with reserved boundary
  - [ ] 2.1 Rewrite `idAllocInit` in `pidLib.c`
    - Validate parameters: return -1 if `max_id <= 0`, `reserved_end < 0`, or `reserved_end >= max_id`
    - Compute total IDs as `max_id + 1` (IDs 0 through max_id)
    - Compute `num_words = BITMAP_WORDS(max_id + 1)`
    - Allocate and zero-initialize bitmap via `calloc`
    - Set `allocator->max_id = max_id`
    - Set `allocator->reserved_end = reserved_end`
    - Set `allocator->num_words = num_words`
    - Set `allocator->reserved_cursor = 0`
    - Set `allocator->normal_cursor = reserved_end + 1`
    - Set `allocator->allocated_count = 0`
    - Set `allocator->lock = 0`
    - Set sentinel bits for positions beyond max_id in the last word
    - Return 0 on success
    - _Requirements: 1.1, 1.2, 1.3_

  - [ ]* 2.2 Write property test for initialization invariant
    - **Property 1: Initialization Invariant**
    - **Validates: Requirements 1.1, 1.2**

  - [ ]* 2.3 Write property test for invalid initialization rejection
    - **Property 2: Invalid Initialization Rejected**
    - **Validates: Requirements 1.3**

- [ ] 3. Implement `idAlloc` with dual-range support
  - [ ] 3.1 Implement internal scan function in `pidLib.c`
    - Create a static helper: `static int scan_and_alloc(idBitMap *alloc, unsigned int range_start, unsigned int range_end, unsigned int *cursor_ptr)`
    - Load cursor atomically
    - Compute range_size = range_end - range_start + 1
    - Iterate through range_size positions starting from cursor, wrapping within [range_start, range_end]
    - For each position: compute word_idx and bit_pos, skip fully-allocated words, attempt atomic fetch_or
    - On success: advance cursor via CAS, increment allocated_count atomically, return bit_idx
    - On full scan with no free bit: return -1
    - _Requirements: 2.1, 2.2, 2.3, 3.1, 3.2, 4.1, 4.2, 4.3_

  - [ ] 3.2 Rewrite `idAlloc` to dispatch based on `isReserve`
    - If `isReserve != 0`: call `scan_and_alloc(alloc, 0, alloc->reserved_end, &alloc->reserved_cursor)`
    - If `isReserve == 0`: call `scan_and_alloc(alloc, alloc->reserved_end + 1, alloc->max_id, &alloc->normal_cursor)`
    - Return the result directly (ID or -1)
    - _Requirements: 2.1, 3.1, 7.1, 7.2_

  - [ ]* 3.3 Write property test for sequential normal allocation with wrap-around
    - **Property 3: Sequential Normal Allocation with Wrap-Around**
    - **Validates: Requirements 2.1, 4.1, 7.1**

  - [ ]* 3.4 Write property test for sequential reserved allocation with wrap-around
    - **Property 4: Sequential Reserved Allocation with Wrap-Around**
    - **Validates: Requirements 3.1, 4.2, 7.2**

  - [ ]* 3.5 Write property test for normal cursor advancement
    - **Property 5: Normal Cursor Advancement**
    - **Validates: Requirements 2.3**

  - [ ]* 3.6 Write property test for reserved cursor advancement
    - **Property 6: Reserved Cursor Advancement**
    - **Validates: Requirements 3.2**

- [ ] 4. Implement `idFree` with 0-indexed range
  - [ ] 4.1 Rewrite `idFree` in `pidLib.c`
    - Validate id is in [0, max_id]; return -1 if out of range
    - Compute bit_idx = id (direct, since 0-indexed)
    - Compute word_idx = bit_idx / BITS_PER_WORD, bit_pos = bit_idx % BITS_PER_WORD
    - Load word atomically; if bit is already 0, return -2 (double-free)
    - Atomic fetch_and to clear bit; if old value had bit already 0 (race), return -2
    - On success: atomic decrement allocated_count, return 0
    - _Requirements: 5.1, 5.2, 5.3_

  - [ ]* 4.2 Write property test for alloc/free round-trip
    - **Property 7: Alloc/Free Round-Trip (Bit State)**
    - **Validates: Requirements 2.2, 5.1**

  - [ ]* 4.3 Write property test for double-free detection
    - **Property 8: Double-Free Detection**
    - **Validates: Requirements 5.3**

  - [ ]* 4.4 Write property test for out-of-range free rejection
    - **Property 9: Out-of-Range Free Rejected**
    - **Validates: Requirements 5.2**

- [ ] 5. Checkpoint - Verify core functionality
  - Ensure all tests pass, ask the user if questions arise.

- [ ] 6. Implement exhaustion recovery and capacity
  - [ ] 6.1 Update `idAllocCapacity` in `pidLib.c`
    - Return `allocator->max_id + 1` (total IDs: 0 through N)
    - _Requirements: implicit (API completeness)_

  - [ ]* 6.2 Write property test for recovery after exhaustion
    - **Property 10: Recovery After Exhaustion**
    - **Validates: Requirements 7.3**

- [ ] 7. Implement concurrent correctness test
  - [ ]* 7.1 Write property test for concurrent uniqueness
    - **Property 11: Concurrent Uniqueness**
    - Multi-threaded test with 2-16 threads allocating from both ranges
    - Verify no duplicate IDs, total allocations <= N+1
    - **Validates: Requirements 6.3**

- [ ] 8. Update build system and existing tests
  - [ ] 8.1 Update Makefile for new test file
    - Add `tests/test_properties_v2.c` (or replace `test_properties.c`) to TEST_SRCS
    - Ensure build target compiles with `-pthread` and links against `pidLib.c spinlock_stub.c`
    - _Requirements: all (build infrastructure)_

  - [ ] 8.2 Update or replace existing unit tests
    - Update `test_init.c`, `test_alloc.c`, `test_free.c`, `test_wraparound.c`, `test_exhaustion.c` to use new API signatures
    - Change ID expectations from 1-indexed to 0-indexed
    - Add `isReserve` parameter to `idAlloc` calls
    - Add `reserved_end` parameter to `idAllocInit` calls
    - _Requirements: all_

- [ ] 9. Final checkpoint - Ensure all tests pass
  - Ensure all tests pass, ask the user if questions arise.

## Notes

- Tasks marked with `*` are optional and can be skipped for faster MVP
- Each task references specific requirements for traceability
- The existing `test_properties.c` follows a custom random harness pattern (no external PBT library) — new property tests should follow the same style
- Property tests use `PBT_ITERATIONS = 100` minimum iterations
- The `spinlock_stub.c` file provides the spinLock/spinUnlock symbols but they are unused in the atomic implementation
