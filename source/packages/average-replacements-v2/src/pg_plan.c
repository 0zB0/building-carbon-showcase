#include "pg_internal.h"

typedef struct {
    const char *kind, *id;
    yyjson_val *value;
} SourceEntry;
static int source_compare(const void *left, const void *right) {
    const SourceEntry *a = left, *b = right;
    int order = strcmp(a->kind, b->kind);
    return order ? order : strcmp(a->id, b->id);
}
static SourceEntry *source_index(V2Pg *p, const BcScenarioSources *sources) {
    size_t bytes = 0;
    if (sources->record_count > p->limits.source.max_records ||
        !bc_size_multiply(sources->record_count, sizeof(SourceEntry), &bytes)) {
        (void)v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RECORD_LIMIT");
        return NULL;
    }
    SourceEntry *entries = bc_alloc(p->allocator, bytes ? bytes : 1);
    if (!entries) {
        (void)v2pg_fail(p, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY");
        return NULL;
    }
    for (size_t i = 0; i < sources->record_count; ++i) {
        if (!sources->records[i].definition || !sources->records[i].value ||
            !yyjson_is_str(af(sources->records[i].value, "id"))) {
            bc_free(p->allocator, entries);
            (void)v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_ARGUMENT");
            return NULL;
        }
        entries[i] = (SourceEntry){sources->records[i].definition, as(af(sources->records[i].value, "id")),
                                   sources->records[i].value};
    }
    qsort(entries, sources->record_count, sizeof(*entries), source_compare);
    return entries;
}
static yyjson_val *source_find(SourceEntry *entries, size_t count, const char *kind, const char *id) {
    SourceEntry key = {kind, id, NULL};
    SourceEntry *found = bsearch(&key, entries, count, sizeof(*entries), source_compare);
    return found ? found->value : NULL;
}
BcStatus v2pg_source_selection(V2Pg *p, const BcScenarioSources *sources, BcJson *out) {
    *out = (BcJson){0};
    if (!sources || sources->scenario_revision || !sources->project_revision ||
        !sources->methodology_profile || (!sources->records && sources->record_count))
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_ARGUMENT");
    SourceEntry *entries = source_index(p, sources);
    if (!entries)
        return p->error ? p->error->status : BC_OUT_OF_MEMORY;
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    yyjson_mut_val *selection = ao(&w), *refs = aa(&w);
    av2_put(&w, selection, "project_revision", av2_pin(&w, sources->project_revision));
    av2_put(&w, selection, "methodology_profile_revision", av2_pin(&w, sources->methodology_profile));
    av2_copy(&w, selection, "dataset_revision_refs",
             af(sources->project_revision, "active_dataset_revision_refs"));
    if (yyjson_is_obj(sources->active_model_revision))
        av2_put(&w, selection, "active_model_revision", av2_pin(&w, sources->active_model_revision));
    else
        av2_put(&w, selection, "active_model_revision", w.status == BC_OK ? yyjson_mut_null(w.doc) : NULL);
    PGresult *rows = NULL;
    if (w.status == BC_OK)
        w.status =
            v2pg_query(p,
                       "SELECT record_id::text,content_hash FROM carbon.heads WHERE workspace_id=$1::uuid "
                       "AND project_id=$2::uuid AND namespace='base' AND slot_kind LIKE 'resource.%' "
                       "ORDER BY slot_kind,slot_id LIMIT 257 FOR SHARE",
                       2, (const char *[]){p->workspace, p->project}, &rows);
    if (w.status == BC_OK && PQntuples(rows) > 256)
        w.status = v2pg_fail(p, BC_RESOURCE_LIMIT, "AVERAGE_V2_RESOURCE_LIMIT");
    for (int i = 0; w.status == BC_OK && i < PQntuples(rows); ++i) {
        yyjson_val *resource =
            source_find(entries, sources->record_count, "RevisionedResource", PQgetvalue(rows, i, 0));
        if (!resource || !ai(af(resource, "content_hash"), PQgetvalue(rows, i, 1))) {
            w.status = v2pg_fail(p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
            break;
        }
        yyjson_mut_val *ref = ao(&w);
        av2_copy(&w, ref, "resource_type", af(resource, "resource_type"));
        av2_put(&w, ref, "revision", av2_pin(&w, resource));
        av2_append(&w, refs, ref);
    }
    PQclear(rows);
    av2_put(&w, selection, "resource_revision_refs", refs);
    at(&w, selection, "purpose", "shared_source_plan_preparation");
    av2_seal(&w, selection);
    BcStatus status = av2_finish(&w, selection, "SourceSelection", out);
    bc_free(p->allocator, entries);
    return status;
}
static BcStatus verify_batch(V2Pg *p, yyjson_mut_doc *doc, yyjson_mut_val *wanted, size_t count,
                             yyjson_val *source_plan,bool create_edges) {
    if (!count)
        return BC_OK;
    Av2 w = v2pg_work(p);
    w.doc = doc;
    yyjson_doc *values = av2_imut(&w, wanted);
    BcString raw = {0};
    if (w.status == BC_OK)
        w.status = bc_canonical_encode(p->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(values), "", &raw,
                                       p->error);
    PGresult *rows = NULL;
    if (w.status == BC_OK && source_plan) {
        if(create_edges)w.status = v2pg_query(
            p,
            "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($6::jsonb) AS w(kind text,id "
            "uuid,hash text)),"
            "inserted AS(INSERT INTO "
            "carbon.record_edges(workspace_id,project_id,source_namespace,source_kind,source_id,"
            "source_hash,relation,target_namespace,target_kind,target_id,target_hash) "
            "SELECT $1::uuid,$2::uuid,'base',$3,$4::uuid,$5,'source','base',w.kind,w.id,w.hash FROM wanted w "
            "ON CONFLICT DO NOTHING RETURNING source_id) SELECT 1 FROM inserted",
            6,
            (const char *[]){p->workspace, p->project, BC_AVERAGE_V2_PLAN_KIND, as(af(source_plan, "id")),
                             as(af(source_plan, "content_hash")), raw.data},
            &rows);
        PQclear(rows);
        rows = NULL;
        /* Each captured pin is an exact immutable edge lookup. A flattened
         * join can instead hash the entire 90k-edge source plan for every
         * 200-pin chunk; retain point probes without changing membership. */
        if (w.status == BC_OK)
            w.status = v2pg_query(p,
                                  "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($6::jsonb) "
                                  "AS w(kind text,id uuid,hash text)) "
                                  "SELECT 1 FROM wanted w CROSS JOIN LATERAL(SELECT 1 FROM carbon.record_edges e WHERE "
                                  "e.workspace_id=$1::uuid AND e.project_id=$2::uuid "
                                  "AND e.source_namespace='base' AND e.source_kind=$3 AND "
                                  "e.source_id=$4::uuid AND e.source_hash=$5 "
                                  "AND e.relation='source' AND e.target_namespace='base' AND "
                                  "e.target_kind=w.kind AND e.target_id=w.id "
                                  "AND e.target_hash=w.hash OFFSET 0) matched",
                                  6,
                                  (const char *[]){p->workspace, p->project, BC_AVERAGE_V2_PLAN_KIND,
                                                   as(af(source_plan, "id")),
                                                   as(af(source_plan, "content_hash")), raw.data},
                                  &rows);
        if (w.status == BC_OK && PQntuples(rows) != (int)count)
            w.status = v2pg_fail(p, create_edges?BC_CONFLICT:BC_STORAGE_FAILURE,
                create_edges?"REFERENCE_EDGE_CONFLICT":"AVERAGE_V2_SOURCE_EDGE_MISSING");
        PQclear(rows);
        bc_string_free(&raw);
        yyjson_doc_free(values);
        return w.status;
    }
    char byte_limit[32];
    (void)snprintf(byte_limit, sizeof(byte_limit), "%llu",
                   (unsigned long long)(p->record_bytes < p->limits.max_source_bytes
                                            ? p->limits.max_source_bytes - p->record_bytes
                                            : 0));
    if (w.status == BC_OK)
        w.status = v2pg_query(
            p,
            "WITH wanted AS MATERIALIZED(SELECT * FROM jsonb_to_recordset($3::jsonb) AS w(kind text,id "
            "uuid,hash text)), measured AS MATERIALIZED( "
            "SELECT w.kind,w.id,w.hash,r.raw_bytes,sum(octet_length(r.raw_bytes)) OVER() AS total_bytes "
            "FROM wanted w LEFT JOIN carbon.records r ON "
            "r.workspace_id=$1::uuid AND r.project_id=$2::uuid AND r.namespace='base' AND r.kind=w.kind "
            "AND r.id=w.id AND r.content_hash=w.hash) SELECT kind,id::text,hash,CASE WHEN "
            "total_bytes<=$4::bigint "
            "AND octet_length(raw_bytes)<=16777216 THEN raw_bytes ELSE NULL END FROM measured",
            4, (const char *[]){p->workspace, p->project, raw.data, byte_limit}, &rows);
    if (w.status == BC_OK && PQntuples(rows) != (int)count)
        w.status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_RECORD_MISSING");
    for (int i = 0; w.status == BC_OK && i < PQntuples(rows); ++i) {
        if (PQgetisnull(rows, i, 3) || PQgetlength(rows, i, 3) > 16777216) {
            w.status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_RECORD_MISSING");
            break;
        }
        BcJson value = {0};
        w.status = v2pg_record_bytes(p, (size_t)PQgetlength(rows, i, 3));
        if (w.status == BC_OK)
            w.status = bc_json_parse(p->allocator, PQgetvalue(rows, i, 3), (size_t)PQgetlength(rows, i, 3),
                                     NULL, &value, p->error);
        yyjson_val *record = yyjson_doc_get_root(value.doc);
        char hash[65];
        if (w.status == BC_OK)
            w.status = bc_schema_validate_ex(p->schemas, "base", PQgetvalue(rows, i, 0), record,
                                             BC_CALCULATION_PRIVATE_SCHEMA_STEPS, p->error);
        if (w.status == BC_OK)
            w.status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, record, "record", hash, p->error);
        if (w.status == BC_OK &&
            (strcmp(hash, PQgetvalue(rows, i, 2)) || !ai(af(record, "id"), PQgetvalue(rows, i, 1)) ||
             (af(record, "workspace_id") && !ai(af(record, "workspace_id"), p->workspace)) ||
             (af(record, "project_id") && !ai(af(record, "project_id"), p->project))))
            w.status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_SOURCE_RECORD_INTEGRITY");
        bc_json_free(&value);
    }
    PQclear(rows);
    bc_string_free(&raw);
    yyjson_doc_free(values);
    return w.status;
}
static BcStatus facts_apply(V2Pg *p, yyjson_val *facts, yyjson_val *source_plan,bool create_edges) {
    static const char *const names[][2] = {{"project_revision", "Project"},
                                           {"methodology_profile", "MethodologyProfileRevision"},
                                           {"assessment_scope", "AssessmentScope"},
                                           {"lifecycle_plan", "LifecyclePlan"},
                                           {"active_model_revision", "ModelRevision"},
                                           {"element_revisions", "ElementRevision"},
                                           {"quantity_observations", "QuantityObservation"},
                                           {"factor_observations", "ImpactObservation"},
                                           {"conversions", "ConversionObservation"},
                                           {"mapping_decisions", "MappingDecision"},
                                           {"evidence", "Evidence"},
                                           {"product_revisions", "ProductRevision"},
                                           {"material_uses", "MaterialUseRevision"},
                                           {"application_requirements", "ApplicationRequirementSet"},
                                           {"lifecycle_events", "LifecycleEvent"},
                                           {"review_decisions", "ReviewDecision"},
                                           {"declaration_revisions", "DeclarationRevision"},
                                           {"transport_plans", "TransportPlan"},
                                           {"energy_inputs", "EnergyInput"},
                                           {"water_inputs", "WaterInput"},
                                           {"mapping_rules", "MappingRule"},
                                           {"quantity_selections", "QuantitySelection"},
                                           {"biogenic_stock_records", "BiogenicStockRecord"},
                                           {"dataset_manifests", "DatasetManifest"},
                                           {"resource_revisions", "RevisionedResource"}};
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    yyjson_mut_val *batch = aa(&w);
    size_t used = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names) && w.status == BC_OK; ++i) {
        yyjson_val *field = af(facts, names[i][0]);
        yyjson_arr_iter it = yyjson_arr_iter_with(field);
        yyjson_val *value = yyjson_is_arr(field) ? yyjson_arr_iter_next(&it) : field;
        do {
            if (!yyjson_is_obj(value))
                break;
            if (v2pg_step(p) != BC_OK) {
                w.status = p->error ? p->error->status : BC_RESOURCE_LIMIT;
                break;
            }
            char hash[65];
            av2_digest(&w, value, hash);
            yyjson_mut_val *pin = ao(&w);
            at(&w, pin, "kind", names[i][1]);
            av2_copy(&w, pin, "id", af(value, "id"));
            if (w.status == BC_OK)
                at(&w, pin, "hash", hash);
            av2_append(&w, batch, pin);
            ++used;
            if (used == 200 && w.status == BC_OK) {
                w.status = verify_batch(p, w.doc, batch, used, source_plan,create_edges);
                if (w.status == BC_OK) {
                    yyjson_mut_doc_free(w.doc);
                    w.doc = NULL;
                    av2_begin(&w, p->error);
                    batch = aa(&w);
                    used = 0;
                }
            }
            value = yyjson_is_arr(field) ? yyjson_arr_iter_next(&it) : NULL;
        } while (value && w.status == BC_OK);
    }
    if (w.status == BC_OK)
        w.status = verify_batch(p, w.doc, batch, used, source_plan,create_edges);
    yyjson_mut_doc_free(w.doc);
    return w.status;
}
BcStatus v2pg_facts_records(V2Pg *p, yyjson_val *facts) {
    return facts_apply(p, facts, NULL,false);
}
BcStatus v2pg_facts_links(V2Pg *p, yyjson_val *source_plan, yyjson_val *facts) {
    return facts_apply(p, facts, source_plan,true);
}
BcStatus v2pg_facts_edges(V2Pg *p,yyjson_val *source_plan,yyjson_val *facts) {
    return facts_apply(p,facts,source_plan,false);
}
static BcStatus summary(V2Pg *p, yyjson_val *index, BcJson *out) {
    Av2 w = v2pg_work(p);
    av2_begin(&w, p->error);
    yyjson_mut_val *value = ao(&w);
    av2_copy(&w, value, "workspace_id", af(index, "workspace_id"));
    av2_copy(&w, value, "project_id", af(index, "project_id"));
    av2_put(&w, value, "source_plan_revision", av2_pin(&w, index));
    yyjson_val *selection = af(index, "source_selection");
    av2_copy(&w, value, "project_revision", af(selection, "project_revision"));
    av2_copy(&w, value, "methodology_profile_revision", af(selection, "methodology_profile_revision"));
    yyjson_arr_iter it = yyjson_arr_iter_with(af(selection, "resource_revision_refs"));
    yyjson_val *ref, *life = NULL;
    while ((ref = yyjson_arr_iter_next(&it)))
        if (ai(af(ref, "resource_type"), "lifecycle_plan")) {
            if (life)
                (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_RESOURCE_AMBIGUOUS",
                               "Source plan has multiple lifecycle resources");
            life = af(ref, "revision");
        }
    if (!life)
        (void)av2_fail(&w, BC_STORAGE_FAILURE, "AVERAGE_V2_RESOURCE_REQUIRED",
                       "Source plan has no exact lifecycle resource");
    av2_copy(&w, value, "lifecycle_resource_revision", life);
    const char *keys[] = {"record_count", "material_count", "service_life_count"};
    for (size_t i = 0; i < 3; ++i)
        av2_copy(&w, value, keys[i], af(index, keys[i]));
    av2_copy(&w, value, "prepared_at", af(index, "created_at"));
    ab(&w, value, "no_carbon_snapshot", true);
    at(&w, value, "scope", "factual_selected_source_preparation_not_numeric_approval");
    ab(&w, value, "normative", false);
    return av2_finish(&w, value, "SourcePlanSummary", out);
}
BcStatus bc_average_v2_store_plan_prepare(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                          const char *project, const BcScenarioSources *sources,
                                          yyjson_val *request, const BcAverageV2PlanMetadata *metadata,
                                          const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!sources || !request || !metadata || !metadata->facts_id || !metadata->source_plan_id ||
        !metadata->artifact_id || !metadata->created_at || !metadata->created_by || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "Exact plan inputs are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_EDITOR, error);
    if (status != BC_OK)
        return status;
    Av2 check = v2pg_work(&p);
    av2_schema(&check, "average_v2_rt", "SourcePlanPrepareRequest", request);
    status = check.status;
    if (status == BC_OK && (!ap(af(request, "project_revision"), sources->project_revision) ||
                            !ap(af(request, "methodology_profile_revision"), sources->methodology_profile)))
        status = v2pg_fail(&p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
    BcJson selection = {0}, facts = {0}, index = {0};
    BcScenarioSourcePlanV2 *native = NULL;
    if (status == BC_OK)
        status = v2pg_source_selection(&p, sources, &selection);
    if (status == BC_OK) {
        bool found = false;
        yyjson_arr_iter it =
            yyjson_arr_iter_with(af(yyjson_doc_get_root(selection.doc), "resource_revision_refs"));
        yyjson_val *ref;
        while ((ref = yyjson_arr_iter_next(&it)))
            found |= ai(af(ref, "resource_type"), "lifecycle_plan") &&
                     ae(af(ref, "revision"), af(request, "lifecycle_resource_revision"));
        if (!found)
            status = v2pg_fail(&p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
    }
    if (status == BC_OK)
        status = v2pg_artifacts(&p, sources->source_artifacts);
    BcScenarioMetadata sm = {metadata->facts_id, metadata->created_at, metadata->created_by,
                             BC_AVERAGE_V2_SOURCE_ENGINE};
    if (status == BC_OK)
        status = bc_scenario_source_plan_v2_create(store->allocator, schemas, sources,
                                                   yyjson_doc_get_root(selection.doc), &sm, &p.limits.source,
                                                   &native, &facts, error);
    if (status == BC_OK)
        status = v2pg_facts_records(&p, yyjson_doc_get_root(facts.doc));
    BcArtifactStore owner_files = *files;
    owner_files.allocator = store->allocator;
    BcAverageV2Metadata im = {metadata->source_plan_id, metadata->created_at, metadata->created_by};
    if (status == BC_OK)
        status = bc_average_v2_source_store_write(&owner_files, schemas, yyjson_doc_get_root(facts.doc),
                                                  metadata->artifact_id, &im, &p.limits.pure, &index, error);
    yyjson_val *value = yyjson_doc_get_root(index.doc);
    if (status == BC_OK)
        status =
            v2pg_artifact_publish(&p, af(value, "facts_document"), as(af(sources->project_revision, "id")));
    if (status == BC_OK)
        status = v2pg_put(&p, BC_AVERAGE_V2_PLAN_KIND, value);
    if (status == BC_OK)
        status = v2pg_facts_links(&p, value, yyjson_doc_get_root(facts.doc));
    if (status == BC_OK)
        status = v2pg_link(&p, BC_AVERAGE_V2_PLAN_KIND, value, "prepared_project", "Project",
                           sources->project_revision);
    if (status == BC_OK)
        status = summary(&p, value, out);
    bc_scenario_source_plan_v2_free(native);
    bc_json_free(&selection);
    bc_json_free(&facts);
    bc_json_free(&index);
    return status;
}
BcStatus bc_average_v2_store_plan_summary(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                          const char *project, const BcRecordRef *ref,
                                          const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!ref || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "Exact plan reference is required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    V2Plan plan = {0};
    status = v2pg_plan_open(&p, ref, &plan);
    if (status == BC_OK)
        status = summary(&p, yyjson_doc_get_root(plan.index.doc), out);
    v2pg_plan_free(&plan);
    return status;
}
