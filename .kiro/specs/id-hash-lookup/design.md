# Design Document: ID Hash Lookup

## Overview

This design introduces a hash-based lookup module (`idHashLookup.c` / `idHashLookup.h`) that provides ID-to-object mapping as a companion to the existing bitmap ID allocator. Given an ID returned by `idAlloc()`, callers can associate a dynamically allocated object with that ID, retrieve it later by ID, and remove it when done.

Key design decisions:

1. **Linux `hash_long` algorithm** — Multiplication by the golden ratio constant followed by a right-shift produces excellent distribution for sequential and sparse ID patterns typical of ID allocators.
2. **Power-of-two bucket count** — The `bits` parameter yields `2^bits` buckets, making the shift-based hash trivially fast with no modulus.
3. **Singly-linked lists for collision resolution** — Simple, cache-friendly-enough for short chains, and easy to implement lock-free traversal patterns.
4. **Per-bucket atomic spinlocks** — Consistent with the existing allocator's use of `__atomic` builtins. Fine-grained locking minimizes contention since concurrent operations on different buckets never block each other.
5. **Fixed object size** — Specified at initialization, enabling uniform allocation without per-call size parameters.

## Architecture

```mermaid
graph TD
    A[Caller] -->|idHashInsert\(ht, id\)| B[hash_long\(id, bits\)]
    A -->|idHashLookup\(ht, id\)| B
    A -->|idHashRemove\(ht, id\)| B
    B --> C[Bucket index]
    C --> D[spinLock bucket]
    D --> E{Operation}
    E -->|Insert| F[malloc Entry + object, prepend to list]
    E -->|Lookup| G[traverse list, compare IDs]
    E -->|Remove| H[unlink Entry, free object + Entry]
    F --> I[spinUnlock bucket]
    G --> I
    H --> I
    I --> J[Return result]
```

```mermaid
graph LR
    subgraph "idHashTable"
        META["bits, obj_size"]
        B0["Bucket 0: lock + head"]
        B1["Bucket 1: lock + head"]
        BN["Bucket 2^bits-1: lock + head"]
    end
    B0 --> E0A["Entry: id=5, obj*"] --> E0B["Entry: id=69, obj*"] --> NULL0["NULL"]
    B1 --> NULL1["NULL"]
    BN --> EN["Entry: id=42, obj*"] --> NULLN["NULL"]
```

## Components and Interfaces

### Data Structures

```c
/* Entry node in a bucket's singly-linked list */
typedef struct idHashEntry {
    unsigned long         id;       /* The ID key */
    void                 *obj;      /* Pointer to malloc'd object of obj_size bytes */
    struct idHashEntry   *next;     /* Next entry in chain */
} idHashEntry;

/* A single bucket: spinlock + list head */
typedef struct idHashBucket {
    int             lock;           /* Atomic spinlock (0 = unlocked) */
    idHashEntry    *head;           /* Head of singly-linked list */
} idHashBucket;

/* The hash table */
typedef struct idHashTable {
    idHashBucket   *buckets;        /* Array of 2^bits buckets */
    unsigned int    bits;           /* Number of bits (log2 of bucket count) */
    size_t          obj_size;       /* Fixed object size in bytes */
} idHashTable;
```

### Hash Function

```c
/*
 * Linux hash_long: multiply by golden ratio, right-shift by (64 - bits).
 * Produces bucket index in [0, 2^bits - 1].
 */
#if __SIZEOF_LONG__ == 8
  #define GOLDEN_RATIO 0x61C8864680B583EBUL
  #define WORD_BITS    64
#else
  #define GOLDEN_RATIO 0x61C88647UL
  #define WORD_BITS    32
#endif

static inline unsigned int hash_long(unsigned long id, unsigned int bits)
{
    return (unsigned int)((id * GOLDEN_RATIO) >> (WORD_BITS - bits));
}
```

### API Functions

```c
/**
 * Initialize hash table with 2^bits buckets and fixed object size.
 * Returns 0 on success.
 * Returns -1 if bits is 0 or > 30.
 * Returns -2 if memory allocation fails.
 */
int idHashInit(idHashTable *ht, unsigned int bits, size_t obj_size);

/**
 * Insert a new entry for the given ID.
 * Allocates an Entry and an object of obj_size bytes.
 * Returns pointer to the new object (caller populates contents).
 * Returns NULL if ID already exists or allocation fails.
 */
void *idHashInsert(idHashTable *ht, unsigned long id);

/**
 * Look up an entry by ID.
 * Returns pointer to the associated object, or NULL if not found.
 */
void *idHashLookup(idHashTable *ht, unsigned long id);

/**
 * Remove an entry by ID.
 * Frees the object and the Entry node.
 * Returns 0 on success, -1 if ID not found.
 */
int idHashRemove(idHashTable *ht, unsigned long id);

/**
 * Destroy the hash table: free all entries, objects, and the bucket array.
 * After this call, the idHashTable structure is invalid.
 */
void idHashDestroy(idHashTable *ht);
```

