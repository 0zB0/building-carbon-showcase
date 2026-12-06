#ifndef BC_AVERAGE_REPLACEMENTS_H
#define BC_AVERAGE_REPLACEMENTS_H
#include "bc/calculation.h"

#define BC_AVERAGE_REPLACEMENT_ENGINE "building-carbon-average-replacements/1.0.0"
#define BC_AVERAGE_REPLACEMENT_COUNT "engineering_average_replacement_count"
#define BC_AVERAGE_REPLACEMENT_SCHEDULE "period_aggregate_no_physical_replacement_schedule"
#define BC_AVERAGE_REPLACEMENT_NAMESPACE "urn:building-carbon:replacement-period-accounting"

typedef struct {
    size_t max_reference_checks;
    size_t max_decimal_operations;
    bool (*cancelled)(void *);
    void *cancellation_context;
} BcAverageReplacementLimits;
typedef struct {
    const char *proposal_id;
    const char *model_id;
    const char *artifact_id;
    const char *evidence_id;
    const char *declaration_revision_id;
    const char *product_revision_id;
    const char *factor_observation_id;
    const char *created_at;
    const char *created_by;
    const char *guard_binary_sha256;
} BcAverageReplacementMetadata;
typedef struct {
    const char *id, *created_at, *created_by;
} BcAverageReplacementCaptureMetadata;

BcAverageReplacementLimits bc_average_replacement_limits(void);
/* Borrow an exact native source context: the caller resolves the native nonnumeric source-anchor preparation,
 * current selected records, permissions and source bytes. No caller
 * multiplier is accepted. The pure helper validates record seals/relations and
 * derives max(0,divide28(T,RSL)-1), then a separate engineering B4 observation.
 * The independently owned proposal and canonical JSON source bytes are outputs;
 * no approval, physical event, flow or future cohort is manufactured. */
BcStatus bc_average_replacement_prepare(BcAllocator *, BcSchemaRegistry *, yyjson_val *source_context,
                                        const BcAverageReplacementMetadata *,
                                        const BcAverageReplacementLimits *, size_t *reference_checks,
                                        BcJson *proposal, BcString *source_json, BcError *);
/* Re-derive a persisted native proposal from its exact captured source context;
 * this is structural/numeric custody, not current DB or reviewer authority. */
BcStatus bc_average_replacement_validate_proposal(BcAllocator *, BcSchemaRegistry *, yyjson_val *,
                                                  const BcAverageReplacementLimits *, BcError *);
/* Re-derive the native candidate and validate exact ordinary promotion/review
 * receipts without claiming an actual physical-flow projection or current DB
 * authority. Only observation identity/creation metadata and review status may
 * differ from the candidate; numeric/source/method/basis fields stay exact. */
BcStatus bc_average_replacement_validate_binding(BcAllocator *, BcSchemaRegistry *, yyjson_val *,
                                                 const BcAverageReplacementLimits *, BcError *);
/* Approved Binding -> a patch for the actual installed flow selection. The
 * anchor is physical provenance only; the contribution covers the whole period.
 * No output event/flow or final physical-instance history is emitted. */
BcStatus bc_average_replacement_project(BcAllocator *, BcSchemaRegistry *, yyjson_val *binding,
                                        yyjson_val *base_context, const BcAverageReplacementLimits *,
                                        size_t *reference_checks, BcJson *projection, BcError *);
/* Verify exact once-only selected ownership and refuse a recognized average
 * convention without its binding. Empty legacy/non-average inputs are no-ops. */
BcStatus bc_average_replacement_gate_bundle(BcAllocator *, BcSchemaRegistry *, yyjson_val *bindings,
                                            yyjson_val *base_bundle, const BcAverageReplacementLimits *,
                                            size_t *reference_checks, BcError *);
bool bc_average_replacement_capture_required(yyjson_val *base_bundle);
/* Caller supplies its independently verified immutable record/source closure.
 * The native helper derives exact line/period attribution from actual snapshot
 * and bindings. This receipt is stored atomically with the publication/index. */
BcStatus bc_average_replacement_capture(BcAllocator *, BcSchemaRegistry *, yyjson_val *bindings,
                                        yyjson_val *snapshot, yyjson_val *record_pins,
                                        yyjson_val *source_artifacts,
                                        const BcAverageReplacementCaptureMetadata *, BcJson *capture,
                                        BcError *);
/* Historical replay uses captured exact receipts, never current head or role
 * substitution. A recognized average input with a NULL capture fails closed. */
BcStatus bc_average_replacement_captured_validate(BcAllocator *, BcSchemaRegistry *, yyjson_val *capture,
                                                  yyjson_val *snapshot, yyjson_val *base_bundle, BcError *);
BcStatus bc_average_replacement_period_view(BcAllocator *, BcSchemaRegistry *, yyjson_val *capture,
                                            yyjson_val *snapshot, BcJson *view, BcError *);
#endif
