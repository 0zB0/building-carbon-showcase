#include "average_v2_authority.h"
#include <string.h>

void bc_api_average_v2_authority_free(BcApiAverageV2Authority *authority) {
    if (!authority)
        return;
    bc_api_scenario_sources_free(&authority->sources);
    bc_domain_graph_free(&authority->graph);
    memset(authority, 0, sizeof(*authority));
}
BcStatus bc_api_average_v2_authority_load(const BcApiConfig *config, BcStore *store,
                                          BcSchemaRegistry *schemas, const char *project, yyjson_val *current,
                                          BcApiAverageV2Authority *out, BcError *error) {
    if (out)
        memset(out, 0, sizeof(*out));
    if (!config || !store || !schemas || !project || !current || !out)
        return bc_api_error(error, BC_INVALID_INPUT, "AVERAGE_V2_AUTHORITY_ARGUMENT");
    BcStatus status = bc_domain_graph_load(store, schemas, project, current, &out->graph, error);
    if (status == BC_OK)
        status = bc_api_scenario_factual_sources(config, &out->graph, current, &out->sources, error);
    /* Existing native graph publication owns ordinary library adoption and
     * generated scope witnesses. Materialize them before the private store
     * verifies exact raw tuples/foreign keys, in this same CAS transaction.
     * No SourcePlan, carbon snapshot or review authority is created here. */
    if (status == BC_OK)
        status = bc_domain_graph_publish(&out->graph, NULL, error);
    if (status != BC_OK)
        bc_api_average_v2_authority_free(out);
    return status;
}
BcStatus bc_api_average_v2_authority_publish(BcApiAverageV2Authority *authority, yyjson_val *summary,
                                             BcError *error) {
    if (!authority || !authority->graph.store || !summary)
        return bc_api_error(error, BC_INVALID_INPUT, "AVERAGE_V2_AUTHORITY_ARGUMENT");
    BcStatus status =
        bc_schema_validate(authority->graph.schemas, "average_v2_rt", "SourcePlanSummary", summary, error);
    yyjson_val *workspace = yyjson_obj_get(summary, "workspace_id"),
               *project = yyjson_obj_get(summary, "project_id"),
               *revision = yyjson_obj_get(summary, "source_plan_revision");
    if (status == BC_OK && (!yyjson_equals_str(workspace, authority->graph.store->workspace) ||
                            !yyjson_equals_str(project, authority->graph.project_id)))
        status = bc_api_error(error, BC_INVALID_INPUT, "AVERAGE_V2_AUTHORITY_SCOPE");
    BcRecordRef owner = {"base", BC_AVERAGE_V2_PLAN_KIND, yyjson_get_str(yyjson_obj_get(revision, "id")),
                         yyjson_get_str(yyjson_obj_get(revision, "content_hash")), "record"};
    if (status == BC_OK)
        status = bc_domain_graph_publish(&authority->graph, &owner, error);
    return status;
}
