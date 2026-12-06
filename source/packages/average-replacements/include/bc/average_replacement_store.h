#ifndef BC_AVERAGE_REPLACEMENT_STORE_H
#define BC_AVERAGE_REPLACEMENT_STORE_H
#include "bc/artifact.h"
#include "bc/average_replacements.h"
#include "bc/persistence.h"
/* Private BASE kinds map to average_rt: AverageReplacementSourceAnchor ->
 * SourceAnchorPreparation, AverageReplacementModelRevision -> ModelRevision,
 * AverageReplacementCandidate -> PreparedCandidate, AverageReplacementBinding
 * -> Binding, AverageReplacementSnapshotCapture -> SnapshotCapture.
 * All have root id/workspace_id/project_id/content_hash. No operation commits. */
BcStatus bc_average_replacement_proposal_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                 const char *project, yyjson_val *proposal, BcError *);
BcStatus bc_average_replacement_proposal_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                              const char *project, const BcRecordRef *, bool require_current,
                                              BcJson *, BcError *);
BcStatus bc_average_replacement_binding_publish(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                const char *project, yyjson_val *binding,
                                                yyjson_val *base_context, BcError *);
BcStatus bc_average_replacement_binding_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                             const char *project, const BcRecordRef *, bool require_current,
                                             BcJson *, BcError *);
BcStatus bc_average_replacement_bindings_load(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                              const char *project, yyjson_val *exact_lifecycle_resources,
                                              BcJson *, BcError *);
/* Historical exact bytes, records and typed edges; source ACL is checked first.
 * Current review/head substitution is deliberately not used for old snapshots. */
BcStatus bc_average_replacement_capture_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                             const char *project, const BcRecordRef *snapshot_index, BcJson *,
                                             bool *found, BcError *);
/* SELECT-only owner custody validation. No current heads/grants or fabricated
 * BcStore actor; exact source anchors are reconstructed from captured records. */
BcStatus bc_average_replacement_capture_records_validate(PGconn *, BcAllocator *, BcSchemaRegistry *,
                                                         BcArtifactStore *, const char *workspace,
                                                         const char *project, yyjson_val *capture, BcError *);
#endif
