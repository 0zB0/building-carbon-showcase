#include "pg_internal.h"

BcStatus bc_average_v2_store_application_load(
    BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files, const char *project,
    yyjson_val *profile, yyjson_val *resource, bool current, const BcAverageV2StoreLimits *limits,
    BcAverageV2ReadContext **reader, BcAverageV2Application **application, BcJson *refs, BcError *error) {
    if (reader)
        *reader = NULL;
    if (application)
        *application = NULL;
    if (refs)
        *refs = (BcJson){0};
    if (!store || !schemas || !files || !project || !profile || !reader || !application || !refs)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_APPLICATION_ARGUMENT", "",
                        "One selected immutable source Resource is required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    Av2 w = v2pg_work(&p);
    av2_begin(&w, error);
    yyjson_mut_val *pins = aa(&w);
    bool enabled = bc_average_v2_profile(profile);
    PGresult *rows = NULL;
    BcJson actual_resource = {0};
    if (enabled) {
        if (!resource || !ai(af(resource, "resource_type"), "lifecycle_plan"))
            status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_REQUIRED");
        BcRecordRef ref = v2pg_ref("RevisionedResource", resource);
        if (status == BC_OK)
            status = v2pg_get(&p, &ref, &actual_resource);
        if (status == BC_OK && !ae(resource, yyjson_doc_get_root(actual_resource.doc)))
            status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_SELECTED_SOURCE_CHANGED");
        if (status == BC_OK)
            status = v2pg_query(
                &p,
                "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid "
                "AND project_id=$2::uuid AND source_namespace='base' AND source_kind='RevisionedResource' "
                "AND source_id=$3::uuid AND source_hash=$4 AND left(relation,19)='average_v2_binding.' "
                "AND target_namespace='base' AND target_kind=$5 ORDER BY target_id LIMIT 10001",
                5, (const char *[]){store->workspace, project, ref.id, ref.hash, BC_AVERAGE_V2_BINDING_KIND},
                &rows);
        if (status == BC_OK && PQntuples(rows) > 10000)
            status = v2pg_fail(&p, BC_RESOURCE_LIMIT, "AVERAGE_V2_MATERIAL_LIMIT");
        for (int i = 0; status == BC_OK && i < PQntuples(rows); ++i) {
            yyjson_mut_val *pin = ao(&w);
            at(&w, pin, "id", PQgetvalue(rows, i, 0));
            at(&w, pin, "content_hash", PQgetvalue(rows, i, 1));
            av2_append(&w, pins, pin);
            status = w.status;
        }
    }
    PQclear(rows);
    w.status = status == BC_OK ? w.status : status;
    status = av2_finish(&w, pins, NULL, refs);
    size_t count = yyjson_arr_size(yyjson_doc_get_root(refs->doc));
    if (status == BC_OK && count)
        status = bc_average_v2_store_bindings_open(
            store, schemas, files, project, yyjson_doc_get_root(refs->doc), current, limits, reader, error);
    BcAverageV2ApplicationSource *sources = NULL;
    if (status == BC_OK && count) {
        sources = bc_alloc(store->allocator, count * sizeof(*sources));
        if (!sources)
            status = v2pg_fail(&p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
    }
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        BcAverageV2BindingView view;
        status = bc_average_v2_store_binding_at(*reader, i, &view, error);
        if (status == BC_OK)
            sources[i] =
                (BcAverageV2ApplicationSource){view.binding, view.source_anchor, view.rsl_witness,
                                               view.candidate, af(view.source_facts, "project_revision")};
    }
    if (status == BC_OK && count)
        status = bc_average_v2_application_create(store->allocator, schemas, profile, resource, sources,
                                                  count, &p.limits.pure, application, error);
    bc_free(store->allocator, sources);
    bc_json_free(&actual_resource);
    v2pg_done(&p);
    if (status != BC_OK) {
        bc_average_v2_application_free(*application);
        bc_average_v2_store_bindings_close(*reader);
        *application = NULL;
        *reader = NULL;
        bc_json_free(refs);
    }
    return status;
}
