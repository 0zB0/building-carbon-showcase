#include "bc/average_replacements.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    BcAverageReplacementLimits limits;
    size_t checks, operations;
    yyjson_mut_doc *doc;
} Average;
static bool marker(yyjson_val *);
static yyjson_val *field(yyjson_val *v, const char *name) {
    return yyjson_obj_get(v, name);
}
static const char *string(yyjson_val *v, const char *name) {
    const char *s = yyjson_get_str(field(v, name));
    return s ? s : "";
}
static bool is(yyjson_val *v, const char *s) {
    return yyjson_equals_str(v, s);
}
static bool equal(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static BcStatus fail(Average *x, BcStatus status, const char *code, const char *message) {
    if (x->status == BC_OK)
        x->status = bc_error(x->error, status, code, "average_replacements", message);
    return x->status;
}
static bool step(Average *x) {
    if (x->status != BC_OK)
        return false;
    if (x->limits.cancelled && x->limits.cancelled(x->limits.cancellation_context)) {
        (void)fail(x, BC_CANCELLED, "AVERAGE_CANCELLED", "Average source derivation was cancelled");
        return false;
    }
    if (x->checks >= x->limits.max_reference_checks) {
        (void)fail(x, BC_RESOURCE_LIMIT, "AVERAGE_REFERENCE_LIMIT",
                   "Average source work exceeds its finite budget");
        return false;
    }
    ++x->checks;
    return true;
}
static void *allocate(void *context, size_t size) {
    return bc_alloc(context, size);
}
static void *resize(void *context, void *p, size_t old, size_t size) {
    return bc_resize(context, p, old, size);
}
static void release(void *context, void *p) {
    bc_free(context, p);
}
static yyjson_mut_val *object(Average *x) {
    yyjson_mut_val *v = x->status == BC_OK ? yyjson_mut_obj(x->doc) : NULL;
    if (!v && x->status == BC_OK)
        (void)fail(x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
    return v;
}
static yyjson_mut_val *array(Average *x) {
    yyjson_mut_val *v = x->status == BC_OK ? yyjson_mut_arr(x->doc) : NULL;
    if (!v && x->status == BC_OK)
        (void)fail(x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
    return v;
}
static void put(Average *x, yyjson_mut_val *v, const char *name, yyjson_mut_val *value) {
    if (x->status == BC_OK && (!value || !yyjson_mut_obj_add_val(x->doc, v, name, value)))
        (void)fail(x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
}
static void text(Average *x, yyjson_mut_val *v, const char *name, const char *value) {
    if (x->status == BC_OK)
        put(x, v, name, value ? yyjson_mut_strcpy(x->doc, value) : NULL);
}
static void copy(Average *x, yyjson_mut_val *v, const char *name, yyjson_val *value) {
    if (x->status == BC_OK)
        put(x, v, name, value ? yyjson_val_mut_copy(x->doc, value) : yyjson_mut_null(x->doc));
}
static void append(Average *x, yyjson_mut_val *v, yyjson_mut_val *value) {
    if (x->status == BC_OK && (!value || !yyjson_mut_arr_append(v, value)))
        (void)fail(x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
}
static void boolean(Average *x, yyjson_mut_val *v, const char *name, bool value) {
    if (x->status == BC_OK)
        put(x, v, name, yyjson_mut_bool(x->doc, value));
}
static void integer(Average *x, yyjson_mut_val *v, const char *name, size_t value) {
    char digits[32];
    (void)snprintf(digits, sizeof(digits), "%zu", value);
    if (x->status == BC_OK)
        put(x, v, name, yyjson_mut_rawcpy(x->doc, digits));
}
static yyjson_doc *immutable(Average *x, yyjson_mut_val *v) {
    yyjson_alc a = {allocate, resize, release, x->a};
    yyjson_doc *out = x->status == BC_OK ? yyjson_mut_val_imut_copy(v, &a) : NULL;
    if (!out && x->status == BC_OK)
        (void)fail(x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
    return out;
}
static void digest(Average *x, yyjson_val *v, char hash[65]) {
    if (x->status == BC_OK)
        x->status = bc_canonical_digest(x->a, BC_CANONICAL_BASE, v, "record", hash, x->error);
}
static void seal(Average *x, yyjson_mut_val *v) {
    yyjson_doc *doc = immutable(x, v);
    char hash[65];
    if (doc)
        digest(x, yyjson_doc_get_root(doc), hash);
    yyjson_doc_free(doc);
    if (x->status == BC_OK)
        text(x, v, "content_hash", hash);
}
static bool pin_matches(Average *x, yyjson_val *ref, yyjson_val *v) {
    if (!step(x))
        return false;
    char hash[65];
    if (!v || !equal(field(ref, "id"), field(v, "id"))) {
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_PIN", "Exact selected source identity is missing");
        return false;
    }
    digest(x, v, hash);
    if (x->status == BC_OK && (!is(field(ref, "content_hash"), hash) ||
                               (field(v, "content_hash") && !is(field(v, "content_hash"), hash))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_PIN", "Exact selected source contents changed");
    return x->status == BC_OK;
}
static yyjson_mut_val *pin(Average *x, yyjson_val *v) {
    yyjson_mut_val *out = object(x);
    copy(x, out, "id", field(v, "id"));
    copy(x, out, "content_hash", field(v, "content_hash"));
    return out;
}
static bool contains(Average *x, yyjson_val *values, yyjson_val *wanted) {
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    yyjson_val *value;
    while ((value = yyjson_arr_iter_next(&it)))
        if (step(x) && equal(value, wanted))
            return true;
    return false;
}
static yyjson_val *find(Average *x, yyjson_val *values, const char *key, yyjson_val *wanted) {
    yyjson_val *found = NULL, *value;
    yyjson_arr_iter it = yyjson_arr_iter_with(values);
    while (x->status == BC_OK && (value = yyjson_arr_iter_next(&it))) {
        if (step(x) && equal(field(value, key), wanted)) {
            if (found)
                (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_AMBIGUOUS",
                           "Source identity must resolve exactly once");
            found = value;
        }
    }
    return found;
}
static int compare(Average *x, BcStringView left, BcStringView right) {
    int order = 0;
    if (step(x))
        x->status = bc_decimal_compare_numbers(left, right, &order, x->error);
    return order;
}
static BcStringView view(BcString *s) {
    return (BcStringView){s->data, s->len};
}
static BcStringView literal(const char *s) {
    return (BcStringView){s, strlen(s)};
}
static void calculate(Average *x, BcDecimalOperation operation, BcStringView left, BcStringView right,
                      BcString *out) {
    *out = (BcString){0};
    if (!step(x))
        return;
    if (x->operations >= x->limits.max_decimal_operations) {
        (void)fail(x, BC_RESOURCE_LIMIT, "AVERAGE_OPERATION_LIMIT",
                   "Average decimal work exceeds its finite budget");
        return;
    }
    ++x->operations;
    uint32_t flags = 0;
    x->status =
        bc_decimal_calculate(x->a, operation, BC_DECIMAL_STRICT_V1, left, right, out, &flags, x->error);
}
static yyjson_val *rule(Average *x, yyjson_val *profile, const char *kind, const char *strategy) {
    yyjson_val *chosen = NULL, *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(profile, "rules"));
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (step(x) && is(field(v, "rule_kind"), kind)) {
            if (chosen)
                (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PROFILE_RULE_AMBIGUOUS",
                           "Average rule kind must be unique");
            chosen = v;
        }
    if (!chosen || !is(field(chosen, "strategy_id"), strategy) ||
        !is(field(chosen, "strategy_revision"), "1") ||
        !is(field(chosen, "choice_status"), "project_choice") ||
        !is(field(chosen, "verification_status"), "explicit_project_convention"))
        (void)fail(x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_PROFILE_OPT_IN_REQUIRED",
                   "Average accounting requires its exact explicit nonnormative profile strategy");
    return chosen;
}
static void reviewed(Average *x, yyjson_val *context, yyjson_val *subject, const char *scope) {
    yyjson_val *rows = field(context, "review_decisions"), *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(rows);
    bool accepted = false;
    yyjson_val *selected = NULL;
    const char *type = !strcmp(scope, "quantity_value") ? "quantity_observation"
                       : !strcmp(scope, "impact_value") ? "impact_observation"
                       : !strcmp(scope, "mapping")      ? "mapping_decision"
                                                        : "evidence_anchor";
    char hash[65];
    digest(x, subject, hash);
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        if (!step(x) || !equal(field(v, "subject_id"), field(subject, "id")) ||
            !is(field(v, "approval_scope"), scope) || !is(field(v, "subject_type"), type))
            continue;
        if (selected && !equal(selected, v))
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_EXACT_REVIEW_REQUIRED",
                       "One exact current approval per subject and scope is required");
        selected = v;
        if (!is(field(v, "subject_content_hash"), hash) || !is(field(v, "interpreted_value_hash"), hash) ||
            !equal(field(field(v, "subject_revision"), "id"), field(subject, "id")) ||
            !is(field(field(v, "subject_revision"), "content_hash"), hash))
            continue;
        accepted = is(field(v, "decision"), "accepted");
    }
    if (!accepted)
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_EXACT_REVIEW_REQUIRED",
                   "Exact source approval is absent or contradicted");
}
static void record(Average *x, const char *kind, yyjson_val *v, yyjson_val *workspace) {
    if (x->status == BC_OK)
        x->status = bc_schema_validate(x->schemas, "base", kind, v, x->error);
    char hash[65];
    digest(x, v, hash);
    if (x->status == BC_OK && ((field(v, "content_hash") ? !is(field(v, "content_hash"), hash)
                                                         : strcmp(kind, "ReviewDecision") != 0) ||
                               !equal(field(v, "workspace_id"), workspace)))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_PIN", "Source record seal or workspace differs");
}
static void evidence_closure(Average *x, yyjson_val *context, yyjson_val *value, size_t depth) {
    if (!step(x) || !value)
        return;
    if (depth > 64) {
        (void)fail(x, BC_RESOURCE_LIMIT, "AVERAGE_SOURCE_DEPTH", "Source evidence nesting exceeds its bound");
        return;
    }
    if (yyjson_is_obj(value)) {
        yyjson_val *id, *key;
        yyjson_arr_iter ids = yyjson_arr_iter_with(field(value, "evidence_ids"));
        while (x->status == BC_OK && (id = yyjson_arr_iter_next(&ids)))
            if (!find(x, field(context, "evidence"), "id", id) && x->status == BC_OK)
                (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_EVIDENCE_MISSING",
                           "Every declared source evidence reference must remain in the captured closure");
        yyjson_obj_iter it = yyjson_obj_iter_with(value);
        while (x->status == BC_OK && (key = yyjson_obj_iter_next(&it)))
            evidence_closure(x, context, yyjson_obj_iter_get_val(key), depth + 1);
    } else if (yyjson_is_arr(value)) {
        yyjson_val *v;
        yyjson_arr_iter it = yyjson_arr_iter_with(value);
        while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it)))
            evidence_closure(x, context, v, depth + 1);
    }
}
static yyjson_val *validate_context(Average *x, yyjson_val *context) {
    if (x->status == BC_OK)
        x->status = bc_schema_validate(x->schemas, "average_rt", "SourceContext", context, x->error);
    yyjson_val *project = field(context, "project_revision"), *workspace = field(project, "workspace_id");
    yyjson_val *anchor = field(context, "source_anchor"), *selection = field(anchor, "source_selection");
    char anchor_hash[65], selection_hash[65];
    digest(x, anchor, anchor_hash);
    digest(x, selection, selection_hash);
    if (x->status == BC_OK &&
        (!is(field(anchor, "content_hash"), anchor_hash) ||
         !is(field(selection, "content_hash"), selection_hash) ||
         !equal(field(anchor, "workspace_id"), workspace) ||
         !equal(field(anchor, "project_id"), field(project, "project_id")) ||
         !pin_matches(x, field(selection, "project_revision"), project) ||
         !pin_matches(x, field(selection, "methodology_profile_revision"),
                      field(context, "methodology_profile")) ||
         !pin_matches(x, field(anchor, "material_use_revision"), field(context, "material_use")) ||
         !pin_matches(x, field(anchor, "quantity_revision"), field(context, "quantity_observation")) ||
         !pin_matches(x, field(anchor, "product_revision"), field(context, "product_revision")) ||
         !pin_matches(x, field(anchor, "mapping_revision"), field(context, "mapping_decision")) ||
         !pin_matches(x, field(anchor, "original_factor_revision"), field(context, "original_impact")) ||
         !pin_matches(x, field(anchor, "lifecycle_plan_revision"), field(context, "lifecycle_plan")) ||
         !equal(field(anchor, "source_event"), field(context, "source_event")) ||
         !equal(field(anchor, "source_flow"), field(context, "source_flow"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_ANCHOR_PIN",
                   "Native source anchor and selected source records must be exact");
    static const char *const names[][2] = {{"project_revision", "Project"},
                                           {"methodology_profile", "MethodologyProfileRevision"},
                                           {"lifecycle_resource_revision", "RevisionedResource"},
                                           {"lifecycle_plan", "LifecyclePlan"},
                                           {"material_use", "MaterialUseRevision"},
                                           {"quantity_observation", "QuantityObservation"},
                                           {"product_revision", "ProductRevision"},
                                           {"mapping_decision", "MappingDecision"},
                                           {"original_impact", "ImpactObservation"},
                                           {"original_declaration", "DeclarationRevision"},
                                           {"source_event", "LifecycleEvent"},
                                           {"source_flow", "PhysicalFlow"}};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && step(x); ++i)
        record(x, names[i][1], field(context, names[i][0]), workspace);
    yyjson_val *profile = field(context, "methodology_profile"), *plan = field(context, "lifecycle_plan"),
               *resource = field(context, "lifecycle_resource_revision"),
               *material = field(context, "material_use"), *quantity = field(context, "quantity_observation"),
               *product = field(context, "product_revision"), *mapping = field(context, "mapping_decision"),
               *impact = field(context, "original_impact"),
               *declaration = field(context, "original_declaration"), *event = field(context, "source_event"),
               *flow = field(context, "source_flow");
    if (x->status == BC_OK)
        x->status = bc_calculation_validate_profile(x->a, x->schemas, profile, x->error);
    if (x->status == BC_OK &&
        (!yyjson_is_false(field(profile, "normative_compliance_claim")) ||
         !equal(field(project, "methodology_profile_revision_id"), field(profile, "id")) ||
         !equal(field(plan, "project_id"), field(project, "project_id")) ||
         !equal(field(resource, "project_id"), field(project, "project_id")) ||
         !is(field(resource, "resource_type"), "lifecycle_plan") || !equal(field(resource, "payload"), plan)))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_SCOPE",
                   "Average requires its exact project plan and nonnormative profile");
    yyjson_val *count_rule = rule(x, profile, "replacement_count", BC_AVERAGE_REPLACEMENT_COUNT);
    (void)rule(x, profile, "replacement_schedule", BC_AVERAGE_REPLACEMENT_SCHEDULE);
    yyjson_val *parameters = field(count_rule, "parameters");
    if (x->status == BC_OK &&
        (!is(field(field(parameters, "formula"), "literal"), "max(0,divide_28_HALF_EVEN(T,RSL)-1)") ||
         !is(field(parameters, "precision"), "28") ||
         !is(field(field(parameters, "rounding"), "literal"), "ROUND_HALF_EVEN") ||
         !yyjson_is_false(field(parameters, "initial_included")) ||
         !is(field(field(parameters, "count_rounding"), "literal"), "none") ||
         !is(field(field(parameters, "period_attribution"), "literal"), "whole_reference_period_B4") ||
         !is(field(field(parameters, "time_anchor"), "literal"), "genuine_installation_only") ||
         !is(field(field(parameters, "factor_temporal_policy"), "literal"), "static_explicit") ||
         !is(field(field(parameters, "source_production_module"), "literal"), "A1-A3") ||
         !is(field(field(parameters, "derived_reporting_module"), "literal"), "B4") ||
         !is(field(field(parameters, "process_scope"), "literal"), "replacement_production_only") ||
         !is(field(field(parameters, "terminal_instance_history"), "literal"),
             "not_modelled_outside_supported_scope") ||
         !is(field(field(parameters, "transport_installation_disposal"), "literal"),
             "outside_supported_scope")))
        (void)fail(x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_FORMULA_UNSUPPORTED",
                   "Average formula, precision and attribution parameters must be exact");
    yyjson_val *period = field(project, "reference_period");
    if (x->status == BC_OK && (!is(field(field(period, "unit"), "unit_id"), "year") ||
                               !is(field(field(period, "unit"), "dimension"), "time") ||
                               !equal(field(field(period, "unit"), "registry_revision_id"),
                                      field(field(profile, "module_registry"), "id")) ||
                               compare(x, bc_json_string(field(period, "value")), literal("0")) <= 0))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PERIOD_UNITS",
                   "Reference period must be known positive BASE years");
    yyjson_val *life = find(x, field(plan, "service_lives"), "material_use_id", field(material, "id"));
    if (x->status == BC_OK &&
        (!life || !is(field(field(field(life, "value"), "unit"), "unit_id"), "year") ||
         !equal(field(field(life, "value"), "unit"), field(period, "unit")) ||
         yyjson_arr_size(field(life, "conditions")) ||
         compare(x, bc_json_string(field(field(life, "value"), "value")), literal("0")) <= 0))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_RSL_REQUIRED",
                   "Exactly one unconditional positive source service life in BASE years is required");
    if (x->status == BC_OK &&
        (!is(field(material, "inclusion"), "included") || !is(field(event, "event_type"), "install") ||
         !is(field(event, "time_years"), "0") || field(event, "previous_instance_id") ||
         !yyjson_is_str(field(event, "new_instance_id")) ||
         !equal(field(event, "physical_scope_id"), field(material, "physical_scope_id")) ||
         !is(field(flow, "purpose"), "installed_product") ||
         !equal(field(flow, "event_id"), field(event, "id")) ||
         !equal(field(flow, "scope_id"), field(material, "physical_scope_id")) ||
         !equal(field(flow, "quantity_observation_id"), field(quantity, "id")) ||
         !equal(field(field(flow, "activity"), "unit"), field(quantity, "unit")) ||
         !equal(field(field(flow, "activity"), "value"), field(quantity, "value"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_INSTALLATION_ANCHOR",
                   "Average v1 requires the exact genuine newly installed source at period start");
    yyjson_val *events = field(plan, "events"), *v;
    if (x->status == BC_OK && yyjson_arr_size(field(plan, "process_overrides")))
        (void)fail(x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_SOURCE_PROCESS_UNSUPPORTED",
                   "Period production does not reinterpret an authored process override");
    yyjson_arr_iter it = yyjson_arr_iter_with(events);
    bool actual_install = false;
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (step(x) && equal(field(v, "physical_scope_id"), field(material, "physical_scope_id"))) {
            if (equal(v, event))
                actual_install = true;
            else
                (void)fail(x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_PHYSICAL_HISTORY_UNSUPPORTED",
                           "Mean accounting cannot claim another replacement, removal or terminal cohort");
        }
    if (!actual_install && !is(field(anchor, "installation_origin"), "native_initial_source_rule") &&
        x->status == BC_OK)
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_INSTALLATION_ANCHOR",
                   "Installation must be the exact plan event or the native initial-source rule");
    it = yyjson_arr_iter_with(field(plan, "end_of_life_routes"));
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (step(x) && equal(field(v, "material_use_id"), field(material, "id")))
            (void)fail(x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_TERMINAL_HISTORY_UNAVAILABLE",
                       "Average v1 does not identify a terminal physical instance");
    if (x->status == BC_OK &&
        (!is(field(quantity, "value_state"), "known") ||
         !is(field(field(quantity, "status"), "review"), "accepted") ||
         !is(field(mapping, "decision"), "accepted") ||
         !equal(field(mapping, "material_use_id"), field(material, "id")) ||
         !pin_matches(x, field(mapping, "product_revision"), product) ||
         !is(field(field(impact, "status"), "review"), "accepted") ||
         !is(field(impact, "declaration_state"), "declared") ||
         !equal(field(impact, "product_variant_id"), field(product, "product_variant_id")) ||
         !equal(field(impact, "declaration_revision_id"), field(declaration, "id")) ||
         !contains(x, field(product, "declaration_revision_ids"), field(declaration, "id"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_IDENTITY",
                   "Source quantity, mapped product and original factor identity must remain exact");
    if (x->status == BC_OK &&
        (marker(impact) ||
         is(field(declaration, "program_operator_namespace"),
            "urn:building-carbon:engineering-average-replacements") ||
         yyjson_arr_size(field(impact, "covered_module_ids")) != 1 ||
         !is(yyjson_arr_get(field(impact, "covered_module_ids"), 0), "A1-A3") ||
         !is(field(field(impact, "numerator_unit"), "unit_id"), "kgCO2e") ||
         !equal(field(field(impact, "reference_basis"), "unit"), field(quantity, "unit")) ||
         compare(x, bc_json_string(field(field(impact, "reference_basis"), "quantity")), literal("0")) <= 0))
        (void)fail(
            x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_SOURCE_BASIS_UNSUPPORTED",
            "V1 derives replacement production only from exact A1-A3 per matching installed reference unit");
    yyjson_val *report =
        find(x, field(profile, "report_sets"), "report_set_id", field(context, "report_set_id"));
    bool b4 = false, production = false;
    it = yyjson_arr_iter_with(field(report, "module_refs"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (step(x)) {
            b4 |= is(field(v, "module_id"), "B4");
            production |= is(field(v, "module_id"), "A1-A3");
            if (!is(field(v, "module_id"), "B4") && !is(field(v, "module_id"), "A1-A3"))
                (void)fail(x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_REPORT_SCOPE_UNSUPPORTED",
                           "Average v1 supports initial and replacement production only");
        }
    if ((!b4 || !production) && x->status == BC_OK)
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_REPORT_SET",
                   "The exact narrow view must include A1-A3 and B4");
    yyjson_val *allowed_method = find(x, field(profile, "allowed_methods"), "method_revision_id",
                                      field(field(impact, "method"), "method_revision_id"));
    if (x->status == BC_OK && (!equal(field(impact, "method"), allowed_method) ||
                               !equal(field(impact, "module_registry_revision_id"),
                                      field(field(profile, "module_registry"), "id"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_FACTOR_METHOD",
                   "Original production must retain the selected exact method and registry");
    it = yyjson_arr_iter_with(field(context, "review_decisions"));
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (step(x))
            record(x, "ReviewDecision", v, workspace);
    reviewed(x, context, quantity, "quantity_value");
    reviewed(x, context, impact, "impact_value");
    reviewed(x, context, mapping, "mapping");
    it = yyjson_arr_iter_with(field(context, "evidence"));
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        record(x, "Evidence", v, workspace);
        reviewed(x, context, v, "evidence_anchor");
        yyjson_val *artifact =
            find(x, field(context, "source_artifacts"), "artifact_id", field(v, "source_document_id"));
        if (x->status == BC_OK &&
            (!artifact || !equal(field(artifact, "sha256"), field(v, "source_content_hash"))))
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SOURCE_ARTIFACT_PIN",
                       "Original source bytes require exact metadata pins");
    }
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && step(x); i++)
        evidence_closure(x, context, field(context, names[i][0]), 0);
    return x->status == BC_OK ? life : NULL;
}

BcAverageReplacementLimits bc_average_replacement_limits(void) {
    return (BcAverageReplacementLimits){2000000u, 10000u, NULL, NULL};
}
static Average begin(BcAllocator *a, BcSchemaRegistry *schemas, const BcAverageReplacementLimits *limits,
                     BcError *error) {
    Average x = {.a = a, .schemas = schemas, .error = error, .limits = bc_average_replacement_limits()};
    if (limits)
        x.limits = *limits;
    yyjson_alc alc = {allocate, resize, release, a};
    x.doc = yyjson_mut_doc_new(&alc);
    if (!x.doc)
        (void)fail(&x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
    return x;
}
static void metadata(Average *x, yyjson_mut_val *v, const char *id, yyjson_val *context,
                     const BcAverageReplacementMetadata *m) {
    text(x, v, "id", id);
    copy(x, v, "workspace_id", field(field(context, "project_revision"), "workspace_id"));
    copy(x, v, "project_id", field(field(context, "project_revision"), "project_id"));
    text(x, v, "created_at", m->created_at);
    text(x, v, "created_by", m->created_by);
}
static void replace_text(Average *x, yyjson_mut_val *v, const char *name, const char *value) {
    if (x->status != BC_OK)
        return;
    yyjson_mut_obj_remove_key(v, name);
    text(x, v, name, value);
}
static void evidence_ids(Average *x, yyjson_mut_val *v, yyjson_val *original, const char *proof_id) {
    yyjson_mut_val *ids = array(x);
    yyjson_arr_iter it = yyjson_arr_iter_with(original);
    yyjson_val *id;
    bool found = false;
    while (x->status == BC_OK && (id = yyjson_arr_iter_next(&it))) {
        found |= is(id, proof_id);
        append(x, ids, yyjson_val_mut_copy(x->doc, id));
    }
    if (!found)
        append(x, ids, x->status == BC_OK ? yyjson_mut_strcpy(x->doc, proof_id) : NULL);
    if (x->status == BC_OK)
        yyjson_mut_obj_remove_key(v, "evidence_ids");
    put(x, v, "evidence_ids", ids);
}
static void prepare(Average *x, yyjson_val *context, const BcAverageReplacementMetadata *m,
                    yyjson_mut_val **out, BcString *source_json) {
    yyjson_val *life = validate_context(x, context);
    if (x->status != BC_OK)
        return;
    if (!m || !m->created_at || strlen(m->created_at) < 20) {
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_METADATA",
                   "Exact caller-owned publication metadata is required");
        return;
    }
    BcString quotient = {0}, count = {0}, value = {0};
    yyjson_val *original = field(context, "original_impact"),
               *period = field(field(context, "project_revision"), "reference_period");
    calculate(x, BC_DECIMAL_DIVIDE, bc_json_string(field(period, "value")),
              bc_json_string(field(field(life, "value"), "value")), &quotient);
    if (x->status == BC_OK)
        calculate(x, BC_DECIMAL_SUBTRACT, view(&quotient), literal("1"), &count);
    if (x->status == BC_OK && compare(x, view(&count), literal("0")) < 0) {
        bc_string_free(&count);
        x->status = bc_decimal_normalize_number(x->a, literal("0"), &count, x->error);
    }
    if (x->status == BC_OK)
        calculate(x, BC_DECIMAL_MULTIPLY, bc_json_string(field(original, "value")), view(&count), &value);
    yyjson_mut_val *model = object(x), *ids = object(x), *calculation = object(x);
    metadata(x, model, m->model_id, context, m);
    text(x, model, "contract_version", "0.1.0");
    text(x, model, "engine_revision", BC_AVERAGE_REPLACEMENT_ENGINE);
    text(x, model, "guard_binary_sha256", m->guard_binary_sha256);
    const char *const keys[] = {"proposal_id",         "artifact_id",
                                "evidence_id",         "declaration_revision_id",
                                "product_revision_id", "factor_observation_id"};
    const char *const values[] = {m->proposal_id,         m->artifact_id,
                                  m->evidence_id,         m->declaration_revision_id,
                                  m->product_revision_id, m->factor_observation_id};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        text(x, ids, keys[i], values[i]);
    put(x, model, "candidate_ids", ids);
    copy(x, model, "source_context", context);
    char life_hash[65];
    digest(x, life, life_hash);
    if (x->status == BC_OK)
        text(x, model, "service_life_source_hash", life_hash);
    text(x, calculation, "formula", "max(0,divide_28_HALF_EVEN(T,RSL)-1)");
    integer(x, calculation, "precision", 28);
    text(x, calculation, "rounding", "ROUND_HALF_EVEN");
    text(x, calculation, "count_rounding", "none");
    boolean(x, calculation, "initial_installation_included", false);
    text(x, calculation, "factor_temporal_policy", "static_explicit");
    text(x, calculation, "period_start_years", "0");
    copy(x, calculation, "reference_period_years", field(period, "value"));
    copy(x, calculation, "service_life_years", field(field(life, "value"), "value"));
    if (x->status == BC_OK) {
        text(x, calculation, "quotient", quotient.data);
        text(x, calculation, "replacement_count", count.data);
    }
    copy(x, calculation, "source_factor_value", field(original, "value"));
    if (x->status == BC_OK)
        text(x, calculation, "derived_factor_value", value.data);
    text(x, calculation, "reporting_module_id", "B4");
    integer(x, calculation, "physical_replacement_events_emitted", 0);
    text(x, calculation, "terminal_instance_history", "not_modelled_outside_supported_scope");
    text(x, calculation, "anchor_semantics", "genuine_installation_provenance_not_B4_occurrence_time");
    put(x, model, "calculation", calculation);
    boolean(x, model, "normative", false);
    seal(x, model);
    yyjson_doc *model_doc = immutable(x, model);
    yyjson_val *model_value = model_doc ? yyjson_doc_get_root(model_doc) : NULL;
    if (x->status == BC_OK)
        x->status = bc_schema_validate(x->schemas, "average_rt", "ModelRevision", model_value, x->error);
    if (x->status == BC_OK)
        x->status = bc_canonical_encode(x->a, BC_CANONICAL_BASE, model_value, "", source_json, x->error);
    char raw_hash[65];
    if (x->status == BC_OK)
        x->status = bc_sha256(source_json->data, source_json->len, raw_hash, x->error);
    yyjson_mut_val *proposal = object(x), *artifact = object(x), *evidence = object(x), *locator = object(x);
    metadata(x, proposal, m->proposal_id, context, m);
    copy(x, proposal, "model", model_value);
    text(x, artifact, "artifact_id", m->artifact_id);
    if (x->status == BC_OK)
        text(x, artifact, "sha256", raw_hash);
    integer(x, artifact, "byte_length", source_json->len);
    text(x, artifact, "media_type", "application/vnd.building-carbon.average-replacement-model+json");
    text(x, artifact, "redistribution", "reference_only");
    put(x, proposal, "source_document", artifact);
    metadata(x, evidence, m->evidence_id, context, m);
    if (x->status == BC_OK)
        yyjson_mut_obj_remove_key(evidence, "project_id");
    text(x, evidence, "source_document_id", m->artifact_id);
    if (x->status == BC_OK)
        text(x, evidence, "source_content_hash", raw_hash);
    text(x, locator, "kind", "json");
    text(x, locator, "pointer", "");
    put(x, evidence, "locator", locator);
    if (x->status == BC_OK)
        text(x, evidence, "source_text", source_json->data);
    text(x, evidence, "supported_claim",
         "Native nonnormative period-average replacement production; installation is provenance, not a B4 "
         "occurrence date");
    seal(x, evidence);
    put(x, proposal, "source_evidence", evidence);
    yyjson_mut_val *declaration = object(x);
    metadata(x, declaration, m->declaration_revision_id, context, m);
    if (x->status == BC_OK)
        yyjson_mut_obj_remove_key(declaration, "project_id");
    text(x, declaration, "declaration_id", m->model_id);
    text(x, declaration, "version", "1");
    text(x, declaration, "program_operator_namespace",
         "urn:building-carbon:engineering-average-replacements");
    text(x, declaration, "program_document_id", m->model_id);
    yyjson_mut_val *standards = array(x), *pcrs = array(x);
    append(
        x, standards,
        x->status == BC_OK
            ? yyjson_mut_strcpy(
                  x->doc,
                  "No normative standard claimed; explicit engineering average production convention 0.1.0")
            : NULL);
    append(x, pcrs,
           x->status == BC_OK
               ? yyjson_mut_strcpy(x->doc,
                                   "No PCR claimed; native nonnormative period-production calculation only")
               : NULL);
    put(x, declaration, "standard_references", standards);
    put(x, declaration, "pcr_references", pcrs);
    char date[11];
    memcpy(date, m->created_at, 10);
    date[10] = '\0';
    text(x, declaration, "valid_from", date);
    copy(x, declaration, "valid_until", field(field(context, "original_declaration"), "valid_until"));
    text(x, declaration, "declaration_status", "active");
    text(x, declaration, "third_party_verification", "not_verified");
    yyjson_mut_val *ev_ids = array(x);
    append(x, ev_ids, x->status == BC_OK ? yyjson_mut_strcpy(x->doc, m->evidence_id) : NULL);
    put(x, declaration, "evidence_ids", ev_ids);
    seal(x, declaration);
    put(x, proposal, "engineering_declaration", declaration);
    yyjson_mut_val *product =
        x->status == BC_OK ? yyjson_val_mut_copy(x->doc, field(context, "product_revision")) : NULL;
    replace_text(x, product, "id", m->product_revision_id);
    replace_text(x, product, "created_at", m->created_at);
    replace_text(x, product, "created_by", m->created_by);
    replace_text(x, product, "version", "average-replacements-metadata/1");
    yyjson_mut_val *declarations =
        x->status == BC_OK ? yyjson_mut_obj_get(product, "declaration_revision_ids") : NULL;
    append(x, declarations,
           x->status == BC_OK ? yyjson_mut_strcpy(x->doc, m->declaration_revision_id) : NULL);
    if (x->status == BC_OK)
        yyjson_mut_obj_remove_key(product, "content_hash");
    seal(x, product);
    put(x, proposal, "product_revision", product);
    yyjson_mut_val *impact = x->status == BC_OK ? yyjson_val_mut_copy(x->doc, original) : NULL;
    replace_text(x, impact, "id", m->factor_observation_id);
    replace_text(x, impact, "created_at", m->created_at);
    replace_text(x, impact, "created_by", m->created_by);
    replace_text(x, impact, "declaration_revision_id", m->declaration_revision_id);
    replace_text(x, impact, "source_scenario_id", m->model_id);
    if (x->status == BC_OK) {
        replace_text(x, impact, "value", value.data);
        replace_text(x, impact, "raw_value", value.data);
    }
    replace_text(x, impact, "reason",
                 "Separate native engineering period aggregate; original source observation is unchanged");
    replace_text(x, impact, "rule_id", BC_AVERAGE_REPLACEMENT_COUNT);
    yyjson_mut_val *modules = array(x);
    append(x, modules, x->status == BC_OK ? yyjson_mut_strcpy(x->doc, "B4") : NULL);
    if (x->status == BC_OK)
        yyjson_mut_obj_remove_key(impact, "covered_module_ids");
    put(x, impact, "covered_module_ids", modules);
    yyjson_mut_val *status = x->status == BC_OK ? yyjson_mut_obj_get(impact, "status") : NULL;
    replace_text(x, status, "acquisition", "structured_import");
    replace_text(x, status, "review", "candidate");
    evidence_ids(x, impact, field(original, "evidence_ids"), m->evidence_id);
    yyjson_mut_val *basis = x->status == BC_OK ? yyjson_mut_obj_get(impact, "reference_basis") : NULL;
    yyjson_mut_val *conditions = x->status == BC_OK ? yyjson_mut_obj_get(basis, "conditions") : NULL;
    yyjson_mut_val *condition = object(x);
    text(x, condition, "property_namespace", BC_AVERAGE_REPLACEMENT_NAMESPACE);
    text(x, condition, "property_id", "model_revision_hash");
    text(x, condition, "property_revision", "1");
    text(x, condition, "operator", "eq");
    copy(x, condition, "value", field(model_value, "content_hash"));
    ev_ids = array(x);
    append(x, ev_ids, x->status == BC_OK ? yyjson_mut_strcpy(x->doc, m->evidence_id) : NULL);
    put(x, condition, "evidence_ids", ev_ids);
    append(x, conditions, condition);
    if (x->status == BC_OK)
        yyjson_mut_obj_remove_key(impact, "content_hash");
    seal(x, impact);
    put(x, proposal, "derived_impact", impact);
    text(x, proposal, "state", "candidate_requires_ordinary_source_adoption_and_human_reviews");
    boolean(x, proposal, "normative", false);
    seal(x, proposal);
    *out = proposal;
    yyjson_doc_free(model_doc);
    bc_string_free(&quotient);
    bc_string_free(&count);
    bc_string_free(&value);
}
BcStatus bc_average_replacement_prepare(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *context,
                                        const BcAverageReplacementMetadata *m,
                                        const BcAverageReplacementLimits *limits, size_t *checks,
                                        BcJson *proposal, BcString *source_json, BcError *error) {
    if (proposal)
        *proposal = (BcJson){0};
    if (source_json)
        *source_json = (BcString){0};
    if (checks)
        *checks = 0;
    if (!a || !schemas || !context || !m || !proposal || !source_json)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "",
                        "Average prepare requires exact source context and owned outputs");
    Average x = begin(a, schemas, limits, error);
    yyjson_mut_val *result = NULL;
    if (x.status == BC_OK)
        prepare(&x, context, m, &result, source_json);
    yyjson_doc *doc = immutable(&x, result);
    if (x.status == BC_OK)
        x.status =
            bc_schema_validate(schemas, "average_rt", "PreparedCandidate", yyjson_doc_get_root(doc), error);
    if (x.status == BC_OK) {
        proposal->doc = doc;
        proposal->allocator = a;
    } else {
        yyjson_doc_free(doc);
        bc_string_free(source_json);
    }
    if (checks)
        *checks = x.checks;
    yyjson_mut_doc_free(x.doc);
    return x.status;
}
static void validate_proposal(Average *x, yyjson_val *proposal) {
    if (x->status == BC_OK)
        x->status = bc_schema_validate(x->schemas, "average_rt", "PreparedCandidate", proposal, x->error);
    yyjson_val *model = field(proposal, "model"), *ids = field(model, "candidate_ids");
    BcAverageReplacementMetadata m = {string(ids, "proposal_id"),
                                      string(model, "id"),
                                      string(ids, "artifact_id"),
                                      string(ids, "evidence_id"),
                                      string(ids, "declaration_revision_id"),
                                      string(ids, "product_revision_id"),
                                      string(ids, "factor_observation_id"),
                                      string(model, "created_at"),
                                      string(model, "created_by"),
                                      string(model, "guard_binary_sha256")};
    yyjson_mut_val *expected = NULL;
    BcString raw = {0};
    if (x->status == BC_OK)
        prepare(x, field(model, "source_context"), &m, &expected, &raw);
    yyjson_doc *doc = immutable(x, expected);
    char actual_hash[65], expected_hash[65];
    if (x->status == BC_OK)
        digest(x, proposal, actual_hash);
    if (x->status == BC_OK)
        digest(x, yyjson_doc_get_root(doc), expected_hash);
    if (x->status == BC_OK &&
        (strcmp(actual_hash, expected_hash) || !is(field(proposal, "content_hash"), expected_hash)))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PROPOSAL_DERIVATION",
                   "Persisted candidate differs from its exact native derivation");
    yyjson_doc_free(doc);
    bc_string_free(&raw);
}
BcStatus bc_average_replacement_validate_proposal(BcAllocator *a, BcSchemaRegistry *schemas,
                                                  yyjson_val *proposal,
                                                  const BcAverageReplacementLimits *limits, BcError *error) {
    if (!a || !schemas || !proposal)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "", "Average proposal is required");
    Average x = begin(a, schemas, limits, error);
    validate_proposal(&x, proposal);
    yyjson_mut_doc_free(x.doc);
    return x.status;
}

static bool marker(yyjson_val *impact) {
    if (is(field(impact, "rule_id"), BC_AVERAGE_REPLACEMENT_COUNT))
        return true;
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(field(impact, "reference_basis"), "conditions"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(field(v, "property_namespace"), BC_AVERAGE_REPLACEMENT_NAMESPACE))
            return true;
    return false;
}
static bool selected_id(yyjson_val *bundle, yyjson_val *id) {
    yyjson_val *selection, *factor;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(bundle, "factor_selections"));
    while ((selection = yyjson_arr_iter_next(&it))) {
        yyjson_arr_iter ids = yyjson_arr_iter_with(field(selection, "factor_observation_ids"));
        while ((factor = yyjson_arr_iter_next(&ids)))
            if (equal(id, factor))
                return true;
    }
    return false;
}
static bool marked_source(yyjson_val *bundle, yyjson_val *impact) {
    if (marker(impact))
        return true;
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(bundle, "declaration_revisions"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (equal(field(v, "id"), field(impact, "declaration_revision_id")) &&
            is(field(v, "program_operator_namespace"),
               "urn:building-carbon:engineering-average-replacements"))
            return true;
    yyjson_val *id;
    it = yyjson_arr_iter_with(field(impact, "evidence_ids"));
    while ((id = yyjson_arr_iter_next(&it))) {
        yyjson_val *evidence;
        yyjson_arr_iter rows = yyjson_arr_iter_with(field(bundle, "evidence"));
        while ((evidence = yyjson_arr_iter_next(&rows)))
            if (equal(field(evidence, "id"), id)) {
                yyjson_val *source;
                yyjson_arr_iter sources = yyjson_arr_iter_with(field(bundle, "source_artifacts"));
                while ((source = yyjson_arr_iter_next(&sources)))
                    if (equal(field(source, "artifact_id"), field(evidence, "source_document_id")) &&
                        is(field(source, "media_type"),
                           "application/vnd.building-carbon.average-replacement-model+json"))
                        return true;
            }
    }
    return false;
}
bool bc_average_replacement_capture_required(yyjson_val *bundle) {
    if (field(bundle, "base_bundle"))
        bundle = field(bundle, "base_bundle");
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(field(bundle, "methodology_profile"), "rules"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(field(v, "strategy_id"), BC_AVERAGE_REPLACEMENT_COUNT) ||
            is(field(v, "strategy_id"), BC_AVERAGE_REPLACEMENT_SCHEDULE))
            return true;
    /* No allocation or selected-record cross-product for ordinary legacy data. */
    bool possible = false;
    it = yyjson_arr_iter_with(field(bundle, "factor_observations"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (marker(v))
            possible = true;
    it = yyjson_arr_iter_with(field(bundle, "declaration_revisions"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(field(v, "program_operator_namespace"),
               "urn:building-carbon:engineering-average-replacements"))
            possible = true;
    it = yyjson_arr_iter_with(field(bundle, "source_artifacts"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(field(v, "media_type"), "application/vnd.building-carbon.average-replacement-model+json"))
            possible = true;
    if (!possible)
        return false;
    it = yyjson_arr_iter_with(field(bundle, "factor_observations"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (selected_id(bundle, field(v, "id")) && marked_source(bundle, v))
            return true;
    return false;
}
static bool semantic_record_equal(yyjson_val *a, yyjson_val *b, const char *const *names, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (!equal(field(a, names[i]), field(b, names[i])))
            return false;
    return true;
}
static yyjson_val *installation_flow(Average *x, yyjson_val *base, yyjson_val *source) {
    yyjson_val *wanted = field(source, "source_flow"), *v, *found = NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(base, "physical_flows"));
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it))) {
        if (!step(x) || !is(field(v, "purpose"), "installed_product") ||
            !equal(field(v, "scope_id"), field(wanted, "scope_id")) ||
            !equal(field(v, "quantity_observation_id"), field(wanted, "quantity_observation_id")))
            continue;
        if (found)
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_INSTALLATION_ANCHOR",
                       "Installation source must resolve exactly once");
        found = v;
    }
    return found;
}
static bool approved_impact(Average *x, yyjson_val *candidate, yyjson_val *approved) {
    if (!is(field(field(approved, "status"), "review"), "accepted"))
        return false;
    yyjson_mut_val *value = x->status == BC_OK ? yyjson_val_mut_copy(x->doc, approved) : NULL;
    if (!value && x->status == BC_OK)
        (void)fail(x, BC_OUT_OF_MEMORY, "AVERAGE_MEMORY", "Average allocation failed");
    yyjson_mut_val *status = value ? yyjson_mut_obj_get(value, "status") : NULL;
    const char *metadata_fields[] = {"id", "created_at", "created_by"};
    for (size_t i = 0; i < sizeof(metadata_fields) / sizeof(metadata_fields[0]); i++)
        replace_text(x, value, metadata_fields[i], string(candidate, metadata_fields[i]));
    replace_text(x, status, "review", "candidate");
    if (value)
        yyjson_mut_obj_remove_key(value, "content_hash");
    seal(x, value);
    yyjson_doc *doc = immutable(x, value);
    bool matches = doc && pin_matches(x, candidate, yyjson_doc_get_root(doc));
    yyjson_doc_free(doc);
    return matches;
}
static void validate_binding(Average *x, yyjson_val *binding) {
    if (x->status == BC_OK)
        x->status = bc_schema_validate(x->schemas, "average_rt", "Binding", binding, x->error);
    char hash[65];
    digest(x, binding, hash);
    if (x->status == BC_OK && !is(field(binding, "content_hash"), hash))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_BINDING_HASH", "Average binding seal differs");
    yyjson_val *proposal = field(binding, "proposal"), *model = field(proposal, "model"),
               *source = field(model, "source_context"), *target = field(binding, "selection"),
               *accepted = field(binding, "accepted_records"), *impact = field(accepted, "derived_impact"),
               *product = field(accepted, "product_revision"), *mapping = field(accepted, "mapping_decision"),
               *declaration = field(accepted, "engineering_declaration"),
               *evidence = field(accepted, "source_evidence");
    validate_proposal(x, proposal);
    if (x->status == BC_OK && (!pin_matches(x, field(proposal, "product_revision"), product) ||
                               !pin_matches(x, field(proposal, "engineering_declaration"), declaration) ||
                               !pin_matches(x, field(proposal, "source_evidence"), evidence) ||
                               !approved_impact(x, field(proposal, "derived_impact"), impact)))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_APPROVED_CANDIDATE_CHANGED",
                   "Ordinary approval must preserve the exact native engineering candidate");
    const char *const kinds[] = {"ProductRevision", "MappingDecision", "ImpactObservation",
                                 "DeclarationRevision", "Evidence"};
    yyjson_val *values[] = {product, mapping, impact, declaration, evidence};
    const char *const pin_names[] = {"product_revision", "mapping_revision", "impact_revision",
                                     "declaration_revision", "evidence_revision"};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]) && step(x); ++i) {
        record(x, kinds[i], values[i], field(binding, "workspace_id"));
        (void)pin_matches(x, field(target, pin_names[i]), values[i]);
    }
    if (x->status == BC_OK &&
        (!equal(field(binding, "project_id"), field(field(source, "project_revision"), "project_id")) ||
         !equal(field(binding, "workspace_id"), field(field(source, "project_revision"), "workspace_id")) ||
         !pin_matches(x, field(target, "methodology_profile_revision"),
                      field(source, "methodology_profile")) ||
         !pin_matches(x, field(target, "material_use_revision"), field(source, "material_use")) ||
         !pin_matches(x, field(target, "quantity_revision"), field(source, "quantity_observation")) ||
         !pin_matches(x, field(target, "lifecycle_plan_revision"), field(source, "lifecycle_plan")) ||
         !equal(field(target, "report_set_id"), field(source, "report_set_id")) ||
         !is(field(mapping, "decision"), "accepted") ||
         !pin_matches(x, field(mapping, "product_revision"), product) ||
         !equal(field(mapping, "material_use_id"), field(field(source, "material_use"), "id"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_BINDING_SCOPE",
                   "Approved binding must preserve exact native source identity and period scope");
    reviewed(x, binding, impact, "impact_value");
    reviewed(x, binding, mapping, "mapping");
    reviewed(x, binding, evidence, "evidence_anchor");
    reviewed(x, binding, field(source, "quantity_observation"), "quantity_value");
    reviewed(x, binding, field(source, "original_impact"), "impact_value");
    yyjson_val *original_evidence;
    yyjson_arr_iter original_evidence_it = yyjson_arr_iter_with(field(source, "evidence"));
    while (x->status == BC_OK && (original_evidence = yyjson_arr_iter_next(&original_evidence_it)))
        if (step(x))
            reviewed(x, binding, original_evidence, "evidence_anchor");
    yyjson_arr_iter review_it = yyjson_arr_iter_with(field(binding, "review_decisions"));
    yyjson_val *review;
    while (x->status == BC_OK && (review = yyjson_arr_iter_next(&review_it)))
        if (step(x))
            record(x, "ReviewDecision", review, field(binding, "workspace_id"));
}
BcStatus bc_average_replacement_validate_binding(BcAllocator *a, BcSchemaRegistry *schemas,
                                                 yyjson_val *binding,
                                                 const BcAverageReplacementLimits *limits, BcError *error) {
    if (!a || !schemas || !binding)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "", "Exact native binding is required");
    Average x = begin(a, schemas, limits, error);
    validate_binding(&x, binding);
    yyjson_mut_doc_free(x.doc);
    return x.status;
}
static yyjson_mut_val *project(Average *x, yyjson_val *binding, yyjson_val *base) {
    validate_binding(x, binding);
    yyjson_val *proposal = field(binding, "proposal"), *model = field(proposal, "model"),
               *source = field(model, "source_context"), *target = field(binding, "selection"),
               *accepted = field(binding, "accepted_records"), *impact = field(accepted, "derived_impact"),
               *product = field(accepted, "product_revision"), *mapping = field(accepted, "mapping_decision");
    if (x->status == BC_OK &&
        (!equal(field(binding, "project_id"), field(field(base, "project_revision"), "project_id")) ||
         !equal(field(binding, "workspace_id"), field(field(base, "project_revision"), "workspace_id")) ||
         !pin_matches(x, field(target, "methodology_profile_revision"), field(base, "methodology_profile")) ||
         !pin_matches(x, field(source, "methodology_profile"), field(base, "methodology_profile")) ||
         !equal(field(field(base, "project_revision"), "reference_period"),
                field(field(source, "project_revision"), "reference_period")) ||
         !equal(field(field(base, "project_revision"), "assessment_start_year"),
                field(field(source, "project_revision"), "assessment_start_year")) ||
         !is(field(mapping, "decision"), "accepted") ||
         !pin_matches(x, field(mapping, "product_revision"), product) ||
         !equal(field(mapping, "material_use_id"), field(field(source, "material_use"), "id"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_BINDING_SCOPE",
                   "Binding must select the exact current average source and approved metadata product");
    yyjson_val *material = find(x, field(base, "material_uses"), "id",
                                field(field(target, "material_use_revision"), "id")),
               *quantity = find(x, field(base, "quantity_observations"), "id",
                                field(field(target, "quantity_revision"), "id")),
               *actual_product = find(x, field(base, "product_revisions"), "id", field(product, "id")),
               *actual_mapping = find(x, field(base, "mapping_decisions"), "id", field(mapping, "id")),
               *original = find(x, field(base, "factor_observations"), "id",
                                field(field(source, "original_impact"), "id"));
    yyjson_val *resource = find(x, field(base, "resource_revisions"), "id",
                                field(field(target, "lifecycle_resource_revision"), "id"));
    record(x, "RevisionedResource", resource, field(binding, "workspace_id"));
    if (x->status == BC_OK &&
        (!pin_matches(x, field(target, "material_use_revision"), material) ||
         !pin_matches(x, field(target, "quantity_revision"), quantity) ||
         !pin_matches(x, field(source, "material_use"), material) ||
         !pin_matches(x, field(source, "quantity_observation"), quantity) ||
         !pin_matches(x, product, actual_product) || !pin_matches(x, mapping, actual_mapping) ||
         !pin_matches(x, field(source, "original_impact"), original) ||
         !pin_matches(x, field(target, "lifecycle_plan_revision"), field(base, "lifecycle_plan")) ||
         !pin_matches(x, field(source, "lifecycle_plan"), field(base, "lifecycle_plan")) ||
         !pin_matches(x, field(target, "lifecycle_resource_revision"), resource) ||
         !is(field(resource, "resource_type"), "lifecycle_plan") ||
         !equal(field(resource, "project_id"), field(binding, "project_id")) ||
         !pin_matches(x, field(source, "lifecycle_plan"), field(resource, "payload"))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_SELECTED_SOURCE_CHANGED",
                   "Source quantity, production observation and service-life plan must remain exact");
    yyjson_val *flow = installation_flow(x, base, source),
               *event = flow ? find(x, field(base, "lifecycle_events"), "id", field(flow, "event_id")) : NULL;
    record(x, "PhysicalFlow", flow, field(binding, "workspace_id"));
    record(x, "LifecycleEvent", event, field(binding, "workspace_id"));
    const char *const flow_fields[] = {"workspace_id", "event_id", "scope_id",
                                       "purpose",      "activity", "quantity_observation_id"};
    const char *const event_fields[] = {"id",
                                        "workspace_id",
                                        "event_type",
                                        "time_years",
                                        "physical_scope_id",
                                        "affected_fraction",
                                        "new_instance_id",
                                        "rule_id"};
    if (x->status == BC_OK && (!flow || !event ||
                               !semantic_record_equal(flow, field(source, "source_flow"), flow_fields,
                                                      sizeof(flow_fields) / sizeof(flow_fields[0])) ||
                               !semantic_record_equal(event, field(source, "source_event"), event_fields,
                                                      sizeof(event_fields) / sizeof(event_fields[0]))))
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_INSTALLATION_ANCHOR",
                   "Numeric source must use the actual prepared installation, never a replacement or "
                   "synthetic date");
    yyjson_val *v;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(base, "lifecycle_events"));
    while (x->status == BC_OK && (v = yyjson_arr_iter_next(&it)))
        if (step(x) && equal(field(v, "physical_scope_id"), field(material, "physical_scope_id")) &&
            !equal(field(v, "id"), field(event, "id")))
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PHYSICAL_HISTORY_UNSUPPORTED",
                       "Mean accounting cannot invent replacement or terminal physical-instance history");
    yyjson_mut_val *out = object(x), *selection = object(x), *factors = array(x);
    put(x, out, "binding_revision", pin(x, binding));
    put(x, out, "model_revision", pin(x, model));
    put(x, out, "source_anchor_revision", pin(x, field(source, "source_anchor")));
    put(x, out, "prepared_source_installed_flow_revision", pin(x, field(source, "source_flow")));
    put(x, out, "source_installation_event_revision", pin(x, event));
    put(x, out, "source_installed_flow_revision", pin(x, flow));
    copy(x, selection, "physical_flow_id", field(flow, "id"));
    copy(x, selection, "event_id", field(event, "id"));
    copy(x, selection, "scope_id", field(flow, "scope_id"));
    copy(x, selection, "report_set_id", field(target, "report_set_id"));
    append(x, factors, x->status == BC_OK ? yyjson_val_mut_copy(x->doc, field(impact, "id")) : NULL);
    put(x, selection, "factor_observation_ids", factors);
    put(x, out, "selection", selection);
    copy(x, out, "derived_impact", impact);
    put(x, out, "source_factor_revision", pin(x, original));
    text(x, out, "period_start_years", "0");
    copy(x, out, "period_end_years", field(field(model, "calculation"), "reference_period_years"));
    copy(x, out, "replacement_count", field(field(model, "calculation"), "replacement_count"));
    boolean(x, out, "no_new_physical_events_or_flows", true);
    boolean(x, out, "normative", false);
    seal(x, out);
    return out;
}
BcStatus bc_average_replacement_project(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *binding,
                                        yyjson_val *base, const BcAverageReplacementLimits *limits,
                                        size_t *checks, BcJson *projection, BcError *error) {
    if (projection)
        *projection = (BcJson){0};
    if (checks)
        *checks = 0;
    if (!a || !schemas || !binding || !base || !projection)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "",
                        "Exact binding, actual initial sources and owned output are required");
    Average x = begin(a, schemas, limits, error);
    yyjson_mut_val *value = x.status == BC_OK ? project(&x, binding, base) : NULL;
    yyjson_doc *doc = immutable(&x, value);
    if (x.status == BC_OK)
        x.status = bc_schema_validate(schemas, "average_rt", "Projection", yyjson_doc_get_root(doc), error);
    if (x.status == BC_OK) {
        projection->doc = doc;
        projection->allocator = a;
    } else
        yyjson_doc_free(doc);
    if (checks)
        *checks = x.checks;
    yyjson_mut_doc_free(x.doc);
    return x.status;
}
BcStatus bc_average_replacement_gate_bundle(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *bindings,
                                            yyjson_val *base, const BcAverageReplacementLimits *limits,
                                            size_t *checks, BcError *error) {
    if (checks)
        *checks = 0;
    if (!bc_average_replacement_capture_required(base)) {
        if (yyjson_arr_size(bindings))
            return bc_error(error, BC_INVALID_INPUT, "AVERAGE_PROFILE_OPT_IN_REQUIRED", "",
                            "Average bindings cannot alter an ordinary discrete profile");
        return BC_OK;
    }
    if (!a || !schemas || !base || !yyjson_arr_size(bindings))
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_BINDING_REQUIRED", "",
                        "Selected native period source requires its exact approved average binding");
    if (yyjson_arr_size(bindings) > 128)
        return bc_error(error, BC_RESOURCE_LIMIT, "AVERAGE_BINDING_LIMIT", "",
                        "Average v1 supports at most 128 exact selected material bindings");
    Average x = begin(a, schemas, limits, error);
    const char *outside[] = {"transport_plans", "energy_inputs", "water_inputs", "biogenic_stock_records"};
    for (size_t i = 0; i < sizeof(outside) / sizeof(outside[0]) && step(&x); i++)
        if (yyjson_arr_size(field(base, outside[i])))
            (void)fail(&x, BC_CAPABILITY_UNAVAILABLE, "AVERAGE_SOURCE_PROCESS_UNSUPPORTED",
                       "Average v1 does not silently omit another selected physical process");
    yyjson_val *binding;
    yyjson_arr_iter it = yyjson_arr_iter_with(bindings);
    while (x.status == BC_OK && (binding = yyjson_arr_iter_next(&it))) {
        yyjson_mut_val *projected = project(&x, binding, base);
        yyjson_doc *doc = immutable(&x, projected);
        yyjson_val *p = doc ? yyjson_doc_get_root(doc) : NULL;
        yyjson_val *selection, *impact = field(field(binding, "accepted_records"), "derived_impact");
        size_t uses = 0, production_uses = 0;
        yyjson_arr_iter selections = yyjson_arr_iter_with(field(base, "factor_selections"));
        while (x.status == BC_OK && (selection = yyjson_arr_iter_next(&selections))) {
            yyjson_val *id;
            yyjson_arr_iter ids = yyjson_arr_iter_with(field(selection, "factor_observation_ids"));
            while (x.status == BC_OK && (id = yyjson_arr_iter_next(&ids))) {
                if (!step(&x))
                    break;
                yyjson_val *source_impact = field(
                    field(field(field(binding, "proposal"), "model"), "source_context"), "original_impact");
                if (equal(id, field(source_impact, "id")) &&
                    equal(field(selection, "report_set_id"),
                          field(field(binding, "selection"), "report_set_id"))) {
                    ++production_uses;
                    yyjson_val *expected = field(p, "selection");
                    const char *const keys[] = {"physical_flow_id", "event_id", "scope_id", "report_set_id"};
                    if (!semantic_record_equal(selection, expected, keys, sizeof(keys) / sizeof(keys[0])))
                        (void)fail(
                            &x, BC_INVALID_INPUT, "AVERAGE_PRODUCTION_SOURCE_CHANGED",
                            "Original production must retain the same actual installed-source/report owner");
                }
                if (equal(id, field(impact, "id"))) {
                    ++uses;
                    yyjson_val *expected = field(p, "selection");
                    const char *const keys[] = {"physical_flow_id", "event_id", "scope_id", "report_set_id"};
                    if (!semantic_record_equal(selection, expected, keys, sizeof(keys) / sizeof(keys[0])))
                        (void)fail(
                            &x, BC_INVALID_INPUT, "AVERAGE_PERIOD_DOUBLE_COUNT",
                            "Native period factor belongs only to its genuine installed-source/report owner");
                }
            }
        }
        if (x.status == BC_OK && uses != 1)
            (void)fail(
                &x, BC_INVALID_INPUT, "AVERAGE_PERIOD_DOUBLE_COUNT",
                "Native period total must be selected exactly once, never per physical replacement event");
        if (x.status == BC_OK && production_uses != 1)
            (void)fail(&x, BC_INVALID_INPUT, "AVERAGE_PRODUCTION_SOURCE_CHANGED",
                       "Original production must be retained exactly once alongside its derived period "
                       "contribution");
        yyjson_doc_free(doc);
    }
    /* Every selected marked observation needs an exact binding, independently
     * of whether an average profile name remains present. */
    yyjson_val *impact;
    it = yyjson_arr_iter_with(field(base, "factor_observations"));
    while (x.status == BC_OK && (impact = yyjson_arr_iter_next(&it))) {
        if (!step(&x) || !selected_id(base, field(impact, "id")) || !marked_source(base, impact))
            continue;
        size_t owners = 0;
        yyjson_arr_iter owners_it = yyjson_arr_iter_with(bindings);
        while (x.status == BC_OK && (binding = yyjson_arr_iter_next(&owners_it)))
            if (step(&x) && equal(field(field(field(binding, "accepted_records"), "derived_impact"), "id"),
                                  field(impact, "id")))
                ++owners;
        if (x.status == BC_OK && owners != 1)
            (void)fail(&x, BC_INVALID_INPUT, "AVERAGE_BINDING_REQUIRED",
                       "Every actual selected period source requires exactly one bound native derivation");
    }
    it = yyjson_arr_iter_with(field(base, "material_uses"));
    yyjson_val *material;
    while (x.status == BC_OK && (material = yyjson_arr_iter_next(&it)))
        if (step(&x) && is(field(material, "inclusion"), "included") &&
            contains(&x, field(field(base, "assessment_scope"), "included_scope_ids"),
                     field(material, "physical_scope_id"))) {
            size_t owners = 0;
            yyjson_arr_iter owners_it = yyjson_arr_iter_with(bindings);
            while (x.status == BC_OK && (binding = yyjson_arr_iter_next(&owners_it)))
                if (step(&x) &&
                    equal(field(field(field(binding, "selection"), "material_use_revision"), "id"),
                          field(material, "id")))
                    ++owners;
            if (x.status == BC_OK && owners != 1)
                (void)fail(&x, BC_INVALID_INPUT, "AVERAGE_BINDING_REQUIRED",
                           "Average profile cannot silently omit the selected material replacement burden");
        }
    if (checks)
        *checks = x.checks;
    yyjson_mut_doc_free(x.doc);
    return x.status;
}

static yyjson_val *period_line(Average *x, yyjson_val *snapshot, yyjson_val *binding) {
    yyjson_val *impact = field(field(binding, "accepted_records"), "derived_impact"),
               *report = field(field(binding, "selection"), "report_set_id"), *found = NULL, *line;
    bool extended = field(field(snapshot, "input_bundle"), "base_bundle") != NULL;
    yyjson_arr_iter it = yyjson_arr_iter_with(field(snapshot, "lines"));
    while (x->status == BC_OK && (line = yyjson_arr_iter_next(&it))) {
        yyjson_val *id = extended ? field(field(field(line, "factor"), "target"), "revision") : NULL;
        bool matches =
            extended
                ? (is(field(field(line, "factor"), "namespace"), "base") &&
                   is(field(field(field(line, "factor"), "target"), "definition"), "ImpactObservation") &&
                   equal(field(id, "id"), field(impact, "id")) &&
                   equal(field(id, "content_hash"), field(impact, "content_hash")))
                : equal(field(line, "factor_observation_id"), field(impact, "id"));
        if (!step(x) || !matches || !equal(field(line, "report_set_id"), report))
            continue;
        if (!is(field(line, "reporting_module_id"), "B4"))
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PERIOD_MODULE",
                       "Period source is replacement production B4 only");
        if (found)
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PERIOD_DOUBLE_COUNT",
                       "Snapshot repeats the whole-period source");
        found = line;
    }
    if (!found && x->status == BC_OK)
        (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PERIOD_LINE_MISSING",
                   "Snapshot omits its selected average period contribution");
    return found;
}
static yyjson_mut_val *period_attributions(Average *x, yyjson_val *bindings, yyjson_val *snapshot,
                                           yyjson_val *base) {
    yyjson_mut_val *rows = array(x);
    yyjson_val *binding;
    yyjson_arr_iter it = yyjson_arr_iter_with(bindings);
    while (x->status == BC_OK && (binding = yyjson_arr_iter_next(&it))) {
        yyjson_val *line = period_line(x, snapshot, binding), *proposal = field(binding, "proposal"),
                   *model = field(proposal, "model"), *context = field(model, "source_context"),
                   *flow = installation_flow(x, base, context),
                   *event =
                       flow ? find(x, field(base, "lifecycle_events"), "id", field(flow, "event_id")) : NULL;
        if (x->status == BC_OK &&
            (!is(field(event, "event_type"), "install") || !is(field(line, "event_time_years"), "0") ||
             !is(field(event, "time_years"), "0")))
            (void)fail(x, BC_INVALID_INPUT, "AVERAGE_PERIOD_ANCHOR",
                       "Period attribution must retain the genuine installation provenance only");
        yyjson_mut_val *v = object(x);
        put(x, v, "binding_revision", pin(x, binding));
        put(x, v, "model_revision", pin(x, model));
        put(x, v, "source_anchor_revision", pin(x, field(context, "source_anchor")));
        put(x, v, "prepared_source_installed_flow_revision", pin(x, field(context, "source_flow")));
        copy(x, v, "stable_line_key", field(line, "stable_line_key"));
        put(x, v, "source_installation_event_revision", pin(x, event));
        put(x, v, "source_installed_flow_revision", pin(x, flow));
        copy(x, v, "material_use_revision", field(field(binding, "selection"), "material_use_revision"));
        put(x, v, "original_factor_revision", pin(x, field(context, "original_impact")));
        put(x, v, "derived_factor_revision",
            pin(x, field(field(binding, "accepted_records"), "derived_impact")));
        copy(x, v, "report_set_id", field(field(binding, "selection"), "report_set_id"));
        text(x, v, "reporting_module_id", "B4");
        text(x, v, "period_start_years", "0");
        copy(x, v, "period_end_years", field(field(model, "calculation"), "reference_period_years"));
        copy(x, v, "replacement_count", field(field(model, "calculation"), "replacement_count"));
        text(x, v, "semantics", "whole_period_aggregate_no_modelled_replacement_date");
        text(x, v, "physical_anchor_time_years", "0");
        text(x, v, "process_scope", "replacement_production_only");
        text(x, v, "terminal_instance_history", "not_modelled_outside_supported_scope");
        boolean(x, v, "normative", false);
        append(x, rows, v);
    }
    return rows;
}
BcStatus bc_average_replacement_capture(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *bindings,
                                        yyjson_val *snapshot, yyjson_val *record_pins,
                                        yyjson_val *source_artifacts,
                                        const BcAverageReplacementCaptureMetadata *metadata, BcJson *capture,
                                        BcError *error) {
    if (capture)
        *capture = (BcJson){0};
    if (!a || !schemas || !snapshot || !metadata || !metadata->id || !metadata->created_at ||
        !metadata->created_by || !capture)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "",
                        "Exact snapshot, capture metadata and owned output are required");
    yyjson_val *input = field(snapshot, "input_bundle"), *base = field(input, "base_bundle");
    if (!base)
        base = input;
    Average x = begin(a, schemas, NULL, error);
    if (x.status == BC_OK)
        x.status = bc_average_replacement_gate_bundle(a, schemas, bindings, base, NULL, NULL, error);
    yyjson_mut_val *out = object(&x);
    text(&x, out, "id", metadata->id);
    text(&x, out, "created_at", metadata->created_at);
    text(&x, out, "created_by", metadata->created_by);
    copy(&x, out, "workspace_id", field(snapshot, "workspace_id"));
    copy(&x, out, "project_id", field(base, "project_id"));
    text(&x, out, "snapshot_namespace", field(input, "base_bundle") ? "whole_life" : "base");
    copy(&x, out, "snapshot_id", field(snapshot, "id"));
    copy(&x, out, "input_hash", field(input, "input_hash"));
    copy(&x, out, "result_hash", field(snapshot, "result_hash"));
    copy(&x, out, "bindings", bindings);
    put(&x, out, "attributions", period_attributions(&x, bindings, snapshot, base));
    copy(&x, out, "record_pins", record_pins);
    copy(&x, out, "source_artifacts", source_artifacts);
    boolean(&x, out, "normative", false);
    seal(&x, out);
    yyjson_doc *doc = immutable(&x, out);
    if (x.status == BC_OK)
        x.status =
            bc_schema_validate(schemas, "average_rt", "SnapshotCapture", yyjson_doc_get_root(doc), error);
    if (x.status == BC_OK) {
        capture->doc = doc;
        capture->allocator = a;
    } else
        yyjson_doc_free(doc);
    yyjson_mut_doc_free(x.doc);
    return x.status;
}
BcStatus bc_average_replacement_captured_validate(BcAllocator *a, BcSchemaRegistry *schemas,
                                                  yyjson_val *capture, yyjson_val *snapshot, yyjson_val *base,
                                                  BcError *error) {
    bool needed = bc_average_replacement_capture_required(base);
    if (!capture || yyjson_is_null(capture)) {
        if (!needed)
            return BC_OK;
        return bc_error(error, BC_STORAGE_FAILURE, "AVERAGE_CAPTURE_REQUIRED", "",
                        "Selected period source requires captured attribution and original source custody");
    }
    if (!a || !schemas || !base || !snapshot)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "",
                        "Captured average validation needs exact snapshot and base input");
    Average x = begin(a, schemas, NULL, error);
    if (x.status == BC_OK)
        x.status = bc_schema_validate(schemas, "average_rt", "SnapshotCapture", capture, error);
    char hash[65];
    digest(&x, capture, hash);
    bool extended = field(field(snapshot, "input_bundle"), "base_bundle") != NULL;
    if (x.status == BC_OK &&
        (!is(field(capture, "content_hash"), hash) ||
         !equal(field(capture, "snapshot_id"), field(snapshot, "id")) ||
         !equal(field(capture, "project_id"), field(base, "project_id")) ||
         !equal(field(capture, "workspace_id"), field(snapshot, "workspace_id")) ||
         !equal(field(capture, "result_hash"), field(snapshot, "result_hash")) ||
         !equal(field(capture, "input_hash"), field(field(snapshot, "input_bundle"), "input_hash")) ||
         !is(field(capture, "snapshot_namespace"), extended ? "whole_life" : "base")))
        (void)fail(&x, BC_INVALID_INPUT, "AVERAGE_CAPTURE_PIN",
                   "Captured source must match the exact published result and scope");
    if (x.status == BC_OK)
        x.status = bc_average_replacement_gate_bundle(a, schemas, field(capture, "bindings"), base, NULL,
                                                      NULL, error);
    yyjson_mut_val *expected = period_attributions(&x, field(capture, "bindings"), snapshot, base);
    yyjson_doc *doc = immutable(&x, expected);
    if (x.status == BC_OK && !equal(field(capture, "attributions"), yyjson_doc_get_root(doc)))
        (void)fail(&x, BC_INVALID_INPUT, "AVERAGE_PERIOD_ATTRIBUTION",
                   "Captured period attribution differs from exact once-only source ownership");
    yyjson_doc_free(doc);
    yyjson_mut_doc_free(x.doc);
    return x.status;
}
BcStatus bc_average_replacement_period_view(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *capture,
                                            yyjson_val *snapshot, BcJson *view_out, BcError *error) {
    if (view_out)
        *view_out = (BcJson){0};
    if (!a || !schemas || !snapshot || !view_out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_ARGUMENT", "",
                        "Exact snapshot and owned attribution view are required");
    yyjson_val *input = field(snapshot, "input_bundle"), *base = field(input, "base_bundle");
    if (!base)
        base = input;
    BcStatus status = bc_average_replacement_captured_validate(a, schemas, capture, snapshot, base, error);
    Average x = begin(a, schemas, NULL, error);
    if (x.status == BC_OK)
        x.status = status;
    yyjson_mut_val *out = object(&x);
    copy(&x, out, "workspace_id", field(snapshot, "workspace_id"));
    copy(&x, out, "project_id", field(base, "project_id"));
    copy(&x, out, "snapshot_id", field(snapshot, "id"));
    copy(&x, out, "result_hash", field(snapshot, "result_hash"));
    if (capture && !yyjson_is_null(capture)) {
        put(&x, out, "capture", pin(&x, capture));
        copy(&x, out, "attributions", field(capture, "attributions"));
    } else {
        put(&x, out, "capture", x.status == BC_OK ? yyjson_mut_null(x.doc) : NULL);
        put(&x, out, "attributions", array(&x));
    }
    yyjson_doc *doc = immutable(&x, out);
    if (x.status == BC_OK)
        x.status = bc_schema_validate(schemas, "average_rt", "PeriodAttributionView",
                                      yyjson_doc_get_root(doc), error);
    if (x.status == BC_OK) {
        view_out->doc = doc;
        view_out->allocator = a;
    } else
        yyjson_doc_free(doc);
    yyjson_mut_doc_free(x.doc);
    return x.status;
}