### Per-Bucket Spinlock Protocol

```c
static inline void bucket_lock(idHashBucket *b)
{
    while (__atomic_test_and_set(&b->lock, __ATOMIC_ACQUIRE))
        ; /* spin */
}

static inline void bucket_unlock(idHashBucket *b)
{
    __atomic_clear(&b->lock, __ATOMIC_RELEASE);
}
```

Each operation (insert, lookup, remove) locks only the single bucket determined by `hash_long(id, bits)`. This ensures:
- Operations on different buckets proceed fully in parallel.
- Operations on the same bucket are serialized, preventing list corruption.

### Insert Algorithm

```
idHashInsert(ht, id):
    idx = hash_long(id, ht->bits)
    bucket_lock(&ht->buckets[idx])
    
    // Check for duplicate
    cur = ht->buckets[idx].head
    while cur != NULL:
        if cur->id == id:
            bucket_unlock(&ht->buckets[idx])
            return NULL  // duplicate
        cur = cur->next
    
    // Allocate entry and object
    entry = malloc(sizeof(idHashEntry))
    obj = malloc(ht->obj_size)
    if entry == NULL or obj == NULL:
        free(entry); free(obj)
        bucket_unlock(&ht->buckets[idx])
        return NULL
    
    entry->id = id
    entry->obj = obj
    entry->next = ht->buckets[idx].head
    ht->buckets[idx].head = entry
    
    bucket_unlock(&ht->buckets[idx])
    return obj
```

### Lookup Algorithm

```
idHashLookup(ht, id):
    idx = hash_long(id, ht->bits)
    bucket_lock(&ht->buckets[idx])
    
    cur = ht->buckets[idx].head
    while cur != NULL:
        if cur->id == id:
            result = cur->obj
            bucket_unlock(&ht->buckets[idx])
            return result
        cur = cur->next
    
    bucket_unlock(&ht->buckets[idx])
    return NULL
```

### Remove Algorithm

```
idHashRemove(ht, id):
    idx = hash_long(id, ht->bits)
    bucket_lock(&ht->buckets[idx])
    
    prev = NULL
    cur = ht->buckets[idx].head
    while cur != NULL:
        if cur->id == id:
            // Unlink
            if prev == NULL:
                ht->buckets[idx].head = cur->next
            else:
                prev->next = cur->next
            bucket_unlock(&ht->buckets[idx])
            free(cur->obj)
            free(cur)
            return 0
        prev = cur
        cur = cur->next
    
    bucket_unlock(&ht->buckets[idx])
    return -1
```

## Data Models

### Memory Layout

```
idHashTable
├── bits = 6 (example)
├── obj_size = 128 (example)
└── buckets → [Bucket 0] [Bucket 1] ... [Bucket 63]
                  │
                  ├── lock = 0
                  └── head → Entry{id=5, obj→[128 bytes], next→}
                                                                  └→ Entry{id=69, obj→[128 bytes], next→NULL}
```

### Bucket Count and Hash Distribution

| bits | Buckets | Typical Use Case |
|------|---------|-----------------|
| 4    | 16      | Small tables (< 100 objects) |
| 6    | 64      | Medium tables (hundreds of objects) |
| 8    | 256     | Large tables (thousands of objects) |
| 10   | 1024    | Very large tables |
| 20   | 1M      | Massive tables |
| 30   | 1G      | Maximum (practical limit of memory) |

### Error Codes

| Function | Return | Meaning |
|----------|--------|---------|
| `idHashInit` | 0 | Success |
| `idHashInit` | -1 | Invalid bits (0 or > 30) |
| `idHashInit` | -2 | Memory allocation failure |
| `idHashInsert` | non-NULL | Success (pointer to new object) |
| `idHashInsert` | NULL | Duplicate ID or allocation failure |
| `idHashLookup` | non-NULL | Found (pointer to object) |
| `idHashLookup` | NULL | ID not present |
| `idHashRemove` | 0 | Success |
| `idHashRemove` | -1 | ID not found |

### Hash Function Properties

The `hash_long` algorithm provides:
- **Deterministic**: Same ID always maps to same bucket.
- **Full domain**: Any `unsigned long` value is a valid input.
- **Avalanche**: Adjacent IDs (e.g., sequential from allocator) map to widely separated buckets due to golden ratio multiplication.
- **No modulus**: The right-shift naturally produces values in [0, 2^bits - 1].


## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system — essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

### Property 1: Initialization Invariant

