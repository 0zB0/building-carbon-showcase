#include "bc/calculation.h"
#include "bc/canonical.h"
#include "bc/categorical_order.h"
#include "bc/decimal.h"
#include "bc/quantity_basis.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    yyjson_val *id, *hash;
} SeenRecord;
typedef struct CalcArray CalcArray;
typedef struct CalcIndex CalcIndex;
typedef struct SelectedLine SelectedLine;
typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    yyjson_val *bundle, *profile, *registry, *report_set_ids;
    BcCalculationLimits limits;
    BcCalculationDiagnostics diagnostics;
    BcError *error;
    BcStatus status;
    yyjson_mut_doc *doc;
    const BcCalculationMetadata *metadata;
    SeenRecord *seen_records;
    size_t seen_count, seen_capacity;
    CalcArray *arrays;
    CalcIndex *indexes;
    SelectedLine **scope_lines;
    size_t scope_line_count;
    unsigned *physical_factor_masks;
    BcCategoricalOrderRegistry categorical;
} Calculation;
struct SelectedLine {
    yyjson_val *selection, *flow, *event, *factor, *use, *report, *quantity;
    yyjson_mut_val *line;
    char stable_key[65];
    bool physical_complete;
};
typedef struct {
    yyjson_val *value;
    BcStringView key;
    bool required;
} OrderedValue;
static yyjson_val *at(Calculation *, yyjson_val *, size_t);
static int ordered_value_compare(const void *left, const void *right) {
    const OrderedValue *a = left, *b = right;
    size_t n = a->key.len < b->key.len ? a->key.len : b->key.len;
    int comparison = memcmp(a->key.data, b->key.data, n);
    return comparison ? comparison : (a->key.len > b->key.len) - (a->key.len < b->key.len);
}

static yyjson_val *field(yyjson_val *value, const char *name) {
    return yyjson_obj_get(value, name);
}
static const char *string(yyjson_val *value) {
    const char *s = yyjson_get_str(value);
    return s ? s : "";
}
static bool text_is(yyjson_val *value, const char *expected) {
    return yyjson_is_str(value) && yyjson_get_len(value) == strlen(expected) &&
           memcmp(yyjson_get_str(value), expected, yyjson_get_len(value)) == 0;
}
static bool equal(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static BcStatus fail(Calculation *c, BcStatus status, const char *code, const char *path,
                     const char *message) {
    if (c->status == BC_OK)
        c->status = bc_error(c->error, status, code, path, message);
    return c->status;
}
static BcStatus oom(Calculation *c) {
    return fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Calculation allocation failed");
}
static OrderedValue *ordered_values(Calculation *c, yyjson_val *values, const char *member) {
    if (c->status != BC_OK)
        return NULL;
    size_t count = yyjson_arr_size(values), bytes = 0;
    if (!bc_size_multiply(count, sizeof(OrderedValue), &bytes)) {
        (void)fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "",
                   "Ordering allocation size overflow");
        return NULL;
    }
    OrderedValue *items = bc_alloc(c->allocator, bytes ? bytes : 1);
    if (!items) {
        (void)oom(c);
        return NULL;
    }
    for (size_t i = 0; i < count; ++i) {
        yyjson_val *value = at(c, values, i);
        items[i] = (OrderedValue){value, bc_json_string(field(value, member)), false};
    }
    qsort(items, count, sizeof(*items), ordered_value_compare);
    return items;
}
static bool checkpoint(Calculation *c) {
    if (c->status != BC_OK)
        return false;
    if (c->limits.cancelled && c->limits.cancelled(c->limits.cancellation_context)) {
        (void)fail(c, BC_CANCELLED, "CALCULATION_CANCELLED", "", "Calculation was cancelled");
        return false;
    }
    return true;
}
static bool reference_step(Calculation *c) {
    if (!checkpoint(c))
        return false;
    if (c->diagnostics.reference_checks >= c->limits.max_reference_checks) {
        (void)fail(c, BC_RESOURCE_LIMIT, "CALCULATION_REFERENCE_LIMIT", "",
                   "Reference validation exceeds its work budget");
        return false;
    }
    ++c->diagnostics.reference_checks;
    return true;
}
#include "index.h"
static yyjson_val *find(Calculation *c, yyjson_val *array, const char *key, yyjson_val *value) {
    if (!value || !reference_step(c))
        return NULL;
    CalcIndex *index = index_for(c, array, key);
    if (!index)
        return NULL;
    BcStringView query = bc_json_string(value);
    size_t position = index_lower(index, query);
    return position < index->count && equal(field(index->items[position].value, key), value)
               ? index->items[position].value
               : NULL;
}
static bool contains(Calculation *c, yyjson_val *array, yyjson_val *value) {
    if (yyjson_arr_size(array) > 16 && yyjson_is_str(value)) {
        if (!reference_step(c))
            return false;
        CalcIndex *index = index_for(c, array, "");
        if (!index)
            return false;
        size_t position = index_lower(index, bc_json_string(value));
        return position < index->count && equal(index->items[position].value, value);
    }
    for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
        if (!reference_step(c))
            return false;
        if (equal(at(c, array, i), value))
            return true;
    }
    return false;
}
static BcStatus validate_report_selection(Calculation *c) {
    if (!c->report_set_ids)
        return BC_OK;
    yyjson_val *reports = field(c->profile, "report_sets");
    if (!yyjson_is_arr(c->report_set_ids) || !yyjson_arr_size(c->report_set_ids) ||
        yyjson_arr_size(c->report_set_ids) > yyjson_arr_size(reports))
        return fail(c, BC_INVALID_INPUT, "REPORT_SET_SELECTION_INVALID", "report_set_ids",
                    "Report selection must be a nonempty bounded array of exact unique profile IDs");
    yyjson_arr_iter it = yyjson_arr_iter_with(c->report_set_ids);
    yyjson_val *id;
    while ((id = yyjson_arr_iter_next(&it)) && reference_step(c))
        if (!yyjson_is_str(id) || !yyjson_get_len(id))
            return fail(c, BC_INVALID_INPUT, "REPORT_SET_SELECTION_INVALID", "report_set_ids",
                        "Each selected report set requires its exact nonempty profile ID");
    CalcIndex *selected = index_for(c, c->report_set_ids, "");
    if (!selected)
        return c->status;
    for (size_t i = 0; i < selected->count && reference_step(c); ++i) {
        if (i && !view_compare(selected->items[i - 1].key, selected->items[i].key))
            return fail(c, BC_INVALID_INPUT, "DUPLICATE_REPORT_SET_SELECTION", "report_set_ids",
                        "Selected report set IDs must be unique");
        if (!find(c, reports, "report_set_id", selected->items[i].value))
            return fail(c, BC_INVALID_INPUT, "REPORT_SET_UNKNOWN", "report_set_ids",
                        "Selected report set is absent from the frozen methodology profile");
    }
    return c->status;
}
static bool report_selected(Calculation *c, yyjson_val *id) {
    return !c->report_set_ids || contains(c, c->report_set_ids, id);
}
static yyjson_val *required(Calculation *c, const char *collection, yyjson_val *reference) {
    yyjson_val *id = yyjson_is_obj(reference) ? field(reference, "id") : reference;
    yyjson_val *target = find(c, field(c->bundle, collection), "id", id);
    if (c->status != BC_OK)
        return NULL;
    if (!target) {
        (void)fail(c, BC_INVALID_INPUT, "PINNED_REFERENCE_MISSING", collection,
                   "Frozen input does not contain the referenced record");
        return NULL;
    }
    if (yyjson_is_obj(reference) && !equal(field(reference, "content_hash"), field(target, "content_hash"))) {
        (void)fail(c, BC_INVALID_INPUT, "PINNED_REVISION_MISMATCH", collection,
                   "Reference does not pin the embedded record contents");
        return NULL;
    }
    return target;
}
static bool same_pin(yyjson_val *reference, yyjson_val *record) {
    return equal(field(reference, "id"), field(record, "id")) &&
           equal(field(reference, "content_hash"), field(record, "content_hash"));
}
static yyjson_val *module(Calculation *c, yyjson_val *id) {
    return find(c, field(c->registry, "modules"), "module_id", id);
}
static bool module_contains(Calculation *c, yyjson_val *container_id, yyjson_val *atom) {
    yyjson_val *m = module(c, container_id);
    return m && contains(c, field(m, "atomic_module_ids"), atom);
}
static bool refs_cover_atom(Calculation *c, yyjson_val *refs, yyjson_val *atom) {
    for (size_t i = 0; i < yyjson_arr_size(refs); ++i)
        if (module_contains(c, field(at(c, refs, i), "module_id"), atom))
            return true;
    return false;
}
static bool ids_cover_atom(Calculation *c, yyjson_val *ids, yyjson_val *atom) {
    for (size_t i = 0; i < yyjson_arr_size(ids); ++i)
        if (module_contains(c, at(c, ids, i), atom))
            return true;
    return false;
}
static bool allowed_modules(Calculation *c, yyjson_val *ids, yyjson_val *refs) {
    for (size_t i = 0; i < yyjson_arr_size(ids); ++i) {
        yyjson_val *m = module(c, at(c, ids, i));
        yyjson_val *atoms = field(m, "atomic_module_ids");
        for (size_t j = 0; j < yyjson_arr_size(atoms); ++j)
            if (!refs_cover_atom(c, refs, at(c, atoms, j)))
                return false;
    }
    return true;
}
static BcStatus check_digest(Calculation *c, yyjson_val *v, const char *kind, const char *member) {
    char hash[65];
    BcStatus status = bc_canonical_digest_ex(c->allocator, BC_CANONICAL_BASE, v, kind,
                                             BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, c->error);
    if (status != BC_OK) {
        c->status = status;
        return status;
    }
    if (!text_is(field(v, member), hash))
        return fail(c, BC_INVALID_INPUT,
                    strcmp(kind, "input") == 0 ? "INPUT_HASH_MISMATCH" : "CONTENT_HASH_MISMATCH", member,
                    "Canonical content digest does not match frozen input");
    return BC_OK;
}
static int record_compare(const void *x, const void *y) {
    yyjson_val *a = *(yyjson_val *const *)x, *b = *(yyjson_val *const *)y;
    return strcmp(string(field(a, "id")), string(field(b, "id")));
}
static BcStatus unique_records(Calculation *c, yyjson_val *array, const char *path) {
    size_t n = yyjson_arr_size(array), bytes = 0;
    if (!n)
        return BC_OK;
    if (!bc_size_multiply(n, sizeof(yyjson_val *), &bytes))
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", path, "Record count overflow");
    yyjson_val **items = bc_alloc(c->allocator, bytes);
    if (!items)
        return oom(c);
    for (size_t i = 0; i < n; ++i)
        items[i] = at(c, array, i);
    qsort(items, n, sizeof(*items), record_compare);
    for (size_t i = 1; i < n && c->status == BC_OK; ++i)
        if (equal(field(items[i - 1], "id"), field(items[i], "id")))
            (void)fail(c, BC_INVALID_INPUT, "DUPLICATE_ID", path, "Frozen collection has duplicate IDs");
    bc_free(c->allocator, items);
    return c->status;
}
static BcStatus inspect_frozen(Calculation *c, yyjson_val *v, size_t depth) {
    if (!checkpoint(c))
        return c->status;
    if (depth > 64)
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_DEPTH_LIMIT", "", "Frozen input is too deep");
    if (yyjson_is_arr(v)) {
        for (size_t i = 0; i < yyjson_arr_size(v) && c->status == BC_OK; ++i)
            (void)inspect_frozen(c, at(c, v, i), depth + 1);
        return c->status;
    }
    if (!yyjson_is_obj(v))
        return BC_OK;
    yyjson_val *workspace = field(v, "workspace_id");
    if (workspace && !equal(workspace, field(c->bundle, "workspace_id")))
        return fail(c, BC_INVALID_INPUT, "WORKSPACE_MISMATCH", "workspace_id",
                    "Embedded record belongs to another workspace");
    if (field(v, "content_hash") && field(v, "id") && workspace && field(v, "created_at")) {
        if (check_digest(c, v, "record", "content_hash") != BC_OK)
            return c->status;
        if (!seen_record(c, v))
            return c->status;
    }
    yyjson_val *registry_id = field(v, "registry_revision_id");
    if (registry_id && !equal(registry_id, field(c->registry, "id")))
        return fail(c, BC_INVALID_INPUT, "REGISTRY_REVISION_MISMATCH", "registry_revision_id",
                    "Registry reference differs from the frozen profile registry");
    if (registry_id && field(v, "module_id") && !module(c, field(v, "module_id")))
        return fail(c, BC_INVALID_INPUT, "MODULE_UNKNOWN", "module_id", "Module is absent from registry");
    if (registry_id && field(v, "unit_id")) {
        yyjson_val *unit = find(c, field(c->registry, "units"), "unit_id", field(v, "unit_id"));
        if (!unit || !equal(field(unit, "dimension"), field(v, "dimension")))
            return fail(c, BC_INVALID_INPUT, "UNIT_INCOMPATIBLE", "unit_id",
                        "Unit or dimension differs from the frozen registry");
    }
    yyjson_val *evidence = field(v, "evidence_ids");
    for (size_t i = 0; i < yyjson_arr_size(evidence); ++i)
        if (!find(c, field(c->bundle, "evidence"), "id", at(c, evidence, i)))
            return fail(c, BC_INVALID_INPUT, "EVIDENCE_REFERENCE_MISSING", "evidence_ids",
                        "Evidence is absent from the frozen input");
    if (field(v, "declaration_state")) {
        yyjson_val *method = field(v, "method");
        yyjson_val *allowed = find(c, field(c->profile, "allowed_methods"), "method_revision_id",
                                   field(method, "method_revision_id"));
        if (!allowed || !equal(method, allowed))
            return fail(c, BC_INVALID_INPUT, "METHOD_INCOMPATIBLE", "method",
                        "Factor method is not allowed by the pinned profile");
        if (!contains(c, field(c->profile, "allowed_indicators"), field(v, "indicator_id")))
            return fail(c, BC_INVALID_INPUT, "INDICATOR_INCOMPATIBLE", "indicator_id",
                        "Factor indicator is not allowed by the pinned profile");
        if (!equal(field(v, "module_registry_revision_id"), field(c->registry, "id")))
            return fail(c, BC_INVALID_INPUT, "REGISTRY_REVISION_MISMATCH", "module_registry_revision_id",
                        "Factor uses another registry revision");
        yyjson_val *ids = field(v, "covered_module_ids");
        for (size_t i = 0; i < yyjson_arr_size(ids); ++i)
            if (!module(c, at(c, ids, i)))
                return fail(c, BC_INVALID_INPUT, "MODULE_UNKNOWN", "covered_module_ids",
                            "Factor covers an unregistered module");
        if (!equal(field(v, "product_variant_id"), field(field(v, "reference_basis"), "product_variant_id")))
            return fail(c, BC_INVALID_INPUT, "PRODUCT_VARIANT_MISMATCH", "reference_basis",
                        "Factor reference basis belongs to another product variant");
    }
    yyjson_obj_iter it = yyjson_obj_iter_with(v);
    yyjson_val *key;
    while (c->status == BC_OK && (key = yyjson_obj_iter_next(&it)))
        (void)inspect_frozen(c, yyjson_obj_iter_get_val(key), depth + 1);
    return c->status;
}

