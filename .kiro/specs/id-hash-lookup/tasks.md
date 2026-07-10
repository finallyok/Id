# Implementation Plan: ID Hash Lookup

## Overview

Implement a hash-based ID-to-object lookup module (`idHashLookup.c` / `idHashLookup.h`) using the Linux `hash_long` algorithm, singly-linked list collision resolution, and per-bucket atomic spinlocks. The module integrates with the existing bitmap ID allocator project, following its coding style and build conventions.

## Tasks

- [x] 1. Create header and core data structures
  - [x] 1.1 Create `idHashLookup.h` with type definitions and API declarations
    - Define `idHashEntry`, `idHashBucket`, and `idHashTable` structs
    - Define `GOLDEN_RATIO` and `WORD_BITS` macros with 32/64-bit selection
    - Declare `idHashInit`, `idHashInsert`, `idHashLookup`, `idHashRemove`, `idHashDestroy`
    - Include guards and necessary headers (`stddef.h`, `stdlib.h`)
    - _Requirements: 1.1, 1.2, 2.2, 3.2, 4.1, 5.1, 8.1_

  - [x] 1.2 Implement `hash_long` and bucket lock/unlock in `idHashLookup.c`
    - Implement `static inline unsigned int hash_long(unsigned long id, unsigned int bits)` using golden ratio multiplication and right-shift
    - Implement `static inline void bucket_lock(idHashBucket *b)` using `__atomic_test_and_set` with `__ATOMIC_ACQUIRE`
    - Implement `static inline void bucket_unlock(idHashBucket *b)` using `__atomic_clear` with `__ATOMIC_RELEASE`
    - _Requirements: 2.1, 2.2, 2.3, 7.4_

- [x] 2. Implement initialization and destruction
  - [x] 2.1 Implement `idHashInit` in `idHashLookup.c`
    - Validate bits parameter (reject 0 or > 30, return -1)
    - Allocate `2^bits` buckets via `calloc` (ensures head=NULL, lock=0)
    - Store bits and obj_size in the table struct
    - Return -2 on allocation failure
    - _Requirements: 1.1, 1.2, 1.3, 1.4_

  - [x] 2.2 Implement `idHashDestroy` in `idHashLookup.c`
    - Traverse all buckets, free each entry's object and the entry itself
    - Free the bucket array
    - Set `ht->buckets = NULL` and `ht->bits = 0` to invalidate the structure
    - _Requirements: 8.1, 8.2_

  - [x] 2.3 Write property tests for initialization (Properties 1, 2)
    - **Property 1: Initialization Invariant** — For random valid bits in [1,30] and obj_size > 0, verify 2^bits buckets all have head==NULL and lock==0, and stored obj_size matches
    - **Property 2: Invalid Initialization Rejected** — For random bits==0 or bits>30, verify error returned and no resources allocated
    - **Validates: Requirements 1.1, 1.2, 1.3**
    - File: `tests/test_hash_properties.c` (begin file with Property 1 and 2 tests, minimum 100 iterations each)

- [x] 3. Implement insert and lookup operations
  - [x] 3.1 Implement `idHashInsert` in `idHashLookup.c`
    - Compute bucket index via `hash_long`
    - Lock bucket, traverse list to check for duplicate ID (return NULL if found)
    - Allocate entry and object; on failure free both and return NULL
    - Prepend entry to bucket list, unlock, return object pointer
    - _Requirements: 3.1, 3.2, 3.3, 3.4, 6.1, 7.1_

  - [x] 3.2 Implement `idHashLookup` in `idHashLookup.c`
    - Compute bucket index via `hash_long`
    - Lock bucket, traverse list comparing IDs
    - Return object pointer if found, NULL otherwise; unlock bucket
    - _Requirements: 4.1, 4.2, 6.2, 7.1_

  - [x] 3.3 Write property tests for insert/lookup (Properties 3, 4, 5, 6)
    - **Property 3: Hash Function Range** — For random IDs and valid bits, verify hash_long result is in [0, 2^bits-1] and matches golden ratio formula
    - **Property 4: Insert/Lookup Round-Trip** — For random sets of distinct IDs, verify each lookup returns the pointer originally returned by insert
    - **Property 5: Duplicate Insert Rejected** — For random IDs, verify second insert returns NULL and original pointer still retrievable
    - **Property 6: Lookup Missing Returns NULL** — For random IDs not inserted, verify lookup returns NULL
    - **Validates: Requirements 2.1, 2.3, 3.1, 3.2, 3.4, 4.1, 4.2, 6.1, 6.2**
    - File: `tests/test_hash_properties.c` (append Properties 3-6, minimum 100 iterations each)

