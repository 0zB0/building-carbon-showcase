#ifndef BC_DECLARED_MAINTENANCE_SOURCES_H
#define BC_DECLARED_MAINTENANCE_SOURCES_H
#include "bc/calculation_jobs.h"
#include "bc/declared_maintenance_store.h"
/* Capture/check exact selected private source custody; bundle is actual BASE
 * or frozen EXT with base_bundle/base_calculation_snapshot. No latest rebinding. */
BcStatus bc_declared_maintenance_sources_enqueue(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *bundle,const BcCalculationJobMetadata *,BcJson *capture,BcError *);
BcStatus bc_declared_maintenance_sources_current(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *payload,yyjson_val *bundle,BcError *);
/* Called after exact index insertion under the existing worker fence/Project
 * lock. Metadata.declared_maintenance_capture names the job receipt; publication
 * creates a separate immutable capture keyed by snapshot.id and links index.
 * Caller commits the entire publication atomically. Legacy is allocation-free. */
BcStatus bc_declared_maintenance_sources_publish(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *project,yyjson_val *payload,yyjson_val *bundle,yyjson_val *snapshot,
    const BcRecordRef *snapshot_index,atomic_bool *stopped,BcError *);
/* Historical capture + current source ACL/FS. Already verified snapshot/index
 * are supplied by the caller; no current review/programme-head equality here. */
BcStatus bc_declared_maintenance_sources_read(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    yyjson_val *snapshot,yyjson_val *snapshot_index,BcJson *capture,BcError *);
/* Central snapshot-open guard. Never recursively calls snapshot_open. Exact
 * immutable source-profile provenance proves a cheap legacy path; ambiguous
 * provenance falls back to the verified frozen bytes, never to missing metadata. */
BcStatus bc_declared_maintenance_sources_snapshot_guard(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *snapshot_id,BcError *);
/* Owner/restore SELECT-only path. No fabricated BcStore/actor authorization,
 * new connection, current head/grant lookup or mutation. Frozen bytes/index were
 * already verified by caller. NULL capture is rejected for recognized aggregates.
 * Checks original exact source/review records, source artifact bytes, captured
 * binding projection and actual BASE/EXT snapshot/index ancestry. */
BcStatus bc_declared_maintenance_sources_captured_validate(PGconn *,BcAllocator *,BcSchemaRegistry *,
    BcArtifactStore *,const char *workspace,const char *project,yyjson_val *capture,
    yyjson_val *snapshot,yyjson_val *snapshot_index,BcError *);
#endif