static BcStatus categorical_step(void *context) {
    Calculation *c = context;
    (void)reference_step(c);
    return c->status;
}
static BcStatus validate_profile(Calculation *c) {
    yyjson_val *context = field(c->profile, "decimal_context");
    int precision = 0;
    BcStatus status = bc_decimal_compare_numbers(bc_json_number(field(context, "precision")),
                                                 (BcStringView){"28", 2}, &precision, c->error);
    if (status != BC_OK) {
        c->status = status;
        return status;
    }
    if (precision || !text_is(field(context, "rounding"), "ROUND_HALF_EVEN"))
        return fail(c, BC_CAPABILITY_UNAVAILABLE, "DECIMAL_CONTEXT_UNSUPPORTED", "decimal_context",
                    "Core engine requires precision 28 and ROUND_HALF_EVEN");
    yyjson_val *modules = field(c->registry, "modules");
    for (size_t i = 0; i < yyjson_arr_size(modules); ++i) {
        yyjson_val *m = at(c, modules, i), *id = field(m, "module_id");
        for (size_t j = 0; j < i; ++j)
            if (equal(id, field(at(c, modules, j), "module_id")))
                return fail(c, BC_INVALID_INPUT, "DUPLICATE_MODULE", "modules", "Module IDs must be unique");
        yyjson_val *atoms = field(m, "atomic_module_ids");
        for (size_t j = 0; j < yyjson_arr_size(atoms); ++j) {
            yyjson_val *atom = at(c, atoms, j), *target = module(c, atom);
            if (!target || yyjson_arr_size(field(target, "atomic_module_ids")) != 1 ||
                !equal(at(c, field(target, "atomic_module_ids"), 0), atom))
                return fail(c, BC_INVALID_INPUT, "MODULE_ATOM_INVALID", "atomic_module_ids",
                            "An atomic module must resolve to its own singleton definition");
        }
        yyjson_val *ancestor = field(m, "parent_module_id");
        for (size_t depth = 0; ancestor; ++depth) {
            if (depth >= yyjson_arr_size(modules) || equal(ancestor, id))
                return fail(c, BC_INVALID_INPUT, "DEPENDENCY_CYCLE", "modules",
                            "Module parent hierarchy contains a cycle");
            yyjson_val *parent = module(c, ancestor);
            if (!parent)
                return fail(c, BC_INVALID_INPUT, "MODULE_PARENT_UNKNOWN", "parent_module_id",
                            "Module parent does not exist");
            ancestor = field(parent, "parent_module_id");
        }
    }
    yyjson_val *units = field(c->registry, "units");
    for (size_t i = 0; i < yyjson_arr_size(units); ++i)
        for (size_t j = 0; j < i; ++j) {
            if (!reference_step(c))
                return c->status;
            if (equal(field(at(c, units, i), "unit_id"), field(at(c, units, j), "unit_id")))
                return fail(c, BC_INVALID_INPUT, "DUPLICATE_UNIT", "units", "Unit IDs must be unique");
        }
    yyjson_val *methods = field(c->profile, "allowed_methods");
    for (size_t i = 0; i < yyjson_arr_size(methods); ++i) {
        yyjson_val *method = at(c, methods, i);
        yyjson_val *registered =
            find(c, field(c->registry, "methods"), "method_revision_id", field(method, "method_revision_id"));
        if (!registered || !equal(registered, method))
            return fail(c, BC_INVALID_INPUT, "METHOD_INCOMPATIBLE", "allowed_methods",
                        "Profile method differs from its registered definition");
    }
    static const char *const kinds[] = {
        "scope",           "replacement_schedule", "replacement_count", "endpoint",
        "loss_allocation", "energy_allocation",    "circularity",       "biogenic",
        "data_quality",    "applicability",        "factor_selection",  "comparison"};
    yyjson_val *rules = field(c->profile, "rules");
    for (size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); ++k) {
        bool found = false;
        for (size_t i = 0; i < yyjson_arr_size(rules); ++i)
            found |= text_is(field(at(c, rules, i), "rule_kind"), kinds[k]);
        if (!found)
            return fail(c, BC_INVALID_INPUT, "PROFILE_RULE_MISSING", "rules",
                        "Methodology profile omits a required rule kind");
    }
    for (size_t i = 0; i < yyjson_arr_size(rules); ++i) {
        yyjson_val *rule = at(c, rules, i);
        for (size_t j = 0; j < i; ++j)
            if (equal(field(rule, "rule_id"), field(at(c, rules, j), "rule_id")))
                return fail(c, BC_INVALID_INPUT, "DUPLICATE_RULE", "rules",
                            "Profile rule IDs must be unique");
        if (text_is(field(rule, "rule_kind"), "factor_selection") &&
            (!text_is(field(rule, "strategy_id"), "exact_cover_no_overlap") ||
             !text_is(field(rule, "strategy_revision"), "1")))
            return fail(c, BC_CAPABILITY_UNAVAILABLE, "FACTOR_STRATEGY_UNSUPPORTED", "rules",
                        "Selected factor coverage strategy is not implemented");
    }
    const char *const groups[] = {"required_modules", "optional_modules", "excluded_modules"};
    for (size_t i = 0; i < 3; ++i)
        for (size_t j = i + 1; j < 3; ++j) {
            yyjson_val *left = field(c->profile, groups[i]), *right = field(c->profile, groups[j]);
            for (size_t k = 0; k < yyjson_arr_size(left); ++k) {
                yyjson_val *atoms = field(module(c, field(at(c, left, k), "module_id")), "atomic_module_ids");
                for (size_t a = 0; a < yyjson_arr_size(atoms); ++a)
                    if (refs_cover_atom(c, right, at(c, atoms, a)))
                        return fail(c, BC_INVALID_INPUT, "PROFILE_SCOPE_OVERLAP", groups[i],
                                    "Required, optional and excluded module scopes overlap");
            }
        }
    yyjson_val *reports = field(c->profile, "report_sets");
    for (size_t i = 0; i < yyjson_arr_size(reports); ++i) {
        yyjson_val *report = at(c, reports, i);
        if (!find(c, rules, "rule_id", field(report, "factor_selection_rule_id")))
            return fail(c, BC_INVALID_INPUT, "PROFILE_RULE_UNKNOWN", "report_sets",
                        "Report set references an absent factor selection rule");
        for (size_t j = 0; j < i; ++j)
            if (equal(field(report, "report_set_id"), field(at(c, reports, j), "report_set_id")))
                return fail(c, BC_INVALID_INPUT, "DUPLICATE_REPORT_SET", "report_sets",
                            "Report set IDs must be unique");
        yyjson_val *refs = field(report, "module_refs");
        for (size_t j = 0; j < yyjson_arr_size(refs); ++j) {
            yyjson_val *atoms = field(module(c, field(at(c, refs, j), "module_id")), "atomic_module_ids");
            for (size_t k = 0; k < j; ++k)
                for (size_t a = 0; a < yyjson_arr_size(atoms); ++a)
                    if (module_contains(c, field(at(c, refs, k), "module_id"), at(c, atoms, a)))
                        return fail(c, BC_INVALID_INPUT, "REPORT_SET_OVERLAP", "report_sets",
                                    "Report set contains overlapping atomic modules");
        }
    }
    if (c->status == BC_OK)
        c->status = bc_categorical_order_registry(c->profile, &c->categorical,
                                                  categorical_step, c, c->error);
    return c->status;
}
static BcStatus validate_references(Calculation *c) {
    static const char *const collections[] = {"quantity_observations",
                                              "factor_observations",
                                              "product_revisions",
                                              "declaration_revisions",
                                              "mapping_rules",
                                              "material_uses",
                                              "application_requirements",
                                              "lifecycle_events",
                                              "physical_flows",
                                              "review_decisions",
                                              "quantity_selections",
                                              "mapping_decisions",
                                              "conversions",
                                              "evidence",
                                              "transport_plans",
                                              "energy_inputs",
                                              "water_inputs",
                                              "dataset_manifests",
                                              "resource_revisions",
                                              "biogenic_stock_records"};
    for (size_t i = 0; i < sizeof(collections) / sizeof(collections[0]); ++i)
        if (unique_records(c, field(c->bundle, collections[i]), collections[i]) != BC_OK)
            return c->status;
    yyjson_val *project = field(c->bundle, "project_revision");
    yyjson_val *scenario = field(c->bundle, "scenario_revision");
    if (!same_pin(field(scenario, "base_project_revision"), project))
        return fail(c, BC_INVALID_INPUT, "SCENARIO_PROJECT_PIN_MISMATCH", "scenario_revision",
                    "Scenario does not pin the embedded project revision");
    if (!equal(field(project, "project_id"), field(c->bundle, "project_id")) ||
        !equal(field(scenario, "project_id"), field(c->bundle, "project_id")) ||
        !equal(field(project, "methodology_profile_revision_id"), field(c->profile, "id")))
        return fail(c, BC_INVALID_INPUT, "PROJECT_PROFILE_MISMATCH", "project_revision",
                    "Bundle, scenario, project and methodology profile are not aligned");
    if (equal(field(field(scenario, "parent_revision"), "id"), field(scenario, "id")) ||
        equal(field(field(scenario, "baseline_revision"), "id"), field(scenario, "id")))
        return fail(c, BC_INVALID_INPUT, "SCENARIO_CYCLE", "scenario_revision",
                    "A scenario revision cannot be its own parent or baseline");
    yyjson_val *refs = field(scenario, "resource_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs); ++i) {
        yyjson_val *ref = at(c, refs, i);
        yyjson_val *resource = required(c, "resource_revisions", field(ref, "revision"));
        if (!resource || !equal(field(resource, "resource_type"), field(ref, "resource_type")))
            return fail(c, BC_INVALID_INPUT, "SCENARIO_RESOURCE_PIN_MISMATCH", "resource_revision_refs",
                        "Scenario resource reference is missing or differently typed");
    }
    refs = field(scenario, "dataset_revision_refs");
    for (size_t i = 0; i < yyjson_arr_size(refs); ++i)
        if (!required(c, "dataset_manifests", at(c, refs, i)))
            return c->status;
    yyjson_val *uses = field(c->bundle, "material_uses");
    for (size_t i = 0; i < yyjson_arr_size(uses); ++i) {
        yyjson_val *use = at(c, uses, i);
        if (!required(c, "quantity_observations", field(use, "quantity_observation_id")) ||
            !required(c, "application_requirements", field(use, "application_requirements_revision_id")))
            return c->status;
    }
    yyjson_val *selections = field(c->bundle, "quantity_selections");
    for (size_t i = 0; i < yyjson_arr_size(selections); ++i) {
        yyjson_val *selection = at(c, selections, i);
        if (!required(c, "material_uses", field(selection, "material_use_id")) ||
            !required(c, "quantity_observations", field(selection, "quantity_observation_id")))
            return c->status;
        if (find(c, selections, "material_use_id", field(selection, "material_use_id")) != selection)
            return fail(c, BC_INVALID_INPUT, "QUANTITY_SELECTION_AMBIGUOUS", "quantity_selections",
                        "Material use has more than one selected quantity");
    }
    yyjson_val *mappings = field(c->bundle, "mapping_decisions");
    bool ordinal_sensitive = c->categorical.count > 0;
    yyjson_val *applications = field(c->bundle, "application_requirements");
    for (size_t i = 0; c->status == BC_OK && !ordinal_sensitive && i < yyjson_arr_size(applications); ++i)
        c->status = bc_categorical_order_requirements(&c->categorical,
            yyjson_arr_get(applications, i), &ordinal_sensitive, c->error);
    for (size_t i = 0; i < yyjson_arr_size(mappings); ++i) {
        yyjson_val *mapping = at(c, mappings, i);
        yyjson_val *use = required(c, "material_uses", field(mapping, "material_use_id")),
                   *product = required(c, "product_revisions", field(mapping, "product_revision")),
                   *mapping_rule = required(c, "mapping_rules", field(mapping, "mapping_rule_revision"));
        if (!use || !product || !mapping_rule)
            return c->status;
        if (text_is(field(mapping, "decision"), "accepted")) {
            yyjson_val *review = required(c, "review_decisions", field(mapping, "review_decision_id"));
            if (!review || !text_is(field(review, "decision"), "accepted") ||
                !text_is(field(review, "approval_scope"), "mapping") ||
                !equal(field(review, "subject_id"), field(mapping, "id")) ||
                !equal(field(review, "subject_content_hash"), field(mapping, "content_hash")))
                return fail(c, BC_INVALID_INPUT, "MAPPING_REVIEW_MISMATCH", "mapping_decisions",
                            "Mapping acceptance does not pin its reviewed content");
            yyjson_val *conditions = field(mapping, "condition_results");
            for (size_t j = 0; j < yyjson_arr_size(conditions); ++j)
                if (!text_is(field(at(c, conditions, j), "status"), "compatible"))
                    return fail(c, BC_INVALID_INPUT, "MAPPING_CONFLICT", "condition_results",
                                "Accepted mapping has unknown or incompatible conditions");
            if (ordinal_sensitive || bc_categorical_order_marked(mapping)) {
                yyjson_val *application = required(c, "application_requirements", field(use, "application_requirements_revision_id")),
                           *rule_application = required(c, "application_requirements", field(mapping_rule, "application_requirements_revision"));
                if (c->status == BC_OK)
                    c->status = bc_categorical_order_mapping(&c->categorical, application, rule_application,
                                                              product, mapping, c->error);
                if (c->status != BC_OK)
                    return c->status;
            }
        }
    }
    yyjson_val *flows = field(c->bundle, "physical_flows");
    for (size_t i = 0; i < yyjson_arr_size(flows); ++i) {
        yyjson_val *flow = at(c, flows, i);
        yyjson_val *event = required(c, "lifecycle_events", field(flow, "event_id"));
        if (!event)
            return c->status;
        if (!equal(field(flow, "scope_id"), field(event, "physical_scope_id")))
            return fail(c, BC_INVALID_INPUT, "FLOW_EVENT_SCOPE_MISMATCH", "physical_flows",
                        "Flow and lifecycle event have different physical scopes");
        if (field(flow, "quantity_observation_id") &&
            !required(c, "quantity_observations", field(flow, "quantity_observation_id")))
            return c->status;
    }
    yyjson_val *factors = field(c->bundle, "factor_observations");
    for (size_t i = 0; i < yyjson_arr_size(factors); ++i) {
        yyjson_val *factor = at(c, factors, i);
        if (!required(c, "declaration_revisions", field(factor, "declaration_revision_id")))
            return c->status;
        if (!find(c, field(c->bundle, "product_revisions"), "product_variant_id",
                  field(factor, "product_variant_id")))
            return fail(c, BC_INVALID_INPUT, "PINNED_REFERENCE_MISSING", "factor_observations",
                        "Factor product variant is absent from frozen products");
    }
    yyjson_val *obligations=field(field(c->bundle,"lifecycle_plan"),"process_overrides");
    if(yyjson_arr_size(obligations)>256)return fail(c,BC_RESOURCE_LIMIT,"PHYSICAL_OVERRIDE_LIMIT","process_overrides","Physical override obligations exceed their bound");
    for(size_t i=0;i<yyjson_arr_size(obligations)&&reference_step(c);i++){
        yyjson_val *instruction=at(c,obligations,i),*ids=field(instruction,"replacement_flow_ids");
        if(!text_is(field(instruction,"mode"),"replace_whole_aggregate"))return fail(c,BC_CAPABILITY_UNAVAILABLE,"AGGREGATE_NOT_DECOMPOSABLE","process_overrides","Frozen source line has no explicit component decomposition");
        for(size_t j=0;j<i&&reference_step(c);j++)if(equal(field(at(c,obligations,j),"source_contribution_id"),field(instruction,"source_contribution_id")))return fail(c,BC_INVALID_INPUT,"BASE_OVERRIDE_SOURCE_DUPLICATE","source_contribution_id","One contribution cannot be replaced twice");
        for(size_t j=0;j<yyjson_arr_size(ids)&&reference_step(c);j++){
            yyjson_val *id=at(c,ids,j);if(!required(c,"physical_flows",id))return c->status;
            for(size_t k=0;k<j&&reference_step(c);k++)if(equal(id,at(c,ids,k)))return fail(c,BC_INVALID_INPUT,"BASE_OVERRIDE_REPLACEMENT_DUPLICATE","replacement_flow_ids","Replacement flow obligations must be unique");
            bool selected=false;yyjson_val *factor_bindings=field(c->bundle,"factor_selections");
            for(size_t k=0;k<yyjson_arr_size(factor_bindings)&&reference_step(c);k++)if(equal(field(at(c,factor_bindings,k),"physical_flow_id"),id))selected=true;
            if(!selected)return fail(c,BC_INVALID_INPUT,"BASE_OVERRIDE_REPLACEMENT_NOT_SELECTED","replacement_flow_ids","Every promised flow must be selected in the frozen numeric closure");
        }
    }
    if (yyjson_arr_size(field(c->bundle, "process_overrides")))
        return fail(c, BC_CAPABILITY_UNAVAILABLE, "PROCESS_OVERRIDE_UNSUPPORTED", "process_overrides",
                    "Core calculation requires overrides resolved into the frozen physical flows");
    return c->status;
}

