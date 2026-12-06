#ifndef BC_CANONICAL_H
#define BC_CANONICAL_H
#include "bc/json.h"
typedef enum {
    BC_CANONICAL_BASE,
    BC_CANONICAL_WHOLE_LIFE,
    BC_CANONICAL_QUANTITY,
    BC_CANONICAL_JSON
} BcCanonicalProfile;
/* Output owned by allocator. Source doc is borrowed and never changed. */
BcStatus bc_canonical_encode(BcAllocator *allocator, BcCanonicalProfile profile, yyjson_val *value,
                             const char *member, BcString *out, BcError *error);
/* Explicit bounded policy for internal generated documents. Public callers keep
 * the default 32 MiB limit; this function never changes that default. */
BcStatus bc_canonical_encode_ex(BcAllocator *allocator, BcCanonicalProfile profile, yyjson_val *value,
                                const char *member, size_t max_output_bytes, BcString *out, BcError *error);
BcStatus bc_canonical_digest(BcAllocator *allocator, BcCanonicalProfile profile, yyjson_val *value,
                             const char *kind, char sha256[65], BcError *error);
BcStatus bc_canonical_digest_ex(BcAllocator *allocator, BcCanonicalProfile profile, yyjson_val *value,
                                const char *kind, size_t max_output_bytes, char sha256[65], BcError *error);
BcStatus bc_sha256(const void *data, size_t size, char out[65], BcError *error);
#endif
