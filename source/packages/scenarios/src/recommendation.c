#include "bc/recommendation.h"
#include "bc/comparisons.h"
#include "internal.h"
#include <errno.h>

static void reject(Sc *c, const char *code, const char *path) {
    (void)serr(c, BC_CONFLICT, code, path,
               "Recommendation must match the exact evaluated sources and an unconditional design decision");
}
static bool has(yyjson_val *array, yyjson_val *id) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (seq(v, id))
            return true;
    return false;
}
static yyjson_val *find(Sc *c, yyjson_val *array, const char *field, yyjson_val *id) {
    yyjson_val *found = NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while (step(c) && (v = yyjson_arr_iter_next(&it)))
        if (seq(sf(v, field), id)) {
            if (found)
                reject(c, "RECOMMENDATION_SOURCE_AMBIGUOUS", field);
            found = v;
        }
    return found;
}
static bool snapshot_pin(yyjson_val *ref, yyjson_val *snapshot) {
    return seq(sf(ref, "snapshot_id"), sf(snapshot, "id")) &&
           seq(sf(ref, "result_hash"), sf(snapshot, "result_hash")) &&
           seq(sf(ref, "input_hash"), sf(sf(snapshot, "input_bundle"), "input_hash")) &&
           spin(sf(ref, "scenario_revision"), sf(sf(snapshot, "input_bundle"), "scenario_revision"));
}
static bool resources_same(Sc *c, yyjson_val *a, yyjson_val *b) {
    size_t count[2] = {0, 0};
    yyjson_val *arrays[] = {a, b};
    for (size_t side = 0; side < 2; side++) {
        yyjson_arr_iter it = yyjson_arr_iter_with(arrays[side]);
        yyjson_val *v;
        while (step(c) && (v = yyjson_arr_iter_next(&it))) {
            if (sis(sf(v, "resource_type"), "recommendation_revisions"))
                continue;
            count[side]++;
            yyjson_val *other = find(c, arrays[1 - side], "resource_type", sf(v, "resource_type"));
            if (!other || !seq(sf(v, "revision"), sf(other, "revision")))
                return false;
        }
    }
    return count[0] == count[1];
}
static const char *record_id(yyjson_val *v) {
    return ss(sf(v, sf(v, "id") ? "id" : "artifact_id"));
}
static int record_order(const void *a, const void *b) {
    return strcmp(record_id(*(yyjson_val *const *)a), record_id(*(yyjson_val *const *)b));
}
static bool same_collection(Sc *c, yyjson_val *a, yyjson_val *b) {
    if (!yyjson_is_arr(a) || !yyjson_is_arr(b))
        return seq(a, b);
    size_t n = yyjson_arr_size(a), bytes = 0;
    if (n != yyjson_arr_size(b))
        return false;
    if (n > c->limits.max_records || n > SIZE_MAX / 2 ||
        !bc_size_multiply(n * 2, sizeof(yyjson_val *), &bytes)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "RECOMMENDATION_SOURCE_LIMIT", "", "Source comparison exceeds its bounded collection policy");
        return false;
    }
    yyjson_val **rows = bc_alloc(c->a, bytes ? bytes : 1);
    if (!rows) {
        soom(c);
        return false;
    }
    yyjson_arr_iter first = yyjson_arr_iter_with(a), second = yyjson_arr_iter_with(b);
    for (size_t i = 0; i < n; i++) {
        rows[i] = yyjson_arr_iter_next(&first);
        rows[n + i] = yyjson_arr_iter_next(&second);
    }
    qsort(rows, n, sizeof(*rows), record_order);
    qsort(rows + n, n, sizeof(*rows), record_order);
    bool equal = true;
    for (size_t i = 0; i < n && step(c); i++)
        if (!seq(rows[i], rows[n + i])) {
            equal = false;
            break;
        }
    bc_free(c->a, rows);
    return equal && c->status == BC_OK;
}
static void inputs(Sc *c, yyjson_val *actual, yyjson_val *evaluated) {
    /* New scenario identity creates new derived flow/event identities. Their
     * inputs, typed resource pins and current approvals must remain exact.
     * Recommendation publication itself is an administrative resource change. */
    const char *fields[] = {"methodology_profile", "quantity_observations", "factor_observations",
                           "conversions", "mapping_decisions", "evidence", "source_artifacts",
                           "product_revisions", "material_uses", "application_requirements",
                           "review_decisions", "process_overrides", "model_mode", "active_model_revision",
                           "declaration_revisions", "assessment_scope", "transport_plans", "lifecycle_plan",
                           "energy_inputs", "water_inputs", "mapping_rules", "quantity_selections",
                           "biogenic_stock_records", "dataset_manifests"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]) && step(c); i++)
        if (!same_collection(c, sf(actual, fields[i]), sf(evaluated, fields[i])))
            reject(c, "RECOMMENDATION_INPUT_CHANGED", fields[i]);
    yyjson_val *ap = sf(actual, "project_revision"), *ep = sf(evaluated, "project_revision");
    const char *project[] = {"workspace_id", "project_id", "assessment_purpose", "location",
                             "functional_equivalent", "reference_period", "methodology_profile_revision_id",
                             "assessment_start_year", "assessment_stage"};
    for (size_t i = 0; i < sizeof(project) / sizeof(project[0]) && step(c); i++)
        if (!seq(sf(ap, project[i]), sf(ep, project[i])))
            reject(c, "RECOMMENDATION_PROJECT_CONTEXT_CHANGED", project[i]);
    yyjson_val *as = sf(actual, "scenario_revision"), *es = sf(evaluated, "scenario_revision");
    if (!seq(sf(as, "dataset_revision_refs"), sf(es, "dataset_revision_refs")) ||
        !resources_same(c, sf(as, "resource_revision_refs"), sf(es, "resource_revision_refs")))
        reject(c, "RECOMMENDATION_INPUT_PINS_CHANGED", "resource_revision_refs");
}
static void evidence(Sc *c, yyjson_val *ids, yyjson_val *bundle) {
    yyjson_arr_iter it = yyjson_arr_iter_with(ids);
    yyjson_val *id;
    while (step(c) && (id = yyjson_arr_iter_next(&it))) {
        yyjson_val *ev = find(c, sf(bundle, "evidence"), "id", id), *review = NULL;
        yyjson_arr_iter reviews = yyjson_arr_iter_with(sf(bundle, "review_decisions"));
        yyjson_val *v;
        while (step(c) && (v = yyjson_arr_iter_next(&reviews)))
            if (sis(sf(v, "subject_type"), "evidence_anchor") &&
                sis(sf(v, "approval_scope"), "evidence_anchor") && seq(sf(v, "subject_id"), id)) {
                if (review)
                    reject(c, "RECOMMENDATION_REVIEW_AMBIGUOUS", "evidence_ids");
                review = v;
            }
        if (!ev || !review || !sis(sf(review, "decision"), "accepted") ||
            !spin(sf(review, "subject_revision"), ev) ||
            !seq(sf(review, "interpreted_value_hash"), sf(ev, "content_hash")))
            reject(c, "RECOMMENDATION_EVIDENCE_REVIEW_REQUIRED", "evidence_ids");
    }
}
static yyjson_val *mapping(Sc *c, yyjson_val *bundle, yyjson_val *material) {
    yyjson_val *found = NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(sf(bundle, "mapping_decisions"));
    yyjson_val *v;
    while (step(c) && (v = yyjson_arr_iter_next(&it)))
        if (seq(sf(v, "material_use_id"), material) && sis(sf(v, "decision"), "accepted")) {
            if (found)
                reject(c, "RECOMMENDATION_MAPPING_AMBIGUOUS", "product_pairs");
            found = v;
        }
    return found;
}
static void pairs(Sc *c, yyjson_val *rec, yyjson_val *before, yyjson_val *after) {
    yyjson_val *affected = sf(rec, "affected_material_use_ids"), *rows = sf(rec, "product_pairs");
    yyjson_arr_iter it = yyjson_arr_iter_with(rows);
    yyjson_val *pair;
    while (step(c) && (pair = yyjson_arr_iter_next(&it))) {
        yyjson_val *bm = sf(pair, "baseline_material_use_id"), *am = sf(pair, "alternative_material_use_id"),
                   *b = mapping(c, before, bm), *a = mapping(c, after, am);
        if (!has(affected, bm) || !has(affected, am) || !b || !a ||
            !seq(sf(pair, "baseline_product_revision"), sf(b, "product_revision")) ||
            !seq(sf(pair, "alternative_product_revision"), sf(a, "product_revision")))
            reject(c, "RECOMMENDATION_PRODUCT_PAIR_MISMATCH", "product_pairs");
        if (!has(sf(sf(rec, "search_scope"), "candidate_product_revision_ids"),
                 sf(sf(pair, "alternative_product_revision"), "id")))
            reject(c, "RECOMMENDATION_SEARCH_SCOPE_MISMATCH", "search_scope");
        const char *keys[] = {"baseline_product_revision", "alternative_product_revision"};
        yyjson_val *bundles[] = {before, after};
        const char *plants[] = {"baseline_plant_id", "alternative_plant_id"};
        for (size_t side = 0; side < 2 && step(c); side++) {
            yyjson_val *product = find(c, sf(bundles[side], "product_revisions"), "id", sf(sf(pair, keys[side]), "id"));
            if (!product || !spin(sf(pair, keys[side]), product) ||
                (sf(pair, plants[side]) && !seq(sf(pair, plants[side]), sf(product, "plant_id"))))
                reject(c, "RECOMMENDATION_PRODUCT_PAIR_MISMATCH", "product_pairs");
        }
    }
    it = yyjson_arr_iter_with(affected);
    yyjson_val *id;
    while (step(c) && (id = yyjson_arr_iter_next(&it))) {
        bool found = false;
        yyjson_arr_iter pairs_it = yyjson_arr_iter_with(rows);
        while (step(c) && (pair = yyjson_arr_iter_next(&pairs_it)))
            if (seq(sf(pair, "baseline_material_use_id"), id) || seq(sf(pair, "alternative_material_use_id"), id))
                found = true;
        if (!found)
            reject(c, "RECOMMENDATION_AFFECTED_SCOPE_MISMATCH", "affected_material_use_ids");
    }
    it = yyjson_arr_iter_with(sf(rec, "changes"));
    while (step(c) && (pair = yyjson_arr_iter_next(&it)))
        if ((sis(sf(pair, "type"), "product_substitution") || sis(sf(pair, "type"), "quantity_override")) &&
            !has(affected, sf(pair, "subject_id")))
            reject(c, "RECOMMENDATION_AFFECTED_SCOPE_MISMATCH", "changes");
}
static bool quantity_matches(Sc *c, yyjson_val *bundle, yyjson_val *material, yyjson_val *measurement) {
    yyjson_val *selection = find(c, sf(bundle, "quantity_selections"), "material_use_id", material);
    yyjson_val *quantity = find(c, sf(bundle, "quantity_observations"), "id", sf(selection, "quantity_observation_id"));
    return quantity && sis(sf(quantity, "value_state"), "known") &&
           seq(sf(quantity, "value"), sf(measurement, "value")) && seq(sf(quantity, "unit"), sf(measurement, "unit"));
}
static void quantities(Sc *c, yyjson_val *rec, yyjson_val *before, yyjson_val *after) {
    yyjson_arr_iter it = yyjson_arr_iter_with(sf(rec, "quantity_changes"));
    yyjson_val *v;
    while (step(c) && (v = yyjson_arr_iter_next(&it))) {
        if (!has(sf(rec, "affected_material_use_ids"), sf(v, "baseline_material_use_id")) ||
            !has(sf(rec, "affected_material_use_ids"), sf(v, "alternative_material_use_id")) ||
            !quantity_matches(c, before, sf(v, "baseline_material_use_id"), sf(v, "baseline_quantity")) ||
            !quantity_matches(c, after, sf(v, "alternative_material_use_id"), sf(v, "alternative_quantity")))
            reject(c, "RECOMMENDATION_QUANTITY_MISMATCH", "quantity_changes");
        evidence(c, sf(v, "evidence_ids"), after);
    }
}
static void alignment(Sc *c, yyjson_val *claimed, yyjson_val *computed) {
    yyjson_val *a = sf(claimed, "coverage_alignment"), *b = sf(computed, "coverage_alignment");
    if (yyjson_arr_size(a) != yyjson_arr_size(b))
        reject(c, "RECOMMENDATION_COMPARISON_MISMATCH", "coverage_alignment");
    yyjson_arr_iter it = yyjson_arr_iter_with(a);
    yyjson_val *v;
    while (step(c) && (v = yyjson_arr_iter_next(&it))) {
        bool found = false;
        yyjson_arr_iter other = yyjson_arr_iter_with(b);
        yyjson_val *row;
        while (step(c) && (row = yyjson_arr_iter_next(&other))) {
            yyjson_val *base = sf(v, "baseline_scope_id"), *alt = sf(v, "alternative_scope_id");
            bool same_base = (!base && !sf(row, "baseline_scope_id")) || seq(base, sf(row, "baseline_scope_id"));
            bool same_alt = (!alt && !sf(row, "alternative_scope_id")) || seq(alt, sf(row, "alternative_scope_id"));
            if (same_base && same_alt && seq(sf(v, "status"), sf(row, "status")) &&
                seq(sf(v, "module_refs"), sf(row, "module_refs")))
                found = true;
        }
        if (!found)
            reject(c, "RECOMMENDATION_COMPARISON_MISMATCH", "coverage_alignment");
    }
}
static void sensitivity(Sc *c, yyjson_val *rec) {
    yyjson_val *s = sf(rec, "sensitivity");
    if (sis(sf(s, "status"), "not_run") || !sis(sf(s, "conclusion"), "robust"))
        reject(c, "RECOMMENDATION_SENSITIVITY_UNRESOLVED", "sensitivity");
    yyjson_arr_iter it = yyjson_arr_iter_with(sf(s, "cases"));
    yyjson_val *v;
    int base_sign = 0;
    if (c->status == BC_OK)
        c->status = bc_decimal_compare_numbers(bc_json_string(sf(sf(rec, "comparison"), "delta_kgco2e")),
                                               (BcStringView){"0", 1}, &base_sign, c->error);
    while (step(c) && (v = yyjson_arr_iter_next(&it))) {
        BcString delta = {0};
        uint32_t flags = 0;
        c->status = bc_decimal_calculate(c->a, BC_DECIMAL_SUBTRACT, BC_DECIMAL_BASE_V1,
                                         bc_json_string(sf(v, "alternative_kgco2e")),
                                         bc_json_string(sf(v, "baseline_kgco2e")), &delta, &flags, c->error);
        int sign = 0;
        if (c->status == BC_OK)
            c->status = bc_decimal_compare_numbers((BcStringView){delta.data, delta.len},
                                                   (BcStringView){"0", 1}, &sign, c->error);
        if (c->status == BC_OK && (flags || !sis(sf(v, "delta_kgco2e"), delta.data) ||
                                  !sis(sf(v, "comparison_status"), "comparable") || sign != base_sign ||
                                  !sis(sf(v, "preferred"), sign < 0 ? "alternative" : sign > 0 ? "baseline" : "tie")))
            reject(c, "RECOMMENDATION_SENSITIVITY_INVALID", "sensitivity/cases");
        bc_string_free(&delta);
    }
}
BcStatus bc_recommendation_accept(BcAllocator *a, BcSchemaRegistry *schemas,
                                  const BcRecommendationAcceptanceContext *context, yyjson_val *request,
                                  yyjson_val *scenario, yyjson_val *evaluated, const char *created_at,
                                  const char *created_by, const BcScenarioLimits *limits, BcJson *out,
                                  BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !context || !out || !context->accepted_revision_id || !created_at || !created_by)
        return bc_error(error, BC_INVALID_INPUT, "RECOMMENDATION_CONTEXT_REQUIRED", "",
                        "Exact persisted recommendation and snapshot context is required");
    Sc c = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_scenario_limits()};
    if (!sdoc(&c))
        return c.status;
    yyjson_val *r = context->revision, *baseline = context->baseline_snapshot,
               *alternative = context->alternative_snapshot;
    (void)schema(&c, "base", "RecommendationRevision", r);
    (void)seal_check(&c, BC_CANONICAL_BASE, r, "record", "content_hash");
    if (sis(sf(r, "id"), context->accepted_revision_id))
        reject(&c, "RECOMMENDATION_REVISION_ID_REUSED", "id");
    if (!spin(sf(request, "source_recommendation_revision"), r))
        reject(&c, "RECOMMENDATION_PIN_MISMATCH", "source_recommendation_revision");
    if (!sis(sf(r, "state"), "ready_for_design_decision") || sf(r, "decision") ||
        !seq(sf(r, "workspace_id"), sf(scenario, "workspace_id")) ||
        !seq(sf(r, "project_id"), sf(scenario, "project_id")) ||
        !seq(sf(request, "changes"), sf(r, "changes"))) {
        reject(&c, "RECOMMENDATION_NOT_READY", "state");
    }
    if (!seq(sf(request, "baseline_revision_id"), sf(sf(sf(r, "baseline_snapshot"), "scenario_revision"), "id")))
        reject(&c, "RECOMMENDATION_BASELINE_MISMATCH", "baseline_revision_id");
    if (!snapshot_pin(sf(r, "baseline_snapshot"), baseline) ||
        !snapshot_pin(sf(r, "alternative_snapshot"), alternative) ||
        seq(sf(baseline, "id"), sf(alternative, "id")))
        reject(&c, "RECOMMENDATION_SNAPSHOT_PIN_MISMATCH", "baseline_snapshot");
    if (seq(sf(scenario, "id"), sf(sf(sf(baseline, "input_bundle"), "scenario_revision"), "id")))
        reject(&c, "RECOMMENDATION_BASELINE_MUTATION", "scenario_revision");
    if (yyjson_arr_size(sf(r, "unresolved_conditions")))
        reject(&c, "RECOMMENDATION_NOT_READY", "unresolved_conditions");
    yyjson_val *before = sf(baseline, "input_bundle"), *after = sf(alternative, "input_bundle");
    if (c.status == BC_OK)
        inputs(&c, evaluated, after);
    yyjson_arr_iter checks = yyjson_arr_iter_with(sf(r, "functional_checks"));
    yyjson_val *v;
    while (step(&c) && (v = yyjson_arr_iter_next(&checks))) {
        if (!sis(sf(v, "status"), "compatible") || !yyjson_arr_size(sf(v, "evidence_ids")))
            reject(&c, "RECOMMENDATION_FUNCTIONAL_CHECK_FAILED", "functional_checks");
        evidence(&c, sf(v, "evidence_ids"), evaluated);
    }
    pairs(&c, r, before, after);
    quantities(&c, r, before, after);
    sensitivity(&c, r);
    if (!has(sf(sf(r, "search_scope"), "candidate_scenario_revision_ids"), sf(sf(after, "scenario_revision"), "id")))
        reject(&c, "RECOMMENDATION_SEARCH_SCOPE_MISMATCH", "search_scope");
    BcComparisonResult comparison = {0};
    yyjson_val *claimed = sf(r, "comparison");
    checks = yyjson_arr_iter_with(sf(claimed, "condition_results"));
    while (step(&c) && (v = yyjson_arr_iter_next(&checks)))
        if (!sis(sf(v, "status"), "compatible"))
            reject(&c, "RECOMMENDATION_NOT_READY", "comparison/condition_results");
    yyjson_mut_val *comparison_request = sobj(&c);
    const char *fields[] = {"baseline_snapshot_id", "alternative_snapshot_id", "report_set_id", "delta_mode"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        (void)sput(&c, comparison_request, fields[i], scopy(&c, sf(claimed, fields[i])));
    yyjson_doc *request_doc = simut(&c, comparison_request);
    BcComparisonMetadata metadata = {ss(sf(claimed, "id")), ss(sf(claimed, "created_at")), ss(sf(claimed, "created_by"))};
    BcComparisonLimits comparison_limits = bc_comparison_limits();
    comparison_limits.max_reference_checks = c.limits.max_reference_checks;
    comparison_limits.max_records = c.limits.max_records;
    comparison_limits.cancelled = c.limits.cancelled;
    comparison_limits.cancellation_context = c.limits.cancellation_context;
    if (c.status == BC_OK)
        c.status = bc_compare_base_snapshots(a, schemas, yyjson_doc_get_root(request_doc), baseline,
                                             alternative, &metadata, &comparison_limits, NULL, &comparison, error);
    yyjson_val *computed = yyjson_doc_get_root(comparison.comparison.doc);
    const char *exact[] = {"status", "baseline_known_kgco2e", "alternative_known_kgco2e", "delta_kgco2e",
                           "percent_saving", "percent_saving_unavailable_reason", "delta_mode", "report_set_id",
                           "change_attribution", "omitted_baseline_scope_ids", "omitted_alternative_scope_ids"};
    for (size_t i = 0; i < sizeof(exact) / sizeof(exact[0]) && step(&c); i++) {
        yyjson_val *one = sf(claimed, exact[i]), *two = sf(computed, exact[i]);
        if ((one || two) && !seq(one, two))
            reject(&c, "RECOMMENDATION_COMPARISON_MISMATCH", exact[i]);
    }
    alignment(&c, claimed, computed);
    if (!sis(sf(computed, "status"), "comparable") || sis(sf(computed, "delta_mode"), "conditional") ||
        !seq(sf(r, "baseline_coverage"), sf(baseline, "coverage")) ||
        !seq(sf(r, "alternative_coverage"), sf(alternative, "coverage")))
        reject(&c, "RECOMMENDATION_COVERAGE_MISMATCH", "comparison");
    const char *attribution = ss(sf(computed, "change_attribution"));
    const char *interpretation = !strcmp(attribution, "design_change") ? "design_option"
                                 : !strcmp(attribution, "methodology_change") ? "methodology_comparison"
                                 : !strcmp(attribution, "mixed") ? "mixed" : "data_correction";
    if (!sis(sf(r, "interpretation"), interpretation))
        reject(&c, "RECOMMENDATION_ATTRIBUTION_MISMATCH", "interpretation");
    yyjson_mut_val *accepted = scopy(&c, r), *decision = sobj(&c), *review_ids = sarr(&c), *created = sobj(&c);
    BcStringView version = bc_json_number(sf(r, "version"));
    char number[24];
    uint64_t next_version = 0;
    if (!version.data || version.len >= sizeof(number))
        reject(&c, "RECOMMENDATION_VERSION_LIMIT", "version");
    else {
        memcpy(number, version.data, version.len);
        number[version.len] = 0;
        errno = 0;
        unsigned long long n = strtoull(number, NULL, 10);
        if (errno || n >= 9007199254740991ULL)
            reject(&c, "RECOMMENDATION_VERSION_LIMIT", "version");
        else
            next_version = (uint64_t)n + 1;
    }
    yyjson_val *bundles[] = {before, evaluated};
    for (size_t side = 0; side < 2; side++) {
        checks = yyjson_arr_iter_with(sf(bundles[side], "review_decisions"));
        while (step(&c) && (v = yyjson_arr_iter_next(&checks))) {
            if (!sis(sf(v, "decision"), "accepted"))
                reject(&c, "RECOMMENDATION_CURRENT_REVIEW_REQUIRED", "review_decisions");
            bool seen = false;
            for (size_t i = 0; i < yyjson_mut_arr_size(review_ids) && step(&c); i++)
                if (!strcmp(yyjson_mut_get_str(yyjson_mut_arr_get(review_ids, i)), ss(sf(v, "id"))))
                    seen = true;
            if (!seen)
                (void)sapp(&c, review_ids, scopy(&c, sf(v, "id")));
        }
    }
    if (!yyjson_mut_arr_size(review_ids))
        reject(&c, "RECOMMENDATION_CURRENT_REVIEW_REQUIRED", "review_decisions");
    if (c.status == BC_OK) {
        const char *remove[] = {"id", "created_at", "created_by", "version", "state", "content_hash"};
        for (size_t i = 0; i < sizeof(remove) / sizeof(remove[0]); i++)
            yyjson_mut_obj_remove_str(accepted, remove[i]);
        (void)sput(&c, accepted, "id", sstr(&c, context->accepted_revision_id));
        (void)sput(&c, accepted, "created_at", sstr(&c, created_at));
        (void)sput(&c, accepted, "created_by", sstr(&c, created_by));
        char next_text[24];
        (void)snprintf(next_text, sizeof(next_text), "%llu", (unsigned long long)next_version);
        (void)sput(&c, accepted, "version", yyjson_mut_rawcpy(c.doc, next_text));
        (void)sput(&c, accepted, "state", sstr(&c, "accepted_for_design"));
        (void)sput(&c, created, "id", scopy(&c, sf(scenario, "id")));
        (void)sput(&c, created, "content_hash", scopy(&c, sf(scenario, "content_hash")));
        (void)sput(&c, decision, "decision", sstr(&c, "accepted_for_design"));
        (void)sput(&c, decision, "actor_id", sstr(&c, created_by));
        (void)sput(&c, decision, "decided_at", sstr(&c, created_at));
        (void)sput(&c, decision, "reason", scopy(&c, sf(request, "reason")));
        (void)sput(&c, decision, "review_decision_ids", review_ids);
        (void)sput(&c, decision, "created_scenario_revision", created);
        (void)sput(&c, accepted, "decision", decision);
        (void)sseal(&c, accepted, BC_CANONICAL_BASE, "record", "content_hash");
    }
    bc_comparison_result_free(&comparison);
    yyjson_doc_free(request_doc);
    BcStatus status = sfinish(&c, accepted, out);
    if (status == BC_OK) {
        status = bc_schema_validate(schemas, "base", "RecommendationRevision", yyjson_doc_get_root(out->doc), error);
        if (status != BC_OK)
            bc_json_free(out);
    }
    return status;
}
