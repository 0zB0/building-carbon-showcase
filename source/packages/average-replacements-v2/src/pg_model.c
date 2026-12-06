#include "pg_internal.h"

static BcStatus group_candidate(V2Pg *p, V2Plan *plan, yyjson_val *key, V2Candidate *existing, bool *found) {
    *found = false;
    yyjson_val *index = yyjson_doc_get_root(plan->index.doc);
    const char *hash = as(af(key, "content_hash"));
    char relation[100];
    (void)snprintf(relation, sizeof(relation), "factor_model.%s", hash);
    PGresult *rows = NULL;
    BcStatus status =
        v2pg_query(p,
                   "SELECT "
                   "pg_advisory_xact_lock(hashtextextended('carbon.average.model.v2:'||$1||':'||$2||':'||$3||"
                   "':'||$4,1840914))::text",
                   4, (const char *[]){p->workspace, p->project, as(af(index, "id")), hash}, &rows);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = v2pg_query(p,
                            "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE "
                            "workspace_id=$1::uuid AND project_id=$2::uuid "
                            "AND source_namespace='base' AND source_kind=$3 AND source_id=$4::uuid AND "
                            "source_hash=$5 AND relation=$6 "
                            "AND target_namespace='base' AND target_kind=$7 ORDER BY target_id LIMIT 2",
                            7,
                            (const char *[]){p->workspace, p->project, BC_AVERAGE_V2_PLAN_KIND,
                                             as(af(index, "id")), as(af(index, "content_hash")), relation,
                                             BC_AVERAGE_V2_CANDIDATE_KIND},
                            &rows);
    if (status == BC_OK && PQntuples(rows) > 1)
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_GROUP_AMBIGUOUS");
    if (status == BC_OK && PQntuples(rows) == 1) {
        BcRecordRef ref = {"base", BC_AVERAGE_V2_CANDIDATE_KIND, PQgetvalue(rows, 0, 0),
                           PQgetvalue(rows, 0, 1), "record"};
        status = v2pg_candidate_open_shared(p, &ref, plan, existing);
        if (status == BC_OK &&
            !ae(key, af(af(yyjson_doc_get_root(existing->candidate.doc), "model"), "formula_key")))
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_GROUP_KEY");
        *found = status == BC_OK;
    }
    PQclear(rows);
    return status;
}

