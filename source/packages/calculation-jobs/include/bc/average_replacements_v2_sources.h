#ifndef BC_AVERAGE_REPLACEMENTS_V2_SOURCES_H
#define BC_AVERAGE_REPLACEMENTS_V2_SOURCES_H
#include "bc/average_v2_capture.h"
#include <stdatomic.h>

typedef struct BcAverageV2EnqueueContext BcAverageV2EnqueueContext;
/* Internal API assembly capability, never client metadata. The exact current
 * Reader, Application and refs must agree and gate this immutable owned bundle.
 * Reader and bundle outlive the returned context; Application may then be
 * released with the source graph. Each enqueue fence still rechecks current
 * heads, role and ACL/FS in this same non-null PostgreSQL transaction. */
BcStatus bc_average_v2_sources_enqueue_prepare(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                               const char *project_id, BcAverageV2ReadContext *,
                                               const BcAverageV2Application *, yyjson_val *binding_refs,
                                               yyjson_val *actual_input_bundle,
                                               BcAverageV2EnqueueContext **, BcError *);
void bc_average_v2_sources_enqueue_context_free(BcAverageV2EnqueueContext *);

/* Large exact selections live in a bounded immutable artifact. Queue payloads
 * retain their original 64 KiB limit and carry only this SourceArtifact pin. */
BcStatus bc_average_v2_sources_enqueue(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                       const char *project_id, yyjson_val *actual_input_bundle,
                                       const char *job_id, const char *created_at, const char *created_by,
                                       BcJson *selector_artifact, bool *handled, BcError *);
BcStatus bc_average_v2_sources_attach(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                      const char *project_id, const char *job_id,
                                      yyjson_val *selector_artifact, BcError *);

/* Independent version-two path. Shared callers dispatch instead of the old
 * version-one handler when this helper reports handled=true. No old captured
 * source or frozen profile is reinterpreted. Queue metadata is only a selector;
 * exact native records/reviews/current roles/ACL/files remain decisive. */
BcStatus bc_average_v2_sources_current(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                       const char *project_id, yyjson_val *job_payload,
                                       yyjson_val *actual_input_bundle, bool *handled, BcError *);
BcStatus bc_average_v2_sources_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                       const char *project_id, yyjson_val *job_payload,
                                       yyjson_val *actual_input_bundle, yyjson_val *sealed_snapshot,
                                       const BcRecordRef *snapshot_index, atomic_bool *stopped, bool *handled,
                                       BcError *);
/* Guard called after the ordinary snapshot row/source authorization. It uses
 * exact private capture/index provenance and never recursively opens snapshot.
 * handled=false leaves the unchanged v1 guard responsible for v1/legacy data. */
BcStatus bc_average_v2_sources_snapshot_guard(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                              const char *snapshot_id, bool *handled, BcError *);
#endif
