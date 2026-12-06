#include "bc/memory.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static void *system_allocate(void *c, size_t n) {
    (void)c;
    return malloc(n ? n : 1);
}
static void *system_resize(void *c, void *p, size_t old, size_t n) {
    (void)c;
    (void)old;
    return realloc(p, n ? n : 1);
}
static void system_release(void *c, void *p) {
    (void)c;
    free(p);
}
BcAllocator bc_system_allocator = {NULL, system_allocate, system_resize, system_release};
void *bc_alloc(BcAllocator *a, size_t n) {
    return a && a->allocate ? a->allocate(a->context, n) : NULL;
}
void *bc_resize(BcAllocator *a, void *p, size_t old, size_t n) {
    return a && a->resize ? a->resize(a->context, p, old, n) : NULL;
}
void bc_free(BcAllocator *a, void *p) {
    if (a && p)
        a->release(a->context, p);
}
bool bc_size_multiply(size_t a, size_t b, size_t *out) {
    if (b && a > SIZE_MAX / b)
        return false;
    *out = a * b;
    return true;
}
void bc_string_free(BcString *s) {
    if (s) {
        bc_free(s->allocator, s->data);
        memset(s, 0, sizeof(*s));
    }
}
typedef union {
    struct {
        size_t size;
    } meta;
    max_align_t alignment;
} Header;
static void *test_allocate(void *context, size_t size) {
    BcTestAllocator *a = context;
    if (a->calls++ >= a->fail_after || size > SIZE_MAX - sizeof(Header) ||
        size > a->max_live_bytes - a->live_bytes)
        return NULL;
    Header *h = malloc(sizeof(*h) + (size ? size : 1));
    if (!h)
        return NULL;
    h->meta.size = size;
    a->live_bytes += size;
    ++a->live_allocations;
    return h + 1;
}
static void test_release(void *context, void *ptr) {
    if (!ptr)
        return;
    BcTestAllocator *a = context;
    Header *h = (Header *)ptr - 1;
    a->live_bytes -= h->meta.size;
    --a->live_allocations;
    free(h);
}
static void *test_resize(void *context, void *ptr, size_t old, size_t size) {
    if (!ptr)
        return test_allocate(context, size);
    void *next = test_allocate(context, size);
    if (!next)
        return NULL;
    memcpy(next, ptr, old < size ? old : size);
    test_release(context, ptr);
    return next;
}
void bc_test_allocator_init(BcTestAllocator *a, size_t fail_after, size_t maximum) {
    memset(a, 0, sizeof(*a));
    a->fail_after = fail_after;
    a->max_live_bytes = maximum;
    a->allocator = (BcAllocator){a, test_allocate, test_resize, test_release};
}