static BcStatus validate_bundle(Calculation *c) {
    c->status = bc_schema_validate_ex(c->schemas, "base", "CalculationInputBundle", c->bundle,
                                      BC_CALCULATION_PRIVATE_SCHEMA_STEPS, c->error);
    if (c->status != BC_OK)
        return c->status;
    c->profile = field(c->bundle, "methodology_profile");
    c->registry = field(c->profile, "module_registry");
    if (check_digest(c, c->bundle, "input", "input_hash") != BC_OK ||
        inspect_frozen(c, c->bundle, 0) != BC_OK || validate_profile(c) != BC_OK ||
        validate_references(c) != BC_OK)
        return c->status;
    return BC_OK;
}

static yyjson_mut_val *object(Calculation *c) {
    yyjson_mut_val *v = c->status == BC_OK ? yyjson_mut_obj(c->doc) : NULL;
    if (!v && c->status == BC_OK)
        (void)oom(c);
    return v;
}
static yyjson_mut_val *array(Calculation *c) {
    yyjson_mut_val *v = c->status == BC_OK ? yyjson_mut_arr(c->doc) : NULL;
    if (!v && c->status == BC_OK)
        (void)oom(c);
    return v;
}
static yyjson_mut_val *copy(Calculation *c, yyjson_val *source) {
    yyjson_mut_val *v = c->status == BC_OK && source ? yyjson_val_mut_copy(c->doc, source) : NULL;
    if (!v && c->status == BC_OK)
        (void)oom(c);
    return v;
}
static void put(Calculation *c, yyjson_mut_val *target, const char *name, yyjson_mut_val *value) {
    if (c->status != BC_OK)
        return;
    yyjson_mut_val *key = yyjson_mut_strcpy(c->doc, name);
    if (!key || !value || !yyjson_mut_obj_add(target, key, value))
        (void)oom(c);
}
static void put_copy(Calculation *c, yyjson_mut_val *target, const char *name, yyjson_val *value) {
    put(c, target, name, copy(c, value));
}
static void put_text(Calculation *c, yyjson_mut_val *target, const char *name, const char *value) {
    if (c->status == BC_OK)
        put(c, target, name, yyjson_mut_strcpy(c->doc, value));
}
static void put_bool(Calculation *c, yyjson_mut_val *target, const char *name, bool value) {
    if (c->status == BC_OK)
        put(c, target, name, yyjson_mut_bool(c->doc, value));
}
static void put_unsigned(Calculation *c, yyjson_mut_val *target, const char *name, uint64_t value) {
    if (c->status == BC_OK) {
        char digits[32];
        (void)snprintf(digits, sizeof(digits), "%" PRIu64, value);
        put(c, target, name, yyjson_mut_rawcpy(c->doc, digits));
    }
}
static void put_count(Calculation *c, yyjson_mut_val *target, const char *name, size_t value) {
    put_unsigned(c, target, name, (uint64_t)value);
}
static void append(Calculation *c, yyjson_mut_val *target, yyjson_mut_val *value) {
    if (c->status == BC_OK && (!value || !yyjson_mut_arr_append(target, value)))
        (void)oom(c);
}
static void add_text(Calculation *c, yyjson_mut_val *target, const char *value) {
    if (c->status == BC_OK)
        append(c, target, yyjson_mut_strcpy(c->doc, value));
}
static void union_evidence(Calculation *c, yyjson_mut_val *target, yyjson_val *source) {
    for (size_t i = 0; i < yyjson_arr_size(source) && c->status == BC_OK; ++i) {
        yyjson_val *id = at(c, source, i);
        bool seen = false;
        for (size_t j = 0; j < yyjson_mut_arr_size(target); ++j) {
            yyjson_mut_val *existing = yyjson_mut_arr_get(target, j);
            seen |= yyjson_mut_get_len(existing) == yyjson_get_len(id) &&
                    memcmp(yyjson_mut_get_str(existing), yyjson_get_str(id), yyjson_get_len(id)) == 0;
        }
        if (!seen)
            append(c, target, copy(c, id));
    }
}
static BcStatus arithmetic(Calculation *c, BcDecimalOperation op, BcStringView left, BcStringView right,
                           BcString *out) {
    *out = (BcString){0};
    if (!checkpoint(c))
        return c->status;
    if (c->diagnostics.decimal_operations >= c->limits.max_operations)
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_OPERATION_LIMIT", "",
                    "Calculation exceeds its decimal operation budget");
    ++c->diagnostics.decimal_operations;
    uint32_t flags = 0;
    c->status =
        bc_decimal_calculate(c->allocator, op, BC_DECIMAL_BASE_V1, left, right, out, &flags, c->error);
    c->diagnostics.decimal_status |= flags;
    return c->status;
}
static BcStatus compare_zero(Calculation *c, yyjson_val *number, int *result) {
    c->status = bc_decimal_compare_numbers(bc_json_string(number), (BcStringView){"0", 1}, result, c->error);
    return c->status;
}
static void uuid_from_hash(const char hash[65], char uuid[37]) {
    (void)snprintf(uuid, 37, "%.8s-%.4s-8%.3s-a%.3s-%.12s", hash, hash + 8, hash + 13, hash + 17, hash + 20);
}
static void metadata(Calculation *c, yyjson_mut_val *target, const char *id) {
    put_text(c, target, "id", id);
    put_copy(c, target, "workspace_id", field(c->bundle, "workspace_id"));
    put_text(c, target, "created_at", c->metadata->created_at);
    put_text(c, target, "created_by", c->metadata->created_by);
}
static BcStatus hash_mutable(Calculation *c, yyjson_mut_val *v, const char *kind, char hash[65]) {
    if (c->status != BC_OK)
        return c->status;
    yyjson_alc allocator = {c->allocator->allocate, c->allocator->resize, c->allocator->release,
                            c->allocator->context};
    yyjson_doc *tmp = yyjson_mut_val_imut_copy(v, &allocator);
    if (!tmp)
        return oom(c);
    if (kind)
        c->status = bc_canonical_digest_ex(c->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(tmp), kind,
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, c->error);
    else {
        BcString encoded = {0};
        c->status = bc_canonical_encode(c->allocator, BC_CANONICAL_JSON, yyjson_doc_get_root(tmp), "",
                                        &encoded, c->error);
        if (c->status == BC_OK)
            c->status = bc_sha256(encoded.data, encoded.len, hash, c->error);
        bc_string_free(&encoded);
    }
    yyjson_doc_free(tmp);
    return c->status;
}
static yyjson_val *choose_use(Calculation *c, yyjson_val *flow, yyjson_val *factor, yyjson_val **selected_quantity) {
    yyjson_val *chosen = NULL;
    CalcIndex *uses = index_for(c, field(c->bundle, "material_uses"), "physical_scope_id");
    if (!uses)
        return NULL;
    BcStringView scope = bc_json_string(field(flow, "scope_id"));
    size_t first = index_lower(uses, scope);
    for (size_t i = first; i < uses->count && !view_compare(uses->items[i].key, scope); ++i) {
        yyjson_val *use = uses->items[i].value;
        if (!reference_step(c))
            return NULL;
        if (!equal(field(use, "physical_scope_id"), field(flow, "scope_id")))
            continue;
        yyjson_val *selection =
            find(c, field(c->bundle, "quantity_selections"), "material_use_id", field(use, "id"));
        yyjson_val *quantity_id =
            selection ? field(selection, "quantity_observation_id") : field(use, "quantity_observation_id");
        if (field(flow, "quantity_observation_id") &&
            !equal(field(flow, "quantity_observation_id"), quantity_id))
            continue;
        CalcIndex *mappings = index_for(c, field(c->bundle, "mapping_decisions"), "material_use_id");
        if (!mappings)
            return NULL;
        BcStringView use_id = bc_json_string(field(use, "id"));
        size_t mapping_first = index_lower(mappings, use_id);
        bool mapped = false;
        for (size_t j = mapping_first; j < mappings->count && !view_compare(mappings->items[j].key, use_id);
             ++j) {
            yyjson_val *mapping = mappings->items[j].value;
            if (!equal(field(mapping, "material_use_id"), field(use, "id")) ||
                !text_is(field(mapping, "decision"), "accepted"))
                continue;
            yyjson_val *product = required(c, "product_revisions", field(mapping, "product_revision"));
            if (product && equal(field(product, "product_variant_id"), field(factor, "product_variant_id")))
                mapped = true;
        }
        if (!mapped)
            continue;
        if (!text_is(field(use, "inclusion"), "included")) {
            (void)fail(c, BC_INVALID_INPUT, "MATERIAL_SCOPE_NOT_INCLUDED", "material_uses",
                       "Selected numeric flow uses an excluded or unresolved material");
            return NULL;
        }
        yyjson_val *quantity = required(c, "quantity_observations", quantity_id);
        if (!quantity || !text_is(field(quantity, "value_state"), "known") ||
            !text_is(field(field(quantity, "status"), "review"), "accepted")) {
            (void)fail(c, BC_INVALID_INPUT, "QUANTITY_NOT_ACCEPTED", "quantity_observations",
                       "Selected material quantity must be known and accepted");
            return NULL;
        }
        if (chosen) {
            (void)fail(c, BC_INVALID_INPUT, "MATERIAL_FLOW_AMBIGUOUS", "material_uses",
                       "Numeric flow matches more than one selected material use");
            return NULL;
        }
        chosen = use; *selected_quantity=quantity;
    }
    return chosen;
}
static bool physical_boundary(Calculation *c,yyjson_val *factor,const char *wanted) {
    yyjson_val *rows=field(field(factor,"reference_basis"),"conditions");size_t found=0;bool matches=false;
    for(size_t i=0;i<yyjson_arr_size(rows)&&reference_step(c);i++){
        yyjson_val *row=at(c,rows,i);
        if(!text_is(field(row,"property_namespace"),"urn:building-carbon:physical-input")||!text_is(field(row,"property_id"),"process_scope"))continue;
        found++;matches=text_is(field(row,"property_revision"),"1")&&text_is(field(row,"operator"),"eq")&&text_is(field(row,"value"),wanted)&&yyjson_arr_size(field(row,"evidence_ids"));
    }
    return found==1&&matches;
}
static yyjson_val *event_reporting_module(Calculation *c,yyjson_val *factor,yyjson_val *event,yyjson_val *flow) {
    bool replacement=text_is(field(event,"event_type"),"replace"),refurbishment=text_is(field(event,"event_type"),"refurbish");
    bool loss=text_is(field(flow,"purpose"),"construction_loss");
    bool initial_loss=loss&&text_is(field(event,"event_type"),"install");
    if(!replacement&&!refurbishment&&!initial_loss)return NULL;
    if(!text_is(field(flow,"purpose"),"replacement_product")&&!text_is(field(flow,"purpose"),"removed_product")&&!text_is(field(flow,"purpose"),"transport")&&!loss&&!text_is(field(flow,"purpose"),"other"))return NULL;
    if(text_is(field(flow,"purpose"),"other")&&!physical_boundary(c,factor,"construction_other_excluding_material_loss")){
        (void)fail(c,BC_INVALID_INPUT,"LIFECYCLE_PROCESS_BOUNDARY","reference_basis.conditions","Construction process reporting needs its exact source boundary");return NULL;
    }
    yyjson_val *rules=field(c->profile,"rules");bool pinned=false,markup_valid=false;size_t markup_rules=0;
    for(size_t i=0;i<yyjson_arr_size(rules)&&c->status==BC_OK;i++){
        yyjson_val *rule=at(c,rules,i);
        if(initial_loss){
            yyjson_val *parameters=field(rule,"parameters");
            if(text_is(field(rule,"strategy_id"),"delivered_fraction_to_registered_module")&&text_is(field(rule,"strategy_revision"),"1")&&text_is(field(field(parameters,"destination_module"),"literal"),"A5")&&text_is(field(field(parameters,"basis"),"literal"),"fraction_of_delivered")&&yyjson_is_true(field(parameters,"include_production"))&&yyjson_is_true(field(parameters,"include_transport")))pinned=true;
            if(text_is(field(rule,"strategy_id"),"installed_markup_to_registered_module")){
                markup_rules++;
                markup_valid=text_is(field(rule,"strategy_revision"),"1")&&text_is(field(rule,"rule_kind"),"loss_allocation")&&text_is(field(rule,"verification_status"),"explicit_project_convention")&&
                    text_is(field(field(parameters,"destination_module"),"literal"),"A5")&&text_is(field(field(parameters,"basis"),"literal"),"fraction_of_installed")&&
                    text_is(field(field(parameters,"arithmetic_recipe"),"literal"),"installed_times_one_plus_markup_v1")&&yyjson_is_true(field(parameters,"include_production"))&&yyjson_is_true(field(parameters,"include_transport"));
            }
        }else if(equal(field(rule,"rule_id"),field(event,"rule_id"))&&text_is(field(rule,"strategy_id"),"discrete_k_times_service_life")&&text_is(field(rule,"strategy_revision"),"1"))pinned=true;
    }
    if(initial_loss&&markup_rules)pinned=markup_rules==1&&markup_valid;
    if(!pinned||(!initial_loss&&(!field(event,"previous_instance_id")||!field(event,"new_instance_id")))){
        (void)fail(c,BC_INVALID_INPUT,"LIFECYCLE_REPORTING_OWNERSHIP","lifecycle_events","Replacement reporting requires the exact pinned discrete profile rule and both physical instance identities");return NULL;
    }
    static const char *const source_modules[]={"A1","A2","A3","A1-A3","A4","A5","C1","C2","C3","C4"};
    yyjson_val *covered=field(factor,"covered_module_ids");
    for(size_t i=0;i<yyjson_arr_size(covered)&&c->status==BC_OK;i++){
        bool allowed=false;for(size_t j=0;j<sizeof(source_modules)/sizeof(*source_modules);j++)if(text_is(at(c,covered,i),source_modules[j]))allowed=true;
        if(initial_loss&&(text_is(at(c,covered,i),"C1")||text_is(at(c,covered,i),"C2")||text_is(at(c,covered,i),"C3")||text_is(at(c,covered,i),"C4"))&&!physical_boundary(c,factor,"construction_waste_treatment"))allowed=false;
        if(text_is(field(flow,"purpose"),"other")&&!text_is(at(c,covered,i),"A5"))allowed=false;
        if(!allowed)(void)fail(c,BC_INVALID_INPUT,"LIFECYCLE_SOURCE_MODULE_UNSUPPORTED","covered_module_ids","Discrete replacement reporting cannot alias arbitrary modules or an already aggregated replacement factor");
    }
    yyjson_val *modules=field(c->registry,"modules");const char *target=initial_loss?"A5":replacement?"B4":"B5";
    for(size_t i=0;i<yyjson_arr_size(modules)&&c->status==BC_OK;i++)if(text_is(field(at(c,modules,i),"module_id"),target))return field(at(c,modules,i),"module_id");
    if(c->status==BC_OK)(void)fail(c,BC_INVALID_INPUT,"LIFECYCLE_TARGET_MODULE_MISSING","module_registry","Pinned registry lacks the replacement reporting module");
    return NULL;
}
static yyjson_val *reporting_module(Calculation *c, yyjson_val *factor,yyjson_val *event,yyjson_val *flow) {
    yyjson_val *mapped=event_reporting_module(c,factor,event,flow);if(mapped||c->status!=BC_OK)return mapped;
    yyjson_val *covered = field(factor, "covered_module_ids");
    if (yyjson_arr_size(covered) == 1)
        return at(c, covered, 0);
    yyjson_val *modules = field(c->registry, "modules"), *chosen = NULL;
    for (size_t i = 0; i < yyjson_arr_size(modules); ++i) {
        yyjson_val *m = at(c, modules, i), *atoms = field(m, "atomic_module_ids");
        bool same = true;
        for (size_t j = 0; j < yyjson_arr_size(atoms); ++j)
            same &= ids_cover_atom(c, covered, at(c, atoms, j));
        for (size_t j = 0; j < yyjson_arr_size(covered); ++j) {
            yyjson_val *source_atoms = field(module(c, at(c, covered, j)), "atomic_module_ids");
            for (size_t k = 0; k < yyjson_arr_size(source_atoms); ++k)
                same &= contains(c, atoms, at(c, source_atoms, k));
        }
        yyjson_val *id = field(m, "module_id");
        if (same && (!chosen || strcmp(string(id), string(chosen)) < 0))
            chosen = id;
    }
    if (!chosen)
        (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "AGGREGATE_NOT_DECOMPOSABLE", "covered_module_ids",
                   "Aggregate factor has no exact registered reporting module");
    return chosen;
}
static int selected_compare(const void *left, const void *right) {
    return strcmp(((const SelectedLine *)left)->stable_key, ((const SelectedLine *)right)->stable_key);
}
#include "line_index.h"
/* Coverage for an intervention is its whole source process set. A known
 * manufacturing subtotal does not turn missing delivery, installation or
 * removal into zero. This annotation changes coverage, never frozen amounts. */
