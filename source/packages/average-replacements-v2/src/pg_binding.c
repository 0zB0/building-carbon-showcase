#include "pg_internal.h"

BcStatus v2pg_adopted(V2Pg *p, const char *kind, yyjson_val *pin, yyjson_val **out) {
    *out = NULL;
    Av2 w = v2pg_work(p);
    Av2Entry *entry = av2_lookup(&w, p->adoption->entries, p->adoption->count, kind, pin);
    if (entry)
        *out = entry->value;
    return w.status;
}
static int hash_compare(const void *left, const void *right) {
    return strcmp(((const Av2Entry *)left)->hash, ((const Av2Entry *)right)->hash);
}
BcStatus v2pg_binding_dependencies(V2Pg *p, yyjson_val *binding, yyjson_val *subject) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(subject, "dependency_hashes"));
    yyjson_val *hash;
    BcStatus status = BC_OK;
    BcRecordRef owner = v2pg_ref(BC_AVERAGE_V2_BINDING_KIND, binding);
    while (status == BC_OK && (hash = yyjson_arr_iter_next(&it))) {
        status = v2pg_step(p);
        Av2Entry key = {0};
        (void)snprintf(key.hash, sizeof(key.hash), "%s", as(hash));
        Av2Entry *entry = bsearch(&key, p->current_records, p->current_record_count,
                                  sizeof(*p->current_records), hash_compare);
        if (entry && status == BC_OK) {
            BcRecordRef target = {"base", entry->definition, entry->id, entry->hash, "record"};
            status = bc_store_link(p->store, p->project, &owner, "source", &target, p->error);
        }
        /* Registry constants and original artifact byte hashes are not
         * individually invented carbon.records. The authoritative shared
         * review recipe has already checked their complete exact closure. */
    }
    return status;
}
BcStatus v2pg_binding_owner(V2Pg *p, yyjson_val *binding, bool reserve) {
    if (reserve && (p->captured || !p->store))
        return v2pg_fail(p, BC_INVALID_INPUT, "AVERAGE_V2_READ_ONLY_CONTEXT");
    yyjson_val *selection = af(binding, "selection"),
               *resource = af(selection, "lifecycle_resource_revision"),
               *material = af(selection, "material_use_revision");
    char relation[100];
    (void)snprintf(relation, sizeof(relation), "average_v2_binding.%s", as(af(material, "id")));
    PGresult *rows = NULL;
    BcStatus status = BC_OK;
    if (reserve)
        status = v2pg_query(
            p,
            "SELECT "
            "pg_advisory_xact_lock(hashtextextended('carbon.average.binding.v2:'||$1||':'||$2||':'||$3||':'||"
            "$4,1840913))::text",
            4, (const char *[]){p->workspace, p->project, as(af(resource, "id")), as(af(material, "id"))},
            &rows);
    PQclear(rows);
    rows = NULL;
    if (status == BC_OK)
        status = v2pg_query(
            p,
            "SELECT target_id::text,target_hash FROM carbon.record_edges WHERE workspace_id=$1::uuid "
            "AND project_id=$2::uuid AND source_namespace='base' AND source_kind='RevisionedResource' "
            "AND source_id=$3::uuid AND source_hash=$4 AND relation=$5 AND target_namespace='base' "
            "AND target_kind=$6 ORDER BY target_id LIMIT 2",
            6,
            (const char *[]){p->workspace, p->project, as(af(resource, "id")),
                             as(af(resource, "content_hash")), relation, BC_AVERAGE_V2_BINDING_KIND},
            &rows);
    if (status == BC_OK && (PQntuples(rows) > 1 || (!reserve && PQntuples(rows) != 1)))
        status = v2pg_fail(p, BC_STORAGE_FAILURE, "AVERAGE_V2_BINDING_OWNER_EDGE");
    if (status == BC_OK && PQntuples(rows) == 1 &&
        (!ai(af(binding, "id"), PQgetvalue(rows, 0, 0)) ||
         !ai(af(binding, "content_hash"), PQgetvalue(rows, 0, 1))))
        status = v2pg_fail(p, BC_CONFLICT, "AVERAGE_V2_MATERIAL_ALREADY_BOUND");
    PQclear(rows);
    return status;
}
static BcStatus binding_save(V2Pg *p, yyjson_val *binding, yyjson_val *anchor, yyjson_val *witness,
                             V2Candidate *candidate) {
    BcStatus status = v2pg_binding_owner(p, binding, true);
    if (status == BC_OK)
        status = v2pg_put(p, BC_AVERAGE_V2_ANCHOR_KIND, anchor);
    if (status == BC_OK)
        status = v2pg_put(p, BC_AVERAGE_V2_WITNESS_KIND, witness);
    if (status == BC_OK)
        status = v2pg_put(p, BC_AVERAGE_V2_BINDING_KIND, binding);
    const char *proof_kinds[] = {BC_AVERAGE_V2_PLAN_KIND, BC_AVERAGE_V2_ANCHOR_KIND,
                                 BC_AVERAGE_V2_WITNESS_KIND, BC_AVERAGE_V2_CANDIDATE_KIND};
    yyjson_val *proofs[] = {yyjson_doc_get_root(candidate->plan.index.doc), anchor, witness,
                            yyjson_doc_get_root(candidate->candidate.doc)};
    for (size_t i = 0; i < 4 && status == BC_OK; ++i)
        status = v2pg_link(p, BC_AVERAGE_V2_BINDING_KIND, binding, "native_proof", proof_kinds[i], proofs[i]);
    yyjson_val *selection = af(binding, "selection");
    const char *const fields[] = {"methodology_profile_revision",
                                  "lifecycle_resource_revision",
                                  "lifecycle_plan_revision",
                                  "material_use_revision",
                                  "quantity_revision",
                                  "product_revision",
                                  "mapping_revision",
                                  "impact_revision",
                                  "declaration_revision",
                                  "evidence_revision"};
    const char *const kinds[] = {"MethodologyProfileRevision",
                                 "RevisionedResource",
                                 "LifecyclePlan",
                                 "MaterialUseRevision",
                                 "QuantityObservation",
                                 "ProductRevision",
                                 "MappingDecision",
                                 "ImpactObservation",
                                 "DeclarationRevision",
                                 "Evidence"};
    BcRecordRef owner = v2pg_ref(BC_AVERAGE_V2_BINDING_KIND, binding);
    for (size_t i = 0; i < 10 && status == BC_OK; ++i) {
        BcRecordRef target = v2pg_pin_ref(kinds[i], af(selection, fields[i]));
        status = bc_store_link(p->store, p->project, &owner, "source", &target, p->error);
    }
    yyjson_arr_iter it = yyjson_arr_iter_with(af(binding, "review_decision_refs"));
    yyjson_val *pin;
    while (status == BC_OK && (pin = yyjson_arr_iter_next(&it))) {
        yyjson_val *review = NULL;
        status = v2pg_adopted(p, "ReviewDecision", pin, &review);
        if (status == BC_OK)
            status = v2pg_link(p, BC_AVERAGE_V2_BINDING_KIND, binding, "source", "ReviewDecision", review);
        if (status == BC_OK)
            status = v2pg_binding_dependencies(p, binding, review);
    }
    yyjson_val *mapping = NULL;
    if (status == BC_OK)
        status = v2pg_adopted(p, "MappingDecision", af(selection, "mapping_revision"), &mapping);
    if (status == BC_OK) {
        BcRecordRef rule = v2pg_pin_ref("MappingRule", af(mapping, "mapping_rule_revision"));
        status = bc_store_link(p->store, p->project, &owner, "source", &rule, p->error);
    }
    if (status == BC_OK) {
        char relation[100];
        (void)snprintf(relation, sizeof(relation), "average_v2_binding.%s",
                       as(af(af(selection, "material_use_revision"), "id")));
        BcRecordRef resource =
            v2pg_pin_ref("RevisionedResource", af(selection, "lifecycle_resource_revision"));
        status = bc_store_link(p->store, p->project, &resource, relation, &owner, p->error);
    }
    return status;
}
static BcStatus binding_reviews(V2Pg *p, Av2 *w, yyjson_mut_val *root, yyjson_val *common, yyjson_val *item) {
    const char *fields[] = {"evidence_revision", "impact_revision", "mapping_revision"};
    const char *kinds[] = {"Evidence", "ImpactObservation", "MappingDecision"};
    const char *scopes[] = {"evidence_anchor", "impact_value", "mapping"};
    const char *types[] = {"evidence_anchor", "impact_observation", "mapping_decision"};
    yyjson_mut_val *refs = aa(w);
    BcStatus status = w->status;
    for (size_t i = 0; i < 3 && status == BC_OK; ++i) {
        yyjson_val *subject = NULL, *review = NULL;
        status = v2pg_adopted(p, kinds[i], af(i == 2 ? item : common, fields[i]), &subject);
        if (status == BC_OK)
            status = v2pg_approval(p, kinds[i], subject, scopes[i], types[i], true, &review);
        if (status == BC_OK) {
            char hash[65];
            status = bc_canonical_digest(p->allocator, BC_CANONICAL_BASE, review, "record", hash, p->error);
            yyjson_mut_val *pin = ao(w);
            av2_copy(w, pin, "id", af(review, "id"));
            if (status == BC_OK)
                at(w, pin, "content_hash", hash);
            av2_append(w, refs, pin);
        }
    }
    av2_put(w, root, "review_decision_refs", refs);
    return status == BC_OK ? w->status : status;
}
BcStatus bc_average_v2_store_bind_batch(BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files,
                                        const char *project, const BcScenarioSources *current,
                                        yyjson_val *request, const BcAverageV2BatchMetadata *metadata,
                                        const BcAverageV2StoreLimits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!out || !request || !current || !metadata || !metadata->id || !metadata->created_at ||
        !metadata->created_by)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_BATCH_ARGUMENT", "",
                        "Exact current batch and publication metadata are required");
    V2Pg p;
    BcStatus status = v2pg_start(&p, store, schemas, files, project, limits, BC_ROLE_EDITOR, error);
    if (status == BC_OK)
        status = bc_store_require_role(store, BC_ROLE_REVIEWER, error);
    if (status != BC_OK)
        return status;
    Av2 check = v2pg_work(&p);
    av2_schema(&check, "average_v2_rt", "BindBatchRequest", request);
    status = check.status;
    if (status == BC_OK && yyjson_arr_size(af(request, "items")) > p.limits.max_batch_items)
        status = v2pg_fail(&p, BC_RESOURCE_LIMIT, "AVERAGE_V2_BATCH_LIMIT");
    V2Candidate candidate = {0};
    BcRecordRef ref = v2pg_pin_ref(BC_AVERAGE_V2_CANDIDATE_KIND, af(request, "candidate_revision"));
    if (status == BC_OK)
        status = v2pg_candidate_open(&p, &ref, &candidate);
    yyjson_val *common = af(request, "common_selection"),
               *proposal = yyjson_doc_get_root(candidate.candidate.doc),
               *source_plan = yyjson_doc_get_root(candidate.plan.index.doc), *model = af(proposal, "model");
    if (status == BC_OK && !ap(af(request, "source_plan_revision"), source_plan))
        status = v2pg_fail(&p, BC_INVALID_INPUT, "AVERAGE_V2_BINDING_PIN");
    if (status == BC_OK)
        status = v2pg_head(&p, "resource.lifecycle_plan", project, "RevisionedResource",
                           af(common, "lifecycle_resource_revision"));
    Av2 receipt = v2pg_work(&p);
    av2_begin(&receipt, error);
    receipt.status = status == BC_OK ? receipt.status : status;
    yyjson_mut_val *root = ao(&receipt), *results = aa(&receipt);
    BcAverageV2Metadata rm = {metadata->id, metadata->created_at, metadata->created_by};
    av2_meta(&receipt, root, yyjson_doc_get_root(candidate.plan.facts.doc), &rm);
    av2_copy(&receipt, root, "source_plan_revision", af(request, "source_plan_revision"));
    av2_copy(&receipt, root, "candidate_revision", af(request, "candidate_revision"));
    av2_copy(&receipt, root, "lifecycle_resource_revision", af(common, "lifecycle_resource_revision"));
    an(&receipt, root, "selected_count", yyjson_arr_size(af(request, "items")));
    at(&receipt, root, "scope", "exact_resource_material_batch_not_project_completion_claim");
    ab(&receipt, root, "normative", false);
    yyjson_arr_iter it = yyjson_arr_iter_with(af(request, "items"));
    yyjson_val *item;
    size_t used = 0;
    const char *seen[200];
    while (receipt.status == BC_OK && (item = yyjson_arr_iter_next(&it))) {
        const char *material_id = as(af(af(item, "material_use_revision"), "id"));
        for (size_t i = 0; i < used; ++i)
            if (!strcmp(seen[i], material_id))
                (void)av2_fail(&receipt, BC_INVALID_INPUT, "AVERAGE_V2_DUPLICATE_MATERIAL",
                               "A batch may bind each exact material once");
        if (receipt.status != BC_OK)
            break;
        seen[used++] = material_id;
        char anchor_id[37], witness_id[37], binding_id[37];
        receipt.status =
            v2pg_uuid(&p, "source-anchor", metadata->id, af(item, "material_use_revision"), anchor_id);
        if (receipt.status == BC_OK)
            receipt.status =
                v2pg_uuid(&p, "rsl-witness", metadata->id, af(item, "material_use_revision"), witness_id);
        if (receipt.status == BC_OK)
            receipt.status =
                v2pg_uuid(&p, "binding", metadata->id, af(item, "material_use_revision"), binding_id);
        BcJson anchor = {0}, witness = {0}, binding = {0};
        BcScenarioMetadata am = {anchor_id, metadata->created_at, metadata->created_by, BC_AVERAGE_V2_ENGINE};
        BcAverageV2Metadata wm = {witness_id, metadata->created_at, metadata->created_by};
        yyjson_val *factor = af(af(model, "formula_key"), "original_factor_revision");
        if (receipt.status == BC_OK)
            receipt.status = bc_scenario_source_plan_v2_anchor(candidate.plan.native, source_plan,
                                                               af(item, "material_use_revision"), factor, &am,
                                                               &anchor, error);
        if (receipt.status == BC_OK)
            receipt.status = bc_average_v2_rsl_witness(candidate.plan.pure, af(item, "material_use_revision"),
                                                       &wm, &witness, error);
        if (receipt.status == BC_OK)
            receipt.status =
                v2pg_current(&p, current, request, &candidate.plan, af(item, "material_use_revision"), factor,
                             af(item, "quantity_revision"));
        if (receipt.status == BC_OK)
            receipt.status = v2pg_witness_current(&p, yyjson_doc_get_root(witness.doc));
        if (receipt.status == BC_OK)
            receipt.status =
                v2pg_head(&p, "mapping", material_id, "MappingDecision", af(item, "mapping_revision"));
        Av2 w = v2pg_work(&p);
        av2_begin(&w, error);
        w.status = receipt.status == BC_OK ? w.status : receipt.status;
        yyjson_mut_val *value = ao(&w), *selection = ac(&w, common);
        BcAverageV2Metadata bm = {binding_id, metadata->created_at, metadata->created_by};
        av2_meta(&w, value, yyjson_doc_get_root(candidate.plan.facts.doc), &bm);
        at(&w, value, "contract_version", "0.2.0");
        av2_put(&w, value, "source_plan_revision", av2_pin(&w, source_plan));
        av2_put(&w, value, "source_anchor_revision", av2_pin(&w, yyjson_doc_get_root(anchor.doc)));
        av2_put(&w, value, "rsl_witness_revision", av2_pin(&w, yyjson_doc_get_root(witness.doc)));
        av2_put(&w, value, "candidate_revision", av2_pin(&w, proposal));
        av2_put(&w, value, "factor_model_revision", av2_pin(&w, model));
        av2_copy(&w, value, "formula_key_hash", af(af(model, "formula_key"), "content_hash"));
        const char *fields[] = {"material_use_revision", "quantity_revision", "mapping_revision"};
        for (size_t i = 0; i < 3; ++i)
            av2_copy(&w, selection, fields[i], af(item, fields[i]));
        av2_put(&w, value, "selection", selection);
        if (w.status == BC_OK)
            w.status = binding_reviews(&p, &w, value, common, item);
        ab(&w, value, "normative", false);
        av2_seal(&w, value);
        receipt.status = av2_finish(&w, value, "Binding", &binding);
        yyjson_val *bound = yyjson_doc_get_root(binding.doc);
        if (receipt.status == BC_OK)
            receipt.status = bc_average_v2_validate_binding(
                candidate.plan.pure, p.adoption, bound, yyjson_doc_get_root(anchor.doc),
                yyjson_doc_get_root(witness.doc), proposal, error);
        if (receipt.status == BC_OK)
            receipt.status = binding_save(&p, bound, yyjson_doc_get_root(anchor.doc),
                                          yyjson_doc_get_root(witness.doc), &candidate);
        if (receipt.status == BC_OK) {
            yyjson_mut_val *result = ao(&receipt);
            av2_copy(&receipt, result, "material_use_revision", af(item, "material_use_revision"));
            av2_put(&receipt, result, "binding_revision", av2_pin(&receipt, bound));
            av2_append(&receipt, results, result);
        }
        bc_json_free(&binding);
        bc_json_free(&witness);
        bc_json_free(&anchor);
    }
    av2_put(&receipt, root, "bindings", results);
    av2_seal(&receipt, root);
    status = av2_finish(&receipt, root, "BindBatchReceipt", out);
    v2pg_done(&p);
    v2pg_candidate_free(&candidate);
    return status;
}
