#ifndef BC_SCENARIO_COMMANDS_H
#define BC_SCENARIO_COMMANDS_H
#include "bc/scenarios.h"
#include "bc/recommendation.h"

typedef struct {
    /* Current exact parent input sources; NULL only for a first baseline.
     * Each source context contains only current ReviewDecision heads. Parent
     * reviews never authorize the proposed context merely by being present. */
    const BcScenarioSources *base_sources;
    /* Exact proposed project/profile/resources/domain closure. Its
     * scenario_revision field is ignored; this factory creates that revision. */
    const BcScenarioSources *proposed_sources;
    /* Caller clock read under the command's database locks; UTC Z timestamp. */
    const char *checked_at;
    /* Optional exact persisted recommendation/snapshots for an explicit design
     * acceptance. They never become selectable numeric source records. */
    const BcRecommendationAcceptanceContext *recommendation;
    yyjson_val *epd_source_sets;
} BcScenarioCommandContext;
typedef struct {
    const char *scenario_revision_id;
    const char *scenario_id;
    const char *preview_id;
    const char *created_at;
    const char *created_by;
    const char *expires_at;
    const char *engine_version;
} BcScenarioCommandMetadata;

/* Pure command preparation. Inputs are borrowed. Successful outputs are owned
 * immutable BcJson documents. The caller enforces authorization, If-Match,
 * current project/scenario heads, idempotency and atomic PostgreSQL publication.
 * No time, random ID, current-head lookup or external access occurs here. */
BcStatus bc_scenario_command_create_baseline(BcAllocator *, BcSchemaRegistry *, yyjson_val *create_request,
                                             const BcScenarioCommandContext *,
                                             const BcScenarioCommandMetadata *, const BcScenarioLimits *,
                                             BcJson *creation_result, BcError *);
BcStatus bc_scenario_command_preview(BcAllocator *, BcSchemaRegistry *, yyjson_val *preview_request,
                                     const BcScenarioCommandContext *, const BcScenarioCommandMetadata *,
                                     const BcScenarioLimits *, BcJson *preview, BcError *);
/* Inspection only: actual typed flows/events/selections from the same source
 * factory. It does not return a CalculationInputBundle or authorize math. */
BcStatus bc_scenario_command_physical_preview(BcAllocator *,BcSchemaRegistry *,yyjson_val *,
                                              const BcScenarioCommandContext *,const BcScenarioCommandMetadata *,
                                              const BcScenarioLimits *,BcJson *,BcError *);
/* prepared_preview must be loaded from trusted immutable server storage. BASE
 * preview hashes exclude expiry/publication metadata and cannot authenticate a
 * client-supplied replacement of that metadata.
 * Revalidates schema, digest, expiry, exact parent/changes/proposed state and a
 * freshly resolved preview under current supplied pins/reviews before returning
 * the immutable child ScenarioCreationResult. A failed gate returns no output. */
BcStatus bc_scenario_command_commit(BcAllocator *, BcSchemaRegistry *, yyjson_val *create_request,
                                    yyjson_val *prepared_preview, const BcScenarioCommandContext *,
                                    const BcScenarioCommandMetadata *, const BcScenarioLimits *,
                                    BcJson *creation_result, BcError *);
/* Dedicated QI provenance writer. The caller has independently validated the
 * old/new committed publications and exact unchanged causal pins. This gate
 * preserves the scenario identity/baseline, creates an empty domain change set
 * and rebuilds the actual selected dependency graph. It does not manufacture
 * a BASE change preview or a domain change to bypass its normal command gate. */
BcStatus bc_scenario_command_rebase(BcAllocator *, BcSchemaRegistry *, yyjson_val *target_state,
                                    const char *accepted_rebase_preview_hash,
                                    const BcScenarioCommandContext *, const BcScenarioCommandMetadata *,
                                    const BcScenarioLimits *, BcJson *scenario_revision, BcError *);
#endif