static int physical_group(const SelectedLine *a,const SelectedLine *b) {
    yyjson_val *av[]={field(a->flow,"scope_id"),field(a->event,"id"),field(a->report,"report_set_id")};
    yyjson_val *bv[]={field(b->flow,"scope_id"),field(b->event,"id"),field(b->report,"report_set_id")};
    for(size_t i=0;i<3;i++){int order=view_compare(bc_json_string(av[i]),bc_json_string(bv[i]));if(order)return order;}
    return 0;
}
static int physical_group_order(const void *a,const void *b) {return physical_group(*(SelectedLine *const *)a,*(SelectedLine *const *)b);}
static unsigned physical_factor_mask(Calculation *c, yyjson_val *factor) {
    /* The fixed physical-process mask is a property of this exact immutable
     * factor, independent of event/scope/report ownership. Charge every use;
     * expand and validate all source module references once per calculation. */
    if (!reference_step(c))
        return 0;
    CalcIndex *factors = index_for(c, field(c->bundle, "factor_observations"), "id");
    if (!factors)
        return 0;
    size_t position = index_lower(factors, bc_json_string(field(factor, "id")));
    if (position >= factors->count || factors->items[position].value != factor) {
        (void)fail(c, BC_INTERNAL_ERROR, "FACTOR_MASK_IDENTITY_MISMATCH", "factor_observations",
                   "Physical coverage cache must resolve the exact selected frozen factor");
        return 0;
    }
    if (!c->physical_factor_masks) {
        size_t bytes = 0;
        if (!bc_size_multiply(factors->count, sizeof(*c->physical_factor_masks), &bytes)) {
            (void)fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "factor_observations",
                       "Physical factor mask allocation size overflow");
            return 0;
        }
        c->physical_factor_masks = bc_alloc(c->allocator, bytes ? bytes : 1);
        if (!c->physical_factor_masks) {
            (void)oom(c);
            return 0;
        }
        memset(c->physical_factor_masks, 0, bytes);
    }
    const unsigned known = 1u << 9;
    unsigned *cached = &c->physical_factor_masks[factors->items[position].position];
    if (*cached & known)
        return *cached & (known - 1u);
    static const char *const atoms[] = {"A1","A2","A3","A4","A5","C1","C2","C3","C4"};
    yyjson_val *ids = field(factor, "covered_module_ids");
    unsigned source = 0;
    for (size_t j = 0; j < 9 && reference_step(c); ++j)
        for (size_t k = 0; k < yyjson_arr_size(ids) && reference_step(c); ++k) {
            yyjson_val *module_atoms = field(module(c, at(c, ids, k)), "atomic_module_ids");
            for (size_t a = 0; a < yyjson_arr_size(module_atoms) && reference_step(c); ++a)
                if (text_is(at(c, module_atoms, a), atoms[j]))
                    source |= 1u << j;
        }
    if (c->status == BC_OK)
        *cached = source | known;
    return source;
}
static BcStatus physical_coverage(Calculation *c,SelectedLine *lines,size_t count) {
    size_t bytes=0;if(!bc_size_multiply(count,sizeof(SelectedLine *),&bytes))return fail(c,BC_RESOURCE_LIMIT,"CALCULATION_SIZE_OVERFLOW","","Physical coverage size overflow");
    SelectedLine **ordered=bc_alloc(c->allocator,bytes?bytes:1);if(!ordered)return oom(c);
    for(size_t i=0;i<count;i++)ordered[i]=&lines[i];
    qsort(ordered,count,sizeof(*ordered),physical_group_order);
    for(size_t first=0;first<count&&reference_step(c);){
        size_t end=first+1;while(end<count&&!physical_group(ordered[first],ordered[end])&&reference_step(c))end++;
        unsigned mask=0,loss_production=0;bool losses=false,loss_transport=false,loss_treatment=false,other=false,source_a4=false,source_a5=false,project_transport=false;
        for(size_t i=first;i<end&&reference_step(c);i++){
            SelectedLine *line=ordered[i];bool loss=text_is(field(line->flow,"purpose"),"construction_loss");losses|=loss;
            unsigned source=physical_factor_mask(c,line->factor);
            mask|=source;if(loss)loss_production|=source&7u;
            loss_transport|=loss&&(source&8u);loss_treatment|=loss&&(source&480u);
            other|=text_is(field(line->flow,"purpose"),"other")&&(source&16u);
            bool installed=text_is(field(line->flow,"purpose"),"installed_product")||text_is(field(line->flow,"purpose"),"replacement_product");
            source_a4|=installed&&(source&8u);source_a5|=installed&&(source&16u);
            project_transport|=text_is(field(line->flow,"purpose"),"transport");
        }
        if((source_a4&&project_transport)||(source_a5&&(losses||other)))
            (void)fail(c,BC_INVALID_INPUT,"PHYSICAL_PROCESS_OWNERSHIP_OVERLAP","factor_selections","Source aggregate and project process claim the same physical intervention; an exact whole-source override is required");
        bool intervention=text_is(field(ordered[first]->event,"event_type"),"replace")||text_is(field(ordered[first]->event,"event_type"),"refurbish");
        bool complete=intervention?mask==511u:!losses||(loss_production==7u&&loss_transport&&loss_treatment&&other);
        for(size_t i=first;i<end;i++)ordered[i]->physical_complete=complete;
        first=end;
    }
    bc_free(c->allocator,ordered);return c->status;
}
static BcStatus prepare_lines(Calculation *c, SelectedLine **out, size_t *count) {
    *out = NULL;
    *count = 0;
    yyjson_val *selections = field(c->bundle, "factor_selections");
    size_t n = 0, bytes = 0;
    for (size_t i = 0; i < yyjson_arr_size(selections); ++i) {
        yyjson_val *selection = at(c, selections, i);
        if (c->report_set_ids) {
            if (!find(c, field(c->profile, "report_sets"), "report_set_id",
                      field(selection, "report_set_id")))
                return fail(c, BC_INVALID_INPUT, "REPORT_SET_UNKNOWN", "factor_selections",
                            "Factor selection references an absent report set");
            if (!report_selected(c, field(selection, "report_set_id")))
                continue;
        }
        size_t factors = yyjson_arr_size(field(selection, "factor_observation_ids"));
        if (factors > c->limits.max_lines || n > c->limits.max_lines - factors)
            return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_LINE_LIMIT", "factor_selections",
                        "Selected factors exceed the calculation line limit");
        n += factors;
    }
    if (!bc_size_multiply(n, sizeof(SelectedLine), &bytes))
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Line allocation size overflow");
    SelectedLine *lines = bc_alloc(c->allocator, bytes ? bytes : 1);
    if (!lines)
        return oom(c);
    memset(lines, 0, bytes);
    size_t used = 0;
    for (size_t i = 0; i < yyjson_arr_size(selections) && c->status == BC_OK; ++i) {
        yyjson_val *selection = at(c, selections, i);
        if (!report_selected(c, field(selection, "report_set_id")))
            continue;
        yyjson_val *flow = required(c, "physical_flows", field(selection, "physical_flow_id"));
        yyjson_val *event = required(c, "lifecycle_events", field(selection, "event_id"));
        yyjson_val *report =
            find(c, field(c->profile, "report_sets"), "report_set_id", field(selection, "report_set_id"));
        if (c->status != BC_OK)
            break;
        if (!report) {
            (void)fail(c, BC_INVALID_INPUT, "REPORT_SET_UNKNOWN", "factor_selections",
                       "Factor selection references an absent report set");
            break;
        }
        if (!equal(field(selection, "event_id"), field(flow, "event_id")) ||
            !equal(field(selection, "scope_id"), field(flow, "scope_id"))) {
            (void)fail(c, BC_INVALID_INPUT, "FLOW_SELECTION_MISMATCH", "factor_selections",
                       "Selection does not match the frozen flow event and scope");
            break;
        }
        if (!contains(c, field(field(c->bundle, "assessment_scope"), "included_scope_ids"),
                      field(flow, "scope_id"))) {
            (void)fail(c, BC_INVALID_INPUT, "FLOW_SCOPE_NOT_INCLUDED", "factor_selections",
                       "Selected physical flow is outside the assessment scope");
            break;
        }
        yyjson_val *factor_ids = field(selection, "factor_observation_ids");
        for (size_t j = 0; j < yyjson_arr_size(factor_ids) && c->status == BC_OK; ++j) {
            yyjson_val *factor = required(c, "factor_observations", at(c, factor_ids, j));
            if (!factor)
                break;
            if (!text_is(field(factor, "declaration_state"), "declared") ||
                !text_is(field(field(factor, "status"), "review"), "accepted")) {
                (void)fail(c, BC_INVALID_INPUT, "FACTOR_NOT_ACCEPTED", "factor_selections",
                           "Selected factor must be declared and accepted");
                break;
            }
            yyjson_val *numerator = find(c, field(c->registry, "units"), "unit_id",
                                         field(field(factor, "numerator_unit"), "unit_id"));
            if (!text_is(field(numerator, "dimension"), "climate_impact") ||
                !text_is(field(numerator, "si_unit_id"), "kgCO2e") ||
                !text_is(field(numerator, "scale_to_si"), "1")) {
                (void)fail(c, BC_CAPABILITY_UNAVAILABLE, "NUMERATOR_UNIT_UNSUPPORTED", "numerator_unit",
                           "Core factor numerator must be expressed in registered kgCO2e");
                break;
            }
            if (!allowed_modules(c, field(factor, "covered_module_ids"), field(report, "module_refs"))) {
                (void)fail(c, BC_INVALID_INPUT, "FACTOR_OUTSIDE_REPORT_SET", "factor_selections",
                           "Selected factor covers modules outside its report set");
                break;
            }
            yyjson_val *mapped=event_reporting_module(c,factor,event,flow);
            if(c->status!=BC_OK)break;
            if(mapped&&!refs_cover_atom(c,field(report,"module_refs"),mapped)){
                (void)fail(c,BC_INVALID_INPUT,"LIFECYCLE_TARGET_OUTSIDE_REPORT_SET","report_set_id","Actual replacement target must be explicitly included in its report set");break;
            }
            SelectedLine line = {
                .selection = selection, .flow = flow, .event = event, .factor = factor, .report = report};
            bool material_flow = text_is(field(flow, "purpose"), "installed_product") ||
                                 text_is(field(flow, "purpose"), "replacement_product");
            if (material_flow || field(flow, "quantity_observation_id"))
                line.use = choose_use(c, flow, factor, &line.quantity);
            if (!line.use && (text_is(field(flow, "purpose"), "installed_product") ||
                              text_is(field(flow, "purpose"), "replacement_product"))) {
                (void)fail(c, BC_INVALID_INPUT, "MATERIAL_MAPPING_MISSING", "factor_selections",
                           "Selected material flow lacks its accepted pinned product mapping");
                break;
            }
            if (c->status == BC_OK)
                lines[used++] = line;
        }
    }
    if (c->status == BC_OK)
        (void)validate_line_overlap(c, lines, used);
    if (c->status == BC_OK)
        (void)physical_coverage(c, lines, used);
    if (c->status != BC_OK) {
        bc_free(c->allocator, lines);
        return c->status;
    }
    *out = lines;
    *count = n;
    return BC_OK;
}

