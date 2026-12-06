#ifndef BC_SCENARIO_SOURCE_PLAN_V2_H
#define BC_SCENARIO_SOURCE_PLAN_V2_H
#include "bc/scenarios.h"

typedef struct BcScenarioSourcePlanV2 BcScenarioSourcePlanV2;
/* Project-only nonnumeric selected-source preparation. The immutable sources
 * are borrowed until free. The existing factory resolves resources/datasets,
 * typed units, mapping and reviews. No Scenario, PhysicalFlow, factor selection
 * or numeric snapshot supplied by the caller becomes derivation authority.
 * Full selected source facts are exported once. Per-MU anchors contain only
 * exact references plus the genuine native installed event/flow. */
BcStatus bc_scenario_source_plan_v2_create(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                           yyjson_val *source_selection, const BcScenarioMetadata *,
                                           const BcScenarioLimits *, BcScenarioSourcePlanV2 **,
                                           BcJson *facts_document, BcError *);
/* Reconstruct the actual selected source stages from complete stored facts,
 * then compare the regenerated whole-document canonical seal. The borrowed
 * facts document must outlive the returned native context. This is source
 * derivation custody, not current DB membership, review-role or FS authority. */
BcStatus bc_scenario_source_plan_v2_reopen(BcAllocator *, BcSchemaRegistry *, yyjson_val *facts_document,
                                           const BcScenarioLimits *, BcScenarioSourcePlanV2 **, BcError *);
/* Current admission uses the same selected source stages without exporting a
 * second complete factual artifact. Its install descriptor is runtime-only,
 * contains no invented SourcePlanIndex/Scenario/snapshot, and is never stored
 * as a numeric or approval record. Both contexts keep cumulative work limits. */
BcStatus bc_scenario_source_context_v2_create(BcAllocator *, BcSchemaRegistry *,
                                             const BcScenarioSources *, yyjson_val *source_selection,
                                             const BcScenarioLimits *, BcScenarioSourcePlanV2 **, BcError *);
BcStatus bc_scenario_source_context_v2_install(BcScenarioSourcePlanV2 *, yyjson_val *material_revision,
                                              yyjson_val *original_factor_revision,
                                              BcJson *runtime_install_descriptor, BcError *);
BcStatus bc_scenario_source_plan_v2_anchor(BcScenarioSourcePlanV2 *, yyjson_val *source_plan_index,
                                           yyjson_val *material_revision,
                                           yyjson_val *original_factor_revision, const BcScenarioMetadata *,
                                           BcJson *anchor, BcError *);
size_t bc_scenario_source_plan_v2_reference_checks(const BcScenarioSourcePlanV2 *);
void bc_scenario_source_plan_v2_free(BcScenarioSourcePlanV2 *);
#endif
