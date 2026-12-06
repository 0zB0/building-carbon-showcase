#ifndef BC_API_DECLARED_MAINTENANCE_H
#define BC_API_DECLARED_MAINTENANCE_H
#include "api.h"
#include "bc/declared_maintenance_store.h"
#include "bc/scenarios.h"
BcStatus bc_api_declared_maintenance_binding_write(const BcApiConfig *,BcStore *,BcSchemaRegistry *,
    const BcApiRequest *,const char *project_id,yyjson_val *,BcApiResponse *,BcError *);
BcStatus bc_api_declared_maintenance_binding_get(const BcApiConfig *,BcStore *,BcSchemaRegistry *,
    const BcApiRequest *,const char *binding_id,BcApiResponse *,BcError *);
/* A descriptor contains the planner's exact resolved lifecycle_plan. No latest
 * resource lookup, fake Scenario or numerical source union is introduced. */
BcStatus bc_api_declared_maintenance_capture(BcStore *,BcSchemaRegistry *,BcArtifactStore *,
    const char *,yyjson_val *candidate_bindings,yyjson_val *selected_descriptor,
    const BcRecordRef *owner,const char *created_at,BcError *);
BcStatus bc_api_declared_maintenance_scenario_capture(const BcApiConfig *,BcStore *,BcSchemaRegistry *,
    const char *,const BcScenarioSources *,yyjson_val *scenario_revision,const BcRecordRef *,
    const char *created_at,BcError *);
#endif
