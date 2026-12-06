#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/pv_numeric.h"
#include "bc/pv_numeric_schema.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    BcPvSourceLimits limits;
    size_t operations;
    BcError *error;
    BcStatus status;
    BcStatus (*budget_step)(void *, BcError *);
    void *step_context;
} Pv;
static BcPvSourceLimits numeric_limits(void) { return (BcPvSourceLimits){BC_PV_SOURCE_BYTES, 65536, NULL}; }
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static bool is(yyjson_val *v, const char *text) {
    return yyjson_equals_str(v, text);
}
static bool number_is(yyjson_val *v, const char *expected) {
    int comparison = 1;
    return bc_decimal_compare_numbers(bc_json_number(v), (BcStringView){expected, strlen(expected)},
                                      &comparison, NULL) == BC_OK &&
           comparison == 0;
}
static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "The exact PV source/model cannot authorize this calculation");
}
static BcStatus step(Pv *p) {
    if (p->status != BC_OK) return p->status;
    if (p->limits.stop && atomic_load(p->limits.stop))
        return p->status = fail(p->error, BC_CANCELLED, "PV_SOURCE_CANCELLED");
    if (++p->operations > p->limits.max_operations)
        return p->status = fail(p->error, BC_RESOURCE_LIMIT, "PV_SOURCE_OPERATION_LIMIT");
    if (p->budget_step) return p->status = p->budget_step(p->step_context,p->error);
    return BC_OK;
}
static bool hash(const char *v) {
    if (!v || strlen(v) != 64)
        return false;
    for (size_t i = 0; i < 64; i++)
        if (!((v[i] >= '0' && v[i] <= '9') || (v[i] >= 'a' && v[i] <= 'f')))
            return false;
    return true;
}
static yyjson_mut_doc *document(BcAllocator *a) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    return yyjson_mut_doc_new(&alc);
}
static bool string(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, const char *s) {
    return s && yyjson_mut_obj_add_strcpy(d, v, key, s);
}
static bool copy(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, yyjson_val *source) {
    return yyjson_mut_obj_add_val(d, v, key, source ? yyjson_val_mut_copy(d, source) : yyjson_mut_null(d));
}
static BcStatus freeze(Pv *p, yyjson_mut_doc *d, BcJson *out) {
    yyjson_alc alc = {p->allocator->allocate, p->allocator->resize, p->allocator->release,
                      p->allocator->context};
    size_t length = 0;
    char *raw = d ? yyjson_mut_write_opts(d, 0, &alc, &length, NULL) : NULL;
    if (!raw)
        return fail(p->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    BcJsonLimits limits = bc_json_limits();
    limits.max_bytes = 8u * 1024u * 1024u;
    BcStatus status = bc_json_parse(p->allocator, raw, length, &limits, out, p->error);
    bc_free(p->allocator, raw);
    return status;
}
bool bc_pv_numeric_is_model(yyjson_val *model) {
    return is(get(get(model, "tool"), "name"), BC_PV_NUMERIC_TOOL);
}
static BcStatus amount(Pv *p, yyjson_val *v) {
    BcStringView number = bc_json_string(v);
    if (!bc_decimal_is_canonical(number.data, number.len) || !number.len || number.data[0] == '-' ||
        number.len > 64)
        return fail(p->error, BC_INVALID_INPUT, "PV_SOURCE_QUANTITY_INVALID");
    const char *dot = memchr(number.data, '.', number.len);
    if (dot && number.len - (size_t)(dot - number.data) - 1 > 6)
        return fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_SOURCE_PRECISION_UNSUPPORTED");
    int cmp = 0;
    BcStatus status = step(p);
    if (status == BC_OK)
        status =
            bc_decimal_compare_numbers(number, (BcStringView){"1000000000000000000", 19}, &cmp, p->error);
    if (status == BC_OK && cmp > 0)
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_SOURCE_RANGE_UNSUPPORTED");
    return status;
}
static BcStatus residual(Pv *p, yyjson_val *source, BcString *out) {
    static const char *const fields[] = {"generation_kwh", "self_consumption_kwh", "export_kwh",
                                         "non_storage_losses_kwh"};
    *out = (BcString){0};
    BcStatus status = BC_OK;
    for (size_t i = 0; status == BC_OK && i < 4; i++)
        status = amount(p, get(source, fields[i]));
    BcString current = {0};
    BcStringView left = bc_json_string(get(source, fields[0]));
    for (size_t i = 1; status == BC_OK && i < 4; i++) {
        BcString next = {0};
        uint32_t flags = 0;
        status = step(p);
        if (status == BC_OK)
            status = bc_decimal_calculate(p->allocator, BC_DECIMAL_SUBTRACT, BC_DECIMAL_STRICT_V1, left,
                                          bc_json_string(get(source, fields[i])), &next, &flags, p->error);
        if (status == BC_OK && flags)
            status = fail(p->error, BC_INVALID_INPUT, "PV_SOURCE_ROUNDING");
        bc_string_free(&current);
        current = next;
        left = (BcStringView){current.data, current.len};
    }
    if (status == BC_OK) {
        *out = current;
        current = (BcString){0};
    }
    bc_string_free(&current);
    return status;
}
static bool source_pin(yyjson_val *ref, const BcPvSourcePin *source) {
    yyjson_val *revision = get(ref, "revision");
    return is(get(ref, "definition"), "SourceArtifact") && is(get(revision, "id"), source->artifact_id) &&
           is(get(revision, "content_hash"), source->sha256);
}
static BcStatus mutable_hash(Pv *p, yyjson_mut_doc *d, char out[65]) {
    BcJson value = {0};
    BcStatus status = freeze(p, d, &value);
    if (status == BC_OK)
        status = bc_canonical_digest(p->allocator, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(value.doc),
                                     "record", out, p->error);
    bc_json_free(&value);
    return status;
}
static bool contains(yyjson_val *array, yyjson_val *value) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *item;
    while ((item = yyjson_arr_iter_next(&it)))
        if (bc_json_equal(item, value))
            return true;
    return false;
}
static yyjson_val *entity(Pv *p, yyjson_val *bundle, const char *field, yyjson_val *id) {
    yyjson_val *found = NULL, *resource, *row;
    yyjson_arr_iter resources = yyjson_arr_iter_with(get(bundle, "resource_revisions"));
    while ((resource = yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter rows = yyjson_arr_iter_with(get(get(resource, "payload"), field));
        while ((row = yyjson_arr_iter_next(&rows))) {
            if (step(p) != BC_OK) return NULL;
            if (bc_json_equal(get(row, "id"), id)) {
                if (found) return NULL;
                found = row;
            }
        }
    }
    return found;
}
static yyjson_val *profile_value(const BcPvNumericContext *c) {
    return c->profile ? c->profile : get(get(c->bundle, "base_bundle"), "methodology_profile");
}
static BcStatus exact_pin(Pv *p, yyjson_val *v, yyjson_val *pin, BcCanonicalProfile family) {
    char digest[65];
    BcStatus status = bc_canonical_digest(p->allocator, family, v, "record", digest, p->error);
    if (status == BC_OK && (!bc_json_equal(get(v, "id"), get(pin, "id")) ||
                            !is(get(pin, "content_hash"), digest)))
        status = fail(p->error, BC_INVALID_INPUT, "PV_NUMERIC_SOURCE_PIN_MISMATCH");
    return status;
}
static BcStatus numeric_profile(Pv *p, yyjson_val *source, const BcPvNumericContext *c) {
    yyjson_val *profile = profile_value(c);
    BcStatus status = bc_schema_validate(p->schemas, "base", "MethodologyProfileRevision", profile, p->error);
    if (status == BC_OK) status = exact_pin(p, profile, get(source, "profile_revision"), BC_CANONICAL_BASE);
    if (status == BC_OK) status = exact_pin(p, c->policy, get(source, "policy_revision"), BC_CANONICAL_WHOLE_LIFE);
    if (status == BC_OK && (!is(get(profile, "workspace_id"), c->workspace_id) ||
        !yyjson_is_false(get(profile, "normative_compliance_claim")) ||
        !bc_json_equal(get(c->policy, "base_methodology_profile_ref"), get(source, "profile_revision"))))
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_NUMERIC_PROFILE_REQUIRED");
    size_t count = 0; bool valid = false; yyjson_val *r;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(profile, "rules"));
    while (status == BC_OK && (r = yyjson_arr_iter_next(&it))) {
        status = step(p);
        if (!is(get(r, "strategy_id"), BC_PV_NUMERIC_STRATEGY) && !is(get(r, "rule_id"), "project.pv_net_delivery")) continue;
        count++; yyjson_val *v = get(r, "parameters");
        valid = is(get(r, "strategy_id"), BC_PV_NUMERIC_STRATEGY) && is(get(r, "strategy_revision"), "1") &&
            is(get(r, "rule_kind"), "other") && is(get(r, "choice_status"), "project_choice") &&
            is(get(r, "verification_status"), "explicit_project_convention") && yyjson_obj_size(v) == 7 &&
            is(get(get(v, "source_version"), "literal"), "0.2.0") &&
            is(get(get(v, "factor_basis"), "literal"), "per_1_kwh_net_delivered_output_losses_included") &&
            is(get(get(v, "process_scope"), "literal"), "operational_generation_excluding_equipment_materials") &&
            is(get(get(v, "arithmetic_recipe"), "literal"), "BASE28_HALF_EVEN_activity_divide_reference_then_multiply_v1") &&
            is(get(get(v, "numeric_owner"), "literal"), "B6_self_consumption_only") &&
            yyjson_is_false(get(v, "export_credit")) && yyjson_is_false(get(v, "grid_displacement"));
    }
    if (status == BC_OK && (count != 1 || !valid))
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_NUMERIC_PROFILE_REQUIRED");
    return status;
}
static bool dependency_has(yyjson_val *model, const char *kind, yyjson_val *id) {
    yyjson_arr_iter it = yyjson_arr_iter_with(get(model, "dependency_refs")); yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "namespace"), "extension") && is(get(get(v, "target"), "definition"), kind) &&
            bc_json_equal(get(get(v, "target"), "id"), id)) return true;
    return false;
}
static BcStatus numeric_support(Pv *p, yyjson_val *source, const BcPvNumericContext *c) {
    yyjson_val *factor = c->factor ? c->factor : entity(p,c->bundle, "factors", get(get(source, "factor_revision"), "id"));
    yyjson_val *system = c->system ? c->system : entity(p,c->bundle, "systems", get(get(source, "technical_system_revision"), "id"));
    BcStatus status = p->status == BC_OK ? numeric_profile(p, source, c) : p->status;
    if (status == BC_OK) status = bc_schema_validate(p->schemas, "whole_life", "FactorRevision", factor, p->error);
    if (status == BC_OK) status = bc_schema_validate(p->schemas, "whole_life", "TechnicalSystem", system, p->error);
    if (status == BC_OK) status = exact_pin(p, factor, get(source, "factor_revision"), BC_CANONICAL_WHOLE_LIFE);
    if (status == BC_OK) status = exact_pin(p, system, get(source, "technical_system_revision"), BC_CANONICAL_WHOLE_LIFE);
    if (status == BC_OK && (!is(get(factor, "review_state"), "accepted") || !is(get(system, "review_state"), "accepted") ||
        !is(get(factor, "factor_kind"), "energy") || !is(get(factor, "energy_basis"), "electricity_delivered") ||
        !is(get(get(factor, "reference_quantity"), "state"), "known") ||
        !is(get(get(factor, "reference_quantity"), "unit_id"), "kWh") ||
        !is(get(get(factor, "reference_quantity"), "value"), "1") ||
        !is(get(get(factor, "value"), "state"), "known") ||
        !is(get(get(factor, "value"), "unit_id"), "kgCO2e") ||
        !is(get(factor, "temporal_policy"), "exact_interval") ||
        !bc_json_equal(get(factor, "data_period"), get(source, "interval")) ||
        !is(get(factor, "indicator_id"), "GWP-total") ||
        yyjson_arr_size(get(factor, "process_boundary")) != 1 ||
        !is(yyjson_arr_get(get(factor, "process_boundary"), 0), "pv_net_delivery_operational_generation_excluding_equipment_v1") ||
        !bc_json_equal(get(factor, "method"), get(c->policy, "method"))))
        status = fail(p->error, BC_INVALID_INPUT, "PV_NUMERIC_FACTOR_BOUNDARY_MISMATCH");
    bool carrier = false, scope = false, service = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(factor, "applicable_carrier_ids")); yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it))) carrier |= is(v, "electricity");
    it = yyjson_arr_iter_with(get(system, "served_scope_ids"));
    while ((v = yyjson_arr_iter_next(&it))) scope |= bc_json_equal(v, get(source, "physical_scope_id"));
    it = yyjson_arr_iter_with(get(system, "carrier_ids")); bool system_carrier = false;
    while ((v = yyjson_arr_iter_next(&it))) system_carrier |= is(v, "electricity");
    it = yyjson_arr_iter_with(get(system, "service_types"));
    while ((v = yyjson_arr_iter_next(&it))) service |= is(v, "on_site_electricity_generation");
    if (status == BC_OK && (!carrier || !scope || !service || !system_carrier ||
        !dependency_has(c->model, "FactorRevision", get(factor, "id")) ||
        !dependency_has(c->model, "TechnicalSystem", get(system, "id")) ||
        !contains(get(c->model_review, "dependency_hashes"), get(get(source, "factor_revision"), "content_hash")) ||
        !contains(get(c->model_review, "dependency_hashes"), get(get(source, "technical_system_revision"), "content_hash")) ||
        !contains(get(c->model_review, "dependency_hashes"), get(get(source, "profile_revision"), "content_hash"))))
        status = fail(p->error, BC_INVALID_INPUT, "PV_NUMERIC_DEPENDENCY_MISMATCH");
    int sign = -1;
    if (status == BC_OK) status = bc_decimal_compare_numbers(bc_json_string(get(get(factor, "value"), "value")), (BcStringView){"0",1}, &sign, p->error);
    if (status == BC_OK && sign < 0) status = fail(p->error, BC_INVALID_INPUT, "PV_NUMERIC_NEGATIVE_CREDIT_FORBIDDEN");
    return status;
}
static BcStatus model_binding(Pv *p, yyjson_val *source, const BcPvSourcePin *pin, const BcPvNumericContext *c,
                              char model_hash[65]) {
    yyjson_val *model = c->model, *tool = get(model, "tool"),
               *manifest = get(model, "external_input_manifest");
    BcStatus status =
        bc_schema_validate(p->schemas, "whole_life", "OperationalModelRevision", model, p->error);
    if (status == BC_OK && (yyjson_arr_size(get(model,"dependency_refs")) > 16 ||
        yyjson_arr_size(get(model,"evidence_refs")) > 16 || yyjson_arr_size(get(c->model_review,"dependency_hashes")) > 64))
        status = fail(p->error,BC_RESOURCE_LIMIT,"PV_NUMERIC_MODEL_REFERENCE_LIMIT");
    if (status == BC_OK &&
        (!bc_pv_numeric_is_model(model) || !is(get(tool, "engine_version"), "1") ||
         !is(get(tool, "adapter_version"), "0.2.0") || !is(get(model, "model_kind"), "reviewed_manual") ||
         !is(get(model, "purpose"), "operational_prediction")))
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_MODEL_CAPABILITY_MISMATCH");
    if (status == BC_OK &&
        (!source_pin(get(model, "source_artifact_ref"), pin) ||
         !source_pin(get(manifest, "artifact_ref"), pin) || !is(get(manifest, "content_hash"), pin->sha256) ||
         !is(get(manifest, "locator"), BC_PV_NUMERIC_LOCATOR)))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_SOURCE_MISMATCH");
    yyjson_val *coverage = get(model, "coverage_manifest"), *row = yyjson_arr_get(coverage, 0);
    if (status == BC_OK &&
        (yyjson_arr_size(coverage) != 1 ||
         !bc_json_equal(get(row, "coverage_id"), get(source, "physical_scope_id")) ||
         !is(get(row, "service_id"), "pv_net_self_consumption") ||
         !is(get(row, "energy_boundary"), "building_consumption") ||
         !yyjson_get_bool(get(row, "selected_for_calculation")) || yyjson_arr_size(get(row, "zone_ids")) ||
         yyjson_arr_size(get(row, "system_ids")) != 1 ||
         !bc_json_equal(yyjson_arr_get(get(row, "system_ids"), 0), get(get(source, "technical_system_revision"), "id")) ||
         !bc_json_equal(get(row, "interval"), get(source, "interval")) ||
         yyjson_arr_size(get(row, "included_process_ids")) != 1 ||
         !is(yyjson_arr_get(get(row, "included_process_ids"), 0), "pv_net_delivery_operational_generation_v1")))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_COVERAGE_MISMATCH");
    if (status == BC_OK && (!is(get(model, "review_state"), "accepted") ||
                            !is(get(get(model, "diagnostics"), "state"), "accepted")))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_REVIEW_REQUIRED");
    yyjson_mut_doc *d = document(p->allocator);
    yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    bool ok = v && copy(d, v, "dependencies", get(model, "dependency_refs")) &&
              copy(d, v, "external_input_manifest", manifest) &&
              copy(d, v, "use_assumption_refs", get(model, "use_assumption_refs"));
    char input_hash[65] = {0};
    if (status == BC_OK)
        status = ok ? mutable_hash(p, d, input_hash) : fail(p->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    if (status == BC_OK && !is(get(model, "model_input_hash"), input_hash))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_INPUT_HASH_MISMATCH");
    yyjson_val *review = c->model_review, *subject = get(review, "reviewed_subject");
    if (status == BC_OK)
        status = bc_schema_validate(p->schemas, "whole_life", "InputReviewDecision", review, p->error);
    if (status == BC_OK && (!is(get(review, "decision"), "accepted") ||
                            !is(get(subject, "definition"), "OperationalModelRevision") ||
                            !bc_json_equal(get(subject, "id"), get(model, "id")) ||
                            !is(get(get(model, "review_ref"), "definition"), "InputReviewDecision") ||
                            !bc_json_equal(get(get(model, "review_ref"), "id"), get(review, "id")) ||
                            !contains(get(review, "dependency_hashes"), get(model, "model_input_hash"))))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_REVIEW_BINDING_MISMATCH");
    d = document(p->allocator);
    v = d ? yyjson_val_mut_copy(d, model) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    if (v)
        yyjson_mut_obj_remove_str(v, "review_ref");
    char interpreted[65] = {0};
    if (status == BC_OK)
        status = v ? mutable_hash(p, d, interpreted) : fail(p->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    if (status == BC_OK && !is(get(review, "interpreted_value_hash"), interpreted))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_REVIEW_BINDING_MISMATCH");
    yyjson_arr_iter evidence = yyjson_arr_iter_with(get(model, "evidence_refs"));
    yyjson_val *item;
    while (status == BC_OK && (item = yyjson_arr_iter_next(&evidence)))
        if (!contains(get(review, "dependency_hashes"), get(get(item, "revision"), "content_hash")))
            status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_REVIEW_DEPENDENCY_MISMATCH");
    if (status == BC_OK) status = numeric_support(p, source, c);
    size_t selected = 0;
    yyjson_arr_iter resources = yyjson_arr_iter_with(get(c->bundle, "resource_revisions"));
    yyjson_val *resource;
    while (status == BC_OK && (resource = yyjson_arr_iter_next(&resources))) {
        static const char *const numeric_arrays[] = {"demands", "delivered", "intensities",
                                                     "demand_conversions", "energy_balances"};
        status = step(p);
        for (size_t i = 0; status == BC_OK && i < sizeof(numeric_arrays) / sizeof(numeric_arrays[0]); i++) {
            yyjson_arr_iter rows = yyjson_arr_iter_with(get(get(resource, "payload"), numeric_arrays[i]));
            while ((item = yyjson_arr_iter_next(&rows))) {
                if (p->limits.stop && atomic_load(p->limits.stop)) {
                    status = fail(p->error, BC_CANCELLED, "PV_SOURCE_CANCELLED");
                    break;
                }
                if (!bc_json_equal(get(get(item, "model_ref"), "id"), get(model, "id"))) continue;
                status = step(p);
                if (status == BC_OK && (i != 1 || !is(get(item, "source_kind"), "imported_delivered") ||
                    !is(get(item, "energy_basis"), "electricity_delivered") ||
                    !is(get(item, "carrier_id"), "electricity") ||
                    !is(get(item, "quantity_scope"), "absolute_interval_energy") ||
                    !bc_json_equal(get(item, "coverage"), row) ||
                    !is(get(get(item, "quantity"), "state"), "known") ||
                    !is(get(get(item, "quantity"), "unit_id"), "kWh") ||
                    !bc_json_equal(get(get(item, "quantity"), "value"), get(source, "self_consumption_kwh")) ||
                    !bc_json_equal(get(get(item, "factor_ref"), "id"), get(get(source, "factor_revision"), "id")) ||
                    !bc_json_equal(get(item, "model_input_hash"), get(model, "model_input_hash"))))
                    status = fail(p->error, BC_INVALID_INPUT, "PV_NUMERIC_OUTPUT_BINDING_MISMATCH");
                selected++;
            }
        }
    }
    if (status == BC_OK && (selected > 1 || (is(get(c->bundle, "purpose"), "calculation_input") && selected != 1)))
        status = fail(p->error, BC_INVALID_INPUT, "PV_NUMERIC_EXACT_OUTPUT_REQUIRED");
    if (status == BC_OK)
        status =
            bc_canonical_digest(p->allocator, BC_CANONICAL_WHOLE_LIFE, model, "record", model_hash, p->error);
    if (status == BC_OK && c->resource_revision) {
        yyjson_val *bound_resource = c->resource_revision;
        status = bc_schema_validate(p->schemas, "whole_life", "ExtensionResourceRevision", bound_resource,
                                    p->error);
        char bound_resource_hash[65];
        if (status == BC_OK)
            status = bc_canonical_digest(p->allocator, BC_CANONICAL_WHOLE_LIFE, bound_resource, "record",
                                         bound_resource_hash, p->error);
        if (status == BC_OK && (!is(get(bound_resource, "workspace_id"), c->workspace_id) ||
                                !is(get(bound_resource, "project_id"), c->project_id) ||
                                !is(get(bound_resource, "resource_type"), "operational_models") ||
                                !is(get(bound_resource, "content_hash"), bound_resource_hash) ||
                                !contains(get(get(bound_resource, "payload"), "models"), model)))
            status = fail(p->error, BC_INVALID_INPUT, "PV_RESOURCE_BINDING_MISMATCH");
    }
    return status;
}
static BcStatus policy_binding(Pv *p, yyjson_val *policy) {
    BcStatus status = bc_schema_validate(p->schemas, "whole_life", "ExtensionPolicy", policy, p->error);
    yyjson_val *context = get(policy, "decimal_context");
    if (status == BC_OK &&
        (!number_is(get(context, "precision"), "28") || !is(get(context, "rounding"), "ROUND_HALF_EVEN") ||
         !number_is(get(context, "emax"), "999999") || !number_is(get(context, "emin"), "-999999") ||
         !number_is(get(context, "clamp"), "0")))
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_DECIMAL_CONTEXT_UNSUPPORTED");
    bool unit = false, carrier = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(get(policy, "units"));
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "unit_id"), "kWh")) {
            if (unit || !is(get(v, "quantity_kind"), "energy") || !is(get(v, "canonical_unit_id"), "kWh") ||
                !is(get(v, "scale_to_canonical"), "1") || !is(get(v, "offset_to_canonical"), "0"))
                return fail(p->error, BC_INVALID_INPUT, "PV_SOURCE_UNIT_MISMATCH");
            unit = true;
        }
    it = yyjson_arr_iter_with(get(get(policy, "energy_carrier_registry"), "carriers"));
    while ((v = yyjson_arr_iter_next(&it)))
        if (is(get(v, "carrier_id"), "electricity")) {
            if (carrier || !is(get(v, "kind"), "electricity"))
                return fail(p->error, BC_INVALID_INPUT, "PV_SOURCE_CARRIER_MISMATCH");
            carrier = true;
        }
    if (status == BC_OK && (!unit || !carrier))
        status = fail(p->error, BC_INVALID_INPUT, "PV_SOURCE_UNIT_OR_CARRIER_MISSING");
    char digest[65];
    if (status == BC_OK)
        status =
            bc_canonical_digest(p->allocator, BC_CANONICAL_WHOLE_LIFE, policy, "record", digest, p->error);
    if (status == BC_OK && !is(get(policy, "content_hash"), digest))
        status = fail(p->error, BC_INVALID_INPUT, "PV_POLICY_HASH_MISMATCH");
    return status;
}
static yyjson_mut_val *pin_value(yyjson_mut_doc *d, yyjson_val *source, const char *digest) {
    if (!source)
        return yyjson_mut_null(d);
    yyjson_mut_val *v = yyjson_mut_obj(d);
    return v && copy(d, v, "id", get(source, "id")) &&
                   (digest ? string(d, v, "content_hash", digest)
                           : copy(d, v, "content_hash", get(source, "content_hash")))
               ? v
               : NULL;
}
static BcStatus arithmetic(Pv *p, BcDecimalOperation op, BcStringView a, BcStringView b, BcString *out) {
    uint32_t flags = 0;
    BcStatus status = step(p);
    if (status == BC_OK) status = bc_decimal_calculate(p->allocator, op, BC_DECIMAL_STRICT_V1, a, b, out, &flags, p->error);
    return status;
}
static BcStatus allocation_value(Pv *p, yyjson_val *source, yyjson_val *factor_value, BcJson *out) {
    BcString net = {0}, self = {0}, exported = {0}, total = {0}, sum = {0};
    BcStatus status = arithmetic(p, BC_DECIMAL_ADD, bc_json_string(get(source, "self_consumption_kwh")),
        bc_json_string(get(source, "export_kwh")), &net);
    const char *keys[] = {"self_consumption_kwh", "export_kwh"};
    BcString *values[] = {&self, &exported};
    for (size_t i = 0; status == BC_OK && i < 2; i++) {
        BcString ratio = {0};
        status = arithmetic(p, BC_DECIMAL_DIVIDE, bc_json_string(get(source, keys[i])), (BcStringView){"1",1}, &ratio);
        if (status == BC_OK) status = arithmetic(p, BC_DECIMAL_MULTIPLY, (BcStringView){ratio.data,ratio.len}, bc_json_string(factor_value), values[i]);
        bc_string_free(&ratio);
    }
    BcString ratio = {0};
    if (status == BC_OK) status = arithmetic(p, BC_DECIMAL_DIVIDE, (BcStringView){net.data,net.len}, (BcStringView){"1",1}, &ratio);
    if (status == BC_OK) status = arithmetic(p, BC_DECIMAL_MULTIPLY, (BcStringView){ratio.data,ratio.len}, bc_json_string(factor_value), &total);
    if (status == BC_OK) status = arithmetic(p, BC_DECIMAL_ADD, (BcStringView){self.data,self.len}, (BcStringView){exported.data,exported.len}, &sum);
    if (status == BC_OK && (sum.len != total.len || memcmp(sum.data,total.data,sum.len)))
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_NUMERIC_ALLOCATION_ROUNDING_UNRESOLVED");
    yyjson_mut_doc *d = document(p->allocator); yyjson_mut_val *v = d ? yyjson_mut_obj(d) : NULL;
    if (d) yyjson_mut_doc_set_root(d,v);
    bool ok = v && copy(d,v,"physical_origin_id",get(source,"physical_origin_id")) &&
        copy(d,v,"technical_system_revision",get(source,"technical_system_revision")) &&
        copy(d,v,"interval",get(source,"interval")) && string(d,v,"net_output_kwh",net.data) &&
        copy(d,v,"self_consumption_kwh",get(source,"self_consumption_kwh")) &&
        copy(d,v,"export_kwh",get(source,"export_kwh")) &&
        copy(d,v,"non_storage_losses_kwh",get(source,"non_storage_losses_kwh")) &&
        copy(d,v,"factor_revision",get(source,"factor_revision")) && copy(d,v,"factor_kgco2e_per_net_kwh",factor_value) &&
        string(d,v,"self_consumption_kgco2e",self.data) && string(d,v,"outside_export_kgco2e",exported.data) &&
        string(d,v,"total_net_output_kgco2e",total.data) && copy(d,v,"process_scope",get(source,"process_scope")) &&
        string(d,v,"ledger_scope","B6_self_consumption_only") &&
        string(d,v,"export_reporting","positive_outside_boundary_allocation_not_D_or_D2_credit") &&
        string(d,v,"grid_import_scope","not_provided_by_this_source") && yyjson_mut_obj_add_false(d,v,"contributes_to_ledger");
    if (status == BC_OK) status = ok ? freeze(p,d,out) : fail(p->error,BC_OUT_OF_MEMORY,"ALLOCATION_FAILED");
    yyjson_mut_doc_free(d); bc_string_free(&ratio); bc_string_free(&net); bc_string_free(&self);
    bc_string_free(&exported); bc_string_free(&total); bc_string_free(&sum);
    return status;
}
BcStatus bc_pv_numeric_check(BcAllocator *a, BcSchemaRegistry *schemas, BcStringView bytes,
                            const BcPvSourcePin *pin, const BcPvNumericContext *c,
                            const BcPvSourceLimits *provided, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !pin || !c || !out || !bytes.data || !bytes.len || !c->workspace_id ||
        !c->project_id || !pin->artifact_id || !hash(pin->sha256) || pin->byte_length != bytes.len)
        return fail(e, BC_INVALID_INPUT, "PV_SOURCE_ARGUMENT_INVALID");
    Pv p = {.allocator=a,.schemas=schemas,.limits=provided ? *provided : numeric_limits(),.error=e,
        .budget_step=c->budget_step,.step_context=c->step_context};
    if (!p.limits.max_source_bytes || p.limits.max_source_bytes > BC_PV_SOURCE_BYTES ||
        !p.limits.max_operations || p.limits.max_operations > 65536)
        return fail(e, BC_INVALID_INPUT, "PV_SOURCE_LIMITS_INVALID");
    BcStatus status = step(&p);
    if (status == BC_OK && bytes.len > p.limits.max_source_bytes)
        status = fail(e, BC_RESOURCE_LIMIT, "PV_SOURCE_BYTE_LIMIT");
    char source_hash[65];
    if (status == BC_OK)
        status = bc_sha256(bytes.data, bytes.len, source_hash, e);
    if (status == BC_OK && strcmp(source_hash, pin->sha256))
        status = fail(e, BC_INVALID_INPUT, "PV_SOURCE_HASH_MISMATCH");
    BcJson source = {0};
    BcJsonLimits limits = bc_json_limits();
    limits.max_bytes = p.limits.max_source_bytes;
    limits.max_depth = 16;
    limits.max_nodes = 4096;
    if (status == BC_OK)
        status = bc_json_parse(a, bytes.data, bytes.len, &limits, &source, e);
    yyjson_val *v = yyjson_doc_get_root(source.doc);
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "pv_numeric_rt", "PvSourceDocument", v, e);
    if (status == BC_OK &&
        (!is(get(v, "workspace_id"), c->workspace_id) || !is(get(v, "project_id"), c->project_id)))
        status = fail(e, BC_INVALID_INPUT, "PV_SOURCE_SCOPE_MISMATCH");
    yyjson_val *interval = get(v, "interval");
    BcStringView start = bc_json_string(get(interval, "start")), end = bc_json_string(get(interval, "end"));
    if (status == BC_OK &&
        (!is(get(interval, "aggregation"), "annual_calendar") ||
         !is(get(interval, "time_basis"), "calendar_year") || !is(get(interval, "timezone"), "UTC") ||
         start.len != 20 || end.len != 20 || memcmp(start.data + 4, "-01-01T00:00:00Z", 16) ||
         memcmp(end.data + 4, "-01-01T00:00:00Z", 16)))
        status = fail(e, BC_CAPABILITY_UNAVAILABLE, "PV_SOURCE_INTERVAL_UNSUPPORTED");
    if (status == BC_OK) {
        unsigned start_year = 0, end_year = 0;
        for (size_t i = 0; i < 4; i++) {
            start_year = start_year * 10u + (unsigned)(start.data[i] - '0');
            end_year = end_year * 10u + (unsigned)(end.data[i] - '0');
        }
        char year[16];
        (void)snprintf(year, sizeof(year), "%u", start_year);
        if (end_year != start_year + 1u || !number_is(get(interval, "calendar_year"), year))
            status = fail(e, BC_INVALID_INPUT, "PV_SOURCE_INTERVAL_MISMATCH");
    }
    BcString balance = {0};
    if (status == BC_OK)
        status = residual(&p, v, &balance);
    bool balanced = status == BC_OK && balance.len == 1 && balance.data[0] == '0';
    if (status == BC_OK && c->require_model_binding && !balanced)
        status = fail(e, BC_INVALID_INPUT, "PV_BALANCE_MISMATCH");
    char model_hash[65] = {0};
    if (status == BC_OK && c->require_model_binding)
        status = model_binding(&p, v, pin, c, model_hash);
    if (status == BC_OK && c->policy)
        status = policy_binding(&p, c->policy);
    BcJson allocation = {0};
    yyjson_val *factor = c->factor;
    if (status == BC_OK && c->require_model_binding && !factor) factor = entity(&p,c->bundle,"factors",get(get(v,"factor_revision"),"id"));
    if (status == BC_OK && c->require_model_binding)
        status = allocation_value(&p,v,get(get(factor,"value"),"value"),&allocation);
    if (status == BC_OK)
        status = step(&p);
    yyjson_mut_doc *d = document(a);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *artifact = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, root);
    bool ok =
        root && artifact && string(d, root, "guard_id", "pv-net-delivery-allocation") &&
        string(d, root, "guard_revision", "0.2.0") &&
        string(d, root, "source_schema_sha256", BC_PV_NUMERIC_SCHEMA_SHA256) &&
        string(d, root, "workspace_id", c->workspace_id) && string(d, root, "project_id", c->project_id) &&
        string(d, artifact, "artifact_id", pin->artifact_id) &&
        string(d, artifact, "content_hash", pin->sha256) &&
        yyjson_mut_obj_add_uint(d, artifact, "byte_length", pin->byte_length) &&
        string(d, artifact, "media_type", BC_PV_NUMERIC_MEDIA) &&
        yyjson_mut_obj_add_val(d, root, "source", artifact) && copy(d, root, "document", v) &&
        string(d, root, "residual_kwh", balance.data ? balance.data : "0") &&
        string(d, root, "balance_state", balanced ? "balanced" : "unbalanced") &&
        yyjson_mut_obj_add_bool(d, root, "calculation_allowed",
                                balanced && c->require_model_binding && c->policy && c->resource_revision &&
                                    c->bundle) &&
        yyjson_mut_obj_add_val(d, root, "model_revision",
                               pin_value(d, c->require_model_binding ? c->model : NULL, model_hash)) &&
        copy(d, root, "model_input_hash",
             c->require_model_binding ? get(c->model, "model_input_hash") : NULL) &&
        yyjson_mut_obj_add_val(d, root, "resource_revision", pin_value(d, c->resource_revision, NULL)) &&
        yyjson_mut_obj_add_val(d, root, "policy_revision", pin_value(d, c->policy, NULL)) &&
        copy(d, root, "allocation", yyjson_doc_get_root(allocation.doc)) &&
        yyjson_mut_obj_add_false(d, root, "normative");
    if (status == BC_OK)
        status = ok ? freeze(&p, d, out) : fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "pv_numeric_rt", "PvSourceCheck", yyjson_doc_get_root(out->doc), e);
    if (status != BC_OK)
        bc_json_free(out);
    yyjson_mut_doc_free(d);
    bc_string_free(&balance);
    bc_json_free(&source);
    bc_json_free(&allocation);
    return status;
}
static bool capture_record_pin(yyjson_val *capture,const char *ns,const char *kind,yyjson_val *ref) {
    yyjson_val *v;yyjson_arr_iter it=yyjson_arr_iter_with(get(capture,"record_pins"));
    while((v=yyjson_arr_iter_next(&it)))if(is(get(v,"namespace"),ns)&&is(get(v,"definition"),kind)&&bc_json_equal(get(v,"revision"),ref))return true;
    return false;
}
static int capture_pin_order(const void *left,const void *right) {
    yyjson_val *a=*(yyjson_val *const *)left,*b=*(yyjson_val *const *)right;
    const char *fields[]={"namespace","definition"};
    for(size_t i=0;i<2;i++){int result=strcmp(yyjson_get_str(get(a,fields[i])),yyjson_get_str(get(b,fields[i])));if(result)return result;}
    return strcmp(yyjson_get_str(get(get(a,"revision"),"id")),yyjson_get_str(get(get(b,"revision"),"id")));
}
BcStatus bc_pv_numeric_capture_validate(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *capture,
                                         BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "pv_numeric_rt", "SnapshotCapture", capture, e);
    char digest[65];
    if (status == BC_OK)
        status = bc_canonical_digest(a, BC_CANONICAL_BASE, capture, "record", digest, e);
    if (status == BC_OK && (!is(get(capture, "content_hash"), digest) ||
                            !is(get(capture, "source_schema_sha256"), BC_PV_NUMERIC_SCHEMA_SHA256)))
        status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_HASH_OR_SCHEMA_MISMATCH");
    size_t count = yyjson_arr_size(get(capture, "checks"));
    if (status == BC_OK && (!count || count > BC_PV_SOURCE_MAX_MODELS))
        status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_CHECKS_INVALID");
    yyjson_val *ordered[1024];size_t pin_count=0;
    bool base_review=false,model_review=false,input_review=false,evidence=false,output=false;
    yyjson_val *record_pin;yyjson_arr_iter pin_it=yyjson_arr_iter_with(get(capture,"record_pins"));
    while(status==BC_OK&&(record_pin=yyjson_arr_iter_next(&pin_it))) {
        if(pin_count==1024){status=fail(e,BC_RESOURCE_LIMIT,"PV_CAPTURE_RECORD_LIMIT");break;}
        ordered[pin_count++]=record_pin;
        bool base=is(get(record_pin,"namespace"),"base"),ext=is(get(record_pin,"namespace"),"whole_life");
        base_review|=base&&is(get(record_pin,"definition"),"ReviewDecision");
        evidence|=base&&is(get(record_pin,"definition"),"Evidence");
        model_review|=ext&&is(get(record_pin,"definition"),"InputReviewDecision");
        input_review|=ext&&is(get(record_pin,"definition"),"InputAcceptanceReview");
        output|=ext&&is(get(record_pin,"definition"),"DeliveredEnergy");
    }
    if(status==BC_OK&&(!base_review||!model_review||!input_review||!evidence||!output))status=fail(e,BC_INVALID_INPUT,"PV_CAPTURE_APPROVAL_SET_REQUIRED");
    if(status==BC_OK)qsort(ordered,pin_count,sizeof(*ordered),capture_pin_order);
    for(size_t i=1;status==BC_OK&&i<pin_count;i++)if(!capture_pin_order(&ordered[i-1],&ordered[i]))status=fail(e,BC_INVALID_INPUT,"PV_CAPTURE_DUPLICATE_RECORD_PIN");
    Pv p = {.allocator=a,.schemas=schemas,.limits=numeric_limits(),.error=e};
    yyjson_arr_iter checks = yyjson_arr_iter_with(get(capture, "checks"));
    yyjson_val *row;
    while (status == BC_OK && (row = yyjson_arr_iter_next(&checks))) {
        if (!bc_json_equal(get(row, "workspace_id"), get(capture, "workspace_id")) ||
            !bc_json_equal(get(row, "project_id"), get(capture, "project_id")) ||
            !is(get(row, "balance_state"), "balanced") || !is(get(row, "residual_kwh"), "0") ||
            !yyjson_get_bool(get(row, "calculation_allowed")) || yyjson_is_null(get(row, "model_revision")) ||
            yyjson_is_null(get(row, "resource_revision")) || yyjson_is_null(get(row, "policy_revision")) ||
            !is(get(row, "source_schema_sha256"), BC_PV_NUMERIC_SCHEMA_SHA256) ||
            !bc_json_equal(get(get(row, "document"), "workspace_id"), get(capture, "workspace_id")) ||
            !bc_json_equal(get(get(row, "document"), "project_id"), get(capture, "project_id")) ||
            yyjson_is_null(get(row, "model_input_hash")) ||
            !contains(get(capture, "source_pins"), get(row, "source")))
            status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_SOURCE_BINDING_MISMATCH");
        if(status==BC_OK&&(!capture_record_pin(capture,"whole_life","OperationalModelRevision",get(row,"model_revision"))||
            !capture_record_pin(capture,"whole_life","ExtensionResourceRevision",get(row,"resource_revision"))||
            !capture_record_pin(capture,"whole_life","ExtensionPolicy",get(row,"policy_revision"))||
            !capture_record_pin(capture,"whole_life","FactorRevision",get(get(row,"document"),"factor_revision"))||
            !capture_record_pin(capture,"whole_life","TechnicalSystem",get(get(row,"document"),"technical_system_revision"))||
            !capture_record_pin(capture,"base","MethodologyProfileRevision",get(get(row,"document"),"profile_revision"))))status=fail(e,BC_INVALID_INPUT,"PV_CAPTURE_RECORD_PIN_MISSING");
        BcString balance = {0};
        if (status == BC_OK)
            status = residual(&p, get(row, "document"), &balance);
        if (status == BC_OK && (balance.len != 1 || balance.data[0] != '0'))
            status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_BALANCE_MISMATCH");
        bc_string_free(&balance);
        BcJson allocation = {0};
        if (status == BC_OK) status = allocation_value(&p,get(row,"document"),
            get(get(row,"allocation"),"factor_kgco2e_per_net_kwh"),&allocation);
        if (status == BC_OK && !bc_json_equal(yyjson_doc_get_root(allocation.doc),get(row,"allocation")))
            status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_CAPTURE_ALLOCATION_MISMATCH");
        bc_json_free(&allocation);
    }
    yyjson_val *rows = get(capture, "checks");
    for (size_t i = 0; status == BC_OK && i < count; i++)
        for (size_t j = 0; j < i; j++)
            if (bc_json_equal(get(get(yyjson_arr_get(rows, i), "model_revision"), "id"),
                              get(get(yyjson_arr_get(rows, j), "model_revision"), "id")))
                status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_DUPLICATE_MODEL");
    yyjson_val *pins = get(capture, "source_pins");
    for (size_t i = 0; status == BC_OK && i < yyjson_arr_size(pins); i++) {
        yyjson_val *pin = yyjson_arr_get(pins, i);
        size_t matches = 0;
        checks = yyjson_arr_iter_with(get(capture, "checks"));
        while ((row = yyjson_arr_iter_next(&checks)))
            if (bc_json_equal(get(row, "source"), pin))
                matches++;
        if (!matches)
            status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_ORPHAN_SOURCE");
        for (size_t j = 0; status == BC_OK && j < i; j++)
            if (bc_json_equal(get(pin, "artifact_id"), get(yyjson_arr_get(pins, j), "artifact_id")))
                status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_DUPLICATE_SOURCE");
    }
    return status;
}
BcStatus bc_pv_numeric_capture_sources(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *capture,
                                        BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !out)
        return fail(e, BC_INVALID_INPUT, "PV_CAPTURE_ARGUMENT_INVALID");
    BcStatus status = bc_pv_numeric_capture_validate(a, schemas, capture, e);
    yyjson_mut_doc *d = document(a);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, get(capture, "source_pins")) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    Pv p = {.allocator=a,.schemas=schemas,.limits=numeric_limits(),.error=e};
    if (status == BC_OK)
        status = v ? freeze(&p, d, out) : fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return status;
}

