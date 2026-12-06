#ifndef BC_SCENARIO_STORE_H
#define BC_SCENARIO_STORE_H
#include "bc/scenario_commands.h"
#include "domain_store.h"
typedef struct BcAverageV2ReadContext BcAverageV2ReadContext;
typedef struct {
    BcScenarioSources sources;
    BcScenarioRecord *records;
    BcJson artifacts, physical_facts, maintenance_bindings, average_bindings;
    BcAverageV2ReadContext *average_v2_reader;
    BcAverageV2Application *average_v2_application;
    BcJson average_v2_binding_refs;
} BcStoredScenarioSources;
void bc_api_scenario_sources_free(BcStoredScenarioSources *);
BcStatus bc_api_scenario_sources(const BcApiConfig *, BcDomainGraph *, yyjson_val *, yyjson_val *,
                                 BcStoredScenarioSources *, BcError *);
/* Project-only factual admission for normalized V2 source plans/models/bindings.
 * Shares exact records, selected review heads, source ACL/bytes and source
 * derivation, but does not open an already-applied numeric V2 application.
 * Scenario/freeze/calculation callers must use bc_api_scenario_sources. */
BcStatus bc_api_scenario_factual_sources(const BcApiConfig *, BcDomainGraph *, yyjson_val *,
                                         BcStoredScenarioSources *, BcError *);
#endif
