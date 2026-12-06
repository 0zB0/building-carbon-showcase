#ifndef BC_AVERAGE_V2_STORE_H
#define BC_AVERAGE_V2_STORE_H
#include "bc/average_v2_application.h"
#include "bc/average_v2_source_store.h"
#include "bc/persistence.h"
#include "bc/scenario_source_plan_v2.h"

#define BC_AVERAGE_V2_PLAN_KIND "AverageReplacementSourcePlanV2"
#define BC_AVERAGE_V2_ANCHOR_KIND "AverageReplacementSourceAnchorV2"
#define BC_AVERAGE_V2_WITNESS_KIND "AverageReplacementRslWitnessV2"
#define BC_AVERAGE_V2_MODEL_KIND "AverageReplacementFactorModelV2"
#define BC_AVERAGE_V2_CANDIDATE_KIND "AverageReplacementCandidateV2"
#define BC_AVERAGE_V2_BINDING_KIND "AverageReplacementBindingV2"
#define BC_AVERAGE_V2_CAPTURE_KIND "AverageReplacementSnapshotCaptureIndexV2"

typedef struct {
    const char *facts_id, *source_plan_id, *artifact_id, *created_at, *created_by;
} BcAverageV2PlanMetadata;
typedef struct {
    const char *id, *created_at, *created_by;
} BcAverageV2BatchMetadata;
typedef struct {
    BcAverageV2Limits pure;
    BcScenarioLimits source;
    size_t max_batch_items;
    uint64_t max_source_bytes;
} BcAverageV2StoreLimits;

BcAverageV2StoreLimits bc_average_v2_store_limits(void);
/* All operations borrow one already authorized transaction and never commit.
 * Write callers hold the workspace heavy guard and Project CAS lock before
 * loading their exact current source graph. The helpers recheck actual scoped
 * records, current relevant approvals, artifact metadata/ACL/bytes and native
 * derivation. Caller owns audit/outbox/idempotency and the final transaction.
 * request values are the closed average_v2_rt DTOs, never numeric snapshots. */
BcStatus bc_average_v2_store_plan_prepare(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                          const char *project_id, const BcScenarioSources *current_sources,
                                          yyjson_val *source_plan_prepare_request,
                                          const BcAverageV2PlanMetadata *, const BcAverageV2StoreLimits *,
                                          BcJson *source_plan_summary, BcError *);
BcStatus bc_average_v2_store_plan_summary(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                          const char *project_id, const BcRecordRef *source_plan,
                                          const BcAverageV2StoreLimits *, BcJson *, BcError *);
BcStatus bc_average_v2_store_material_page(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                           const char *project_id, const BcRecordRef *source_plan,
                                           const char *cursor, size_t limit, const BcAverageV2StoreLimits *,
                                           BcJson *, BcError *);
BcStatus bc_average_v2_store_model_prepare(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                           const char *project_id, const BcScenarioSources *current_sources,
                                           yyjson_val *model_prepare_request,
                                           const BcAverageV2CandidateMetadata *,
                                           const BcAverageV2StoreLimits *, BcJson *candidate, BcError *);
/* Historical exact read: captured source/reviews with current read role and
 * file access. Latest source/review heads are not substituted on this path. */
BcStatus bc_average_v2_store_candidate_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                            const char *project_id, const BcRecordRef *candidate,
                                            const BcAverageV2StoreLimits *, BcJson *, BcError *);
BcStatus bc_average_v2_store_bind_batch(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                        const char *project_id, const BcScenarioSources *current_sources,
                                        yyjson_val *bind_batch_request, const BcAverageV2BatchMetadata *,
                                        const BcAverageV2StoreLimits *, BcJson *batch_receipt, BcError *);
BcStatus bc_average_v2_store_binding_read(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                          const char *project_id, const BcRecordRef *binding,
                                          bool require_current, const BcAverageV2StoreLimits *, BcJson *,
                                          BcError *);
/* The argument is an actual sealed CalculationSnapshotIndex or
 * ExtendedCalculationSnapshotIndex, not a queue/job record. These helpers use
 * exact index/capture edges and verified artifacts without recursively calling
 * bc_calculation_snapshot_open. Legacy non-v2 snapshots return a null capture. */
BcStatus bc_average_v2_store_period_summary(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                            const char *project_id, const BcRecordRef *snapshot_index,
                                            const BcAverageV2StoreLimits *, BcJson *, BcError *);
BcStatus bc_average_v2_store_period_rows(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                         const char *project_id, const BcRecordRef *snapshot_index,
                                         const char *cursor, size_t limit, const BcAverageV2StoreLimits *,
                                         BcJson *, BcError *);
