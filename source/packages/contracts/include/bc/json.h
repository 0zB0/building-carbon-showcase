#ifndef BC_JSON_H
#define BC_JSON_H
#include "bc/error.h"
#include "bc/memory.h"
#include <yyjson.h>
typedef struct {
    size_t max_bytes, max_nodes, max_depth, max_string_bytes, max_number_bytes;
} BcJsonLimits;
typedef struct {
    yyjson_doc *doc;
    BcAllocator *allocator;
} BcJson;
BcJsonLimits bc_json_limits(void);
/* Input borrowed during the call; returned doc owns its bytes. Allocator outlives doc. */
BcStatus bc_json_parse(BcAllocator *allocator, const char *input, size_t length, const BcJsonLimits *limits,
                       BcJson *out, BcError *error);
void bc_json_free(BcJson *json);
BcStringView bc_json_string(yyjson_val *value);
BcStringView bc_json_number(yyjson_val *value);
bool bc_json_equal(yyjson_val *left, yyjson_val *right);
/* For a schema error location; no input value is copied to the error. */
BcStatus bc_json_path(const char *parent, const char *key, size_t length, char out[1024], BcError *error);
#endif
