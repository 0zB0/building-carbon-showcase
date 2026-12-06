#ifndef BC_OPERATIONAL_MODEL_SOURCES_H
#define BC_OPERATIONAL_MODEL_SOURCES_H
#include "bc/calculation_jobs.h"
#include "bc/operational_models.h"
/* All store calls require the caller's current authorized transaction. Review
 * preparation checks original bytes, before the ordinary authenticated review
 * is published. It never creates a review or accepts a caller check receipt. */
BcStatus bc_operational_sources_review(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                       const char *project_id, yyjson_val *replacement_payload, atomic_bool *,
                                       BcError *);
/* Exact frozen EXT resources, current ordinary/embedded/evidence reviews and
 * verified original artifacts. Empty owned arrays mean no recognized models. */
BcStatus bc_operational_sources_check(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                      const char *project_id, yyjson_val *bundle, atomic_bool *,
                                      BcJson *owned_context, BcError *);
/* Caller holds fresh project lock and worker fence. Index must already exist;
 * capture/edges and snapshot publication commit atomically in caller txn. */
BcStatus bc_operational_sources_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                        const char *project_id, yyjson_val *bundle, yyjson_val *snapshot,
                                        const BcRecordRef *snapshot_index, atomic_bool *, BcError *);
/* Historical exact capture/record custody and original source bytes; current
 * source grants are checked before filesystem access. No current review is
 * substituted for a historical captured approval. */
BcStatus bc_operational_sources_snapshot(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                         const char *snapshot_id, BcJson *owned_view, BcError *);
/* Explicit maintenance-owner read only path. The supplied frozen snapshot and
 * bundle were already FD/hash verified. NULL capture is permitted only when no
 * recognized model exists. Historical exact approvals, never current heads. */
BcStatus bc_operational_sources_captured_validate(PGconn *owner_connection, BcAllocator *, BcSchemaRegistry *,
                                                  BcArtifactStore *, yyjson_val *capture,
                                                  yyjson_val *snapshot, yyjson_val *input_bundle, BcError *);
/* Detection, not authorization or approval. Input is an already verified
 * frozen bundle. Caller owns current source access or maintenance-owner scope. */
BcStatus bc_operational_sources_capture_required(PGconn *, BcAllocator *, yyjson_val *input_bundle,
                                                 bool *required, BcError *);
#endif