typedef struct {
    yyjson_val *chosen[8];
    size_t length, matches;
} ConversionPath;
static void conversion_paths(Calculation *c, yyjson_val *unit, yyjson_val *target, yyjson_val *path[8],
                             size_t depth, ConversionPath *out) {
    if (!checkpoint(c) || out->matches > 1)
        return;
    if (equal(unit, target)) {
        ++out->matches;
        out->length = depth;
        memcpy(out->chosen, path, depth * sizeof(*path));
        return;
    }
    if (depth >= 8)
        return;
    yyjson_val *conversions = field(c->bundle, "conversions");
    for (size_t i = 0; i < yyjson_arr_size(conversions); ++i) {
        if (!reference_step(c))
            return;
        yyjson_val *conversion = at(c, conversions, i);
        if (!equal(field(conversion, "input_unit"), unit) || yyjson_arr_size(field(conversion, "conditions")))
            continue;
        bool cycle = false;
        for (size_t j = 0; j < depth; ++j)
            cycle |= equal(field(path[j], "id"), field(conversion, "id")) ||
                     equal(field(path[j], "input_unit"), field(conversion, "output_unit"));
        if (cycle)
            continue;
        path[depth] = conversion;
        conversion_paths(c, field(conversion, "output_unit"), target, path, depth + 1, out);
    }
}
static BcStatus conversion_frozen_step(void *context, BcError *error) {
    Calculation *c=context; (void)error; (void)reference_step(c); return c->status;
}
static BcStatus conversion_frozen_evidence(void *context, yyjson_val *ids, bool *accepted, BcError *error) {
    Calculation *c=context; (void)error; *accepted=true;
    CalcIndex *reviews=index_for(c,field(c->bundle,"review_decisions"),"subject_id");
    if(!reviews)return c->status;
    yyjson_arr_iter it=yyjson_arr_iter_with(ids); yyjson_val *id;
    while((id=yyjson_arr_iter_next(&it))&&reference_step(c)) {
        yyjson_val *source=required(c,"evidence",id);size_t matches=0;bool okay=false;
        BcStringView key=bc_json_string(id);
        for(size_t i=index_lower(reviews,key);i<reviews->count&&!view_compare(reviews->items[i].key,key)&&reference_step(c);i++) {
            yyjson_val *review=reviews->items[i].value;
            if(!text_is(field(review,"approval_scope"),"evidence_anchor")||!text_is(field(review,"subject_type"),"evidence_anchor"))continue;
            matches++;okay=source&&text_is(field(review,"decision"),"accepted")&&same_pin(field(review,"subject_revision"),source)&&
                equal(field(review,"subject_content_hash"),field(source,"content_hash"))&&equal(field(review,"interpreted_value_hash"),field(source,"content_hash"));
        }
        if(matches!=1||!okay)*accepted=false;
    }
    return c->status;
}
static yyjson_val *conversion_product(Calculation *c, SelectedLine *line, yyjson_val **selected_mapping) {
    yyjson_val *product=NULL;CalcIndex *mappings=index_for(c,field(c->bundle,"mapping_decisions"),"material_use_id");
    if(!mappings)return NULL;
    BcStringView key=bc_json_string(field(line->use,"id"));
    for(size_t i=index_lower(mappings,key);i<mappings->count&&!view_compare(mappings->items[i].key,key)&&reference_step(c);i++) {
        yyjson_val *mapping=mappings->items[i].value;
        if(!text_is(field(mapping,"decision"),"accepted"))continue;
        yyjson_val *candidate=required(c,"product_revisions",field(mapping,"product_revision"));
        if(!candidate||!equal(field(candidate,"product_variant_id"),field(line->factor,"product_variant_id"))||
            !contains(c,field(candidate,"declaration_revision_ids"),field(line->factor,"declaration_revision_id")))continue;
        if(product&&!equal(product,candidate)) {
            (void)fail(c,BC_INVALID_INPUT,"QUANTITY_CONVERSION_PRODUCT_AMBIGUOUS","mapping_decisions","Conditioned quantity conversion requires one exact selected product revision");return NULL;
        }
        product=candidate; *selected_mapping=mapping;
    }
    return product;
}
/* Conditioned conversions are not searched as a global graph. Re-derive the
 * explicitly selected product path, then look up at most four exact sealed IDs.
 * Historical bundles without the convention retain their unconditional DFS. */
