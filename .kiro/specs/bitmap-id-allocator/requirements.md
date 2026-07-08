# Requirements Document

## Introduction

A bitmap-based integer ID allocator implemented in C. The allocator manages a pool of integer IDs in the range 1 to N (where N is a preconfigured value). IDs are allocated sequentially with wrap-around behavior. The implementation uses atomic operations (GCC/Clang `__atomic` builtins) for thread safety, with a spinlock fallback (`spinLock`) when atomic-only approaches are insufficient.

## Glossary

- **Allocator**: The bitmap-based ID allocation system that manages allocation and freeing of integer IDs
- **Bitmap**: A bit array data structure where each bit represents the allocation state of a single ID (1 = allocated, 0 = free)
- **ID_Range**: The valid range of allocatable IDs, from 1 to N inclusive
- **N**: The preconfigured maximum ID value, defining the upper bound of the ID_Range
- **Cursor**: An internal index tracking the next position to attempt allocation, enabling sequential increment behavior
- **Wrap_Around**: The behavior where the Cursor returns to the beginning of the ID_Range after reaching N
- **spinLock**: An externally provided spinlock function assumed to exist for mutual exclusion when atomic operations alone are insufficient
- **Caller**: The thread or execution context invoking the Allocator functions

## Requirements

### Requirement 1: Allocator Initialization

**User Story:** As a developer, I want to initialize the Allocator with a preconfigured maximum ID value N, so that the Allocator is ready to manage IDs in the range 1 to N.

#### Acceptance Criteria

1. WHEN the Allocator is initialized with a value N, THE Allocator SHALL set all IDs in the range 1 to N as free in the Bitmap
2. WHEN the Allocator is initialized with a value N, THE Allocator SHALL set the Cursor to position 1
3. IF N is zero or negative, THEN THE Allocator SHALL return an error code indicating invalid configuration

### Requirement 2: Sequential ID Allocation

**User Story:** As a developer, I want to allocate IDs sequentially starting from the current Cursor position, so that allocation is predictable and deterministic under single-threaded access.

#### Acceptance Criteria

1. WHEN an ID allocation is requested and a free ID exists at or after the Cursor position, THE Allocator SHALL allocate the first free ID found starting from the Cursor position and return that ID
2. WHEN an ID is allocated, THE Allocator SHALL mark the corresponding bit in the Bitmap as allocated
3. WHEN an ID is allocated, THE Allocator SHALL advance the Cursor to the position immediately after the allocated ID

### Requirement 3: Wrap-Around Allocation

**User Story:** As a developer, I want the Allocator to wrap around to the beginning of the ID_Range when the Cursor reaches N, so that previously freed IDs can be reused.

#### Acceptance Criteria

1. WHEN the Cursor reaches the end of the ID_Range without finding a free ID, THE Allocator SHALL wrap the Cursor to position 1 and continue searching from the beginning
2. WHEN the Allocator wraps around and searches the entire ID_Range without finding a free ID, THE Allocator SHALL return -1 to indicate allocation failure

### Requirement 4: ID Deallocation

**User Story:** As a developer, I want to free a previously allocated ID, so that the ID becomes available for future allocation.

#### Acceptance Criteria

1. WHEN a valid allocated ID is freed, THE Allocator SHALL mark the corresponding bit in the Bitmap as free
2. IF a Caller attempts to free an ID outside the range 1 to N, THEN THE Allocator SHALL return an error code indicating an invalid ID
3. IF a Caller attempts to free an ID that is already free, THEN THE Allocator SHALL return an error code indicating a double-free condition

### Requirement 5: Thread Safety via Atomic Operations

**User Story:** As a developer, I want the Allocator to be reentrance-safe using atomic operations, so that concurrent threads can allocate and free IDs without data corruption.

#### Acceptance Criteria

1. WHEN modifying the Bitmap, THE Allocator SHALL use GCC/Clang `__atomic` built-in operations to ensure atomic bit manipulation
2. WHEN advancing the Cursor, THE Allocator SHALL use atomic compare-and-swap operations to prevent lost updates from concurrent access
3. WHILE multiple threads invoke allocation concurrently, THE Allocator SHALL guarantee that each ID is allocated to at most one Caller

### Requirement 6: Spinlock Fallback for Compound Operations

**User Story:** As a developer, I want the Allocator to use the spinLock function for operations that cannot be made safe with atomics alone, so that correctness is maintained under all concurrency scenarios.

#### Acceptance Criteria

1. WHEN a sequence of operations cannot be performed atomically using built-in atomic operations alone, THE Allocator SHALL acquire the spinLock before the operation and release the spinLock after the operation
2. WHILE the spinLock is held by the Allocator, THE Allocator SHALL perform the minimum number of operations necessary before releasing the spinLock

### Requirement 7: Exhaustion Handling

**User Story:** As a developer, I want the Allocator to return a clear failure indication when all IDs are allocated, so that the Caller can handle the condition gracefully.

#### Acceptance Criteria

1. WHEN all IDs in the range 1 to N are allocated and a new allocation is requested, THE Allocator SHALL return -1
2. WHEN the Allocator returns -1 due to exhaustion, THE Allocator SHALL leave the Bitmap and Cursor in a consistent state allowing future allocations after an ID is freed
