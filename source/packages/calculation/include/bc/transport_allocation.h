#ifndef BC_TRANSPORT_ALLOCATION_H
#define BC_TRANSPORT_ALLOCATION_H
#include "bc/calculation.h"

#define BC_TRANSPORT_ALLOCATION_MAX_ROWS 4096u
#define BC_TRANSPORT_ALLOCATION_JOB_ROWS 160000u
#define BC_TRANSPORT_ALLOCATION_BYTES (16u * 1024u * 1024u)

typedef BcStatus (*BcTransportAllocationStep)(void *, BcError *);
/* Borrowed, already authorized immutable publication inputs. Review records are
 * typed {namespace,kind,record} entries loaded by exact captured ID/hash. The
 * two custody hashes bind complete job sets, not merely this line's evidence. */
typedef struct {
    yyjson_val *bundle;
    yyjson_val *snapshot;
    yyjson_val *snapshot_index;
    yyjson_val *line;
    yyjson_val *review_records;
    const char *source_custody_hash;
    const char *review_custody_hash;
    size_t job_rows_used;
    BcTransportAllocationStep step;
    void *step_context;
} BcTransportAllocationContext;
/* Pure Decimal projection. No source, review, ledger or result is modified.
 * An unsupported bounded projection returns a typed unavailable document with
 * zero allocation rows; malformed pins, arithmetic and approval fail closed. */
BcStatus bc_transport_allocation_build(BcAllocator *, BcSchemaRegistry *,
    const BcTransportAllocationContext *, BcJson *document, BcError *);
/* Recheck complete private document seals, every row seal, counts and conserved
 * total. The caller separately checks live ACL/FS/current captured reviews. */
BcStatus bc_transport_allocation_validate(BcAllocator *, BcSchemaRegistry *, yyjson_val *,
    const BcCalculationLimits *, BcError *);
/* Deterministic noncredential identity of one snapshot/line/rule projection. */
BcStatus bc_transport_allocation_id(BcAllocator *, const char *snapshot_id,
    const char *stable_line_key, char out[37], BcError *);
#endif
