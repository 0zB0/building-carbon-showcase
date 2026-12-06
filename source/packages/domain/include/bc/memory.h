#ifndef BC_MEMORY_H
#define BC_MEMORY_H
#include <stdbool.h>
#include <stddef.h>
typedef struct BcAllocator {
    void *context;
    void *(*allocate)(void *context, size_t size);
    void *(*resize)(void *context, void *ptr, size_t old_size, size_t new_size);
    void (*release)(void *context, void *ptr);
} BcAllocator;
extern BcAllocator bc_system_allocator;
void *bc_alloc(BcAllocator *allocator, size_t size);
void *bc_resize(BcAllocator *allocator, void *ptr, size_t old_size, size_t new_size);
void bc_free(BcAllocator *allocator, void *ptr);
bool bc_size_multiply(size_t a, size_t b, size_t *out);
typedef struct {
    const char *data;
    size_t len;
} BcStringView;
typedef struct {
    char *data;
    size_t len;
    BcAllocator *allocator;
} BcString;
void bc_string_free(BcString *string);
/* Per-owner deterministic allocator; no process-global failure counters. */
typedef struct {
    BcAllocator allocator;
    size_t calls, fail_after, live_allocations, live_bytes, max_live_bytes;
} BcTestAllocator;
void bc_test_allocator_init(BcTestAllocator *allocator, size_t fail_after, size_t max_live_bytes);
#endif
