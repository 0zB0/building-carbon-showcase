#include "internal.h"

#define AV2_MARKER "urn:building-carbon:replacement-period-accounting"
#define AV2_FORMULA "max(0,divide_28_HALF_EVEN(T,RSL)-1)"
static BcStringView literal(const char *s) {
    return (BcStringView){s, strlen(s)};
}
static int compare(Av2 *w, BcStringView a, BcStringView b) {
    int order = 0;
    if (av2_step(w))
        w->status = bc_decimal_compare_numbers(a, b, &order, w->error);
    return order;
}
static void calculate(Av2 *w, BcDecimalOperation op, BcStringView a, BcStringView b, BcString *out) {
    if (!av2_step(w))
        return;
    if (w->operations++ >= w->limits.max_decimal_operations) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_DECIMAL_LIMIT",
                       "Cumulative scalar derivation exceeds its decimal-operation bound");
        return;
    }
    uint32_t flags = 0;
    w->status = bc_decimal_calculate(w->a, op, BC_DECIMAL_STRICT_V1, a, b, out, &flags, w->error);
}
static bool contains(Av2 *w, yyjson_val *array, yyjson_val *value) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)) && av2_step(w))
        if (ae(v, value))
            return true;
    return false;
}
static yyjson_val *find(Av2 *w, yyjson_val *array, const char *key, yyjson_val *value) {
    yyjson_val *found = NULL, *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    while ((v = yyjson_arr_iter_next(&it)) && av2_step(w))
        if (ae(af(v, key), value)) {
            if (found)
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_AMBIGUOUS_VALUE",
                               "Selected scalar source must be unambiguous");
            found = v;
        }
    return found;
}
static yyjson_val *rule(BcAverageV2Context *c, const char *kind, const char *strategy) {
    Av2 *w = &c->w;
    yyjson_val *found = NULL, *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(af(af(c->facts, "methodology_profile"), "rules"));
    while ((v = yyjson_arr_iter_next(&it)) && av2_step(w))
        if (ai(af(v, "rule_kind"), kind)) {
            if (found)
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PROFILE_AMBIGUOUS",
                               "Average rule kind must be unique");
            found = v;
        }
    if (w->status == BC_OK &&
        (!found || !ai(af(found, "strategy_id"), strategy) || !ai(af(found, "strategy_revision"), "2") ||
         !ai(af(found, "choice_status"), "project_choice") ||
         !ai(af(found, "verification_status"), "explicit_project_convention")))
        (void)av2_fail(w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_PROFILE_REQUIRED",
                       "The separate explicit nonnormative revision-two profile is required");
    return found;
}
static void profile(BcAverageV2Context *c, const char *report_id) {
    Av2 *w = &c->w;
    yyjson_val *p = af(c->facts, "methodology_profile");
    if (w->status == BC_OK && !yyjson_is_false(af(p, "normative_compliance_claim")))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_NONNORMATIVE",
                       "Engineering average production cannot claim normative compliance");
    yyjson_val *count = rule(c, "replacement_count", BC_AVERAGE_V2_COUNT),
               *schedule = rule(c, "replacement_schedule", BC_AVERAGE_V2_SCHEDULE),
               *parameters = af(count, "parameters");
    static const char *const literals[][2] = {
        {"formula", AV2_FORMULA},
        {"rounding", "ROUND_HALF_EVEN"},
        {"count_rounding", "none"},
        {"period_attribution", "whole_reference_period_B4"},
        {"time_anchor", "genuine_installation_only"},
        {"factor_temporal_policy", "static_explicit"},
        {"source_production_module", "A1-A3"},
        {"derived_reporting_module", "B4"},
        {"process_scope", "replacement_production_only"},
        {"terminal_instance_history", "not_modelled_outside_supported_scope"},
        {"transport_installation_disposal", "outside_supported_scope"}};
    for (size_t i = 0; i < sizeof(literals) / sizeof(*literals) && av2_step(w); ++i)
        if (!ai(af(af(parameters, literals[i][0]), "literal"), literals[i][1]))
            (void)av2_fail(w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_FORMULA_UNSUPPORTED",
                           "Formula, attribution and supported scope parameters must be exact");
    if (w->status == BC_OK &&
        (!ai(af(parameters, "precision"), "28") || !yyjson_is_false(af(parameters, "initial_included")) ||
         !yyjson_is_false(af(af(schedule, "parameters"), "physical_replacement_events")) ||
         !yyjson_is_false(af(af(schedule, "parameters"), "terminal_cohort"))))
        (void)av2_fail(w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_FORMULA_UNSUPPORTED",
                       "Precision and no-physical-schedule choices must be exact");
    yyjson_val *report = NULL, *v;
    yyjson_arr_iter reports = yyjson_arr_iter_with(af(p, "report_sets"));
    while ((v = yyjson_arr_iter_next(&reports)) && av2_step(w))
        if (ai(af(v, "report_set_id"), report_id)) {
            if (report)
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REPORT_SET",
                               "Selected report ID must be unique");
            report = v;
        }
    bool initial = false, replacement = false;
    yyjson_arr_iter modules = yyjson_arr_iter_with(af(report, "module_refs"));
    while ((v = yyjson_arr_iter_next(&modules)) && av2_step(w)) {
        initial |= ai(af(v, "module_id"), "A1-A3");
        replacement |= ai(af(v, "module_id"), "B4");
        if ((!ai(af(v, "module_id"), "A1-A3") && !ai(af(v, "module_id"), "B4")) ||
            !ae(af(v, "registry_revision_id"), af(af(p, "module_registry"), "id")))
            (void)av2_fail(w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_REPORT_SCOPE",
                           "Selected view supports only exact initial and replacement production modules");
    }
    if (w->status == BC_OK && (!initial || !replacement || yyjson_arr_size(af(report, "module_refs")) != 2))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REPORT_SET",
                       "Selected report must contain exactly A1-A3 and B4");
    yyjson_val *period = af(af(c->facts, "project_revision"), "reference_period");
    if (w->status == BC_OK &&
        (!ai(af(af(period, "unit"), "unit_id"), "year") || !ai(af(af(period, "unit"), "dimension"), "time") ||
         !ae(af(af(period, "unit"), "registry_revision_id"), af(af(p, "module_registry"), "id")) ||
         compare(w, bc_json_string(af(period, "value")), literal("0")) <= 0))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD",
                       "Reference period must be positive exact BASE years");
}
static bool marked(yyjson_val *impact) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(af(impact, "reference_basis"), "conditions"));
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (ai(af(v, "property_namespace"), AV2_MARKER) ||
            ai(af(v, "property_namespace"), "urn:building-carbon:replacement-period-accounting"))
            return true;
    return false;
}
static size_t lower_relation(Av2 *w, Av2Life *rows, size_t n, const char *key) {
    size_t lo = 0, hi = n;
    while (lo < hi && av2_step(w)) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(rows[mid].id, key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}
static void anchor(BcAverageV2Context *c, yyjson_val *source, yyjson_val *witness) {
    Av2 *w = &c->w;
    av2_schema(w, "average_v2_rt", "SourceAnchor", source);
    av2_check_seal(w, source);
    av2_witness_validate(c, witness);
    if (w->status == BC_OK &&
        (!ap(af(source, "source_plan_revision"), c->index) ||
         !ae(af(source, "workspace_id"), af(c->facts, "workspace_id")) ||
         !ae(af(source, "project_id"), af(c->facts, "project_id")) ||
         !ae(af(source, "material_use_revision"), af(witness, "material_use_revision")) ||
         !ap(af(source, "lifecycle_plan_revision"), af(c->facts, "lifecycle_plan"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_ANCHOR_PIN",
                       "Material anchor and RSL witness must bind the same full source plan");
    const char *fields[] = {"material_use_revision", "quantity_revision", "product_revision",
                            "mapping_revision", "original_factor_revision"};
    const char *defs[] = {"MaterialUseRevision", "QuantityObservation", "ProductRevision", "MappingDecision",
                          "ImpactObservation"};
    yyjson_val *values[5] = {0};
    for (size_t i = 0; i < 5 && av2_step(w); ++i) {
        Av2Entry *e = av2_lookup(w, c->entries, c->entry_count, defs[i], af(source, fields[i]));
        values[i] = e ? e->value : NULL;
    }
    yyjson_val *material = values[0], *quantity = values[1], *product = values[2], *mapping = values[3],
               *impact = values[4], *flow = af(source, "source_flow"), *event = af(source, "source_event"),
               *plan = af(c->facts, "lifecycle_plan");
    av2_check_seal(w, flow);
    av2_check_seal(w, event);
    if (w->status == BC_OK &&
        (!ai(af(material, "inclusion"), "included") || !ai(af(quantity, "value_state"), "known") ||
         !ai(af(af(quantity, "status"), "review"), "accepted") || !ai(af(mapping, "decision"), "accepted") ||
         !ae(af(mapping, "material_use_id"), af(material, "id")) ||
         !ap(af(mapping, "product_revision"), product) || !ai(af(event, "event_type"), "install") ||
         !ai(af(event, "time_years"), "0") || !ai(af(event, "affected_fraction"), "1") ||
         af(event, "previous_instance_id") || !yyjson_is_str(af(event, "new_instance_id")) ||
         !ae(af(event, "physical_scope_id"), af(material, "physical_scope_id")) ||
         !ai(af(flow, "purpose"), "installed_product") || !ae(af(flow, "event_id"), af(event, "id")) ||
         !ae(af(flow, "scope_id"), af(material, "physical_scope_id")) ||
         !ae(af(flow, "quantity_observation_id"), af(quantity, "id")) ||
         !ae(af(af(flow, "activity"), "value"), af(quantity, "value")) ||
         !ae(af(af(flow, "activity"), "unit"), af(quantity, "unit"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_INITIAL_ANCHOR",
                       "Source proof must preserve the genuine initial installed material and unscaled Q");
    const char *scope = as(af(material, "physical_scope_id"));
    size_t position = lower_relation(w, c->events, c->event_count, scope);
    bool explicit_install = false;
    for (; position < c->event_count && !strcmp(c->events[position].id, scope) && av2_step(w); ++position) {
        if (!ae(c->events[position].value, event))
            (void)av2_fail(w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_PHYSICAL_HISTORY",
                           "Average production cannot reinterpret a different authored physical event");
        explicit_install |= ae(c->events[position].value, event);
    }
    if (w->status == BC_OK &&
        ((explicit_install && !ai(af(source, "installation_origin"), "explicit_plan_event")) ||
         (!explicit_install && (!ai(af(source, "installation_origin"), "native_initial_source_rule") ||
                                !ai(af(event, "rule_id"), "scenario_initial_install_v1")))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_INITIAL_ANCHOR",
                       "Initial installation origin does not match the complete plan");
    position = lower_relation(w, c->routes, c->route_count, as(af(material, "id")));
    if (w->status == BC_OK &&
        ((position < c->route_count && !strcmp(c->routes[position].id, as(af(material, "id")))) ||
         yyjson_arr_size(af(plan, "process_overrides")) || yyjson_arr_size(af(c->facts, "transport_plans"))))
        (void)av2_fail(
            w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_SCOPE_UNSUPPORTED",
            "Authored terminal routes, process overrides or transport require a separately supported model");
    Av2Entry *declaration =
        av2_id(w, c->entries, c->entry_count, "DeclarationRevision", af(impact, "declaration_revision_id"));
    if (w->status == BC_OK &&
        (marked(impact) || !ai(af(af(impact, "status"), "review"), "accepted") ||
         !ai(af(impact, "declaration_state"), "declared") ||
         !ae(af(impact, "product_variant_id"), af(product, "product_variant_id")) ||
         !contains(w, af(product, "declaration_revision_ids"), af(declaration->value, "id")) ||
         yyjson_arr_size(af(impact, "covered_module_ids")) != 1 ||
         !ai(yyjson_arr_get(af(impact, "covered_module_ids"), 0), "A1-A3") ||
         !ai(af(af(impact, "numerator_unit"), "unit_id"), "kgCO2e") ||
         !ae(af(af(impact, "reference_basis"), "unit"), af(quantity, "unit")) ||
         compare(w, bc_json_string(af(af(impact, "reference_basis"), "quantity")), literal("0")) <= 0))
        (void)av2_fail(
            w, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_V2_ORIGINAL_FACTOR",
            "Grouped average derives only from an unmarked original per-unit A1-A3 production source");
    yyjson_val *p = af(c->facts, "methodology_profile"), *method = af(impact, "method");
    yyjson_val *allowed =
        find(w, af(p, "allowed_methods"), "method_revision_id", af(method, "method_revision_id"));
    if (w->status == BC_OK && (!ae(method, allowed) || !ae(af(impact, "module_registry_revision_id"),
                                                           af(af(p, "module_registry"), "id"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_METHOD_PIN",
                       "Source factor must retain the exact selected method and registry");
}
yyjson_mut_val *av2_key(BcAverageV2Context *c, yyjson_val *source, yyjson_val *witness,
                        const char *report_id) {
    Av2 *w = &c->w;
    profile(c, report_id);
    anchor(c, source, witness);
    yyjson_mut_val *v = ao(w);
    yyjson_val *p = af(c->facts, "methodology_profile");
    av2_put(w, v, "methodology_profile_revision", av2_pin(w, p));
    av2_copy(w, v, "original_factor_revision", af(source, "original_factor_revision"));
    Av2Entry *factor = av2_lookup(w, c->entries, c->entry_count, "ImpactObservation",
                                  af(source, "original_factor_revision"));
    Av2Entry *declaration = factor ? av2_id(w, c->entries, c->entry_count, "DeclarationRevision",
                                            af(factor->value, "declaration_revision_id"))
                                   : NULL;
    if (declaration)
        av2_put(w, v, "original_declaration_revision", av2_pin(w, declaration->value));
    av2_put(w, v, "module_registry_revision", av2_pin(w, af(p, "module_registry")));
    at(w, v, "report_set_id", report_id);
    av2_copy(w, v, "reference_period", af(af(c->facts, "project_revision"), "reference_period"));
    av2_copy(w, v, "service_life", af(witness, "service_life"));
    at(w, v, "rsl_conditions", "unconditional_exact_full_plan_entry");
    at(w, v, "formula", AV2_FORMULA);
    an(w, v, "precision", 28);
    at(w, v, "rounding", "ROUND_HALF_EVEN");
    ab(w, v, "initial_installation_included", false);
    at(w, v, "count_rounding", "none");
    at(w, v, "source_production_module", "A1-A3");
    at(w, v, "reporting_module_id", "B4");
    at(w, v, "factor_temporal_policy", "static_explicit");
    at(w, v, "process_scope", "replacement_production_only");
    at(w, v, "terminal_instance_history", "not_modelled_outside_supported_scope");
    av2_seal(w, v);
    return v;
}
BcStatus bc_average_v2_formula_key(BcAverageV2Context *c, yyjson_val *source, yyjson_val *witness,
                                   const char *report_id, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!c || !source || !witness || !report_id || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact group source inputs are required");
    av2_begin(&c->w, error);
    return av2_finish(&c->w, av2_key(c, source, witness, report_id), "FormulaKey", out);
}

static void replace(Av2 *w, yyjson_mut_val *v, const char *key, const char *value) {
    if (w->status == BC_OK)
        yyjson_mut_obj_remove_key(v, key);
    at(w, v, key, value);
}
static void candidate_meta(Av2 *w, yyjson_mut_val *v, yyjson_val *facts, const char *id,
                           const BcAverageV2CandidateMetadata *m, bool project) {
    BcAverageV2Metadata metadata = {id, m->created_at, m->created_by};
    av2_meta(w, v, facts, &metadata);
    if (w->status == BC_OK && !project)
        yyjson_mut_obj_remove_key(v, "project_id");
}
static void original_evidence(Av2 *w, yyjson_mut_val *impact, yyjson_val *original, const char *proof_id) {
    yyjson_mut_val *ids = aa(w);
    yyjson_arr_iter it = yyjson_arr_iter_with(af(original, "evidence_ids"));
    yyjson_val *id;
    bool present = false;
    while ((id = yyjson_arr_iter_next(&it)) && av2_step(w)) {
        present |= ai(id, proof_id);
        av2_append(w, ids, ac(w, id));
    }
    if (!present)
        av2_append(w, ids, w->status == BC_OK ? yyjson_mut_strcpy(w->doc, proof_id) : NULL);
    if (w->status == BC_OK)
        yyjson_mut_obj_remove_key(impact, "evidence_ids");
    av2_put(w, impact, "evidence_ids", ids);
}
static yyjson_mut_val *prepare(BcAverageV2Context *c, yyjson_val *source, yyjson_val *witness,
                               const char *report_id, const BcAverageV2CandidateMetadata *m,
                               BcString *source_json) {
    Av2 *w = &c->w;
    yyjson_mut_val *key = av2_key(c, source, witness, report_id);
    Av2Entry *impact_entry = av2_lookup(w, c->entries, c->entry_count, "ImpactObservation",
                                        af(source, "original_factor_revision")),
             *product_entry =
                 av2_lookup(w, c->entries, c->entry_count, "ProductRevision", af(source, "product_revision"));
    yyjson_val *original = impact_entry ? impact_entry->value : NULL,
               *original_product = product_entry ? product_entry->value : NULL;
    Av2Entry *declaration_entry =
        av2_id(w, c->entries, c->entry_count, "DeclarationRevision", af(original, "declaration_revision_id"));
    yyjson_val *period = af(af(c->facts, "project_revision"), "reference_period");
    BcString quotient = {0}, count = {0}, value = {0};
    calculate(w, BC_DECIMAL_DIVIDE, bc_json_string(af(period, "value")),
              bc_json_string(af(af(witness, "service_life"), "value")), &quotient);
    calculate(w, BC_DECIMAL_SUBTRACT, (BcStringView){quotient.data, quotient.len}, literal("1"), &count);
    if (w->status == BC_OK && compare(w, (BcStringView){count.data, count.len}, literal("0")) < 0) {
        bc_string_free(&count);
        w->status = bc_decimal_normalize_number(w->a, literal("0"), &count, w->error);
    }
    calculate(w, BC_DECIMAL_MULTIPLY, bc_json_string(af(original, "value")),
              (BcStringView){count.data, count.len}, &value);
    yyjson_mut_val *model = ao(w), *ids = ao(w), *calculation = ao(w);
    candidate_meta(w, model, c->facts, m->model_id, m, true);
    at(w, model, "contract_version", "0.2.0");
    at(w, model, "engine_revision", BC_AVERAGE_V2_ENGINE);
    av2_put(w, model, "source_plan_revision", av2_pin(w, c->index));
    av2_put(w, model, "representative_anchor_revision", av2_pin(w, source));
    av2_put(w, model, "representative_rsl_witness_revision", av2_pin(w, witness));
    av2_put(w, model, "formula_key", key);
    if (w->status == BC_OK) {
        at(w, calculation, "quotient", quotient.data);
        at(w, calculation, "replacement_count", count.data);
        at(w, calculation, "source_factor_value", as(af(original, "value")));
        at(w, calculation, "derived_factor_value", value.data);
    }
    an(w, calculation, "physical_replacement_events_emitted", 0);
    av2_put(w, model, "calculation", calculation);
    const char *keys[] = {"candidate_id",        "artifact_id",
                          "evidence_id",         "declaration_revision_id",
                          "product_revision_id", "factor_observation_id"};
    const char *values[] = {m->candidate_id,        m->artifact_id,
                            m->evidence_id,         m->declaration_revision_id,
                            m->product_revision_id, m->factor_observation_id};
    for (size_t i = 0; i < 6; ++i)
        at(w, ids, keys[i], values[i]);
    av2_put(w, model, "candidate_ids", ids);
    at(w, model, "guard_binary_sha256", m->guard_binary_sha256);
    ab(w, model, "normative", false);
    av2_seal(w, model);
    yyjson_doc *model_doc = av2_imut(w, model);
    yyjson_val *model_value = yyjson_doc_get_root(model_doc);
    av2_schema(w, "average_v2_rt", "FactorModel", model_value);
    if (av2_step(w))
        w->status = bc_canonical_encode_ex(w->a, BC_CANONICAL_BASE, model_value, "",
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, source_json, w->error);
    char sha[65];
    if (w->status == BC_OK)
        w->status = bc_sha256(source_json->data, source_json->len, sha, w->error);
    yyjson_mut_val *candidate = ao(w), *artifact = ao(w), *evidence = ao(w), *locator = ao(w);
    candidate_meta(w, candidate, c->facts, m->candidate_id, m, true);
    av2_copy(w, candidate, "model", model_value);
    at(w, artifact, "artifact_id", m->artifact_id);
    if (w->status == BC_OK)
        at(w, artifact, "sha256", sha);
    an(w, artifact, "byte_length", source_json->len);
    at(w, artifact, "media_type", "application/vnd.building-carbon.average-replacement-model-v2+json");
    at(w, artifact, "redistribution", "reference_only");
    av2_put(w, candidate, "source_document", artifact);
    candidate_meta(w, evidence, c->facts, m->evidence_id, m, false);
    at(w, evidence, "source_document_id", m->artifact_id);
    if (w->status == BC_OK)
        at(w, evidence, "source_content_hash", sha);
    at(w, locator, "kind", "json");
    at(w, locator, "pointer", "");
    av2_put(w, evidence, "locator", locator);
    if (w->status == BC_OK)
        at(w, evidence, "source_text", source_json->data);
    at(w, evidence, "supported_claim",
       "Native nonnormative whole-period replacement production; no modelled physical replacement date or "
       "final cohort");
    av2_seal(w, evidence);
    av2_put(w, candidate, "source_evidence", evidence);
    yyjson_mut_val *declaration = ao(w);
    candidate_meta(w, declaration, c->facts, m->declaration_revision_id, m, false);
    at(w, declaration, "declaration_id", m->model_id);
    at(w, declaration, "version", "2");
    at(w, declaration, "program_operator_namespace",
       "urn:building-carbon:engineering-average-replacements:v2");
    at(w, declaration, "program_document_id", m->model_id);
    yyjson_mut_val *standards = aa(w), *pcrs = aa(w), *evidence_ids = aa(w);
    av2_append(
        w, standards,
        w->status == BC_OK
            ? yyjson_mut_strcpy(
                  w->doc,
                  "No normative standard claimed; explicit engineering average production convention0.2.0")
            : NULL);
    av2_append(w, pcrs,
               w->status == BC_OK
                   ? yyjson_mut_strcpy(w->doc, "No PCR claimed; scalar replacement production only")
                   : NULL);
    av2_put(w, declaration, "standard_references", standards);
    av2_put(w, declaration, "pcr_references", pcrs);
    char date[11] = {0};
    if (w->status == BC_OK && strlen(m->created_at) >= 10)
        memcpy(date, m->created_at, 10);
    at(w, declaration, "valid_from", date);
    if (declaration_entry)
        av2_copy(w, declaration, "valid_until", af(declaration_entry->value, "valid_until"));
    at(w, declaration, "declaration_status", "active");
    at(w, declaration, "third_party_verification", "not_verified");
    av2_append(w, evidence_ids, w->status == BC_OK ? yyjson_mut_strcpy(w->doc, m->evidence_id) : NULL);
    av2_put(w, declaration, "evidence_ids", evidence_ids);
    av2_seal(w, declaration);
    av2_put(w, candidate, "engineering_declaration", declaration);
    yyjson_mut_val *product = ac(w, original_product);
    replace(w, product, "id", m->product_revision_id);
    replace(w, product, "created_at", m->created_at);
    replace(w, product, "created_by", m->created_by);
    replace(w, product, "version", "average-replacements-metadata/2");
    yyjson_mut_val *declarations =
        w->status == BC_OK ? yyjson_mut_obj_get(product, "declaration_revision_ids") : NULL;
    av2_append(w, declarations,
               w->status == BC_OK ? yyjson_mut_strcpy(w->doc, m->declaration_revision_id) : NULL);
    av2_seal(w, product);
    av2_put(w, candidate, "product_revision", product);
    yyjson_mut_val *impact = ac(w, original);
    replace(w, impact, "id", m->factor_observation_id);
    replace(w, impact, "created_at", m->created_at);
    replace(w, impact, "created_by", m->created_by);
    replace(w, impact, "declaration_revision_id", m->declaration_revision_id);
    replace(w, impact, "source_scenario_id", m->model_id);
    if (w->status == BC_OK) {
        replace(w, impact, "value", value.data);
        replace(w, impact, "raw_value", value.data);
    }
    replace(w, impact, "reason",
            "Separate native engineering period aggregate; original production source is unchanged");
    replace(w, impact, "rule_id", BC_AVERAGE_V2_COUNT);
    yyjson_mut_val *modules = aa(w);
    av2_append(w, modules, w->status == BC_OK ? yyjson_mut_strcpy(w->doc, "B4") : NULL);
    if (w->status == BC_OK)
        yyjson_mut_obj_remove_key(impact, "covered_module_ids");
    av2_put(w, impact, "covered_module_ids", modules);
    yyjson_mut_val *status = w->status == BC_OK ? yyjson_mut_obj_get(impact, "status") : NULL;
    replace(w, status, "acquisition", "structured_import");
    replace(w, status, "review", "candidate");
    original_evidence(w, impact, original, m->evidence_id);
    yyjson_mut_val *basis = w->status == BC_OK ? yyjson_mut_obj_get(impact, "reference_basis") : NULL,
                   *conditions = w->status == BC_OK ? yyjson_mut_obj_get(basis, "conditions") : NULL,
                   *condition = ao(w), *proof_ids = aa(w);
    at(w, condition, "property_namespace", AV2_MARKER);
    at(w, condition, "property_id", "model_revision_hash");
    at(w, condition, "property_revision", "2");
    at(w, condition, "operator", "eq");
    av2_copy(w, condition, "value", af(model_value, "content_hash"));
    av2_append(w, proof_ids, w->status == BC_OK ? yyjson_mut_strcpy(w->doc, m->evidence_id) : NULL);
    av2_put(w, condition, "evidence_ids", proof_ids);
    av2_append(w, conditions, condition);
    av2_seal(w, impact);
    av2_put(w, candidate, "derived_impact", impact);
    at(w, candidate, "state", "candidate_requires_ordinary_source_adoption_and_human_reviews");
    ab(w, candidate, "normative", false);
    av2_seal(w, candidate);
    yyjson_doc_free(model_doc);
    bc_string_free(&quotient);
    bc_string_free(&count);
    bc_string_free(&value);
    return candidate;
}
bool av2_candidate_known(BcAverageV2Context *c, yyjson_val *candidate, bool remember) {
    Av2 *w = &c->w;
    if (!av2_step(w))
        return false;
    if (!c->validated && remember) {
        size_t capacity = 16, bytes = 0;
        while (capacity / 2 < w->limits.max_materials && capacity <= SIZE_MAX / 2)
            capacity *= 2;
        if (!bc_size_multiply(capacity, sizeof(*c->validated), &bytes))
            (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_SIZE", "Validated group index overflows");
        if (w->status == BC_OK) {
            c->validated = bc_alloc(w->a, bytes);
            if (!c->validated)
                av2_memory(w);
            else {
                memset(c->validated, 0, bytes);
                c->validated_capacity = capacity;
            }
        }
    }
    const char *id = as(af(candidate, "id")), *hash = as(af(candidate, "content_hash"));
    if (!c->validated_capacity)
        return false;
    uint64_t h = UINT64_C(14695981039346656037);
    for (const char *p = id; *p; ++p) {
        h ^= (unsigned char)*p;
        h *= UINT64_C(1099511628211);
    }
    size_t slot = (size_t)h & (c->validated_capacity - 1);
    while (c->validated[slot].id[0] && av2_step(w)) {
        if (!strcmp(c->validated[slot].id, id)) {
            if (strcmp(c->validated[slot].hash, hash))
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_CANDIDATE_ID_CONFLICT",
                               "A group candidate identity cannot change inside one prepared context");
            return w->status == BC_OK;
        }
        slot = (slot + 1) & (c->validated_capacity - 1);
    }
    if (!remember || w->status != BC_OK)
        return false;
    if (c->validated_count >= w->limits.max_materials || strlen(id) != 36 || strlen(hash) != 64) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_GROUP_LIMIT",
                       "Validated scalar groups exceed their bounded identity policy");
        return false;
    }
    memcpy(c->validated[slot].id, id, 37);
    memcpy(c->validated[slot].hash, hash, 65);
    ++c->validated_count;
    return true;
}
static bool candidate_arguments(const BcAverageV2CandidateMetadata *m) {
    return m && m->model_id && m->candidate_id && m->artifact_id && m->evidence_id &&
           m->declaration_revision_id && m->product_revision_id && m->factor_observation_id &&
           m->created_at && m->created_by && m->guard_binary_sha256;
}
BcStatus bc_average_v2_prepare(BcAverageV2Context *c, yyjson_val *source, yyjson_val *witness,
                               const char *report_id, const BcAverageV2CandidateMetadata *m,
                               BcJson *candidate, BcString *source_json, BcError *error) {
    if (candidate)
        *candidate = (BcJson){0};
    if (source_json)
        *source_json = (BcString){0};
    if (!c || !source || !witness || !report_id || !candidate_arguments(m) || !candidate || !source_json)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact grouped source and publication metadata are required");
    Av2 *w = &c->w;
    av2_begin(w, error);
    yyjson_mut_val *v = prepare(c, source, witness, report_id, m, source_json);
    BcStatus status = av2_finish(w, v, "Candidate", candidate);
    if (status == BC_OK)
        (void)av2_candidate_known(c, yyjson_doc_get_root(candidate->doc), true);
    if (w->status != BC_OK) {
        bc_json_free(candidate);
        bc_string_free(source_json);
    }
    return w->status;
}
BcStatus bc_average_v2_validate_candidate(BcAverageV2Context *c, yyjson_val *candidate, yyjson_val *source,
                                          yyjson_val *witness, BcError *error) {
    if (!c || !candidate || !source || !witness)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact grouped candidate and representative proofs are required");
    Av2 *w = &c->w;
    av2_begin(w, error);
    av2_schema(w, "average_v2_rt", "Candidate", candidate);
    av2_check_seal(w, candidate);
    yyjson_val *model = af(candidate, "model"), *ids = af(model, "candidate_ids");
    if (w->status == BC_OK && (!ap(af(model, "representative_anchor_revision"), source) ||
                               !ap(af(model, "representative_rsl_witness_revision"), witness)))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REPRESENTATIVE_PIN",
                       "Scalar model must retain its exact representative native anchor and RSL witness");
    BcAverageV2CandidateMetadata m = {as(af(model, "id")),
                                      as(af(ids, "candidate_id")),
                                      as(af(ids, "artifact_id")),
                                      as(af(ids, "evidence_id")),
                                      as(af(ids, "declaration_revision_id")),
                                      as(af(ids, "product_revision_id")),
                                      as(af(ids, "factor_observation_id")),
                                      as(af(model, "created_at")),
                                      as(af(model, "created_by")),
                                      as(af(model, "guard_binary_sha256"))};
    BcString bytes = {0};
    yyjson_mut_val *expected =
        prepare(c, source, witness, as(af(af(model, "formula_key"), "report_set_id")), &m, &bytes);
    yyjson_doc *expected_doc = av2_imut(w, expected);
    /* BASE canonical set members may acquire their canonical order after a
     * stored JSON round trip. Both complete records have been independently
     * sealed, so compare their canonical whole-record identity. */
    if (w->status == BC_OK &&
        !ae(af(candidate, "content_hash"), af(yyjson_doc_get_root(expected_doc), "content_hash")))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_NATIVE_CANDIDATE",
                       "Persisted candidate differs from exact native scalar rederivation");
    yyjson_doc_free(expected_doc);
    bc_string_free(&bytes);
    yyjson_mut_doc_free(w->doc);
    w->doc = NULL;
    if (w->status == BC_OK)
        (void)av2_candidate_known(c, candidate, true);
    return w->status;
}

static yyjson_val *adopted(BcAverageV2Context *c, BcAverageV2AdoptionIndex *index, const char *definition,
                           yyjson_val *revision) {
    Av2Entry *e = av2_lookup(&c->w, index->entries, index->count, definition, revision);
    if (e && !ae(af(e->value, "workspace_id"), af(c->facts, "workspace_id")))
        (void)av2_fail(&c->w, BC_INVALID_INPUT, "AVERAGE_V2_WORKSPACE",
                       "Adopted source belongs to another workspace");
    return e ? e->value : NULL;
}
static void approval(BcAverageV2Context *c, BcAverageV2AdoptionIndex *index, yyjson_val *binding,
                     const char *definition, yyjson_val *subject, const char *scope, const char *type) {
    Av2 *w = &c->w;
    yyjson_val *review = av2_current_review(index, subject, scope),
               *refs = af(binding, "review_decision_refs");
    if (!review)
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_EXACT_REVIEW",
                       "Adopted subject has no current ordinary review receipt");
    char subject_hash[65], review_hash[65];
    av2_digest(w, subject, subject_hash);
    av2_digest(w, review, review_hash);
    bool pinned = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(refs);
    yyjson_val *ref;
    while ((ref = yyjson_arr_iter_next(&it)) && av2_step(w))
        if (ae(af(ref, "id"), af(review, "id")) && ai(af(ref, "content_hash"), review_hash))
            pinned = true;
    if (w->status == BC_OK &&
        (!review || !pinned || !ai(af(review, "decision"), "accepted") ||
         !ae(af(review, "workspace_id"), af(c->facts, "workspace_id")) ||
         !ai(af(review, "subject_type"), type) || !ai(af(review, "subject_content_hash"), subject_hash) ||
         !ai(af(review, "interpreted_value_hash"), subject_hash) ||
         !ai(af(af(review, "subject_revision"), "content_hash"), subject_hash) ||
         !ae(af(af(review, "subject_revision"), "id"), af(subject, "id"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_EXACT_REVIEW",
                       "Adopted subject requires its exact current accepted ordinary review receipt");
    BcJson expected = {0};
    if (av2_step(w))
        w->status = index->review_closure.dependencies(index->review_closure.context, definition, subject,
                                                       &expected, w->error);
    if (w->status == BC_OK && !ae(af(review, "dependency_hashes"), yyjson_doc_get_root(expected.doc)))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_DEPENDENCIES",
                       "Ordinary review must cover the complete authoritative shared dependency recipe");
    bc_json_free(&expected);
}
static void promoted_impact(Av2 *w, yyjson_val *actual, yyjson_val *candidate) {
    yyjson_mut_val *expected = ac(w, candidate);
    replace(w, expected, "id", as(af(actual, "id")));
    replace(w, expected, "created_at", as(af(actual, "created_at")));
    replace(w, expected, "created_by", as(af(actual, "created_by")));
    yyjson_mut_val *status = w->status == BC_OK ? yyjson_mut_obj_get(expected, "status") : NULL;
    replace(w, status, "review", "accepted");
    av2_seal(w, expected);
    yyjson_doc *doc = av2_imut(w, expected);
    /* Both complete records are independently sealed. BASE canonical set
     * members may change order during ordinary publication; ordered arrays
     * remain ordered in this exact whole-record canonical identity. */
    if (w->status == BC_OK &&
        !ae(af(actual, "content_hash"), af(yyjson_doc_get_root(doc), "content_hash")))
        (void)av2_fail(
            w, BC_INVALID_INPUT, "AVERAGE_V2_ADOPTED_FACTOR",
            "Only ordinary observation identity, creation metadata and review promotion may change");
    yyjson_doc_free(doc);
}
BcStatus bc_average_v2_validate_binding(BcAverageV2Context *c, BcAverageV2AdoptionIndex *index,
                                        yyjson_val *binding, yyjson_val *source, yyjson_val *witness,
                                        yyjson_val *candidate, BcError *error) {
    if (!c || !index || !binding || !source || !witness || !candidate)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_ARGUMENT", "",
                        "Exact compact binding and prepared source/adoption indexes are required");
    Av2 *w = &c->w;
    av2_begin(w, error);
    av2_schema(w, "average_v2_rt", "Binding", binding);
    av2_check_seal(w, binding);
    av2_check_seal(w, candidate);
    if (w->status == BC_OK && !av2_candidate_known(c, candidate, false))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_CANDIDATE_NOT_VALIDATED",
                       "Grouped candidate must be natively rederived once in this prepared source context");
    yyjson_val *model = af(candidate, "model"), *selection = af(binding, "selection");
    yyjson_mut_val *key = av2_key(c, source, witness, as(af(selection, "report_set_id")));
    yyjson_doc *key_doc = av2_imut(w, key);
    yyjson_val *expected_key = yyjson_doc_get_root(key_doc);
    if (w->status == BC_OK &&
        (!ap(af(binding, "source_plan_revision"), c->index) ||
         !ap(af(model, "source_plan_revision"), c->index) ||
         !ap(af(binding, "source_anchor_revision"), source) ||
         !ap(af(binding, "rsl_witness_revision"), witness) ||
         !ap(af(binding, "candidate_revision"), candidate) ||
         !ap(af(binding, "factor_model_revision"), model) ||
         !ae(af(binding, "formula_key_hash"), af(expected_key, "content_hash")) ||
         !ae(expected_key, af(model, "formula_key")) ||
         !ae(af(binding, "workspace_id"), af(c->facts, "workspace_id")) ||
         !ae(af(binding, "project_id"), af(c->facts, "project_id")) ||
         !ap(af(selection, "methodology_profile_revision"), af(c->facts, "methodology_profile")) ||
         !ap(af(selection, "lifecycle_plan_revision"), af(c->facts, "lifecycle_plan")) ||
         !ae(af(selection, "material_use_revision"), af(source, "material_use_revision")) ||
         !ae(af(selection, "quantity_revision"), af(source, "quantity_revision"))))
        (void)av2_fail(
            w, BC_INVALID_INPUT, "AVERAGE_V2_BINDING_PIN",
            "Compact binding must preserve its own material witness and the exact shared scalar group");
    yyjson_doc_free(key_doc);
    yyjson_val *product = adopted(c, index, "ProductRevision", af(selection, "product_revision")),
               *mapping = adopted(c, index, "MappingDecision", af(selection, "mapping_revision")),
               *impact = adopted(c, index, "ImpactObservation", af(selection, "impact_revision")),
               *declaration = adopted(c, index, "DeclarationRevision", af(selection, "declaration_revision")),
               *evidence = adopted(c, index, "Evidence", af(selection, "evidence_revision")),
               *resource =
                   adopted(c, index, "RevisionedResource", af(selection, "lifecycle_resource_revision"));
    if (w->status == BC_OK &&
        (!ae(product, af(candidate, "product_revision")) ||
         !ae(declaration, af(candidate, "engineering_declaration")) ||
         !ae(evidence, af(candidate, "source_evidence")) || !ai(af(mapping, "decision"), "accepted") ||
         !ae(af(mapping, "material_use_id"), af(af(source, "material_use_revision"), "id")) ||
         !ap(af(mapping, "product_revision"), product) ||
         !ai(af(resource, "resource_type"), "lifecycle_plan") ||
         !ae(af(resource, "project_id"), af(c->facts, "project_id")) ||
         !ae(af(resource, "payload"), af(c->facts, "lifecycle_plan"))))
        (void)av2_fail(
            w, BC_INVALID_INPUT, "AVERAGE_V2_ADOPTION_PIN",
            "Binding requires exact ordinary engineering source adoption and current material mapping");
    promoted_impact(w, impact, af(candidate, "derived_impact"));
    if (w->status == BC_OK && yyjson_arr_size(af(binding, "review_decision_refs")) != 3)
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_REVIEW_SET",
                       "Compact binding requires exactly the Evidence, Impact and Mapping review receipts");
    approval(c, index, binding, "Evidence", evidence, "evidence_anchor", "evidence_anchor");
    approval(c, index, binding, "ImpactObservation", impact, "impact_value", "impact_observation");
    approval(c, index, binding, "MappingDecision", mapping, "mapping", "mapping_decision");
    yyjson_mut_doc_free(w->doc);
    w->doc = NULL;
    return w->status;
}
