#ifndef BC_QUANTITY_IMPORT_H
#define BC_QUANTITY_IMPORT_H
#include "bc/canonical.h"
#include "bc/physical_id.h"
#include "bc/schema.h"

typedef struct {
    size_t max_source_bytes, max_rows, max_cell_bytes;
} BcQuantityLimits;

/* Stable server-assigned immutable IDs, persisted with the job before prepare.
 * The callback must return the same IDs for a source item on every retry. */
typedef struct { const char *material_use_id, *quantity_id, *evidence_id; } BcQuantityRowIds;
typedef BcStatus (*BcQuantityRowMetadata)(void *context, BcStringView source_item_id,
                                        BcQuantityRowIds *out, BcError *error);
typedef struct {
    const char *import_id, *job_id, *inventory_revision_id, *dataset_revision_id, *source_artifact_id;
    const char *created_at, *created_by, *expires_at, *source_role;
    const char *supported_claim; /* Exact fixed job text; no expert approval is implied. */
    const char *source_redistribution; /* NULL means unknown; never grants permission by inference. */
    BcQuantityRowMetadata row_ids;
    void *row_ids_context;
} BcQuantityMetadata;

typedef struct {
    BcStringView source;
    yyjson_val *options, *inventory_slot, *support_context;
    yyjson_val *previous_inventory, *previous_publication;
    /* Exact dependency lookup results from the authorized storage layer, including
     * an explicit empty array. Unresolved dependencies make preview noncommittable. */
    yyjson_val *dependency_diagnostics;
    BcQuantityMetadata metadata;
} BcQuantityPrepareInput;

BcQuantityLimits bc_quantity_limits(void);
/* QI canonical-v2 hash, streamed for large publications. NULL hashes the full
 * object; a named own hash member is omitted only at the top level. */
BcStatus bc_quantity_hash(BcAllocator *allocator, yyjson_val *object,
                          const char *own_hash_member, char out[65], BcError *error);
/* Output array contains {logical_record_index,raw_cells,source_row}. It owns its
 * bytes, includes no header row and preserves logical CSV record order. */
BcStatus bc_quantity_csv_parse(BcAllocator *allocator, BcSchemaRegistry *schemas,
                               BcStringView source, const BcQuantityLimits *limits,
                               BcJson *out, BcError *error);
BcStatus bc_quantity_support_validate(BcAllocator *allocator, BcSchemaRegistry *schemas,
                                      yyjson_val *support, BcError *error);
/* Revalidate frozen source, row, evidence, units and core/hash closure. Previous
 * inventory/publication are both NULL for create_new, both explicit otherwise. */
BcStatus bc_quantity_publication_validate(BcAllocator *allocator, BcSchemaRegistry *schemas,
    yyjson_val *publication, yyjson_val *inventory, yyjson_val *support,
    yyjson_val *previous_publication, yyjson_val *previous_inventory, BcError *error);
/* Output object is {uploaded_rows,publication,preview}; schema-valid frozen DTOs.
 * No clock, randomness, database, credentials, API or network is used. Caller
 * persists this output and rechecks authorization/CAS/expiry in its transaction. */
BcStatus bc_quantity_prepare(BcAllocator *allocator, BcSchemaRegistry *schemas,
                             const BcQuantityPrepareInput *input, const BcQuantityLimits *limits,
                             BcJson *out, BcError *error);
#endif
