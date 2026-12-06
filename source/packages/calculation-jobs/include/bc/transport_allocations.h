#ifndef BC_TRANSPORT_ALLOCATIONS_H
#define BC_TRANSPORT_ALLOCATIONS_H
#include "bc/calculation_jobs.h"
#include "bc/transport_allocation.h"
/* Borrow the existing fenced, authorized EXT publication transaction. This
 * companion is separate from frozen snapshot bytes and numeric ancestry. */
BcStatus bc_transport_allocation_publish(BcStore *, const BcWorkerConfig *, const BcClaimedJob *,
    BcSchemaRegistry *, yyjson_val *bundle, yyjson_val *snapshot, yyjson_val *snapshot_index,
    atomic_bool *stopped, BcError *);
/* Current complete captured custody and FS check precedes returning any view.
 * GET uses the existing immutable snapshot/line; never a latest source head. */
BcStatus bc_transport_allocation_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
    const char *snapshot_id, const char *stable_line_key, const char *expected_result_hash,
    const BcCalculationLimits *, BcJson *document, char project_id[37], BcError *);
/* Offline owner/restore connection is borrowed. Only immutable captured rows
 * and the caller's already verified frozen snapshot/index are read. There is
 * no reauthorization, current-head/grant check, connection or state mutation. */
BcStatus bc_transport_allocation_validate_capture(PGconn *, BcAllocator *, BcSchemaRegistry *,
    const char *workspace_id, const char *project_id, yyjson_val *document,
    yyjson_val *snapshot, yyjson_val *snapshot_index, BcError *);
#endif
