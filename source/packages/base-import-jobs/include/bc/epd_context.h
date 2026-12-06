#ifndef BC_EPD_CONTEXT_H
#define BC_EPD_CONTEXT_H
#include "bc/base_import_jobs.h"

typedef struct {
    const char *id, *created_at;
} BcEpdContextMetadata;
/* Caller owns an authorized transaction. Writes serialize on the project head;
 * API reserves idempotency before calling. Review caller must atomically advance
 * Project and refresh derived support context before completing its receipt.
 * No function commits independently. */
BcStatus bc_epd_context_create(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                               yyjson_val *input, const BcEpdContextMetadata *, BcJson *context, BcError *);
BcStatus bc_epd_context_details(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *context_id,
                                BcJson *details, char project_id[37], BcError *);
BcStatus bc_epd_context_list(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                             size_t limit, const char *cursor, const char *source_artifact_id, BcJson *page,
                             BcError *);
BcStatus bc_epd_context_review(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *context_id,
                               yyjson_val *input, const char *expected_review_hash,
                               const BcEpdContextMetadata *, BcJson *review, BcError *);
/* Exact grant/record access for every read and idempotent replay. This does not
 * require old review pins still to be accepted, so reviewers can inspect/reject
 * a stale context; availability separately requires the exact current pins. */
BcStatus bc_epd_context_access(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *context_id,
                               char project_id[37], BcError *);
/* Compact immutable descriptor for the private job envelope. Missing/rejected
 * context sets available=false; it never resolves a historical accepted one. */
BcStatus bc_epd_context_resolve(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                                const char *import_kind, const BcBaseImportSource *, yyjson_val *profile_ref,
                                BcJson *snapshot, bool *available, BcError *);
/* Rechecks source/profile/current context+review/current accepted Evidence review
 * pins and grants, then returns {context,profile,evidence,artifacts}. Every old
 * catalog Evidence record and its exact source descriptor is included for the
 * prepared DatasetManifest/edges; no source grants are manufactured. */
BcStatus bc_epd_context_materialize(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *project_id,
                                    yyjson_val *snapshot, BcJson *materialized, bool *available, BcError *);
BcStatus bc_epd_context_snapshot_check(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                       const char *project_id, yyjson_val *snapshot, BcError *);
/* Parser bridge. Materialized data is borrowed for the call; output remains
 * standard BASE candidate record arrays. No review value approval is implied. */
BcStatus bc_epd_context_parse(BcAllocator *, BcSchemaRegistry *, const char *workspace_id,
                              const BcBaseImportMetadata *, const BcBaseImportSource *, BcStringView,
                              yyjson_val *materialized, BcJson *records, BcJson *issues, BcError *);
#endif