/* Completed idempotency replay validates the exact saved bindings/owner edges
 * with one shared historical source/model/FS context. It does not rewrite the
 * cached response, re-approve a decision or substitute current review heads. */
BcStatus bc_average_v2_store_batch_receipt_validate(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                                    const char *project_id, yyjson_val *saved_receipt,
                                                    const BcAverageV2StoreLimits *, BcError *);
typedef struct BcAverageV2ReadContext BcAverageV2ReadContext;
typedef struct {
    yyjson_val *binding, *source_anchor, *rsl_witness, *candidate;
    yyjson_val *source_plan_index, *source_facts;
    yyjson_val *quantity, *source_product;
} BcAverageV2BindingView;
/* Request-local exact closure. SourcePlan facts/native indexes and grouped
 * Candidates are opened once, shared by every compact binding. All returned
 * JSON and record-ref strings are borrowed until close; no full source copy is
 * created per material. There is no commit or approval cache across requests. */
BcStatus bc_average_v2_store_bindings_open(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                           const char *project_id, yyjson_val *exact_binding_refs,
                                           bool require_current, const BcAverageV2StoreLimits *,
                                           BcAverageV2ReadContext **, BcError *);
/* Owner-only archive replay: exact captured source records/edges/metadata/bytes
 * and at-time reviews, using the same native caches. No application actor,
 * current role/grant/head or FOR SHARE is used or fabricated on this path. */
BcStatus bc_average_v2_store_bindings_captured_open(PGconn *, BcAllocator *, BcSchemaRegistry *,
                                                    BcArtifactStore *, const char *workspace_id,
                                                    const char *project_id, yyjson_val *exact_binding_refs,
                                                    const BcAverageV2StoreLimits *, BcAverageV2ReadContext **,
                                                    BcError *);
size_t bc_average_v2_store_bindings_count(const BcAverageV2ReadContext *);
BcStatus bc_average_v2_store_binding_at(BcAverageV2ReadContext *, size_t, BcAverageV2BindingView *,
                                        BcError *);
/* Request-local reuse only: an actual current/native Reader, the same owner,
 * connection and non-null PostgreSQL transaction identity are mandatory.
 * Immutable source DOM/derivation stays verified; exact Project/resource/
 * mapping/review heads, binding ownership, role and artifact ACL/bytes are
 * checked again under their ordinary locks. Captured/historical readers fail. */
BcStatus bc_average_v2_store_bindings_recheck(BcAverageV2ReadContext *, BcStore *, BcSchemaRegistry *,
                                              BcArtifactStore *, const char *project_id, BcError *);
/* Capability construction only. Proves an actual successful current/native
 * Reader belongs to this active owner transaction; it is not a fresh source
 * fence. Selector/prequeue/post-source fences must call bindings_recheck. */
BcStatus bc_average_v2_store_bindings_require_transaction(BcAverageV2ReadContext *, BcStore *,
                                                          BcSchemaRegistry *, BcArtifactStore *,
                                                          const char *project_id, BcError *);
size_t bc_average_v2_store_bindings_record_count(const BcAverageV2ReadContext *);
/* Borrowed sorted unique SourceArtifact array with real scoped metadata and
 * retained redistribution rights, including additional adopted-review files. */
yyjson_val *bc_average_v2_store_bindings_artifacts(const BcAverageV2ReadContext *);
BcStatus bc_average_v2_store_bindings_record_at(BcAverageV2ReadContext *, size_t, BcRecordRef *,
                                                yyjson_val **, BcError *);
void bc_average_v2_store_bindings_close(BcAverageV2ReadContext *);
typedef struct {
    const char *cursor, *candidate_id;
    /* Both exact resource fields or neither; neither selects the original
     * SourcePlan lifecycle Resource, never the latest head. */
    const char *lifecycle_resource_id, *lifecycle_resource_hash;
    const char *observed_at;
    size_t limit;
} BcAverageV2ProgressQuery;
BcStatus bc_average_v2_store_binding_progress(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                              const char *project_id, const BcRecordRef *source_plan,
                                              const BcAverageV2ProgressQuery *,
                                              const BcAverageV2StoreLimits *, BcJson *, BcError *);
/* One selected immutable Lifecycle Resource, no latest fallback. The caller
 * retains both outputs through source-factory use and frees Application before
 * ReadContext. Reference JSON is compact worker metadata, never approval. */
BcStatus bc_average_v2_store_application_load(BcStore *, BcSchemaRegistry *, BcArtifactStore *,
                                              const char *project_id, yyjson_val *actual_profile,
                                              yyjson_val *actual_lifecycle_resource, bool require_current,
                                              const BcAverageV2StoreLimits *, BcAverageV2ReadContext **,
                                              BcAverageV2Application **, BcJson *exact_binding_refs,
                                              BcError *);
#endif
