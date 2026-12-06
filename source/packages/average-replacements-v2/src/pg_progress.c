#include "pg_internal.h"

static yyjson_val *original_resource(yyjson_val *index) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(af(index, "source_selection"), "resource_revision_refs"));
    yyjson_val *value, *found = NULL;
    while ((value = yyjson_arr_iter_next(&it)))
        if (ai(af(value, "resource_type"), "lifecycle_plan")) {
            if (found)
                return NULL;
            found = af(value, "revision");
        }
    return found;
}
BcStatus bc_average_v2_store_binding_progress(BcStore *store, BcSchemaRegistry *schemas,
                                              BcArtifactStore *files, const char *project,
                                              const BcRecordRef *plan_ref,
                                              const BcAverageV2ProgressQuery *query,
                                              const BcAverageV2StoreLimits *limits, BcJson *out,
                                              BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!out || !plan_ref || !query || !query->observed_at || !query->limit || query->limit > 200 ||
        ((query->lifecycle_resource_id && *query->lifecycle_resource_id) !=
         (query->lifecycle_resource_hash && *query->lifecycle_resource_hash)))
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_PROGRESS_ARGUMENT", "",
                        "Exact paired selectors and bounded progress page are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    BcJson plan = {0}, resource = {0}, candidate = {0}, selector = {0}, pins = {0};
    status = v2pg_get(&p, plan_ref, &plan);
    yyjson_val *index = yyjson_doc_get_root(plan.doc), *original = original_resource(index);
    if (status == BC_OK && !original)
        status = v2pg_fail(&p, BC_STORAGE_FAILURE, "AVERAGE_V2_RESOURCE_REQUIRED");
    BcRecordRef resource_ref = v2pg_pin_ref("RevisionedResource", original);
    if (query->lifecycle_resource_id && *query->lifecycle_resource_id) {
        resource_ref.id = query->lifecycle_resource_id;
        resource_ref.hash = query->lifecycle_resource_hash;
    }
    if (status == BC_OK)
        status = v2pg_get(&p, &resource_ref, &resource);
    if (status == BC_OK && !ai(af(yyjson_doc_get_root(resource.doc), "resource_type"), "lifecycle_plan"))
        status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_RESOURCE_REQUIRED");
    PGresult *rows = NULL;
    BcRecordRef candidate_ref = {"base", BC_AVERAGE_V2_CANDIDATE_KIND, "", "", "record"};
    if (status == BC_OK && query->candidate_id && *query->candidate_id) {
        status = v2pg_query(
            &p,
            "SELECT content_hash FROM carbon.records WHERE workspace_id=$1::uuid AND project_id=$2::uuid "
            "AND namespace='base' AND kind=$3 AND id=$4::uuid FOR SHARE",
            4, (const char *[]){store->workspace, project, BC_AVERAGE_V2_CANDIDATE_KIND, query->candidate_id},
            &rows);
        if (status == BC_OK && PQntuples(rows) != 1)
            status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_CANDIDATE_REFERENCE");
        candidate_ref.id = query->candidate_id;
        candidate_ref.hash = status == BC_OK ? PQgetvalue(rows, 0, 0) : "";
        if (status == BC_OK)
            status = v2pg_get(&p, &candidate_ref, &candidate);
        PQclear(rows);
        rows = NULL;
        yyjson_val *value = yyjson_doc_get_root(candidate.doc);
        candidate_ref.hash = as(af(value, "content_hash"));
        if (status == BC_OK && !ap(af(af(value, "model"), "source_plan_revision"), index))
            status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_CANDIDATE_REFERENCE");
    }
    Av2 w = v2pg_work(&p);
    av2_begin(&w, error);
    w.status = status == BC_OK ? w.status : status;
    yyjson_mut_val *selectors = ao(&w);
    av2_put(&w, selectors, "source_plan_revision", av2_pin(&w, index));
    av2_put(&w, selectors, "lifecycle_resource_revision", av2_pin(&w, yyjson_doc_get_root(resource.doc)));
    av2_put(&w, selectors, "candidate_revision",
            candidate.doc ? av2_pin(&w, yyjson_doc_get_root(candidate.doc))
                          : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL));
    status = av2_finish(&w, selectors, NULL, &selector);
    char cursor_hash[65], after[37] = "00000000-0000-0000-0000-000000000000";
    if (status == BC_OK)
        status = bc_canonical_digest(store->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(selector.doc),
                                     "record", cursor_hash, error);
    if (status == BC_OK && query->cursor && *query->cursor) {
        size_t length = strlen(query->cursor);
        if (length != 105 || strncmp(query->cursor, "v2p.", 4) ||
            strncmp(query->cursor + 4, cursor_hash, 64) || query->cursor[68] != '.')
            status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_CURSOR");
        else {
            memcpy(after, query->cursor + 69, 36);
            after[36] = 0;
            /* Reject malformed keyset UUIDs before any SQL cast. */
            for (size_t i = 0; i < 36 && status == BC_OK; ++i) {
                bool dash = i == 8 || i == 13 || i == 18 || i == 23;
                if ((dash && after[i] != '-') || (!dash && !((after[i] >= '0' && after[i] <= '9') ||
                                                             (after[i] >= 'a' && after[i] <= 'f'))))
                    status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_CURSOR");
            }
        }
    }
    char count[16];
    (void)snprintf(count, sizeof(count), "%zu", query->limit + 1);
    if (status == BC_OK)
        status = v2pg_query(&p,
                            "SELECT b.id::text,b.content_hash FROM carbon.record_edges r JOIN carbon.records "
                            "b ON b.workspace_id=r.workspace_id "
                            "AND b.project_id=r.project_id AND b.namespace=r.target_namespace AND "
                            "b.kind=r.target_kind AND b.id=r.target_id "
                            "AND b.content_hash=r.target_hash JOIN carbon.record_edges p ON "
                            "p.workspace_id=b.workspace_id AND p.project_id=b.project_id "
                            "AND p.source_namespace='base' AND p.source_kind=$5 AND p.source_id=b.id AND "
                            "p.source_hash=b.content_hash "
                            "AND p.relation='native_proof' AND p.target_namespace='base' AND "
                            "p.target_kind=$6 AND p.target_id=$7::uuid AND p.target_hash=$8 "
                            "WHERE r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND "
                            "r.source_namespace='base' AND r.source_kind='RevisionedResource' "
                            "AND r.source_id=$3::uuid AND r.source_hash=$4 AND r.relation LIKE "
                            "'average_v2_binding.%' AND r.target_namespace='base' "
                            "AND r.target_kind=$5 AND b.id>$9::uuid AND ($10='' OR EXISTS(SELECT 1 FROM "
                            "carbon.record_edges c WHERE "
                            "c.workspace_id=b.workspace_id AND c.project_id=b.project_id AND "
                            "c.source_namespace='base' AND c.source_kind=$5 "
                            "AND c.source_id=b.id AND c.source_hash=b.content_hash AND "
                            "c.relation='native_proof' AND c.target_namespace='base' "
                            "AND c.target_kind=$11 AND c.target_id=NULLIF($10,'')::uuid AND "
                            "c.target_hash=$12)) ORDER BY b.id LIMIT $13::integer",
                            13,
                            (const char *[]){store->workspace, project, resource_ref.id, resource_ref.hash,
                                             BC_AVERAGE_V2_BINDING_KIND, BC_AVERAGE_V2_PLAN_KIND,
                                             plan_ref->id, plan_ref->hash, after, candidate_ref.id,
                                             BC_AVERAGE_V2_CANDIDATE_KIND, candidate_ref.hash, count},
                            &rows);
    av2_begin(&w, error);
    w.status = status == BC_OK ? w.status : status;
    yyjson_mut_val *references = aa(&w);
    size_t returned = status == BC_OK ? (size_t)PQntuples(rows) : 0;
    size_t used = returned > query->limit ? query->limit : returned;
    char last[37] = {0};
    for (size_t i = 0; i < used && av2_step(&w); ++i) {
        yyjson_mut_val *pin = ao(&w);
        at(&w, pin, "id", PQgetvalue(rows, (int)i, 0));
        at(&w, pin, "content_hash", PQgetvalue(rows, (int)i, 1));
        av2_append(&w, references, pin);
        (void)snprintf(last, sizeof(last), "%s", PQgetvalue(rows, (int)i, 0));
    }
    PQclear(rows);
    status = av2_finish(&w, references, NULL, &pins);
    BcAverageV2ReadContext *context = NULL;
    V2Plan empty_plan = {0};
    if (status == BC_OK && used)
        status = bc_average_v2_store_bindings_open(
            store, schemas, files, project, yyjson_doc_get_root(pins.doc), false, limits, &context, error);
    else if (status == BC_OK)
        status = v2pg_plan_open(&p, plan_ref, &empty_plan);
    av2_begin(&w, error);
    w.status = status == BC_OK ? w.status : status;
    yyjson_mut_val *root = ao(&w), *items = aa(&w);
    at(&w, root, "workspace_id", store->workspace);
    at(&w, root, "project_id", project);
    av2_put(&w, root, "source_plan_revision", av2_pin(&w, index));
    av2_put(&w, root, "lifecycle_resource_revision", av2_pin(&w, yyjson_doc_get_root(resource.doc)));
    av2_put(&w, root, "candidate_revision",
            candidate.doc ? av2_pin(&w, yyjson_doc_get_root(candidate.doc))
                          : (w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL));
    at(&w, root, "observed_at", query->observed_at);
    at(&w, root, "scope", "observed_saved_bindings_not_project_completion");
    ab(&w, root, "normative", false);
    for (size_t i = 0; i < used && av2_step(&w); ++i) {
        BcAverageV2BindingView view;
        w.status = bc_average_v2_store_binding_at(context, i, &view, error);
        yyjson_val *bound = w.status == BC_OK ? view.binding : NULL;
        if (w.status == BC_OK &&
            (!ap(af(bound, "source_plan_revision"), index) ||
             !ap(af(af(bound, "selection"), "lifecycle_resource_revision"),
                 yyjson_doc_get_root(resource.doc)) ||
             (candidate.doc && !ap(af(bound, "candidate_revision"), yyjson_doc_get_root(candidate.doc)))))
            (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_PROGRESS_BINDING",
                           "Observed binding selector differs");
        yyjson_mut_val *item = ao(&w);
        av2_put(&w, item, "binding_revision", av2_pin(&w, bound));
        av2_copy(&w, item, "material_use_revision", af(af(bound, "selection"), "material_use_revision"));
        av2_copy(&w, item, "candidate_revision", af(bound, "candidate_revision"));
        av2_copy(&w, item, "lifecycle_resource_revision",
                 af(af(bound, "selection"), "lifecycle_resource_revision"));
        av2_append(&w, items, item);
    }
    av2_put(&w, root, "items", items);
    if (returned > used && w.status == BC_OK) {
        char next[110];
        (void)snprintf(next, sizeof(next), "v2p.%s.%s", cursor_hash, last);
        at(&w, root, "next_cursor", next);
    } else
        av2_put(&w, root, "next_cursor", w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
    status = av2_finish(&w, root, "BindingProgressPage", out);
    bc_average_v2_store_bindings_close(context);
    v2pg_plan_free(&empty_plan);
    bc_json_free(&plan);
    bc_json_free(&resource);
    bc_json_free(&candidate);
    bc_json_free(&selector);
    bc_json_free(&pins);
    v2pg_done(&p);
    return status;
}
