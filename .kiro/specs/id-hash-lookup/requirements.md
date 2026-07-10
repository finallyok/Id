# Requirements Document

## Introduction

A hash-based lookup system that provides ID-to-object mapping for the bitmap ID allocator. Given an ID returned by `idAlloc()`, the system allows associating, retrieving, and removing dynamically allocated objects. The hash table uses a power-of-two bucket count derived from a configurable `bits` parameter (e.g., bits=6 yields 64 buckets). Hash distribution uses the Linux `hash_long` algorithm (golden ratio multiplication and right-shift). Collisions are resolved via singly-linked lists per bucket. All operations (insert, lookup, remove) support concurrent access using GCC/Clang `__atomic` builtins, consistent with the existing allocator's threading model.

## Glossary

- **Hash_Table**: The data structure containing an array of buckets, the bits parameter, and the object size, used for ID-to-object mapping
- **Bucket**: A slot in the Hash_Table array; each bucket is the head of a singly-linked list of Entry nodes
- **Entry**: A node in a bucket's linked list containing the ID key, a pointer to the dynamically allocated object, and a next pointer
- **Bits**: A configuration parameter determining the number of buckets as 2^bits
- **Object_Size**: The fixed byte size of objects to be dynamically allocated and stored in the Hash_Table, specified at initialization
- **Hash_Function**: The function implementing the Linux hash_long algorithm to map an ID (unsigned long) to a bucket index
- **Golden_Ratio_Constant**: The multiplicative constant used in hash_long (0x61C8864680B583EB for 64-bit, 0x61C88647 for 32-bit)
- **Caller**: The thread or execution context invoking Hash_Table functions
- **ID**: An unsigned integer value returned by `idAlloc()`, used as the key for hash table operations

## Requirements

### Requirement 1: Hash Table Initialization

**User Story:** As a developer, I want to initialize the Hash_Table with a bits parameter and an object size, so that the hash table is ready to store ID-to-object mappings with the appropriate number of buckets.

#### Acceptance Criteria

1. WHEN the Hash_Table is initialized with a valid bits parameter (bits > 0 and bits <= 30), THE Hash_Table SHALL allocate an array of 2^bits Buckets, each initialized to an empty linked list
2. WHEN the Hash_Table is initialized, THE Hash_Table SHALL store the Object_Size for use during subsequent insert operations
3. IF bits is 0 or greater than 30, THEN THE Hash_Table SHALL return an error code indicating invalid configuration
4. IF memory allocation for the bucket array fails, THEN THE Hash_Table SHALL return an error code indicating allocation failure

### Requirement 2: Hash Function

**User Story:** As a developer, I want the Hash_Table to use the Linux hash_long algorithm for mapping IDs to bucket indices, so that hash distribution is uniform and efficient.

#### Acceptance Criteria

1. THE Hash_Function SHALL compute the bucket index by multiplying the ID value by the Golden_Ratio_Constant, then right-shifting the result by (word_size_in_bits - bits) positions
2. THE Hash_Function SHALL use the 64-bit Golden_Ratio_Constant (0x61C8864680B583EB) on 64-bit platforms and the 32-bit constant (0x61C88647) on 32-bit platforms
3. THE Hash_Function SHALL produce a bucket index in the range [0, 2^bits - 1] for all valid ID values

### Requirement 3: Insert Operation

**User Story:** As a developer, I want to insert an ID-to-object mapping into the Hash_Table, so that a dynamically allocated object of the configured size is associated with the given ID.

#### Acceptance Criteria

1. WHEN an insert is requested for a given ID, THE Hash_Table SHALL dynamically allocate a memory block of Object_Size bytes and insert an Entry containing the ID and the object pointer into the appropriate Bucket
2. WHEN an insert is requested, THE Hash_Table SHALL return a pointer to the newly allocated object so the Caller can populate its contents
3. IF memory allocation for the Entry or the object fails, THEN THE Hash_Table SHALL return NULL to indicate insertion failure
4. IF an Entry with the same ID already exists in the Bucket, THEN THE Hash_Table SHALL return NULL to indicate a duplicate key error without modifying the existing Entry

### Requirement 4: Lookup Operation

**User Story:** As a developer, I want to look up an object by its ID, so that I can retrieve the associated object pointer for reading or modification.

#### Acceptance Criteria

1. WHEN a lookup is requested for a given ID, THE Hash_Table SHALL traverse the linked list in the corresponding Bucket and return a pointer to the object associated with that ID
2. IF no Entry with the given ID exists in the Bucket, THEN THE Hash_Table SHALL return NULL

### Requirement 5: Remove Operation

**User Story:** As a developer, I want to remove an ID-to-object mapping from the Hash_Table, so that the Entry and its associated object are deallocated and the ID is no longer present in the table.

#### Acceptance Criteria

1. WHEN a remove is requested for a given ID, THE Hash_Table SHALL unlink the Entry from the Bucket's linked list, free the associated object memory, free the Entry, and return 0 to indicate success
2. IF no Entry with the given ID exists in the Bucket, THEN THE Hash_Table SHALL return -1 to indicate the ID was not found

### Requirement 6: Collision Handling via Singly-Linked List

**User Story:** As a developer, I want collisions to be handled by chaining entries in a singly-linked list per bucket, so that multiple IDs mapping to the same bucket are stored and retrievable.

#### Acceptance Criteria

1. WHEN two or more IDs hash to the same Bucket index, THE Hash_Table SHALL store each Entry in a singly-linked list rooted at that Bucket
2. WHEN traversing a Bucket's linked list during lookup or remove, THE Hash_Table SHALL compare the stored ID in each Entry against the requested ID to locate the correct Entry

### Requirement 7: Concurrency Support

**User Story:** As a developer, I want all Hash_Table operations to be safe for concurrent access from multiple threads, so that insert, lookup, and remove can be called simultaneously without data corruption.

#### Acceptance Criteria

1. WHILE multiple threads invoke insert, lookup, or remove concurrently on the same Bucket, THE Hash_Table SHALL use per-bucket locking via atomic spinlocks to serialize access to each Bucket's linked list
2. WHILE a thread holds a Bucket lock, THE Hash_Table SHALL permit concurrent access to other Buckets without blocking
3. WHILE multiple threads invoke operations on different Buckets concurrently, THE Hash_Table SHALL allow those operations to proceed in parallel without contention
4. THE Hash_Table SHALL use GCC/Clang `__atomic` builtins for all lock acquisition and release operations

### Requirement 8: Hash Table Destruction

**User Story:** As a developer, I want to destroy the Hash_Table and free all associated resources, so that there are no memory leaks when the table is no longer needed.

#### Acceptance Criteria

1. WHEN the Hash_Table is destroyed, THE Hash_Table SHALL traverse all Buckets, free each Entry and its associated object, and then free the Bucket array
2. WHEN the Hash_Table is destroyed, THE Hash_Table SHALL leave the Hash_Table structure in an invalid state to prevent use-after-destroy access