BcStatus bc_pv_numeric_validate_bundle(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *bundle,
    BcStatus (*budget_step)(void *, BcError *), void *step_context, atomic_bool *stop, BcError *e) {
    BcStatus status = BC_OK; BcJson checked[BC_PV_SOURCE_MAX_MODELS] = {{0}};
    size_t count = 0, bytes = 0;
    yyjson_val *base = get(bundle,"base_bundle"), *resource, *model;
    yyjson_arr_iter resources = yyjson_arr_iter_with(get(bundle,"resource_revisions"));
    while (status == BC_OK && (resource = yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter models = yyjson_arr_iter_with(get(get(resource,"payload"),"models"));
        while (status == BC_OK && (model = yyjson_arr_iter_next(&models))) {
            if (budget_step) status = budget_step(step_context,e);
            if (stop && atomic_load(stop)) status = fail(e,BC_CANCELLED,"PV_SOURCE_CANCELLED");
            yyjson_val *source = NULL, *candidate;
            yyjson_val *ref = get(get(model,"source_artifact_ref"),"revision");
            yyjson_arr_iter artifacts = yyjson_arr_iter_with(get(base,"source_artifacts"));
            while ((candidate = yyjson_arr_iter_next(&artifacts))) {
                if (budget_step && status == BC_OK) status = budget_step(step_context,e);
                if (bc_json_equal(get(candidate,"artifact_id"),get(ref,"id")) &&
                    bc_json_equal(get(candidate,"content_hash"),get(ref,"content_hash"))) {
                    if (source) status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_SOURCE_AMBIGUOUS");
                    source = candidate;
                }
            }
            bool tagged = bc_pv_numeric_is_model(model), recognized = tagged || is(get(source,"media_type"),BC_PV_NUMERIC_MEDIA);
            if (!recognized || status != BC_OK) continue;
            if (!tagged || !is(get(source,"media_type"),BC_PV_NUMERIC_MEDIA)) {
                status = fail(e,BC_CAPABILITY_UNAVAILABLE,"PV_MODEL_CAPABILITY_MISMATCH"); break;
            }
            if (count == BC_PV_SOURCE_MAX_MODELS) { status = fail(e,BC_RESOURCE_LIMIT,"PV_SOURCE_MODEL_LIMIT"); break; }
            yyjson_val *root = NULL, *ev; yyjson_arr_iter evidence = yyjson_arr_iter_with(get(base,"evidence"));
            while (status == BC_OK && (ev = yyjson_arr_iter_next(&evidence))) {
                if (budget_step) status = budget_step(step_context,e);
                if (bc_json_equal(get(ev,"source_document_id"),get(ref,"id")) &&
                    bc_json_equal(get(ev,"source_content_hash"),get(ref,"content_hash")) &&
                    is(get(get(ev,"locator"),"kind"),"json") && is(get(get(ev,"locator"),"pointer"),"")) {
                    if (root) status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_ROOT_EVIDENCE_AMBIGUOUS");
                    root = ev;
                }
            }
            BcStringView raw = bc_json_string(get(root,"source_text"));
            if (status == BC_OK && (!root || !raw.data || !raw.len || raw.len > BC_PV_SOURCE_BYTES ||
                bytes > BC_PV_SOURCE_TOTAL_BYTES - raw.len)) status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_ROOT_EVIDENCE_REQUIRED");
            if (status != BC_OK) break;
            bytes += raw.len;
            char root_hash[65]; status = bc_canonical_digest(a,BC_CANONICAL_BASE,root,"record",root_hash,e);
            size_t accepted = 0; yyjson_val *review;
            yyjson_arr_iter rv = yyjson_arr_iter_with(get(base,"review_decisions"));
            while (status == BC_OK && (review = yyjson_arr_iter_next(&rv))) {
                if (budget_step) status = budget_step(step_context,e);
                if (!bc_json_equal(get(review,"subject_id"),get(root,"id")) || !is(get(review,"subject_type"),"evidence_anchor")) continue;
                if (!is(get(review,"decision"),"accepted") || !is(get(review,"approval_scope"),"evidence_anchor") ||
                    !is(get(get(review,"subject_revision"),"content_hash"),root_hash) ||
                    !is(get(review,"subject_content_hash"),root_hash)) status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_ROOT_EVIDENCE_UNREVIEWED");
                accepted++;
            }
            if (status == BC_OK && !accepted) status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_ROOT_EVIDENCE_UNREVIEWED");
            Pv scan = {.allocator=a,.schemas=schemas,.limits={BC_PV_SOURCE_BYTES,2000000,stop},.error=e,
                .budget_step=budget_step,.step_context=step_context};
            yyjson_val *model_review = entity(&scan,bundle,"reviews",get(get(model,"review_ref"),"id"));
            if (status == BC_OK) status = scan.status;
            BcPvSourcePin pin = {yyjson_get_str(get(source,"artifact_id")),yyjson_get_str(get(source,"content_hash")),raw.len};
            BcPvNumericContext c = {.workspace_id=yyjson_get_str(get(bundle,"workspace_id")),
                .project_id=yyjson_get_str(get(base,"project_id")),.model=model,.policy=get(bundle,"policy"),
                .resource_revision=resource,.bundle=bundle,.model_review=model_review,.require_model_binding=true,
                .budget_step=budget_step,.step_context=step_context};
            BcPvSourceLimits limits = numeric_limits(); limits.stop = stop;
            if (status == BC_OK) status = bc_pv_numeric_check(a,schemas,raw,&pin,&c,&limits,&checked[count],e);
            yyjson_val *output=NULL,*r,*row;
            yyjson_arr_iter rs=yyjson_arr_iter_with(get(bundle,"resource_revisions"));
            while((r=yyjson_arr_iter_next(&rs))) {
                yyjson_arr_iter outputs=yyjson_arr_iter_with(get(get(r,"payload"),"delivered"));
                while((row=yyjson_arr_iter_next(&outputs)))if(bc_json_equal(get(get(row,"model_ref"),"id"),get(model,"id")))output=row;
            }
            yyjson_arr_iter allocations=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"energy_source_allocations"));
            while(status==BC_OK&&(row=yyjson_arr_iter_next(&allocations)))
                if(bc_json_equal(get(get(row,"source_ref"),"id"),get(output,"id")))
                    status=fail(e,BC_INVALID_INPUT,"PV_NUMERIC_FOREIGN_PARTITION_FORBIDDEN");
            if(status==BC_OK&&!is(get(get(get(bundle,"policy"),"rules"),"export_credit"),"forbidden"))
                status=fail(e,BC_CAPABILITY_UNAVAILABLE,"PV_NUMERIC_EXPORT_CREDIT_FORBIDDEN");
            size_t owner_cells=0;yyjson_val *owner_row,*cell;
            yyjson_arr_iter owners=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"process_owners"));
            while(status==BC_OK&&(owner_row=yyjson_arr_iter_next(&owners))) {
                if(budget_step)status=budget_step(step_context,e);
                yyjson_val *owner=get(owner_row,"owner");
                if(!is(get(owner,"namespace"),"extension")||!is(get(get(owner,"target"),"definition"),"DeliveredEnergy")||
                    !bc_json_equal(get(get(owner,"target"),"id"),get(output,"id")))continue;
                yyjson_arr_iter cells=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"required_coverage"));
                while(status==BC_OK&&(cell=yyjson_arr_iter_next(&cells))) {
                    if(budget_step)status=budget_step(step_context,e);
                    if(!bc_json_equal(get(cell,"coverage_key"),get(owner_row,"coverage_key")))continue;
                    if(!is(get(get(cell,"reporting_module"),"module_id"),"B6"))
                        status=fail(e,BC_INVALID_INPUT,"PV_NUMERIC_EXPORT_CREDIT_FORBIDDEN");
                    owner_cells++;
                }
            }
            if(status==BC_OK&&is(get(bundle,"purpose"),"calculation_input")&&!owner_cells)
                status=fail(e,BC_INVALID_INPUT,"PV_NUMERIC_PLAN_OWNER_REQUIRED");
            for (size_t i=0; status == BC_OK && i<count; i++) {
                yyjson_val *old = get(yyjson_doc_get_root(checked[i].doc),"document"),
                    *now = get(yyjson_doc_get_root(checked[count].doc),"document");
                bool identity = bc_json_equal(get(old,"physical_origin_id"),get(now,"physical_origin_id")) ||
                    bc_json_equal(get(get(old,"technical_system_revision"),"id"),get(get(now,"technical_system_revision"),"id"));
                if (identity && bc_json_equal(get(old,"interval"),get(now,"interval")))
                    status = fail(e,BC_INVALID_INPUT,"PV_NUMERIC_DUPLICATE_PHYSICAL_OWNER");
            }
            count++;
        }
    }
    for (size_t i=0;i<count;i++) bc_json_free(&checked[i]);
    return status;
}

