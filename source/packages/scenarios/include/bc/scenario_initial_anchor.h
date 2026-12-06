#ifndef BC_SCENARIO_INITIAL_ANCHOR_H
#define BC_SCENARIO_INITIAL_ANCHOR_H
#include "bc/scenarios.h"
/* Project-only nonnumeric preparation. sources.scenario_revision must be NULL;
 * the exact typed descriptor pins resources/datasets, without a fake Scenario.
 * The same selected-source/review/initial derivation stages as the BASE factory
 * emit only an installed source anchor. They stop before causal interventions,
 * transport, removal, numerical coverage or CalculationSnapshot publication.
 * Caller verifies current role/head/source ACL/bytes around the transaction.
 * Both outputs are owned. source_closure is an internal source descriptor, never
 * a CalculationInputBundle or numeric result. metadata.bundle_id is anchor.id. */
BcStatus bc_scenario_prepare_initial_anchor(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                            yyjson_val *source_selection_descriptor,
                                            yyjson_val *material_use_revision,
                                            yyjson_val *original_factor_revision, const BcScenarioMetadata *,
                                            const BcScenarioLimits *, BcJson *source_anchor,
                                            BcJson *source_closure, BcError *);
#endif
