#include "bc/categorical_order.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static yyjson_val *field(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static bool is(yyjson_val *v, const char *word) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(word) &&
           !memcmp(yyjson_get_str(v), word, strlen(word));
}
static bool equal(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static bool text(yyjson_val *v, size_t maximum) {
    return yyjson_is_str(v) && yyjson_get_len(v) > 0 && yyjson_get_len(v) <= maximum &&
           strlen(yyjson_get_str(v)) == yyjson_get_len(v);
}
static yyjson_val *literal(yyjson_val *parameters, const char *key, size_t maximum) {
    yyjson_val *wrapper = field(parameters, key), *value = field(wrapper, "literal");
    return yyjson_is_obj(wrapper) && yyjson_obj_size(wrapper) == 1 && text(value, maximum) ? value : NULL;
}
static BcStatus fail(BcError *e, const char *code, const char *detail) {
    return bc_error(e, BC_INVALID_INPUT, code, "rules", detail);
}
static BcStatus advance(const BcCategoricalOrderRegistry *registry) {
    return registry->step(registry->step_context);
}
BcStatus bc_categorical_order_registry(yyjson_val *profile, BcCategoricalOrderRegistry *out,
                                       BcCategoricalOrderStep step, void *context, BcError *e) {
    if (!out || !profile || !step || !yyjson_is_arr(field(profile, "rules")))
        return fail(e, "CATEGORICAL_ARGUMENT", "Exact profile and its rule array are required");
    *out = (BcCategoricalOrderRegistry){.profile = profile, .step = step, .step_context = context};
    yyjson_val *rules = field(profile, "rules");
    size_t labels = 0;
    for (size_t i = 0; i < yyjson_arr_size(rules); ++i) {
        BcStatus stepped = advance(out);
        if (stepped != BC_OK) return stepped;
        yyjson_val *rule = yyjson_arr_get(rules, i);
        if (!is(field(rule, "strategy_id"), "categorical_class_order_v1")) continue;
        if (yyjson_arr_size(rules) > 8192)
            return bc_error(e, BC_RESOURCE_LIMIT, "CATEGORICAL_RULE_LIMIT", "rules", "Ordinal profile rule limit exceeded");
        yyjson_val *p = field(rule, "parameters"), *classes = field(p, "classes_in_increasing_order");
        if (!is(field(rule, "rule_kind"), "applicability") || !is(field(rule, "strategy_revision"), "1") ||
            !text(field(rule, "rule_id"), 128) || !text(field(rule, "reference"), 4096) ||
            !yyjson_is_obj(p) || yyjson_obj_size(p) != 4 ||
            !yyjson_is_arr(classes) || yyjson_arr_size(classes) < 2 ||
            yyjson_arr_size(classes) > BC_CATEGORICAL_MAX_CLASSES)
            return fail(e, "CATEGORICAL_RULE_INVALID", "Ordinal rule must be the exact revision-one applicability strategy and closed four-field parameters");
        yyjson_val *ns = literal(p, "property_namespace", 1024),
                   *id = literal(p, "property_id", 128), *revision = literal(p, "property_revision", 200);
        if (!ns || !id || !revision)
            return fail(e, "CATEGORICAL_PROPERTY_INVALID", "Ordinal rule must name one exact property namespace, ID and revision using literal wrappers");
        yyjson_val *verification = field(rule, "verification_status");
        if (!is(verification, "explicit_project_convention") && !is(verification, "normative_verified") &&
            !is(verification, "not_verified"))
            return fail(e, "CATEGORICAL_VERIFICATION_INVALID", "Ordinal verification status must remain explicit");
        if (out->count == BC_CATEGORICAL_MAX_REGISTRIES || labels + yyjson_arr_size(classes) > 4096)
            return bc_error(e, BC_RESOURCE_LIMIT, "CATEGORICAL_REGISTRY_LIMIT", "rules", "Ordinal registry or total class limit exceeded");
        for (size_t j = 0; j < out->count; ++j) {
            stepped = advance(out);
            if (stepped != BC_OK) return stepped;
            const BcCategoricalOrderEntry *previous = &out->entries[j];
            if (equal(previous->property_namespace, ns) && equal(previous->property_id, id) &&
                equal(previous->property_revision, revision))
                return fail(e, "CATEGORICAL_REGISTRY_AMBIGUOUS", "More than one ordinal rule owns the exact property tuple");
        }
        for (size_t j = 0; j < yyjson_arr_size(classes); ++j) {
            stepped = advance(out);
            if (stepped != BC_OK) return stepped;
            yyjson_val *label = yyjson_arr_get(classes, j);
            if (!text(label, 200))
                return fail(e, "CATEGORICAL_CLASS_INVALID", "Every registered class must be an exact nonempty bounded string");
            for (size_t k = 0; k < j; ++k) {
                stepped = advance(out);
                if (stepped != BC_OK) return stepped;
                if (equal(label, yyjson_arr_get(classes, k)))
                    return fail(e, "CATEGORICAL_CLASS_DUPLICATE", "A registered class label may occur only once");
            }
        }
        out->entries[out->count++] = (BcCategoricalOrderEntry){rule, ns, id, revision, classes};
        labels += yyjson_arr_size(classes);
    }
    return BC_OK;
}
bool bc_categorical_order_required(yyjson_val *requirement) {
    yyjson_val *op = field(requirement, "comparator");
    return yyjson_is_str(field(requirement, "expected")) &&
           (is(op, "gte") || is(op, "lte") || is(op, "between"));
}
BcStatus bc_categorical_order_requirements(const BcCategoricalOrderRegistry *registry, yyjson_val *application,
                                           bool *required, BcError *e) {
    if (!registry || !registry->step || !required)
        return fail(e, "CATEGORICAL_ARGUMENT", "Exact registry budget and requirement result are required");
    *required = false;
    yyjson_val *requirements = field(application, "requirements");
    for (size_t i = 0; i < yyjson_arr_size(requirements); ++i) {
        BcStatus status = advance(registry);
        if (status != BC_OK) return status;
        if (bc_categorical_order_required(yyjson_arr_get(requirements, i))) { *required = true; return BC_OK; }
    }
    return BC_OK;
}
bool bc_categorical_order_marked(yyjson_val *mapping) {
    yyjson_val *conditions = field(mapping, "condition_results");
    for (size_t i = 0; i < yyjson_arr_size(conditions); ++i) {
        yyjson_val *id = field(yyjson_arr_get(conditions, i), "requirement_id");
        if (yyjson_is_str(id) && yyjson_get_len(id) >= strlen(BC_CATEGORICAL_MARKER_PREFIX) &&
            !memcmp(yyjson_get_str(id), BC_CATEGORICAL_MARKER_PREFIX, strlen(BC_CATEGORICAL_MARKER_PREFIX))) return true;
    }
    return false;
}
BcStatus bc_categorical_order_compare(const BcCategoricalOrderRegistry *registry, yyjson_val *requirement,
                                       yyjson_val *actual, BcCategoricalOrderResult *out, BcError *e) {
    if (!registry || !registry->profile || !registry->step || !requirement || !out)
        return fail(e, "CATEGORICAL_ARGUMENT", "Exact registry, requirement and result are required");
    *out = (BcCategoricalOrderResult){.state = BC_CATEGORICAL_NOT_REQUIRED};
    if (!bc_categorical_order_required(requirement)) return BC_OK;
    out->state = BC_CATEGORICAL_MISSING_REGISTRY;
    const BcCategoricalOrderEntry *selected = NULL;
    for (size_t i = 0; i < registry->count; ++i) {
        BcStatus status = advance(registry);
        if (status != BC_OK) return status;
        const BcCategoricalOrderEntry *entry = &registry->entries[i];
        if (equal(entry->property_namespace, field(requirement, "property_namespace")) &&
            equal(entry->property_id, field(requirement, "property_id")) &&
            equal(entry->property_revision, field(requirement, "property_revision"))) selected = entry;
    }
    if (!selected) return BC_OK;
    out->rule = selected->rule;
    if (is(field(selected->rule, "verification_status"), "not_verified")) {
        out->state = BC_CATEGORICAL_UNVERIFIED; return BC_OK;
    }
    if (is(field(requirement, "comparator"), "between")) {
        out->state = BC_CATEGORICAL_UNSUPPORTED_COMPARATOR; return BC_OK;
    }
    out->state = BC_CATEGORICAL_UNKNOWN_LABEL;
    if (!yyjson_is_str(actual)) return BC_OK;
    size_t actual_rank = SIZE_MAX, expected_rank = SIZE_MAX;
    for (size_t i = 0; i < yyjson_arr_size(selected->classes); ++i) {
        BcStatus status = advance(registry);
        if (status != BC_OK) return status;
        yyjson_val *label = yyjson_arr_get(selected->classes, i);
        if (equal(actual, label)) actual_rank = i;
        if (equal(field(requirement, "expected"), label)) expected_rank = i;
    }
    if (actual_rank == SIZE_MAX || expected_rank == SIZE_MAX) return BC_OK;
    out->state = BC_CATEGORICAL_ORDERED;
    out->order = actual_rank < expected_rank ? -1 : actual_rank > expected_rank ? 1 : 0;
    return BC_OK;
}
static bool hexadecimal(const char *value, size_t length, bool uuid) {
    if (!value || strlen(value) != length) return false;
    for (size_t i = 0; i < length; ++i) {
        if (uuid && (i == 8 || i == 13 || i == 18 || i == 23)) {
            if (value[i] != '-') return false;
        } else if (!((value[i] >= '0' && value[i] <= '9') || (value[i] >= 'a' && value[i] <= 'f') ||
                     (uuid && value[i] >= 'A' && value[i] <= 'F'))) return false;
    }
    return true;
}
BcStatus bc_categorical_order_marker(const BcCategoricalOrderRegistry *registry,
                                      char out[BC_CATEGORICAL_MARKER_BYTES], BcError *e) {
    const char *id = registry ? yyjson_get_str(field(registry->profile, "id")) : NULL,
               *hash = registry ? yyjson_get_str(field(registry->profile, "content_hash")) : NULL;
    if (!out || !hexadecimal(id, 36, true) || !hexadecimal(hash, 64, false))
        return fail(e, "CATEGORICAL_PROFILE_PIN", "Ordinal mapping requires the complete exact profile UUID and SHA-256");
    int n = snprintf(out, BC_CATEGORICAL_MARKER_BYTES, "%s%s.%s", BC_CATEGORICAL_MARKER_PREFIX, id, hash);
    if (n < 0 || (size_t)n >= BC_CATEGORICAL_MARKER_BYTES)
        return fail(e, "CATEGORICAL_PROFILE_PIN", "Ordinal profile marker exceeds its frozen Identifier bound");
    return BC_OK;
}
static BcStatus check_application(const BcCategoricalOrderRegistry *registry, yyjson_val *application,
                                   yyjson_val *product, BcError *e) {
    yyjson_val *requirements = field(application, "requirements"), *properties = field(product, "properties");
    for (size_t i = 0; i < yyjson_arr_size(requirements); ++i) {
        BcStatus stepped = advance(registry);
        if (stepped != BC_OK) return stepped;
        yyjson_val *requirement = yyjson_arr_get(requirements, i);
        if (!bc_categorical_order_required(requirement)) continue;
        yyjson_val *selected = NULL;
        for (size_t j = 0; j < yyjson_arr_size(properties); ++j) {
            stepped = advance(registry);
            if (stepped != BC_OK) return stepped;
            yyjson_val *property = yyjson_arr_get(properties, j);
            if (!equal(field(requirement, "property_namespace"), field(property, "property_namespace")) ||
                !equal(field(requirement, "property_id"), field(property, "property_id")) ||
                !equal(field(requirement, "property_revision"), field(property, "property_revision"))) continue;
            if (selected)
                return fail(e, "CATEGORICAL_PROPERTY_AMBIGUOUS", "Ordinal requirement resolves to more than one exact product property");
            selected = property;
        }
        BcCategoricalOrderResult result;
        BcStatus status = bc_categorical_order_compare(registry, requirement, field(selected, "value"), &result, e);
        if (status != BC_OK) return status;
        bool compatible = result.state == BC_CATEGORICAL_ORDERED &&
            ((is(field(requirement, "comparator"), "gte") && result.order >= 0) ||
             (is(field(requirement, "comparator"), "lte") && result.order <= 0));
        if (!compatible)
            return fail(e, "CATEGORICAL_MAPPING_REQUIREMENT", "Accepted mapping lacks a currently compatible exact registered class requirement");
    }
    return BC_OK;
}
BcStatus bc_categorical_order_mapping(const BcCategoricalOrderRegistry *registry, yyjson_val *application,
                                       yyjson_val *rule_application, yyjson_val *product,
                                       yyjson_val *mapping, BcError *e) {
    if (!registry || !registry->profile || !registry->step || !mapping)
        return fail(e, "CATEGORICAL_ARGUMENT", "Exact registry and accepted mapping are required");
    bool required = false, rule_required = false;
    BcStatus status = bc_categorical_order_requirements(registry, application, &required, e);
    if (status == BC_OK)
        status = bc_categorical_order_requirements(registry, rule_application, &rule_required, e);
    if (status != BC_OK) return status;
    required |= rule_required;
    yyjson_val *conditions = field(mapping, "condition_results");
    size_t count = 0; yyjson_val *marker = NULL;
    for (size_t i = 0; i < yyjson_arr_size(conditions); ++i) {
        status = advance(registry);
        if (status != BC_OK) return status;
        yyjson_val *row = yyjson_arr_get(conditions, i), *id = field(row, "requirement_id");
        if (yyjson_is_str(id) && yyjson_get_len(id) >= strlen(BC_CATEGORICAL_MARKER_PREFIX) &&
            !memcmp(yyjson_get_str(id), BC_CATEGORICAL_MARKER_PREFIX, strlen(BC_CATEGORICAL_MARKER_PREFIX))) {
            ++count; marker = row;
        }
    }
    if (!required && !count) return BC_OK; /* Legacy review/hash behavior is unchanged. */
    char expected[BC_CATEGORICAL_MARKER_BYTES];
    status = bc_categorical_order_marker(registry, expected, e);
    if (status != BC_OK) return status;
    if (!required || count != 1 || !is(field(marker, "requirement_id"), expected) ||
        !is(field(marker, "status"), "compatible"))
        return fail(e, "CATEGORICAL_MAPPING_PROFILE_PIN", "Ordinal mapping must carry exactly one compatible complete selected-profile marker");
    status = check_application(registry, application, product, e);
    if (status == BC_OK && !equal(application, rule_application))
        status = check_application(registry, rule_application, product, e);
    return status;
}