static bool numeric_model_required(yyjson_val *bundle,yyjson_val *model) {
    if(bc_pv_numeric_is_model(model))return true;
    yyjson_val *ref=get(get(model,"source_artifact_ref"),"revision"),*v;
    yyjson_arr_iter artifacts=yyjson_arr_iter_with(get(get(bundle,"base_bundle"),"source_artifacts"));
    while((v=yyjson_arr_iter_next(&artifacts)))if(bc_json_equal(get(v,"artifact_id"),get(ref,"id"))&&
        bc_json_equal(get(v,"content_hash"),get(ref,"content_hash"))&&is(get(v,"media_type"),BC_PV_NUMERIC_MEDIA))return true;
    return false;
}
bool bc_pv_numeric_bundle_required(yyjson_val *bundle) {
    yyjson_val *r,*model;yyjson_arr_iter resources=yyjson_arr_iter_with(get(bundle,"resource_revisions"));
    while((r=yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter models=yyjson_arr_iter_with(get(get(r,"payload"),"models"));
        while((model=yyjson_arr_iter_next(&models)))if(numeric_model_required(bundle,model))return true;
    }
    return false;
}
BcStatus bc_pv_numeric_snapshot_check(BcAllocator *a,BcSchemaRegistry *schemas,yyjson_val *capture,
    yyjson_val *snapshot,BcError *e) {
    yyjson_val *bundle=get(snapshot,"input_bundle");
    size_t required_count=0;bool required=false;yyjson_val *r,*m;yyjson_arr_iter resources=yyjson_arr_iter_with(get(bundle,"resource_revisions"));
    while((r=yyjson_arr_iter_next(&resources))) {
        yyjson_arr_iter models=yyjson_arr_iter_with(get(get(r,"payload"),"models"));
        while((m=yyjson_arr_iter_next(&models)))if(numeric_model_required(bundle,m))required_count++;
        required=required_count!=0;
    }
    if(!required)return !capture||yyjson_is_null(capture)?BC_OK:fail(e,BC_INVALID_INPUT,"PV_CAPTURE_UNEXPECTED");
    if(!capture||yyjson_is_null(capture))return fail(e,BC_INVALID_INPUT,"PV_CAPTURE_REQUIRED");
    BcStatus status=bc_pv_numeric_validate_bundle(a,schemas,bundle,NULL,NULL,NULL,e);
    if(status==BC_OK)status=bc_pv_numeric_capture_validate(a,schemas,capture,e);
    if(status==BC_OK&&required_count!=yyjson_arr_size(get(capture,"checks")))status=fail(e,BC_INVALID_INPUT,"PV_CAPTURE_FROZEN_MODEL_SET_MISMATCH");
    if(status==BC_OK&&(!bc_json_equal(get(capture,"snapshot_id"),get(snapshot,"id"))||
        !bc_json_equal(get(capture,"result_hash"),get(snapshot,"result_hash"))||
        !bc_json_equal(get(get(capture,"input_bundle"),"input_hash"),get(bundle,"input_hash"))))
        status=fail(e,BC_INVALID_INPUT,"PV_CAPTURE_FROZEN_BINDING_MISMATCH");
    if(yyjson_arr_size(get(snapshot,"lines"))>30000)return fail(e,BC_RESOURCE_LIMIT,"PV_NUMERIC_LINE_LIMIT");
    yyjson_val *check;yyjson_arr_iter checks=yyjson_arr_iter_with(get(capture,"checks"));
    while(status==BC_OK&&(check=yyjson_arr_iter_next(&checks))) {
        yyjson_val *model_ref=get(check,"model_revision"),*output=NULL,*source=get(check,"document");
        resources=yyjson_arr_iter_with(get(bundle,"resource_revisions"));
        while((r=yyjson_arr_iter_next(&resources))) {
            yyjson_arr_iter rows=yyjson_arr_iter_with(get(get(r,"payload"),"delivered"));
            while((m=yyjson_arr_iter_next(&rows)))if(bc_json_equal(get(get(m,"model_ref"),"id"),get(model_ref,"id")))output=m;
        }
        if(!output)return fail(e,BC_INVALID_INPUT,"PV_NUMERIC_EXACT_OUTPUT_REQUIRED");
        yyjson_val *exact_model=NULL,*exact_resource=NULL;
        resources=yyjson_arr_iter_with(get(bundle,"resource_revisions"));
        while((r=yyjson_arr_iter_next(&resources))) {
            yyjson_arr_iter models=yyjson_arr_iter_with(get(get(r,"payload"),"models"));
            while((m=yyjson_arr_iter_next(&models)))if(bc_json_equal(get(m,"id"),get(model_ref,"id"))){exact_model=m;exact_resource=r;}
        }
        char model_hash[65];
        if(!exact_model)return fail(e,BC_INVALID_INPUT,"PV_CAPTURE_FROZEN_MODEL_SET_MISMATCH");
        status=bc_canonical_digest(a,BC_CANONICAL_WHOLE_LIFE,exact_model,"record",model_hash,e);
        if(status!=BC_OK)return status;
        if(!is(get(model_ref,"content_hash"),model_hash)||!bc_json_equal(get(get(check,"resource_revision"),"id"),get(exact_resource,"id"))||
           !bc_json_equal(get(get(check,"resource_revision"),"content_hash"),get(exact_resource,"content_hash"))||
           !bc_json_equal(get(get(check,"policy_revision"),"id"),get(get(bundle,"policy"),"id"))||
           !bc_json_equal(get(get(check,"policy_revision"),"content_hash"),get(get(bundle,"policy"),"content_hash")))return fail(e,BC_INVALID_INPUT,"PV_CAPTURE_FROZEN_BINDING_MISMATCH");
        Pv p={.allocator=a,.schemas=schemas,.limits=numeric_limits(),.error=e};
        yyjson_val *actual_factor=entity(&p,bundle,"factors",get(get(source,"factor_revision"),"id"));
        if(!actual_factor||!bc_json_equal(get(get(actual_factor,"value"),"value"),get(get(check,"allocation"),"factor_kgco2e_per_net_kwh")))return fail(e,BC_INVALID_INPUT,"PV_NUMERIC_CAPTURE_FACTOR_MISMATCH");

        size_t expected=0;yyjson_val *owner_row,*cell;
        yyjson_arr_iter owners=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"process_owners"));
        while((owner_row=yyjson_arr_iter_next(&owners))) {
            yyjson_val *owner=get(owner_row,"owner");
            if(!is(get(owner,"namespace"),"extension")||!is(get(get(owner,"target"),"definition"),"DeliveredEnergy")||
                !bc_json_equal(get(get(owner,"target"),"id"),get(output,"id")))continue;
            yyjson_arr_iter cells=yyjson_arr_iter_with(get(get(bundle,"calculation_plan"),"required_coverage"));
            while((cell=yyjson_arr_iter_next(&cells)))if(bc_json_equal(get(cell,"coverage_key"),get(owner_row,"coverage_key"))) {
                if(!is(get(get(cell,"reporting_module"),"module_id"),"B6"))
                    return fail(e,BC_INVALID_INPUT,"PV_NUMERIC_EXPORT_CREDIT_FORBIDDEN");
                expected++;
            }
        }
        size_t found=0;yyjson_arr_iter lines=yyjson_arr_iter_with(get(snapshot,"lines"));yyjson_val *line;
        while((line=yyjson_arr_iter_next(&lines))) {
            yyjson_val *owner=get(line,"origin"),*target=get(owner,"target");
            if(!is(get(owner,"namespace"),"extension")||!is(get(target,"definition"),"DeliveredEnergy")||
                !bc_json_equal(get(target,"id"),get(output,"id")))continue;
            if(!is(get(get(line,"reporting_module"),"module_id"),"B6")||
                !bc_json_equal(get(line,"activity_value"),get(source,"self_consumption_kwh"))||
                !is(get(line,"activity_unit_id"),"kWh")||
                !bc_json_equal(get(line,"result_kgco2e"),get(get(check,"allocation"),"self_consumption_kgco2e"))||
                !bc_json_equal(get(line,"activity_interval"),get(source,"interval"))||
                !bc_json_equal(get(get(get(line,"factor"),"target"),"id"),get(get(source,"factor_revision"),"id")))
                return fail(e,BC_INVALID_INPUT,"PV_NUMERIC_CAPTURE_LINE_MISMATCH");
            found++;
        }
        if(!expected||found!=expected)
            return fail(e,BC_INVALID_INPUT,"PV_NUMERIC_CAPTURE_LINE_REQUIRED");
    }
    return status;
}
