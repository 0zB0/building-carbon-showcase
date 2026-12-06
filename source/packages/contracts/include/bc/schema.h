#ifndef BC_SCHEMA_H
#define BC_SCHEMA_H
#include "bc/json.h"
typedef struct BcSchemaRegistry BcSchemaRegistry;
/* Immutable registry after creation; a registry is owned by one execution context.
 * Compiled regexes and schemas never come from network or caller-selected files. */
BcStatus bc_schema_registry_create(BcAllocator *allocator, BcSchemaRegistry **out, BcError *error);
void bc_schema_registry_free(BcSchemaRegistry *registry);
/* Definition @root selects a bundled resource's root; no external resolution. */
BcStatus bc_schema_validate(BcSchemaRegistry *registry, const char *family, const char *definition,
                            yyjson_val *value, BcError *error);
/* Internal generated-document policy; the default remains two million steps. */
BcStatus bc_schema_validate_ex(BcSchemaRegistry *registry, const char *family, const char *definition,
                               yyjson_val *value, size_t max_steps, BcError *error);
/* Exposed for differential tests against JS RegExp on the audited pattern set. */
BcStatus bc_schema_pattern(BcSchemaRegistry *registry, const char *pattern, BcStringView value, bool *matched,
                           BcError *error);
size_t bc_schema_definition_count(const BcSchemaRegistry *registry);
#endif