- [x] 4. Implement remove operation
  - [x] 4.1 Implement `idHashRemove` in `idHashLookup.c`
    - Compute bucket index via `hash_long`
    - Lock bucket, traverse list with prev pointer to locate entry
    - Unlink entry from list, unlock bucket, free object and entry, return 0
    - Return -1 if ID not found
    - _Requirements: 5.1, 5.2, 6.2, 7.1_

  - [x] 4.2 Write property test for remove (Property 7)
    - **Property 7: Insert/Remove/Lookup Round-Trip** — For random IDs, verify remove returns 0 and subsequent lookup returns NULL; verify remove of non-existent ID returns -1
    - **Validates: Requirements 5.1, 5.2**
    - File: `tests/test_hash_properties.c` (append Property 7, minimum 100 iterations)

- [x] 5. Checkpoint - Verify single-threaded correctness
  - Ensure all tests pass, ask the user if questions arise.

- [x] 6. Unit tests for initialization and operations
  - [x] 6.1 Write unit tests in `tests/test_hash_init.c`
    - Test bits=1 (2 buckets), bits=6 (64 buckets), bits=30 (max)
    - Test bits=0 and bits=31 return -1
    - Test destroy frees all entries (run under ASan/valgrind)
    - Test post-destroy state (buckets pointer is NULL)
    - _Requirements: 1.1, 1.2, 1.3, 1.4, 8.1, 8.2_

  - [x] 6.2 Write unit tests in `tests/test_hash_ops.c`
    - Test insert returns non-NULL, lookup returns same pointer
    - Test duplicate insert returns NULL
    - Test lookup of non-existent ID returns NULL
    - Test remove returns 0 on success, -1 on not found
    - Test ID=0 and ID=ULONG_MAX boundary values
    - Test multiple IDs hashing to same bucket (collision chain)
    - _Requirements: 3.1, 3.2, 3.3, 3.4, 4.1, 4.2, 5.1, 5.2, 6.1, 6.2_

- [x] 7. Concurrent access support
  - [x] 7.1 Write concurrent tests in `tests/test_hash_concurrent.c`
    - Multi-threaded insert/lookup: N threads each insert unique IDs, then all threads look up all IDs
    - Mixed insert/remove/lookup from multiple threads on overlapping buckets
    - Verify no lost entries, no duplicates, no data corruption
    - Run 50 iterations with 2-16 threads (randomized thread count per iteration)
    - _Requirements: 7.1, 7.2, 7.3, 7.4_

  - [x] 7.2 Write property test for concurrency (Property 8)
    - **Property 8: Concurrent Insert/Lookup Correctness** — For random sets of distinct IDs split across N threads, verify all inserts succeed, all lookups return correct pointers, no duplicates or lost entries
    - **Validates: Requirements 7.1**
    - File: `tests/test_hash_properties.c` (append Property 8, 50 iterations with 2-16 threads)

- [x] 8. Update Makefile and integrate
  - [x] 8.1 Update `Makefile` to include new sources and test targets
    - Add `idHashLookup.c` to `SRCS`
    - Add `tests/test_hash_init.c`, `tests/test_hash_ops.c`, `tests/test_hash_properties.c`, `tests/test_hash_concurrent.c` to `TEST_SRCS`
    - Ensure new test binaries link against both `pidLib.c`, `spinlock_stub.c`, and `idHashLookup.c`
    - _Requirements: All (build integration)_

- [x] 9. Final checkpoint - Ensure all tests pass
  - Ensure all tests pass, ask the user if questions arise.

## Notes

- Tasks marked with `*` are optional and can be skipped for faster MVP
- Each task references specific requirements for traceability
- Checkpoints ensure incremental validation
- Property tests validate universal correctness properties (100+ random iterations each)
- Unit tests validate specific examples and edge cases
- Concurrent tests use 50 iterations with randomized thread counts (2-16)
- All lock operations use `__atomic` builtins matching existing project style
- The custom random harness pattern from `tests/test_properties.c` should be followed

## Task Dependency Graph

```json
{
  "waves": [
    { "id": 0, "tasks": ["1.1"] },
    { "id": 1, "tasks": ["1.2"] },
    { "id": 2, "tasks": ["2.1", "2.2"] },
    { "id": 3, "tasks": ["2.3", "3.1", "3.2"] },
    { "id": 4, "tasks": ["3.3", "4.1"] },
    { "id": 5, "tasks": ["4.2", "6.1", "6.2"] },
    { "id": 6, "tasks": ["7.1", "7.2"] },
    { "id": 7, "tasks": ["8.1"] }
  ]
}
```