*For any* valid bits parameter in [1, 30] and any obj_size > 0, after initialization: the bucket array SHALL contain exactly 2^bits buckets, each with head == NULL and lock == 0, and the stored obj_size SHALL equal the provided value.

**Validates: Requirements 1.1, 1.2**

### Property 2: Invalid Initialization Rejected

*For any* bits value where bits == 0 or bits > 30, initialization SHALL return an error code and not allocate any resources.

**Validates: Requirements 1.3**

### Property 3: Hash Function Range and Correctness

*For any* unsigned long ID value and any valid bits in [1, 30], hash_long(id, bits) SHALL equal `(id * GOLDEN_RATIO) >> (WORD_BITS - bits)` and the result SHALL be in the range [0, 2^bits - 1].

**Validates: Requirements 2.1, 2.3**

### Property 4: Insert/Lookup Round-Trip

*For any* set of distinct IDs inserted into a hash table, looking up each inserted ID SHALL return a non-NULL pointer equal to the pointer originally returned by insert. This holds regardless of how many IDs hash to the same bucket (collision handling).

**Validates: Requirements 3.1, 3.2, 4.1, 6.1, 6.2**

### Property 5: Duplicate Insert Rejected

*For any* ID that has already been inserted into the hash table, a second insert of the same ID SHALL return NULL, and the original entry SHALL remain unchanged (lookup still returns the original pointer).

**Validates: Requirements 3.4**

### Property 6: Lookup Missing Returns NULL

*For any* ID that has never been inserted (or has been removed), lookup SHALL return NULL.

**Validates: Requirements 4.2**

### Property 7: Insert/Remove/Lookup Round-Trip

*For any* ID that has been inserted into the hash table, removing it SHALL return 0, and a subsequent lookup of that ID SHALL return NULL. For any ID not present in the table, remove SHALL return -1.

**Validates: Requirements 5.1, 5.2**

### Property 8: Concurrent Insert/Lookup Correctness

*For any* set of distinct IDs and any number of concurrent threads performing insert and lookup operations, no ID SHALL be lost (every successfully inserted ID is retrievable via lookup), no duplicate entries SHALL be created, and no data corruption SHALL occur.

**Validates: Requirements 7.1**

## Error Handling

| Scenario | Function | Behavior |
|----------|----------|----------|
| bits == 0 or bits > 30 | `idHashInit` | Return -1, no allocation |
| Bucket array malloc fails | `idHashInit` | Return -2 |
| Entry or object malloc fails during insert | `idHashInsert` | Return NULL, bucket unchanged |
| Duplicate ID on insert | `idHashInsert` | Return NULL, existing entry unchanged |
| ID not found on lookup | `idHashLookup` | Return NULL |
| ID not found on remove | `idHashRemove` | Return -1 |
| NULL table pointer | All functions | Undefined behavior (caller responsibility) |

Design note: Malloc failures during insert are handled gracefully — if the Entry allocation succeeds but the object allocation fails (or vice versa), both are freed before returning NULL. The bucket list is never left in a partially modified state because the new entry is only prepended after both allocations succeed.

## Testing Strategy

### Dual Testing Approach

**Property-Based Tests** (custom random harness, consistent with existing `test_properties.c` pattern):
- Each property test runs minimum 100 randomized iterations
- Random bits values, ID sets, and operation sequences generated per iteration
- Tests tagged with property number and requirements reference
- Library: Custom harness (no external PBT dependency, matching existing project style)
- Concurrent tests: 50 iterations with 2-16 threads

**Unit Tests** (example-based):
- Specific edge cases: bits=1 (2 buckets), bits=30 (maximum)
- Boundary conditions: ID=0, ID=ULONG_MAX
- Malloc failure paths (via interposer or large allocation triggers)
- Destroy with populated table (verify via ASan/valgrind)
- Post-destroy state validation (buckets pointer is NULL)

**Concurrent Tests**:
- Multi-threaded insert/lookup stress test (Property 8)
- Mixed insert/remove/lookup from multiple threads on same and different buckets
- Verify no lost entries, no duplicate entries, no corruption

### Property Test Configuration

- Minimum 100 iterations per property test (`PBT_ITERATIONS = 100`)
- Concurrent tests: 50 iterations with 2-16 threads (`PBT_ITERATIONS_P8 = 50`)
- Tag format: `/* Feature: id-hash-lookup, Property N: [title] */`
- Build: Extend existing Makefile with `idHashLookup.c` as a source and new test targets

### Test File Structure

- `idHashLookup.h` — Public API header
- `idHashLookup.c` — Implementation
- `tests/test_hash_init.c` — Unit tests for initialization and destruction
- `tests/test_hash_ops.c` — Unit tests for insert/lookup/remove
- `tests/test_hash_properties.c` — Property-based tests (Properties 1-8)
- `tests/test_hash_concurrent.c` — Concurrent stress tests (Property 8)