void v2pg_candidate_free(V2Candidate *value) {
    bc_json_free(&value->candidate);
    bc_json_free(&value->anchor);
    bc_json_free(&value->witness);
    bc_json_free(&value->model);
    if (!value->plan_borrowed)
        v2pg_plan_free(&value->plan);
    memset(value, 0, sizeof(*value));
}
BcStatus v2pg_candidate_open_shared(V2Pg *p, const BcRecordRef *ref, V2Plan *shared, V2Candidate *out) {
    memset(out, 0, sizeof(*out));
    if (strcmp(ref->namespace_name, "base") || strcmp(ref->kind, BC_AVERAGE_V2_CANDIDATE_KIND))
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_CANDIDATE_REFERENCE");
    BcStatus status = v2pg_get(p, ref, &out->candidate);
    yyjson_val *candidate = yyjson_doc_get_root(out->candidate.doc), *model = af(candidate, "model");
    BcRecordRef model_ref = v2pg_ref(BC_AVERAGE_V2_MODEL_KIND, model),
                plan_ref = v2pg_pin_ref(BC_AVERAGE_V2_PLAN_KIND, af(model, "source_plan_revision")),
                anchor_ref =
                    v2pg_pin_ref(BC_AVERAGE_V2_ANCHOR_KIND, af(model, "representative_anchor_revision")),
                witness_ref = v2pg_pin_ref(BC_AVERAGE_V2_WITNESS_KIND,
                                           af(model, "representative_rsl_witness_revision"));
    if (status == BC_OK)
        status = v2pg_get(p, &model_ref, &out->model);
    if (status == BC_OK && !ae(model, yyjson_doc_get_root(out->model.doc)))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_MODEL_INTEGRITY");
    if (status == BC_OK && shared) {
        if (!ap(af(model, "source_plan_revision"), yyjson_doc_get_root(shared->index.doc)))
            status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_PLAN_REFERENCE");
        else {
            out->plan = *shared;
            out->plan_borrowed = true;
        }
    } else if (status == BC_OK)
        status = v2pg_plan_open(p, &plan_ref, &out->plan);
    if (status == BC_OK)
        status = v2pg_get(p, &anchor_ref, &out->anchor);
    if (status == BC_OK)
        status = v2pg_get(p, &witness_ref, &out->witness);
    if (status == BC_OK)
        status = v2pg_native_anchor(p, &out->plan, yyjson_doc_get_root(out->anchor.doc));
    if (status == BC_OK)
        status =
            bc_average_v2_validate_candidate(out->plan.pure, candidate, yyjson_doc_get_root(out->anchor.doc),
                                             yyjson_doc_get_root(out->witness.doc), p->error);
    if (status == BC_OK)
        status = v2pg_artifact(p, af(candidate, "source_document"), true);
    /* The private proposal references a real generated Evidence row, without
     * publishing Product/Declaration/Impact or manufacturing a human review. */
    BcJson evidence = {0};
    BcRecordRef evidence_ref = v2pg_ref("Evidence", af(candidate, "source_evidence"));
    if (status == BC_OK)
        status = v2pg_get(p, &evidence_ref, &evidence);
    if (status == BC_OK && !ae(yyjson_doc_get_root(evidence.doc), af(candidate, "source_evidence")))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_EVIDENCE_INTEGRITY");
    bc_json_free(&evidence);
    if (status != BC_OK)
        v2pg_candidate_free(out);
    return status;
}
BcStatus v2pg_candidate_open(V2Pg *p, const BcRecordRef *ref, V2Candidate *out) {
    return v2pg_candidate_open_shared(p, ref, NULL, out);
}
BcStatus v2pg_current(V2Pg *p, const BcScenarioSources *current, yyjson_val *request, V2Plan *plan,
                      yyjson_val *material_ref, yyjson_val *factor_ref, yyjson_val *quantity_ref) {
    if (!current || !current->project_revision || !current->methodology_profile)
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_ARGUMENT");
    yyjson_val *facts = yyjson_doc_get_root(plan->facts.doc), *original = af(facts, "project_revision");
    if (!ap(af(request, "project_revision"), current->project_revision) ||
        !ap(af(af(facts, "source_selection"), "methodology_profile_revision"),
            current->methodology_profile) ||
        !ae(af(original, "reference_period"), af(current->project_revision, "reference_period")) ||
        !ae(af(original, "assessment_start_year"), af(current->project_revision, "assessment_start_year")))
        return v2pg_fail(p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
    BcStatus status = BC_OK;
    if (!p->current_native) {
        status = v2pg_source_selection(p, current, &p->current_selection);
        if (status == BC_OK)
            status = v2pg_artifacts(p, current->source_artifacts);
        if (status == BC_OK)
            status = v2pg_adoption(p, current->records, current->record_count, current->source_artifacts);
        if (status == BC_OK)
            status = bc_scenario_source_context_v2_create(p->allocator, p->schemas, current,
                                                          yyjson_doc_get_root(p->current_selection.doc),
                                                          &p->limits.source, &p->current_native, p->error);
        if (status == BC_OK)
            p->current_sources = current;
    } else if (p->current_sources != current)
        status = v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_SOURCE_CONTEXT_CHANGED");
    BcJson install = {0};
    if (status == BC_OK)
        status = bc_scenario_source_context_v2_install(p->current_native, material_ref, factor_ref, &install,
                                                       p->error);
    yyjson_val *selected = yyjson_doc_get_root(install.doc);
    if (status == BC_OK && (!ae(af(selected, "material_use_revision"), material_ref) ||
                            !ap(af(selected, "lifecycle_plan_revision"), af(facts, "lifecycle_plan")) ||
                            (quantity_ref && !ae(af(selected, "quantity_revision"), quantity_ref))))
        status = v2pg_fail(p, BC_CONFLICT, "AVERAGE_V2_CURRENT_SOURCE_CHANGED");
    bc_json_free(&install);
    return status;
}
BcStatus bc_average_v2_store_model_prepare(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                           const char *project, const BcScenarioSources *current,
                                           yyjson_val *request, const BcAverageV2CandidateMetadata *metadata,
                                           const BcAverageV2StoreLimits *limits, BcJson *out,
                                           BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!request || !metadata || !metadata->model_id || !metadata->created_at || !metadata->created_by ||
        !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "Exact source/model request is required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_EDITOR, error);
    if (status != BC_OK)
        return status;
    Av2 check = v2pg_work(&p);
    av2_schema(&check, "average_v2_rt", "ModelPrepareRequest", request);
    status = check.status;
    V2Plan plan = {0};
    BcRecordRef plan_ref = v2pg_pin_ref(BC_AVERAGE_V2_PLAN_KIND, af(request, "source_plan_revision"));
    if (status == BC_OK)
        status = v2pg_plan_open(&p, &plan_ref, &plan);
    char anchor_id[37], witness_id[37];
    if (status == BC_OK)
        status = v2pg_uuid(&p, "source-anchor", metadata->model_id, af(request, "material_use_revision"),
                           anchor_id);
    if (status == BC_OK)
        status = v2pg_uuid(&p, "rsl-witness", metadata->model_id, af(request, "material_use_revision"),
                           witness_id);
    BcJson anchor = {0}, witness = {0}, candidate = {0}, key = {0};
    V2Candidate existing = {0};
    bool found = false;
    BcString model_bytes = {0};
    BcScenarioMetadata am = {anchor_id, metadata->created_at, metadata->created_by, BC_AVERAGE_V2_ENGINE};
    if (status == BC_OK)
        status = bc_scenario_source_plan_v2_anchor(
            plan.native, yyjson_doc_get_root(plan.index.doc), af(request, "material_use_revision"),
            af(request, "original_factor_revision"), &am, &anchor, error);
    BcAverageV2Metadata wm = {witness_id, metadata->created_at, metadata->created_by};
    if (status == BC_OK)
        status =
            bc_average_v2_rsl_witness(plan.pure, af(request, "material_use_revision"), &wm, &witness, error);
    if (status == BC_OK)
        status = v2pg_current(&p, current, request, &plan, af(request, "material_use_revision"),
                              af(request, "original_factor_revision"),
                              af(yyjson_doc_get_root(anchor.doc), "quantity_revision"));
    if (status == BC_OK)
        status = v2pg_witness_current(&p, yyjson_doc_get_root(witness.doc));
    if (status == BC_OK)
        status = bc_average_v2_formula_key(plan.pure, yyjson_doc_get_root(anchor.doc),
                                           yyjson_doc_get_root(witness.doc), as(af(request, "report_set_id")),
                                           &key, error);
    if (status == BC_OK)
        status = group_candidate(&p, &plan, yyjson_doc_get_root(key.doc), &existing, &found);
    if (status == BC_OK && !found)
        status = bc_average_v2_prepare(plan.pure, yyjson_doc_get_root(anchor.doc),
                                       yyjson_doc_get_root(witness.doc), as(af(request, "report_set_id")),
                                       metadata, &candidate, &model_bytes, error);
    BcArtifact stored = {0};
    if (status == BC_OK && !found)
        status = bc_artifact_put(files, model_bytes.data, model_bytes.len, &stored, error);
    yyjson_val *value = yyjson_doc_get_root(candidate.doc), *document = af(value, "source_document");
    if (status == BC_OK && !found &&
        (!ai(af(document, "sha256"), stored.sha256) || stored.byte_length != model_bytes.len))
        status = v2pg_fail(&p, BC_STORAGE_FAILURE, "AVERAGE_V2_MODEL_ARTIFACT_INTEGRITY");
    if (status == BC_OK && !found)
        status = v2pg_artifact_publish(&p, document, as(af(current->project_revision, "id")));
    const char *kinds[] = {BC_AVERAGE_V2_ANCHOR_KIND, BC_AVERAGE_V2_WITNESS_KIND, BC_AVERAGE_V2_MODEL_KIND,
                           "Evidence", BC_AVERAGE_V2_CANDIDATE_KIND};
    yyjson_val *records[] = {yyjson_doc_get_root(anchor.doc), yyjson_doc_get_root(witness.doc),
                             af(value, "model"), af(value, "source_evidence"), value};
    for (size_t i = 0; i < 5 && status == BC_OK && !found; ++i)
        status = v2pg_put(&p, kinds[i], records[i]);
    for (size_t i = 0; i < 4 && status == BC_OK && !found; ++i)
        status = v2pg_link(&p, BC_AVERAGE_V2_CANDIDATE_KIND, value, "native_proof", kinds[i], records[i]);
    if (status == BC_OK && !found)
        status = v2pg_link(&p, BC_AVERAGE_V2_MODEL_KIND, af(value, "model"), "source_plan",
                           BC_AVERAGE_V2_PLAN_KIND, yyjson_doc_get_root(plan.index.doc));
    if (status == BC_OK && !found) {
        char relation[100];
        (void)snprintf(relation, sizeof(relation), "factor_model.%s",
                       as(af(yyjson_doc_get_root(key.doc), "content_hash")));
        status = v2pg_link(&p, BC_AVERAGE_V2_PLAN_KIND, yyjson_doc_get_root(plan.index.doc), relation,
                           BC_AVERAGE_V2_CANDIDATE_KIND, value);
    }
    if (status == BC_OK) {
        if (found) {
            *out = existing.candidate;
            existing.candidate = (BcJson){0};
        } else {
            *out = candidate;
            candidate = (BcJson){0};
        }
    }
    bc_json_free(&anchor);
    bc_json_free(&witness);
    bc_json_free(&candidate);
    bc_string_free(&model_bytes);
    bc_json_free(&key);
    v2pg_candidate_free(&existing);
    v2pg_done(&p);
    v2pg_plan_free(&plan);
    return status;
}
BcStatus bc_average_v2_store_candidate_read(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                            const char *project, const BcRecordRef *ref,
                                            const BcAverageV2StoreLimits *limits, BcJson *out,
                                            BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!ref || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_STORE_ARGUMENT", "",
                        "Exact candidate reference is required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_READ, error);
    if (status != BC_OK)
        return status;
    V2Candidate candidate = {0};
    status = v2pg_candidate_open(&p, ref, &candidate);
    if (status == BC_OK) {
        *out = candidate.candidate;
        candidate.candidate = (BcJson){0};
    }
    v2pg_candidate_free(&candidate);
    v2pg_done(&p);
    return status;
}