static bool product_conversion_path(Calculation *c, SelectedLine *line, ConversionPath *chosen) {
    if(!line->use)return false;
    yyjson_val *source_unit=field(field(line->flow,"activity"),"unit"),*target=field(line->factor,"reference_basis");
    /* choose_use already resolves this exact selected quantity through its
     * request-local index. Equal physical units do not equate dry and wet mass. */
    yyjson_val *quantity=line->quantity;
    bool dry=quantity&&text_is(field(quantity,"quantity_semantics"),"installed_dry_mass");
    bool explicit_basis=dry||(quantity&&text_is(field(quantity,"quantity_semantics"),"installed_gross_volume"));
    if(equal(source_unit,field(target,"unit"))) {
        if(!explicit_basis)return false;
        bool required_basis=false,compatible=false;
        if(c->status==BC_OK)c->status=bc_quantity_basis_semantics(quantity,target,&required_basis,&compatible,c->error);
        if(c->status!=BC_OK||compatible)return false;
    }
    yyjson_val *mapping=NULL,*product=conversion_product(c,line,&mapping);
    if(!product) {
        if(explicit_basis&&c->status==BC_OK)(void)fail(c,BC_INVALID_INPUT,"QUANTITY_CONVERSION_PRODUCT_MISSING","product_revisions","A semantic basis transformation requires the exact selected Product and source convention");
        return explicit_basis;
    }
    yyjson_val *properties=field(product,"properties");bool convention=false;
    for(size_t i=0;i<yyjson_arr_size(properties)&&reference_step(c);i++)
        if(text_is(field(at(c,properties,i),"property_namespace"),"urn:building-carbon:quantity-basis"))convention=true;
    if(!quantity||!equal(source_unit,field(quantity,"unit"))||!equal(field(line->flow,"scope_id"),field(line->use,"physical_scope_id"))) {
        (void)fail(c,BC_INVALID_INPUT,"QUANTITY_CONVERSION_SCOPE_MISMATCH","physical_flows","Conditioned material conversion must preserve exact selected quantity unit and scope");return true;
    }
    BcQuantityBasisContext context={.allocator=c->allocator,.schemas=c->schemas,.quantity=quantity,
        .material_use=line->use,.product=product,.registry=c->registry,.reference_basis=target,
        .evidence=conversion_frozen_evidence,.step=conversion_frozen_step,.context=c,.profile=c->profile};
    BcQuantityBasisResult result={0};
    if(c->status==BC_OK)c->status=bc_quantity_basis_resolve(&context,&result,c->error);
    if(c->status==BC_OK&&result.compatible&&result.profile_marker[0])
        c->status=bc_quantity_basis_mapping(&context,&result,mapping,c->error);
    bool handled=convention||explicit_basis;
    if(c->status==BC_OK&&result.compatible&&result.converted) {
        yyjson_val *expected=yyjson_doc_get_root(result.conversions.doc);size_t count=yyjson_arr_size(expected);
        bool present=count>0&&count<=4;
        for(size_t i=0;i<count&&present&&reference_step(c);i++) {
            yyjson_val *record=yyjson_arr_get(expected,i),*stored=find(c,field(c->bundle,"conversions"),"id",field(record,"id"));
            if(!stored||!equal(stored,record))present=false;else chosen->chosen[i]=stored;
        }
        if(present&&c->status==BC_OK){chosen->matches=1;chosen->length=count;handled=true;}
        else if(handled&&c->status==BC_OK)(void)fail(c,BC_INVALID_INPUT,"QUANTITY_CONVERSION_PIN_MISMATCH","conversions","Frozen conversion does not equal the deterministic path of the selected Product, Quantity and MaterialUse");
    } else if(handled&&c->status==BC_OK)
        (void)fail(c,BC_INVALID_INPUT,result.code?result.code:"QUANTITY_CONVERSION_PATH_MISSING","conversions","Product-owned conversion is unresolved for the exact selected physical source and target basis");
    bc_quantity_basis_result_free(&result);
    return handled;
}
static yyjson_mut_val *measurement(Calculation *c, const char *value, yyjson_val *unit) {
    yyjson_mut_val *m = object(c);
    put_text(c, m, "value", value);
    put_copy(c, m, "unit", unit);
    return m;
}
static BcStatus build_line(Calculation *c, SelectedLine *selected) {
    yyjson_val *flow = selected->flow, *factor = selected->factor, *event = selected->event;
    yyjson_val *target_unit = field(field(factor, "reference_basis"), "unit");
    yyjson_val *source_measurement = field(flow, "activity");
    int sign = 0;
    if (compare_zero(c, field(source_measurement, "value"), &sign) != BC_OK)
        return c->status;
    if (sign < 0)
        return fail(c, BC_INVALID_INPUT, "NEGATIVE_PHYSICAL_ACTIVITY", "physical_flows/activity",
                    "Physical activity must be nonnegative; signed impact belongs to its factor");
    int time = 0;
    c->status = bc_decimal_compare_numbers(
        bc_json_string(field(event, "time_years")),
        bc_json_string(field(field(field(c->bundle, "project_revision"), "reference_period"), "value")),
        &time, c->error);
    if (c->status != BC_OK)
        return c->status;
    if (time > 0 || (time == 0 && text_is(field(event, "event_type"), "replace")))
        return fail(c, BC_INVALID_INPUT, "LIFECYCLE_EVENT_OUTSIDE_PERIOD", "lifecycle_events",
                    "Selected event is outside the reference-period endpoint policy");
    ConversionPath chosen = {0};
    yyjson_val *path[8] = {0};
    if (!product_conversion_path(c, selected, &chosen) && c->status == BC_OK)
        conversion_paths(c, field(source_measurement, "unit"), target_unit, path, 0, &chosen);
    if (c->status != BC_OK)
        return c->status;
    if (chosen.matches != 1)
        return fail(c, chosen.matches ? BC_INVALID_INPUT : BC_CAPABILITY_UNAVAILABLE,
                    chosen.matches ? "CONVERSION_PATH_AMBIGUOUS" : "CONVERSION_PATH_MISSING", "conversions",
                    "Activity requires exactly one unconditional pinned conversion path");
    BcString activity = {0}, ratio = {0}, result = {0};
    c->status = bc_decimal_normalize_number(c->allocator, bc_json_string(field(source_measurement, "value")),
                                            &activity, c->error);
    yyjson_mut_val *steps = array(c), *evidence = array(c);
    union_evidence(c, evidence, field(factor, "evidence_ids"));
    yyjson_val *source_unit = field(source_measurement, "unit");
    for (size_t i = 0; i < chosen.length && c->status == BC_OK; ++i) {
        yyjson_val *conversion = chosen.chosen[i];
        BcString converted = {0};
        (void)arithmetic(c, BC_DECIMAL_MULTIPLY, (BcStringView){activity.data, activity.len},
                         bc_json_string(field(conversion, "multiplier")), &converted);
        yyjson_mut_val *step = object(c);
        put_copy(c, step, "conversion_observation_id", field(conversion, "id"));
        if (c->status == BC_OK) {
            put(c, step, "input", measurement(c, activity.data, source_unit));
            put_copy(c, step, "multiplier", field(conversion, "multiplier"));
            put(c, step, "output", measurement(c, converted.data, field(conversion, "output_unit")));
            put_copy(c, step, "evidence_ids", field(conversion, "evidence_ids"));
            union_evidence(c, evidence, field(conversion, "evidence_ids"));
            append(c, steps, step);
        }
        bc_string_free(&activity);
        activity = converted;
        source_unit = field(conversion, "output_unit");
    }
    if (c->status == BC_OK)
        (void)arithmetic(c, BC_DECIMAL_DIVIDE, (BcStringView){activity.data, activity.len},
                         bc_json_string(field(field(factor, "reference_basis"), "quantity")), &ratio);
    if (c->status == BC_OK)
        (void)arithmetic(c, BC_DECIMAL_MULTIPLY, (BcStringView){ratio.data, ratio.len},
                         bc_json_string(field(factor, "value")), &result);
    yyjson_mut_val *line = object(c);
    yyjson_val *reporting = reporting_module(c, factor,event,flow);
    char coverage_key[512];
    int written = snprintf(coverage_key, sizeof(coverage_key), "core.%s.%s.%s.%s", string(field(flow, "id")),
                           string(field(event, "id")), string(field(flow, "scope_id")), string(reporting));
    if (written < 0 || (size_t)written >= sizeof(coverage_key))
        (void)fail(c, BC_RESOURCE_LIMIT, "COVERAGE_KEY_LIMIT", "", "Semantic coverage key exceeds limit");
    if (c->status == BC_OK) {
        put_copy(c, line, "physical_flow_id", field(flow, "id"));
        put_copy(c, line, "event_id", field(event, "id"));
        put_copy(c, line, "scope_id", field(flow, "scope_id"));
        if (selected->use)
            put_copy(c, line, "material_use_id", field(selected->use, "id"));
        put_copy(c, line, "event_time_years", field(event, "time_years"));
        put(c, line, "activity", measurement(c, activity.data, target_unit));
        put(c, line, "conversion_steps", steps);
        put_copy(c, line, "factor_observation_id", field(factor, "id"));
        put_copy(c, line, "method_revision_id", field(field(factor, "method"), "method_revision_id"));
        put_copy(c, line, "indicator_id", field(factor, "indicator_id"));
        put_copy(c, line, "module_registry_revision_id", field(factor, "module_registry_revision_id"));
        put_copy(c, line, "reporting_module_id", reporting);
        put_copy(c, line, "covered_module_ids", field(factor, "covered_module_ids"));
        put_text(c, line, "coverage_key", coverage_key);
        put_copy(c, line, "report_set_id", field(selected->selection, "report_set_id"));
        put_text(c, line, "result_kgco2e", result.data);
        put(c, line, "evidence_ids", evidence);
    }
    static const char *const key_fields[] = {"physical_flow_id",     "event_id",           "scope_id",
                                             "material_use_id",      "coverage_key",       "report_set_id",
                                             "reporting_module_id",  "method_revision_id", "indicator_id",
                                             "factor_observation_id"};
    yyjson_mut_val *identity = array(c);
    for (size_t i = 0; i < sizeof(key_fields) / sizeof(key_fields[0]) && c->status == BC_OK; ++i) {
        yyjson_mut_val *value = yyjson_mut_obj_get(line, key_fields[i]);
        yyjson_mut_val *identity_value =
            value ? yyjson_mut_val_mut_copy(c->doc, value) : yyjson_mut_null(c->doc);
        append(c, identity, identity_value);
    }
    (void)hash_mutable(c, identity, NULL, selected->stable_key);
    if (c->status == BC_OK) {
        char line_id[37];
        uuid_from_hash(selected->stable_key, line_id);
        metadata(c, line, line_id);
        put_text(c, line, "stable_line_key", selected->stable_key);
    }
    selected->line = line;
    bc_string_free(&activity);
    bc_string_free(&ratio);
    bc_string_free(&result);
    return c->status;
}

