# Requirements Document

## Introduction

A bitmap-based integer ID allocator implemented in C. The allocator manages a pool of integer IDs in the range 0 to N (where N is a preconfigured value). The ID space is divided into two regions: a reserved range [0, M] and a normal range [M+1, N], where M < N. IDs are allocated sequentially with wrap-around behavior within their respective range. The implementation uses atomic operations (GCC/Clang `__atomic` builtins) for thread safety.

## Glossary

- **Allocator**: The bitmap-based ID allocation system that manages allocation and freeing of integer IDs
- **Bitmap**: A bit array data structure where each bit represents the allocation state of a single ID (1 = allocated, 0 = free)
- **ID_Range**: The full range of allocatable IDs, from 0 to N inclusive
- **N**: The preconfigured maximum ID value, defining the upper bound of the ID_Range
- **M**: The preconfigured boundary of the reserved range, where M < N
- **Reserved_Range**: IDs from 0 to M inclusive, allocated only when `isReserve` is non-zero
- **Normal_Range**: IDs from M+1 to N inclusive, allocated only when `isReserve` is zero
- **Cursor**: An internal index tracking the next position to attempt allocation within each range, enabling sequential increment behavior
- **Wrap_Around**: The behavior where the scan returns to the beginning of the applicable range after reaching its end
- **Caller**: The thread or execution context invoking the Allocator functions

## Requirements

### Requirement 1: Allocator Initialization

**User Story:** As a developer, I want to initialize the Allocator with a maximum ID value N and a reserved boundary M, so that the Allocator is ready to manage IDs in the range 0 to N with a reserved region [0, M].

#### Acceptance Criteria

1. WHEN the Allocator is initialized with values N and M (where 0 <= M < N), THE Allocator SHALL set all IDs in the range 0 to N as free in the Bitmap
2. WHEN the Allocator is initialized, THE Allocator SHALL set the reserved cursor to position 0 and the normal cursor to position M+1
3. IF N <= 0, or M < 0, or M >= N, THEN THE Allocator SHALL return an error code indicating invalid configuration

### Requirement 2: Sequential ID Allocation (Normal Range)

**User Story:** As a developer, I want to allocate IDs sequentially from the normal range [M+1, N] when `isReserve` is 0, so that allocation is predictable and deterministic under single-threaded access.

#### Acceptance Criteria

1. WHEN an ID allocation is requested with `isReserve == 0` and a free ID exists in the range [M+1, N], THE Allocator SHALL allocate the first free ID found starting from the normal cursor position and return that ID
2. WHEN an ID is allocated, THE Allocator SHALL mark the corresponding bit in the Bitmap as allocated
3. WHEN an ID is allocated from the normal range, THE Allocator SHALL advance the normal cursor to the position immediately after the allocated ID (wrapping to M+1 at the end of the range)

### Requirement 3: Sequential ID Allocation (Reserved Range)

**User Story:** As a developer, I want to allocate IDs sequentially from the reserved range [0, M] when `isReserve` is non-zero, so that reserved IDs are only given out when explicitly requested.

#### Acceptance Criteria

1. WHEN an ID allocation is requested with `isReserve != 0` and a free ID exists in the range [0, M], THE Allocator SHALL allocate the first free ID found starting from the reserved cursor position and return that ID
2. WHEN an ID is allocated from the reserved range, THE Allocator SHALL advance the reserved cursor to the position immediately after the allocated ID (wrapping to 0 at the end of the range)

### Requirement 4: Wrap-Around Allocation

**User Story:** As a developer, I want the Allocator to wrap around within the applicable range when the cursor reaches the end, so that previously freed IDs can be reused.

#### Acceptance Criteria

1. WHEN the normal cursor reaches N without finding a free ID, THE Allocator SHALL wrap to M+1 and continue searching until the starting position is revisited
2. WHEN the reserved cursor reaches M without finding a free ID, THE Allocator SHALL wrap to 0 and continue searching until the starting position is revisited
3. WHEN the Allocator wraps around and searches the entire applicable range without finding a free ID, THE Allocator SHALL return -1 to indicate allocation failure

### Requirement 5: ID Deallocation

**User Story:** As a developer, I want to free a previously allocated ID, so that the ID becomes available for future allocation.

#### Acceptance Criteria

1. WHEN a valid allocated ID is freed, THE Allocator SHALL mark the corresponding bit in the Bitmap as free
2. IF a Caller attempts to free an ID outside the range 0 to N, THEN THE Allocator SHALL return an error code indicating an invalid ID
3. IF a Caller attempts to free an ID that is already free, THEN THE Allocator SHALL return an error code indicating a double-free condition

### Requirement 6: Thread Safety via Atomic Operations

**User Story:** As a developer, I want the Allocator to be reentrance-safe using atomic operations, so that concurrent threads can allocate and free IDs without data corruption.

#### Acceptance Criteria

1. WHEN modifying the Bitmap, THE Allocator SHALL use GCC/Clang `__atomic` built-in operations to ensure atomic bit manipulation
2. WHEN advancing a cursor, THE Allocator SHALL use atomic compare-and-swap operations to prevent lost updates from concurrent access
3. WHILE multiple threads invoke allocation concurrently, THE Allocator SHALL guarantee that each ID is allocated to at most one Caller

### Requirement 7: Exhaustion Handling

**User Story:** As a developer, I want the Allocator to return a clear failure indication when all IDs in the applicable range are allocated, so that the Caller can handle the condition gracefully.

#### Acceptance Criteria

1. WHEN all IDs in the normal range [M+1, N] are allocated and a normal allocation is requested, THE Allocator SHALL return -1
2. WHEN all IDs in the reserved range [0, M] are allocated and a reserved allocation is requested, THE Allocator SHALL return -1
3. WHEN the Allocator returns -1 due to exhaustion, THE Allocator SHALL leave the Bitmap and cursors in a consistent state allowing future allocations after an ID is freed