/* An activity can be shown in independent report sets. Totals never merge those
 * views, and one report cannot silently mix methods or GWP components. */
static BcStatus homogeneous_reports(Calculation *c, SelectedLine *lines, size_t count) {
    CalcIndex *reports = index_for(c, field(c->profile, "report_sets"), "report_set_id");
    if (!reports)
        return c->status;
    size_t bytes = 0;
    if (!bc_size_multiply(reports->count, sizeof(SelectedLine *), &bytes))
        return fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Report index size overflow");
    SelectedLine **first = bc_alloc(c->allocator, bytes ? bytes : 1);
    if (!first)
        return oom(c);
    memset(first, 0, bytes);
    for (size_t i = 0; i < count && reference_step(c); ++i) {
        size_t position = index_lower(reports, bc_json_string(field(lines[i].report, "report_set_id")));
        if (position >= reports->count)
            continue;
        SelectedLine *previous = first[position];
        if (previous &&
            (!equal(field(lines[i].factor, "indicator_id"), field(previous->factor, "indicator_id")) ||
             !equal(field(lines[i].factor, "method"), field(previous->factor, "method"))))
            (void)fail(c, BC_INVALID_INPUT, "REPORT_METHOD_INDICATOR_MIX", "factor_selections",
                       "A report total requires one exact method and indicator");
        first[position] = &lines[i];
    }
    bc_free(c->allocator, first);
    return c->status;
}
static bool atom_computed(Calculation *c, SelectedLine *lines, size_t count, yyjson_val *scope,
                          yyjson_val *atom, yyjson_val *report_id, yyjson_mut_val *evidence, bool *generic,
                          bool *assumed) {
    bool found = false, incomplete_physical = false;
    (void)lines;
    (void)count;
    BcStringView wanted = bc_json_string(scope);
    size_t lo = 0, hi = c->scope_line_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (view_compare(bc_json_string(field(c->scope_lines[mid]->flow, "scope_id")), wanted) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (size_t i = lo; i < c->scope_line_count && c->status == BC_OK; ++i) {
        SelectedLine *line = c->scope_lines[i];
        if (view_compare(bc_json_string(field(line->flow, "scope_id")), wanted))
            break;
        if (!reference_step(c))
            return false;
        yyjson_val *mapped=event_reporting_module(c,line->factor,line->event,line->flow);
        bool covers=mapped?equal(mapped,atom):ids_cover_atom(c,field(line->factor,"covered_module_ids"),atom);
        if (!equal(field(line->flow, "scope_id"), scope) ||
            (report_id && !equal(field(line->report, "report_set_id"), report_id)) || !covers)
            continue;
        found = true;
        if(mapped&&!line->physical_complete)incomplete_physical=true;
        yyjson_val *quality = field(field(line->factor, "status"), "representativeness");
        *assumed |= text_is(quality, "proxy");
        *generic |= !text_is(quality, "product_specific");
        if (evidence)
            union_evidence(c, evidence, field(line->factor, "evidence_ids"));
    }
    return found&&!incomplete_physical;
}
static yyjson_mut_val *build_coverage(Calculation *c, SelectedLine *lines, size_t count, bool *complete,
                                      bool *conditional) {
    yyjson_mut_val *coverage = object(c), *cells = array(c);
    yyjson_val *scope = field(c->bundle, "assessment_scope");
    yyjson_val *scope_ids = field(scope, "included_scope_ids");
    yyjson_val *refs = field(scope, "module_refs");
    yyjson_val *modules = field(c->registry, "modules");
    OrderedValue *ordered_modules = ordered_values(c, modules, "module_id");
    for (size_t i = 0; i < yyjson_arr_size(modules) && c->status == BC_OK; ++i)
        ordered_modules[i].required = refs_cover_atom(c, refs, field(ordered_modules[i].value, "module_id"));
    *complete = yyjson_arr_size(scope_ids) > 0 && yyjson_arr_size(refs) > 0;
    *conditional = false;
    for (size_t i = 0; i < yyjson_arr_size(scope_ids) && c->status == BC_OK; ++i) {
        yyjson_val *scope_id = at(c, scope_ids, i);
        for (size_t j = 0; j < yyjson_arr_size(modules) && c->status == BC_OK; ++j) {
            yyjson_val *m = ordered_modules[j].value, *atom = field(m, "module_id");
            yyjson_val *atoms = field(m, "atomic_module_ids");
            if (yyjson_arr_size(atoms) != 1 || !equal(atom, at(c, atoms, 0)))
                continue;
            bool required_atom = ordered_modules[j].required;
            bool generic = false, assumed = false;
            yyjson_mut_val *evidence = array(c);
            bool known = atom_computed(c, lines, count, scope_id, atom, NULL, evidence, &generic, &assumed);
            if (!required_atom && !known)
                continue;
            yyjson_mut_val *cell = object(c), *module_ref = object(c);
            put_copy(c, cell, "scope_id", scope_id);
            put_copy(c, module_ref, "registry_revision_id", field(c->registry, "id"));
            put_copy(c, module_ref, "module_id", atom);
            put(c, cell, "module", module_ref);
            put_text(c, cell, "state",
                     !known    ? "missing"
                     : assumed ? "assumed"
                     : generic ? "calculated_generic"
                               : "calculated_specific");
            put(c, cell, "evidence_ids", evidence);
            append(c, cells, cell);
            if (required_atom && !known)
                *complete = false;
            *conditional |= assumed;
        }
    }
    yyjson_val *uses = field(c->bundle, "material_uses");
    size_t elements = 0, unknown_mass = 0;
    for (size_t i = 0; i < yyjson_arr_size(uses) && c->status == BC_OK; ++i) {
        yyjson_val *use = at(c, uses, i);
        yyjson_val *element = field(use, "element_revision_id");
        if (element) {
            if (find(c, uses, "element_revision_id", element) == use)
                ++elements;
        }
        if (!text_is(field(use, "inclusion"), "included"))
            continue;
        yyjson_val *selection =
            find(c, field(c->bundle, "quantity_selections"), "material_use_id", field(use, "id"));
        yyjson_val *quantity = required(c, "quantity_observations",
                                        selection ? field(selection, "quantity_observation_id")
                                                  : field(use, "quantity_observation_id"));
        if (!quantity || !text_is(field(quantity, "value_state"), "known") ||
            !text_is(field(field(quantity, "unit"), "dimension"), "mass"))
            ++unknown_mass;
    }
    yyjson_mut_val *excluded = array(c), *limitations = array(c);
    yyjson_val *exclusions = field(scope, "excluded_scopes");
    for (size_t i = 0; i < yyjson_arr_size(exclusions); ++i)
        append(c, excluded, copy(c, field(at(c, exclusions, i), "scope_id")));
    if (!*complete)
        add_text(c, limitations,
                 "Required assessment modules without accepted numeric contributions remain missing.");
    if (*conditional)
        add_text(c, limitations, "Proxy factors contribute as explicit assumptions.");
    put_text(c, coverage, "completeness", *complete ? "complete" : "partial");
    put(c, coverage, "cells", cells);
    put_count(c, coverage, "element_count", elements);
    put_count(c, coverage, "material_use_count", yyjson_arr_size(uses));
    put_count(c, coverage, "unknown_mass_count", unknown_mass);
    put(c, coverage, "excluded_scope_ids", excluded);
    put(c, coverage, "limitations", limitations);
    bc_free(c->allocator, ordered_modules);
    return coverage;
}
static yyjson_mut_val *build_totals(Calculation *c, SelectedLine *lines, size_t count,
                                    bool complete_coverage) {
    yyjson_mut_val *totals = array(c);
    yyjson_val *reports = field(c->profile, "report_sets");
    OrderedValue *ordered_reports = ordered_values(c, reports, "report_set_id");
    yyjson_val *scopes = field(field(c->bundle, "assessment_scope"), "included_scope_ids");
    for (size_t i = 0; i < yyjson_arr_size(reports) && c->status == BC_OK; ++i) {
        yyjson_val *report = ordered_reports[i].value, *report_id = field(report, "report_set_id");
        if (!report_selected(c, report_id))
            continue;
        BcString sum = {0};
        c->status = bc_decimal_normalize_number(c->allocator, (BcStringView){"0", 1}, &sum, c->error);
        for (size_t j = 0; j < count && c->status == BC_OK; ++j) {
            if (!equal(field(lines[j].report, "report_set_id"), report_id))
                continue;
            yyjson_mut_val *result = yyjson_mut_obj_get(lines[j].line, "result_kgco2e");
            BcString next = {0};
            (void)arithmetic(c, BC_DECIMAL_ADD, (BcStringView){sum.data, sum.len},
                             (BcStringView){yyjson_mut_get_str(result), yyjson_mut_get_len(result)}, &next);
            bc_string_free(&sum);
            sum = next;
        }
        bool complete = complete_coverage && yyjson_arr_size(scopes) > 0;
        yyjson_val *refs = field(report, "module_refs");
        for (size_t j = 0; j < yyjson_arr_size(scopes) && complete && c->status == BC_OK; ++j)
            for (size_t k = 0; k < yyjson_arr_size(refs) && complete && c->status == BC_OK; ++k) {
                yyjson_val *atoms = field(module(c, field(at(c, refs, k), "module_id")), "atomic_module_ids");
                for (size_t a = 0; a < yyjson_arr_size(atoms) && complete; ++a) {
                    bool generic = false, assumed = false;
                    complete &= atom_computed(c, lines, count, at(c, scopes, j), at(c, atoms, a), report_id,
                                              NULL, &generic, &assumed);
                }
            }
        yyjson_mut_val *total = object(c);
        put_copy(c, total, "report_set_id", report_id);
        if (c->status == BC_OK)
            put_text(c, total, "known_total_kgco2e", sum.data);
        put_copy(c, total, "label", field(report, complete ? "complete_result_name" : "partial_result_name"));
        put_bool(c, total, "complete", complete);
        append(c, totals, total);
        bc_string_free(&sum);
    }
    bc_free(c->allocator, ordered_reports);
    return totals;
}
static BcStatus validate_metadata(Calculation *c) {
    const BcCalculationMetadata *m = c->metadata;
    if (!m || !m->snapshot_id || !m->created_at || !m->created_by || !m->job_id ||
        !m->assessment_revision_id || !m->assessment_revision_hash || !m->worker_fencing_token)
        return fail(c, BC_INVALID_INPUT, "CALCULATION_METADATA_REQUIRED", "",
                    "Publication metadata requires immutable snapshot, job, fence and assessment identities");
    return BC_OK;
}
static BcStatus build_snapshot(Calculation *c, SelectedLine *lines, size_t count, BcJson *out) {
    for (size_t i = 0; i < count && c->status == BC_OK; ++i)
        (void)build_line(c, lines + i);
    if (c->status != BC_OK)
        return c->status;
    qsort(lines, count, sizeof(*lines), selected_compare);
    for (size_t i = 1; i < count; ++i)
        if (strcmp(lines[i - 1].stable_key, lines[i].stable_key) == 0)
            return fail(c, BC_INVALID_INPUT, "STABLE_LINE_KEY_DUPLICATE", "lines",
                        "Numeric contributions must have unique semantic line keys");
    if (prepare_scope_lines(c, lines, count) != BC_OK)
        return c->status;
    yyjson_mut_val *root = object(c), *ledger = array(c);
    yyjson_mut_doc_set_root(c->doc, root);
    metadata(c, root, c->metadata->snapshot_id);
    yyjson_mut_val *input_pin = object(c);
    put_copy(c, input_pin, "input_hash", field(c->bundle, "input_hash"));
    put(c, root, "input_bundle", input_pin);
    for (size_t i = 0; i < count; ++i)
        append(c, ledger, lines[i].line);
    put(c, root, "lines", ledger);
    bool complete = false, conditional = false;
    yyjson_mut_val *coverage = build_coverage(c, lines, count, &complete, &conditional);
    put(c, root, "coverage", coverage);
    put(c, root, "report_totals", build_totals(c, lines, count, complete));
    put_text(c, root, "state", conditional ? "conditional" : complete ? "current" : "partial");
    put_bool(c, root, "newer_changes_available", false);
    put_bool(c, root, "immutable", true);
    put_text(c, root, "published_at", c->metadata->created_at);
    yyjson_mut_val *guard = object(c), *pin = object(c), *assessment = object(c);
    yyjson_val *scenario = field(c->bundle, "scenario_revision");
    put_copy(c, pin, "id", field(scenario, "id"));
    put_copy(c, pin, "content_hash", field(scenario, "content_hash"));
    put(c, guard, "expected_scenario_revision", pin);
    put_text(c, guard, "job_id", c->metadata->job_id);
    put_unsigned(c, guard, "worker_fencing_token", c->metadata->worker_fencing_token);
    put_text(c, guard, "publication_policy", "compare_and_swap_current_scenario_and_active_fence");
    put(c, root, "publication_guard", guard);
    put_text(c, assessment, "id", c->metadata->assessment_revision_id);
    put_text(c, assessment, "content_hash", c->metadata->assessment_revision_hash);
    put(c, root, "assessment_revision_ref", assessment);
    char hash[65];
    (void)hash_mutable(c, root, "result", hash);
    put_text(c, root, "result_hash", hash);
    if (c->status != BC_OK)
        return c->status;
    yyjson_mut_obj_remove_str(root, "input_bundle");
    put_copy(c, root, "input_bundle", c->bundle);
    if (c->status != BC_OK)
        return c->status;
    yyjson_alc allocator = {c->allocator->allocate, c->allocator->resize, c->allocator->release,
                            c->allocator->context};
    yyjson_doc *snapshot = yyjson_mut_doc_imut_copy(c->doc, &allocator);
    if (!snapshot)
        return oom(c);
    c->status =
        bc_schema_validate_ex(c->schemas, "base", "CalculationSnapshot", yyjson_doc_get_root(snapshot),
                              BC_CALCULATION_PRIVATE_SCHEMA_STEPS, c->error);
    if (c->status == BC_OK) {
        *out = (BcJson){snapshot, c->allocator};
        c->diagnostics.line_count = count;
    } else
        yyjson_doc_free(snapshot);
    return c->status;
}

BcCalculationLimits bc_calculation_limits(void) {
    return (BcCalculationLimits){10000, 100000, 2000000, NULL, NULL};
}
BcJsonLimits bc_calculation_private_json_limits(void) {
    return (BcJsonLimits){256u * 1024u * 1024u, 12000000u, 64u, 2u * 1024u * 1024u, 1024u};
}
BcStatus bc_calculation_private_parse(BcAllocator *allocator, const char *input, size_t length,
                                      BcJson *document, BcError *error) {
    BcJsonLimits limits = bc_calculation_private_json_limits();
    return bc_json_parse(allocator, input, length, &limits, document, error);
}
BcStatus bc_calculation_validate_base_ex(BcAllocator *allocator, BcSchemaRegistry *registry,
                                         yyjson_val *bundle, const BcCalculationLimits *limits,
                                         BcError *error) {
    if (!allocator || !registry || !bundle)
        return bc_error(error, BC_INVALID_INPUT, "CALCULATION_ARGUMENT", "",
                        "Allocator, schema registry and frozen input are required");
    Calculation c = {.allocator = allocator,
                     .schemas = registry,
                     .bundle = bundle,
                     .limits = limits ? *limits : bc_calculation_limits(),
                     .error = error};
    SelectedLine *lines = NULL;
    size_t count = 0;
    (void)validate_bundle(&c);
    if (c.status == BC_OK)
        (void)prepare_lines(&c, &lines, &count);
    if (c.status == BC_OK)
        (void)homogeneous_reports(&c, lines, count);
    bc_free(allocator, lines);
    indexes_free(&c);
    return c.status;
}
BcStatus bc_calculation_validate_base(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                                      BcError *error) {
    return bc_calculation_validate_base_ex(allocator, registry, bundle, NULL, error);
}
static void profile_references(Calculation *c, yyjson_val *value, size_t depth) {
    if (c->status != BC_OK || !reference_step(c))
        return;
    if (depth > 64) {
        (void)fail(c, BC_RESOURCE_LIMIT, "PROFILE_REFERENCE_DEPTH", "",
                   "Profile references exceed the depth budget");
        return;
    }
    if (yyjson_is_arr(value)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(value);
        yyjson_val *item;
        while (c->status == BC_OK && (item = yyjson_arr_iter_next(&it)))
            profile_references(c, item, depth + 1);
    } else if (yyjson_is_obj(value)) {
        yyjson_val *registry_id = field(value, "registry_revision_id");
        if (registry_id && !equal(registry_id, field(c->registry, "id")))
            (void)fail(c, BC_INVALID_INPUT, "PROFILE_REGISTRY_REFERENCE_MISMATCH", "registry_revision_id",
                       "Every profile module and unit reference must name its exact registry");
        if (c->status == BC_OK && registry_id && field(value, "module_id") &&
            !module(c, field(value, "module_id")) && c->status == BC_OK)
            (void)fail(c, BC_INVALID_INPUT, "PROFILE_MODULE_REFERENCE_UNKNOWN", "module_id",
                       "Profile references an absent registry module");
        if (c->status == BC_OK && registry_id && field(value, "unit_id") &&
            !find(c, field(c->registry, "units"), "unit_id", field(value, "unit_id")) && c->status == BC_OK)
            (void)fail(c, BC_INVALID_INPUT, "PROFILE_UNIT_REFERENCE_UNKNOWN", "unit_id",
                       "Profile references an absent registry unit");
        yyjson_obj_iter it = yyjson_obj_iter_with(value);
        yyjson_val *key;
        while (c->status == BC_OK && (key = yyjson_obj_iter_next(&it)))
            profile_references(c, yyjson_obj_iter_get_val(key), depth + 1);
    }
}
BcStatus bc_calculation_validate_profile(BcAllocator *allocator, BcSchemaRegistry *registry,
                                         yyjson_val *profile, BcError *error) {
    if (!allocator || !registry || !profile)
        return bc_error(error, BC_INVALID_INPUT, "PROFILE_ARGUMENT", "",
                        "Allocator, schema registry and exact profile are required");
    Calculation c = {.allocator = allocator,
                     .schemas = registry,
                     .profile = profile,
                     .registry = field(profile, "module_registry"),
                     .limits = bc_calculation_limits(),
                     .error = error};
    c.status = bc_schema_validate(registry, "base", "MethodologyProfileRevision", profile, error);
    yyjson_val *values[] = {profile, c.registry};
    for (size_t i = 0; c.status == BC_OK && i < 2; ++i) {
        char digest[65];
        c.status = bc_canonical_digest(allocator, BC_CANONICAL_BASE, values[i], "record", digest, error);
        BcStringView expected = bc_json_string(field(values[i], "content_hash"));
        if (c.status == BC_OK && (expected.len != 64 || memcmp(expected.data, digest, 64)))
            (void)fail(&c, BC_INVALID_INPUT, "PROFILE_HASH_MISMATCH", "content_hash",
                       "Profile and embedded registry must retain their exact content hashes");
    }
    if (c.status == BC_OK && !equal(field(profile, "workspace_id"), field(c.registry, "workspace_id")))
        (void)fail(&c, BC_INVALID_INPUT, "PROFILE_WORKSPACE_MISMATCH", "module_registry",
                   "Profile and registry must belong to the same workspace");
    if (c.status == BC_OK)
        (void)validate_profile(&c);
    if (c.status == BC_OK)
        profile_references(&c, profile, 0);
    indexes_free(&c);
    return c.status;
}
BcStatus bc_calculate_base_selected_ex(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                                       yyjson_val *report_set_ids, const BcCalculationMetadata *meta,
                                       const BcCalculationLimits *limits,
                                       BcCalculationDiagnostics *diagnostics, BcJson *snapshot,
                                       BcError *error) {
    if (snapshot)
        *snapshot = (BcJson){0};
    if (diagnostics)
        *diagnostics = (BcCalculationDiagnostics){0};
    if (!allocator || !registry || !bundle || !snapshot)
        return bc_error(error, BC_INVALID_INPUT, "CALCULATION_ARGUMENT", "",
                        "Allocator, schema registry, frozen input and output are required");
    Calculation c = {.allocator = allocator,
                     .schemas = registry,
                     .bundle = bundle,
                     .limits = limits ? *limits : bc_calculation_limits(),
                     .error = error,
                     .metadata = meta,
                     .report_set_ids = report_set_ids};
    SelectedLine *lines = NULL;
    size_t count = 0;
    (void)validate_metadata(&c);
    if (c.status == BC_OK)
        (void)validate_bundle(&c);
    if (c.status == BC_OK)
        (void)validate_report_selection(&c);
    if (c.status == BC_OK)
        (void)prepare_lines(&c, &lines, &count);
    if (c.status == BC_OK)
        (void)homogeneous_reports(&c, lines, count);
    if (c.status == BC_OK) {
        yyjson_alc a = {allocator->allocate, allocator->resize, allocator->release, allocator->context};
        c.doc = yyjson_mut_doc_new(&a);
        if (!c.doc)
            (void)oom(&c);
    }
    if (c.status == BC_OK)
        (void)build_snapshot(&c, lines, count, snapshot);
    if (diagnostics)
        *diagnostics = c.diagnostics;
    yyjson_mut_doc_free(c.doc);
    bc_free(allocator, lines);
    indexes_free(&c);
    return c.status;
}
BcStatus bc_calculation_validate_report_sets(BcAllocator *allocator, yyjson_val *methodology_profile,
                                             yyjson_val *report_set_ids, BcError *error) {
    if (!allocator || !methodology_profile || !yyjson_is_obj(methodology_profile))
        return bc_error(error, BC_INVALID_INPUT, "CALCULATION_ARGUMENT", "",
                        "Allocator and exact immutable methodology profile are required");
    Calculation c = {.allocator = allocator,
                     .profile = methodology_profile,
                     .report_set_ids = report_set_ids,
                     .limits = bc_calculation_limits(),
                     .error = error};
    (void)validate_report_selection(&c);
    indexes_free(&c);
    return c.status;
}
BcStatus bc_calculate_base_ex(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                              const BcCalculationMetadata *meta, const BcCalculationLimits *limits,
                              BcCalculationDiagnostics *diagnostics, BcJson *snapshot, BcError *error) {
    return bc_calculate_base_selected_ex(allocator, registry, bundle, NULL, meta, limits, diagnostics,
                                         snapshot, error);
}
BcStatus bc_calculate_base(BcAllocator *allocator, BcSchemaRegistry *registry, yyjson_val *bundle,
                           const BcCalculationMetadata *metadata, BcJson *snapshot, BcError *error) {
    return bc_calculate_base_ex(allocator, registry, bundle, metadata, NULL, NULL, snapshot, error);
}
