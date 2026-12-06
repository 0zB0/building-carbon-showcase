#include "bc/water_cycle.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WC_SOURCE_KIND "building-carbon-water-cycle-source"
#define WC_CLAIM_KIND "water-cycle-projection-context-v1"
#define WC_RULE_RECIPE "BASE28_HALF_EVEN_node_and_external_port_totals_v1"
typedef struct {
    const char *id;
    yyjson_val *value;
    BcString opening, closing, losses, incoming, outgoing;
    size_t indegree;
    bool visited;
} WNode;
typedef struct {
    yyjson_val *value;
    size_t from, to;
    BcString amount;
} WTransfer;
typedef struct {
    yyjson_val *value, *factor;
    const char *role;
    size_t node;
    BcString amount, climate;
    char input_id[37];
} WPort;
typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    BcWaterCycleLimits limits;
    size_t operations;
    yyjson_val *source;
    const BcWaterCycleContext *context;
    yyjson_mut_doc *doc;
    yyjson_mut_val *used_evidence, *used_factors;
    WNode *nodes;
    WTransfer *transfers;
    WPort *ports;
    size_t node_count, transfer_count, port_count;
    BcString inflow, outfall, opening, closing, loss;
} Water;
static yyjson_val *f(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static const char *s(yyjson_val *v) { const char *p = yyjson_get_str(v); return p ? p : ""; }
static bool is(yyjson_val *v, const char *value) { return yyjson_equals_str(v, value); }
static bool same(yyjson_val *a, yyjson_val *b) { return a && b && bc_json_equal(a, b); }
static uint64_t byte_count(yyjson_val *v) {
    if (yyjson_is_uint(v)) return yyjson_get_uint(v);
    BcStringView raw = bc_json_number(v); uint64_t result = 0;
    if (!raw.data || !raw.len || raw.len > 20) return 0;
    for (size_t i = 0; i < raw.len; ++i) {
        unsigned digit = (unsigned char)raw.data[i] - (unsigned)'0';
        if (digit > 9 || result > (UINT64_MAX - digit) / 10u) return 0;
        result = result * 10u + digit;
    }
    return result;
}
static BcStringView view(const BcString *v) { return (BcStringView){v->data, v->len}; }
static BcStatus bad(Water *w, BcStatus status, const char *code, const char *message) {
    if (w->status == BC_OK) w->status = bc_error(w->error, status, code, "water_cycle", message);
    return w->status;
}
static bool step(Water *w) {
    if (w->status != BC_OK) return false;
    if (w->limits.stop && atomic_load(w->limits.stop))
        (void)bad(w, BC_CANCELLED, "WATER_CYCLE_CANCELLED", "Water source validation cancelled");
    if (w->status == BC_OK && w->operations++ >= w->limits.max_operations)
        (void)bad(w, BC_RESOURCE_LIMIT, "WATER_CYCLE_REFERENCE_LIMIT", "Water source reference budget exceeded");
    if (w->status == BC_OK && w->limits.step)
        w->status = w->limits.step(w->limits.step_context, w->error);
    return w->status == BC_OK;
}
static void *allocate(void *context, size_t n) { return bc_alloc(context, n); }
static void *resize(void *context, void *p, size_t old, size_t n) { return bc_resize(context, p, old, n); }
static void release(void *context, void *p) { bc_free(context, p); }
static yyjson_mut_val *object(Water *w) {
    yyjson_mut_val *v = w->status == BC_OK ? yyjson_mut_obj(w->doc) : NULL;
    if (!v && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source allocation failed");
    return v;
}
static yyjson_mut_val *array(Water *w) {
    yyjson_mut_val *v = w->status == BC_OK ? yyjson_mut_arr(w->doc) : NULL;
    if (!v && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source allocation failed");
    return v;
}
static yyjson_mut_val *text(Water *w, const char *value) {
    yyjson_mut_val *v = w->status == BC_OK && value ? yyjson_mut_strcpy(w->doc, value) : NULL;
    if (!v && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source string allocation failed");
    return v;
}
static yyjson_mut_val *copy(Water *w, yyjson_val *value) {
    yyjson_mut_val *v = w->status == BC_OK && value ? yyjson_val_mut_copy(w->doc, value) : NULL;
    if (!v && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source copy allocation failed");
    return v;
}
static void put(Water *w, yyjson_mut_val *o, const char *key, yyjson_mut_val *v) {
    if (w->status != BC_OK) return;
    yyjson_mut_val *k = yyjson_mut_strcpy(w->doc, key);
    if (!o || !k || !v || !yyjson_mut_obj_add(o, k, v))
        (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source field allocation failed");
}
static void append(Water *w, yyjson_mut_val *a, yyjson_mut_val *v) {
    if (w->status == BC_OK && (!a || !v || !yyjson_mut_arr_append(a, v)))
        (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source array allocation failed");
}
static yyjson_mut_val *boolean(Water *w, bool value) {
    yyjson_mut_val *v = w->status == BC_OK ? yyjson_mut_bool(w->doc, value) : NULL;
    if (!v && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source boolean allocation failed");
    return v;
}
static yyjson_mut_val *null_value(Water *w) {
    yyjson_mut_val *v = w->status == BC_OK ? yyjson_mut_null(w->doc) : NULL;
    if (!v && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source null allocation failed");
    return v;
}
static yyjson_doc *immutable(Water *w, yyjson_mut_val *v) {
    yyjson_alc alc = {allocate, resize, release, w->a};
    yyjson_doc *d = w->status == BC_OK ? yyjson_mut_val_imut_copy(v, &alc) : NULL;
    if (!d && w->status == BC_OK) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source immutable allocation failed");
    return d;
}
static bool digest(Water *w, BcCanonicalProfile mode, yyjson_val *v, const char *kind, char out[65]) {
    if (w->status == BC_OK) w->status = bc_canonical_digest(w->a, mode, v, kind, out, w->error);
    return w->status == BC_OK;
}
static bool seal(Water *w, yyjson_mut_val *v) {
    yyjson_doc *d = immutable(w, v);
    char hash[65];
    if (d && digest(w, BC_CANONICAL_BASE, yyjson_doc_get_root(d), "record", hash)) put(w, v, "content_hash", text(w, hash));
    yyjson_doc_free(d);
    return w->status == BC_OK;
}
static yyjson_mut_val *pin(Water *w, yyjson_val *v) {
    yyjson_mut_val *p = object(w);
    put(w, p, "id", copy(w, f(v, "id"))); put(w, p, "content_hash", copy(w, f(v, "content_hash")));
    return p;
}
static bool identity(Water *w, const char *role, const char *id, char out[37]) {
    yyjson_mut_val *seed = array(w);
    append(w, seed, text(w, "water-cycle-source-v1")); append(w, seed, text(w, w->context->id));
    append(w, seed, text(w, role)); append(w, seed, text(w, id));
    yyjson_doc *d = immutable(w, seed); BcString encoded = {0}; char hash[65];
    if (d && w->status == BC_OK) w->status = bc_canonical_encode(w->a, BC_CANONICAL_BASE, yyjson_doc_get_root(d), NULL, &encoded, w->error);
    if (w->status == BC_OK) w->status = bc_sha256(encoded.data, encoded.len, hash, w->error);
    if (w->status == BC_OK) (void)snprintf(out, 37, "%.8s-%.4s-8%.3s-a%.3s-%.12s", hash, hash + 8, hash + 13, hash + 17, hash + 20);
    bc_string_free(&encoded); yyjson_doc_free(d);
    return w->status == BC_OK;
}
static bool math(Water *w, BcDecimalOperation op, BcStringView a, BcStringView b, BcString *out) {
    uint32_t flags = 0;
    if (step(w)) w->status = bc_decimal_calculate(w->a, op, BC_DECIMAL_BASE_V1, a, b, out, &flags, w->error);
    return w->status == BC_OK;
}
static bool number(Water *w, const char *value, BcString *out) {
    if (step(w)) w->status = bc_decimal_normalize_number(w->a, (BcStringView){value, strlen(value)}, out, w->error);
    return w->status == BC_OK;
}
static bool add(Water *w, BcString *sum, BcStringView value, bool subtract) {
    BcString next = {0};
    if (math(w, subtract ? BC_DECIMAL_SUBTRACT : BC_DECIMAL_ADD, view(sum), value, &next)) {
        bc_string_free(sum); *sum = next;
    }
    return w->status == BC_OK;
}
static bool zero(Water *w, BcStringView value) {
    int order = 0;
    if (step(w)) w->status = bc_decimal_compare_numbers(value, (BcStringView){"0", 1}, &order, w->error);
    return w->status == BC_OK && !order;
}
static bool positive(Water *w, BcStringView value) {
    int order = 0;
    if (step(w)) w->status = bc_decimal_compare_numbers(value, (BcStringView){"0", 1}, &order, w->error);
    return w->status == BC_OK && order > 0;
}
static bool json_keys(Water *w, yyjson_val *v, size_t depth) {
    if (!step(w)) return false;
    if (depth > 32) return bad(w, BC_RESOURCE_LIMIT, "WATER_CYCLE_DEPTH_LIMIT", "Source JSON nesting exceeds32") == BC_OK;
    if (yyjson_is_obj(v)) {
        if (yyjson_obj_size(v) > 64) return bad(w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_SHAPE", "Source object has too many fields") == BC_OK;
        yyjson_obj_iter outer = yyjson_obj_iter_with(v); yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&outer)) && step(w)) {
            size_t matches = 0; yyjson_obj_iter inner = yyjson_obj_iter_with(v); yyjson_val *other;
            while ((other = yyjson_obj_iter_next(&inner)) && step(w)) if (same(key, other)) matches++;
            if (matches != 1) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_DUPLICATE_JSON_KEY", "Source JSON contains duplicate keys");
            if (!json_keys(w, yyjson_obj_iter_get_val(key), depth + 1)) break;
        }
    } else if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v); yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&it)) && w->status == BC_OK) (void)json_keys(w, item, depth + 1);
    } else if (yyjson_is_str(v) && memchr(yyjson_get_str(v), '\0', yyjson_get_len(v))) {
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_LEXICAL", "Embedded NUL is not a source identifier or raw water value");
    }
    return w->status == BC_OK;
}
BcWaterCycleLimits bc_water_cycle_limits(void) { return (BcWaterCycleLimits){.max_operations = 2000000}; }
bool bc_water_cycle_is_model(yyjson_val *v) {
    return yyjson_is_obj(f(v, "source_document")) && is(f(f(v, "source_document"), "kind"), WC_SOURCE_KIND);
}
static bool profile_rule(Water *w, yyjson_val *profile, bool required) {
    size_t count = 0; bool okay = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(f(profile, "rules")); yyjson_val *rule;
    while ((rule = yyjson_arr_iter_next(&it)) && step(w)) {
        if (!is(f(rule, "strategy_id"), BC_WATER_CYCLE_STRATEGY) && !is(f(rule, "rule_id"), "project.water_cycle")) continue;
        count++; yyjson_val *p = f(rule, "parameters");
        okay = is(f(rule, "strategy_id"), BC_WATER_CYCLE_STRATEGY) && is(f(rule, "strategy_revision"), "1") &&
            is(f(rule, "rule_kind"), "other") && is(f(rule, "verification_status"), "explicit_project_convention") &&
            yyjson_obj_size(p) == 5 && is(f(f(p, "source_kind"), "literal"), WC_SOURCE_KIND) &&
            is(f(f(p, "source_version"), "literal"), "0.1.0") && is(f(p, "balance_tolerance_m3"), "0") &&
            is(f(f(p, "arithmetic_recipe"), "literal"), WC_RULE_RECIPE) && yyjson_is_false(f(p, "internal_transfer_numeric_owner")) &&
            yyjson_is_false(f(profile, "normative_compliance_claim"));
    }
    if (w->status == BC_OK && ((count && (count != 1 || !okay)) || (!count && required)))
        (void)bad(w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_PROFILE_REQUIRED", "Exact explicit water-cycle engineering profile rule is required");
    return w->status == BC_OK && count == 1 && okay;
}
static int instant(yyjson_val *left, yyjson_val *right) {
    /* The frozen Interval schema has already validated fixed-width UTC fields
     * and a Z suffix. Match Core's comparison, including fractional zero pad. */
    const char *a = s(left), *b = s(right);
    if (yyjson_get_len(left) < 20 || yyjson_get_len(right) < 20) return 0;
    int order = memcmp(a, b, 10);
    if (!order) order = memcmp(a + 11, b + 11, 8);
    if (order) return order;
    size_t na = a[19] == '.' ? yyjson_get_len(left) - 21 : 0,
           nb = b[19] == '.' ? yyjson_get_len(right) - 21 : 0;
    for (size_t i = 0; i < (na > nb ? na : nb); ++i) {
        char da = i < na ? a[20 + i] : '0', db = i < nb ? b[20 + i] : '0';
        if (da != db) return da > db ? 1 : -1;
    }
    return 0;
}
static bool overlaps(yyjson_val *a, yyjson_val *b) {
    return instant(f(a, "start"), f(b, "end")) < 0 && instant(f(b, "start"), f(a, "end")) < 0;
}
static bool evidence(Water *w, yyjson_val *refs) {
    if (!yyjson_is_arr(refs) || !yyjson_arr_size(refs) || yyjson_arr_size(refs) > 64)
        return bad(w, BC_INVALID_INPUT, "WATER_CYCLE_EVIDENCE_REQUIRED", "Every source quantity and node requires exact Evidence") == BC_OK;
    yyjson_arr_iter it = yyjson_arr_iter_with(refs); yyjson_val *ref;
    while ((ref = yyjson_arr_iter_next(&it)) && step(w)) {
        yyjson_val *revision = f(ref, "revision"), *found = NULL, *v;
        yyjson_arr_iter records = yyjson_arr_iter_with(w->context->support_evidence);
        while ((v = yyjson_arr_iter_next(&records)) && step(w)) if (same(f(v, "id"), f(revision, "id"))) {
            if (found && !same(found, v)) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_EVIDENCE_AMBIGUOUS", "Evidence identity is ambiguous");
            found = v;
        }
        char hash[65];
        if (!found || !is(f(ref, "definition"), "Evidence"))
            (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_EVIDENCE_REQUIRED", "Exact source Evidence is absent");
        if (found && w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "base", "Evidence", found, w->error);
        if (found && digest(w, BC_CANONICAL_BASE, found, "record", hash) &&
            (!is(f(revision, "content_hash"), hash) || !is(f(found, "content_hash"), hash) || !is(f(found, "workspace_id"), w->context->workspace_id)))
            (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_EVIDENCE_PIN_MISMATCH", "Source Evidence pin or workspace differs");
        bool used = false; yyjson_mut_arr_iter used_it = yyjson_mut_arr_iter_with(w->used_evidence); yyjson_mut_val *old;
        while ((old = yyjson_mut_arr_iter_next(&used_it)) && step(w))
            if (yyjson_mut_equals_str(yyjson_mut_obj_get(old, "id"), s(f(found, "id")))) used = true;
        if (!used && w->status == BC_OK) append(w, w->used_evidence, copy(w, found));
    }
    return w->status == BC_OK;
}
static yyjson_val *unit(Water *w, yyjson_val *id) {
    yyjson_val *found = NULL, *v; yyjson_arr_iter it = yyjson_arr_iter_with(f(w->context->policy, "units"));
    while ((v = yyjson_arr_iter_next(&it)) && step(w)) if (same(f(v, "unit_id"), id)) {
        if (found) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_UNIT_AMBIGUOUS", "Unit identity is duplicated");
        found = v;
    }
    if (!found || !is(f(found, "quantity_kind"), "water") || !is(f(found, "canonical_unit_id"), "m3_water") ||
        !is(f(found, "offset_to_canonical"), "0") || !positive(w, bc_json_string(f(found, "scale_to_canonical"))))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_UNIT_UNSUPPORTED", "Water quantity needs an exact positive registered scale to m3 without offset");
    return w->status == BC_OK ? found : NULL;
}
static bool quantity(Water *w, yyjson_val *q, BcString *out) {
    yyjson_val *u = unit(w, f(q, "unit_id"));
    if (u && evidence(w, f(q, "evidence_refs")))
        (void)math(w, BC_DECIMAL_MULTIPLY, bc_json_string(f(q, "value")), bc_json_string(f(u, "scale_to_canonical")), out);
    return w->status == BC_OK;
}
static int node_order(const void *a, const void *b) { return strcmp(((const WNode *)a)->id, ((const WNode *)b)->id); }
static size_t node(Water *w, yyjson_val *id) {
    size_t lo = 0, hi = w->node_count;
    while (lo < hi && step(w)) {
        size_t mid = lo + (hi - lo) / 2; int order = strcmp(w->nodes[mid].id, s(id));
        if (order < 0) lo = mid + 1; else hi = mid;
    }
    if (lo == w->node_count || strcmp(w->nodes[lo].id, s(id))) {
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_PARENT_MISSING", "Transfer or port refers to an absent node"); return SIZE_MAX;
    }
    return lo;
}
static yyjson_val *factor(Water *w, yyjson_val *ref, const char *scope) {
    yyjson_val *found = NULL, *v; yyjson_arr_iter it = yyjson_arr_iter_with(w->context->factors);
    while ((v = yyjson_arr_iter_next(&it)) && step(w)) if (same(f(v, "id"), f(ref, "id"))) {
        if (found && !same(found, v)) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_FACTOR_AMBIGUOUS", "Factor identity is ambiguous");
        found = v;
    }
    char hash[65], boundary[100];
    (void)snprintf(boundary, sizeof(boundary), "urn:building-carbon:water-cycle:%s", scope);
    if (!found) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_FACTOR_REQUIRED", "Every accounting port requires its separate exact factor");
    if (found && w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "whole_life", "FactorRevision", found, w->error);
    if (found && digest(w, BC_CANONICAL_WHOLE_LIFE, found, "record", hash) && !is(f(ref, "content_hash"), hash))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_FACTOR_PIN_MISMATCH", "Factor hash differs from the explicit source document");
    if (w->status == BC_OK && (!is(f(found, "factor_kind"), "water") || !is(f(found, "review_state"), "accepted") ||
        yyjson_arr_size(f(found, "process_boundary")) != 1 || !is(yyjson_arr_get(f(found, "process_boundary"), 0), boundary) ||
        !is(f(f(found, "value"), "state"), "known") || !is(f(f(found, "value"), "unit_id"), "kgCO2e") ||
        !is(f(f(found, "reference_quantity"), "state"), "known") ||
        !same(f(found, "method"), f(w->context->policy, "method"))))
        (void)bad(w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_FACTOR_BOUNDARY_UNSUPPORTED", "Only separately reviewed external supply or wastewater factors with the exact method are supported");
    yyjson_val *covered = f(found, "covered_modules");
    if (w->status == BC_OK && (yyjson_arr_size(covered) != 1 || !is(f(yyjson_arr_get(covered, 0), "module_id"), "B7") ||
        !same(f(yyjson_arr_get(covered, 0), "registry_revision_id"), f(f(w->context->profile, "module_registry"), "id"))))
        (void)bad(w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_FACTOR_MODULE_UNSUPPORTED", "Water source factor requires the exact B7 registry module");
    yyjson_val *reference = f(found, "reference_quantity"), *u = w->status == BC_OK ? unit(w, f(reference, "unit_id")) : NULL;
    if (u && !positive(w, bc_json_string(f(reference, "value"))))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_FACTOR_BASIS_INVALID", "Factor reference quantity must be positive");
    if (found && evidence(w, f(found, "evidence_refs"))) {
        /* Exact-interval applicability is also enforced by Core on selected
         * output lines; the source adapter never supplies an interpolation. */
        if (!is(f(found, "temporal_policy"), "static_explicit") && !is(f(found, "temporal_policy"), "exact_interval"))
            (void)bad(w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_FACTOR_TEMPORAL_UNSUPPORTED", "Factor requires an explicit supported temporal policy");
        yyjson_val *period = f(found, "data_period"), *activity = f(w->source, "interval");
        if (is(f(found, "temporal_policy"), "exact_interval") &&
            (instant(f(period, "start"), f(period, "end")) >= 0 || instant(f(activity, "start"), f(period, "start")) < 0 ||
             instant(f(activity, "end"), f(period, "end")) > 0))
            (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_FACTOR_INTERVAL_MISMATCH", "Water activity is outside the exact factor interval");
    }
    bool used = false; yyjson_mut_arr_iter used_it = yyjson_mut_arr_iter_with(w->used_factors); yyjson_mut_val *old;
    while ((old = yyjson_mut_arr_iter_next(&used_it)) && step(w))
        if (yyjson_mut_equals_str(yyjson_mut_obj_get(old, "id"), s(f(found, "id")))) used = true;
    if (!used && w->status == BC_OK) append(w, w->used_factors, copy(w, found));
    return w->status == BC_OK ? found : NULL;
}
static bool unique(Water *w, yyjson_val *rows, const char *key) {
    for (size_t i = 0; i < yyjson_arr_size(rows) && step(w); ++i)
        for (size_t j = 0; j < i && step(w); ++j)
            if (same(f(yyjson_arr_get(rows, i), key), f(yyjson_arr_get(rows, j), key)))
                (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_DUPLICATE_ID", "Graph identities must be unique");
    return w->status == BC_OK;
}
static bool port_climate(Water *w, WPort *p) {
    yyjson_val *ref = f(p->factor, "reference_quantity"), *u = unit(w, f(ref, "unit_id"));
    BcString target_amount = {0}, ratio = {0};
    if (u) (void)math(w, BC_DECIMAL_DIVIDE, view(&p->amount), bc_json_string(f(u, "scale_to_canonical")), &target_amount);
    if (w->status == BC_OK) (void)math(w, BC_DECIMAL_DIVIDE, view(&target_amount), bc_json_string(f(ref, "value")), &ratio);
    if (w->status == BC_OK) (void)math(w, BC_DECIMAL_MULTIPLY, view(&ratio), bc_json_string(f(f(p->factor, "value"), "value")), &p->climate);
    bc_string_free(&target_amount); bc_string_free(&ratio);
    return w->status == BC_OK;
}
static bool graph(Water *w) {
    yyjson_val *nodes = f(w->source, "nodes"), *edges = f(w->source, "internal_transfers"),
               *inflows = f(w->source, "external_inflows"), *outfalls = f(w->source, "wastewater_outfalls");
    w->node_count = yyjson_arr_size(nodes); w->transfer_count = yyjson_arr_size(edges);
    w->port_count = yyjson_arr_size(inflows) + yyjson_arr_size(outfalls);
    if (instant(f(f(w->source, "interval"), "start"), f(f(w->source, "interval"), "end")) >= 0)
        return bad(w, BC_INVALID_INPUT, "WATER_CYCLE_INTERVAL_INVALID", "Water source interval must have positive duration") == BC_OK;
    if (!w->node_count || w->node_count > BC_WATER_CYCLE_NODES || w->transfer_count > BC_WATER_CYCLE_TRANSFERS ||
        !yyjson_arr_size(inflows) || !yyjson_arr_size(outfalls) || yyjson_arr_size(inflows) > BC_WATER_CYCLE_PORTS || yyjson_arr_size(outfalls) > BC_WATER_CYCLE_PORTS)
        return bad(w, BC_RESOURCE_LIMIT, "WATER_CYCLE_GRAPH_LIMIT", "Water graph exceeds the explicit source adapter limits") == BC_OK;
    w->nodes = bc_alloc(w->a, w->node_count * sizeof(*w->nodes));
    if (w->nodes) memset(w->nodes, 0, w->node_count * sizeof(*w->nodes));
    w->transfers = w->transfer_count ? bc_alloc(w->a, w->transfer_count * sizeof(*w->transfers)) : NULL;
    if (w->transfers) memset(w->transfers, 0, w->transfer_count * sizeof(*w->transfers));
    w->ports = bc_alloc(w->a, w->port_count * sizeof(*w->ports));
    if (w->ports) memset(w->ports, 0, w->port_count * sizeof(*w->ports));
    if (!w->nodes || (w->transfer_count && !w->transfers) || !w->ports)
        return bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water graph allocation failed") == BC_OK;
    (void)number(w, "0", &w->inflow); (void)number(w, "0", &w->outfall);
    (void)number(w, "0", &w->opening); (void)number(w, "0", &w->closing); (void)number(w, "0", &w->loss);
    (void)unique(w, nodes, "node_id"); (void)unique(w, edges, "transfer_id");
    (void)unique(w, inflows, "inflow_id"); (void)unique(w, inflows, "physical_origin_id");
    (void)unique(w, outfalls, "outfall_id"); (void)unique(w, outfalls, "physical_outfall_id");
    yyjson_val *omitted = f(w->source, "unmodeled_processes");
    (void)unique(w, omitted, "process");
    for (size_t i = 0; i < w->node_count && step(w); ++i) {
        w->nodes[i].value = yyjson_arr_get(nodes, i); w->nodes[i].id = s(f(w->nodes[i].value, "node_id"));
    }
    if (w->status == BC_OK) qsort(w->nodes, w->node_count, sizeof(*w->nodes), node_order);
    for (size_t i = 0; i < w->node_count && step(w); ++i) {
        WNode *n = &w->nodes[i];
        (void)evidence(w, f(n->value, "evidence_refs"));
        (void)quantity(w, f(n->value, "opening_stock"), &n->opening);
        (void)quantity(w, f(n->value, "closing_stock"), &n->closing);
        (void)quantity(w, f(n->value, "losses"), &n->losses);
        (void)number(w, "0", &n->incoming); (void)number(w, "0", &n->outgoing);
        (void)add(w, &w->opening, view(&n->opening), false); (void)add(w, &w->closing, view(&n->closing), false); (void)add(w, &w->loss, view(&n->losses), false);
    }
    for (size_t i = 0; i < w->transfer_count && step(w); ++i) {
        WTransfer *t = &w->transfers[i]; t->value = yyjson_arr_get(edges, i);
        t->from = node(w, f(t->value, "from_node_id")); t->to = node(w, f(t->value, "to_node_id"));
        (void)evidence(w, f(t->value, "evidence_refs")); (void)quantity(w, f(t->value, "quantity"), &t->amount);
        if (w->status == BC_OK && (t->from == t->to || !positive(w, view(&t->amount))))
            (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_TRANSFER_INVALID", "Internal transfer must have positive amount and distinct exact nodes");
        if (w->status == BC_OK) {
            w->nodes[t->to].indegree++;
            (void)add(w, &w->nodes[t->from].outgoing, view(&t->amount), false);
            (void)add(w, &w->nodes[t->to].incoming, view(&t->amount), false);
        }
    }
    for (size_t i = 0; i < w->port_count && step(w); ++i) {
        WPort *p = &w->ports[i]; bool incoming = i < yyjson_arr_size(inflows);
        p->value = yyjson_arr_get(incoming ? inflows : outfalls, incoming ? i : i - yyjson_arr_size(inflows));
        p->role = incoming ? "external_supply" : "external_wastewater";
        p->node = node(w, f(p->value, incoming ? "destination_node_id" : "source_node_id"));
        (void)evidence(w, f(p->value, "evidence_refs")); (void)quantity(w, f(p->value, "quantity"), &p->amount);
        p->factor = factor(w, f(p->value, "factor_revision"), incoming ? "external_supply_only" : "external_wastewater_treatment_only");
        if (w->status == BC_OK) {
            (void)add(w, incoming ? &w->nodes[p->node].incoming : &w->nodes[p->node].outgoing, view(&p->amount), false);
            (void)add(w, incoming ? &w->inflow : &w->outfall, view(&p->amount), false);
            (void)identity(w, p->role, s(f(p->value, incoming ? "inflow_id" : "outfall_id")), p->input_id);
            (void)port_climate(w, p);
        }
    }
    /* Kahn's bounded topological traversal rejects a balanced feedback cycle;
     * a repeated internal use must be an explicit separate temporal stage. */
    size_t visited = 0;
    while (visited < w->node_count && step(w)) {
        size_t ready = SIZE_MAX;
        for (size_t i = 0; i < w->node_count && step(w); ++i) if (!w->nodes[i].visited && !w->nodes[i].indegree) { ready = i; break; }
        if (ready == SIZE_MAX) { (void)bad(w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_FEEDBACK_UNSUPPORTED", "Explicit finite acyclic transfer stages are required"); break; }
        w->nodes[ready].visited = true; visited++;
        for (size_t i = 0; i < w->transfer_count && step(w); ++i) if (w->transfers[i].from == ready) w->nodes[w->transfers[i].to].indegree--;
    }
    for (size_t i = 0; i < w->node_count && step(w); ++i) {
        WNode *n = &w->nodes[i]; BcString residual = {0};
        (void)number(w, "0", &residual); (void)add(w, &residual, view(&n->opening), false);
        (void)add(w, &residual, view(&n->incoming), false); (void)add(w, &residual, view(&n->closing), true);
        (void)add(w, &residual, view(&n->losses), true); (void)add(w, &residual, view(&n->outgoing), true);
        if (w->status == BC_OK && !zero(w, view(&residual))) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_NODE_BALANCE_MISMATCH", "Node opening+incoming differs from closing+loss+outgoing");
        bc_string_free(&residual);
    }
    BcString residual = {0}; (void)number(w, "0", &residual);
    (void)add(w, &residual, view(&w->opening), false); (void)add(w, &residual, view(&w->inflow), false);
    (void)add(w, &residual, view(&w->closing), true); (void)add(w, &residual, view(&w->loss), true); (void)add(w, &residual, view(&w->outfall), true);
    if (w->status == BC_OK && !zero(w, view(&residual))) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_GLOBAL_BALANCE_MISMATCH", "External inflow and stocks do not reconcile with outfall and losses");
    bc_string_free(&residual);
    return w->status == BC_OK;
}
static void cleanup(Water *w) {
    for (size_t i = 0; w->nodes && i < w->node_count; ++i) {
        bc_string_free(&w->nodes[i].opening); bc_string_free(&w->nodes[i].closing); bc_string_free(&w->nodes[i].losses);
        bc_string_free(&w->nodes[i].incoming); bc_string_free(&w->nodes[i].outgoing);
    }
    for (size_t i = 0; w->transfers && i < w->transfer_count; ++i) bc_string_free(&w->transfers[i].amount);
    for (size_t i = 0; w->ports && i < w->port_count; ++i) { bc_string_free(&w->ports[i].amount); bc_string_free(&w->ports[i].climate); }
    bc_free(w->a, w->nodes); bc_free(w->a, w->transfers); bc_free(w->a, w->ports);
    bc_string_free(&w->inflow); bc_string_free(&w->outfall); bc_string_free(&w->opening); bc_string_free(&w->closing); bc_string_free(&w->loss);
    yyjson_mut_doc_free(w->doc);
}
static bool start(Water *w) {
    yyjson_alc alc = {allocate, resize, release, w->a};
    w->doc = yyjson_mut_doc_new(&alc);
    if (!w->doc) (void)bad(w, BC_OUT_OF_MEMORY, "WATER_CYCLE_MEMORY", "Water source arena allocation failed");
    w->used_evidence = array(w); w->used_factors = array(w);
    return w->status == BC_OK;
}
static yyjson_mut_val *evidence_ref(Water *w, yyjson_val *root) {
    yyjson_mut_val *v = object(w);
    put(w, v, "definition", text(w, "Evidence")); put(w, v, "revision", pin(w, root));
    return v;
}
static void evidence_ref_add(Water *w, yyjson_mut_val *refs, yyjson_val *ref) {
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(refs); yyjson_mut_val *old;
    while ((old = yyjson_mut_arr_iter_next(&it)) && step(w)) {
        yyjson_mut_val *r = yyjson_mut_obj_get(old, "revision");
        if (yyjson_mut_equals_str(yyjson_mut_obj_get(r, "id"), s(f(f(ref, "revision"), "id")))) return;
    }
    append(w, refs, copy(w, ref));
}
static yyjson_mut_val *port_refs(Water *w, yyjson_val *root, WPort *p) {
    yyjson_mut_val *refs = array(w); append(w, refs, evidence_ref(w, root));
    yyjson_val *arrays[] = {f(p->value, "evidence_refs"), f(f(p->value, "quantity"), "evidence_refs")};
    for (size_t k = 0; k < 2 && step(w); ++k) {
        yyjson_arr_iter it = yyjson_arr_iter_with(arrays[k]); yyjson_val *ref;
        while ((ref = yyjson_arr_iter_next(&it)) && step(w)) evidence_ref_add(w, refs, ref);
    }
    return refs;
}
static yyjson_mut_val *known_quantity(Water *w, BcStringView amount, const char *raw, yyjson_mut_val *refs) {
    yyjson_mut_val *q = object(w);
    put(w, q, "state", text(w, "known"));
    yyjson_mut_val *n = w->status == BC_OK ? yyjson_mut_strncpy(w->doc, amount.data, amount.len) : NULL;
    put(w, q, "value", n); put(w, q, "quantity_kind", text(w, "water"));
    put(w, q, "unit_id", text(w, "m3_water")); put(w, q, "raw_value", text(w, raw));
    put(w, q, "evidence_refs", refs);
    return q;
}
static yyjson_mut_val *root_evidence(Water *w, BcStringView original) {
    const BcWaterCycleContext *c = w->context;
    yyjson_mut_val *root = object(w), *locator = object(w);
    put(w, root, "id", text(w, c->id)); put(w, root, "workspace_id", text(w, c->workspace_id));
    put(w, root, "created_at", text(w, c->created_at)); put(w, root, "created_by", text(w, c->created_by));
    put(w, root, "source_document_id", text(w, c->source.artifact_id)); put(w, root, "source_content_hash", text(w, c->source.sha256));
    yyjson_mut_val *raw = w->status == BC_OK ? yyjson_mut_strncpy(w->doc, original.data, original.len) : NULL;
    put(w, root, "source_text", raw);
    yyjson_mut_val *claim = object(w);
    put(w, claim, "kind", text(w, WC_CLAIM_KIND)); put(w, claim, "project_id", text(w, c->project_id));
    put(w, claim, "profile_revision", pin(w, c->profile)); put(w, claim, "policy_revision", pin(w, c->policy));
    yyjson_doc *claim_doc = immutable(w, claim); BcString encoded = {0};
    if (claim_doc && w->status == BC_OK) w->status = bc_canonical_encode(w->a, BC_CANONICAL_JSON, yyjson_doc_get_root(claim_doc), NULL, &encoded, w->error);
    put(w, root, "supported_claim", w->status == BC_OK ? yyjson_mut_strncpy(w->doc, encoded.data, encoded.len) : NULL);
    yyjson_doc_free(claim_doc); bc_string_free(&encoded);
    put(w, locator, "kind", text(w, "json")); put(w, locator, "pointer", text(w, ""));
    put(w, root, "locator", locator); (void)seal(w, root);
    return root;
}
static yyjson_mut_val *inputs(Water *w, yyjson_val *root) {
    yyjson_mut_val *result = array(w); yyjson_val *inflows = f(w->source, "external_inflows");
    const char *origin_type = s(f(yyjson_arr_get(inflows, 0), "source_type"));
    for (size_t i = 0; i < yyjson_arr_size(inflows) && step(w); ++i)
        if (!is(f(yyjson_arr_get(inflows, i), "source_type"), origin_type))
            (void)bad(w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_MIXED_ORIGIN_TYPE_UNSUPPORTED", "A mixed-origin outfall requires an explicit source classification outside this version");
    for (size_t i = 0; i < w->port_count && step(w); ++i) {
        WPort *p = &w->ports[i]; bool supply = !strcmp(p->role, "external_supply");
        yyjson_mut_val *v = object(w), *factor_ref = object(w), *boundary = object(w), *wastewater = object(w);
        put(w, v, "id", text(w, p->input_id)); put(w, v, "evidence_refs", port_refs(w, root, p));
        put(w, v, "review_state", text(w, "candidate")); put(w, v, "data_nature", text(w, "modeled"));
        put(w, v, "scope_id", copy(w, f(w->source, "scope_id"))); put(w, v, "interval", copy(w, f(w->source, "interval")));
        put(w, v, "source_type", text(w, supply ? s(f(p->value, "source_type")) : origin_type));
        put(w, v, "service_boundary", text(w, supply ? "supply" : "wastewater"));
        put(w, v, "quantity", known_quantity(w, view(&p->amount), s(f(f(p->value, "quantity"), "raw_value")), port_refs(w, root, p)));
        put(w, factor_ref, "definition", text(w, "FactorRevision")); put(w, factor_ref, "id", copy(w, f(p->factor, "id")));
        put(w, v, "factor_ref", factor_ref); put(w, wastewater, "kind", text(w, "quantity"));
        if (!supply || (yyjson_arr_size(inflows) == 1 && zero(w, view(&w->opening)))) {
            BcStringView amount = supply ? view(&w->outfall) : view(&p->amount);
            put(w, wastewater, "quantity", known_quantity(w, amount, amount.data, port_refs(w, root, p)));
        } else {
            yyjson_mut_val *unknown = object(w);
            put(w, unknown, "state", text(w, "not_declared")); put(w, unknown, "quantity_kind", text(w, "water"));
            put(w, unknown, "reason", text(w, "Wastewater is a separate outfall owner; no per-inflow allocation is declared."));
            put(w, wastewater, "quantity", unknown);
        }
        put(w, v, "wastewater", wastewater);
        put(w, boundary, "building_heating_included", boolean(w, false)); put(w, boundary, "building_pumping_included", boolean(w, false));
        put(w, boundary, "overlap_resolution_rule_id", null_value(w)); put(w, v, "energy_boundary", boundary);
        put(w, v, "reuse_balance", null_value(w)); append(w, result, v);
    }
    return result;
}
static void decimal_field(Water *w, yyjson_mut_val *v, const char *name, const BcString *value) {
    yyjson_mut_val *n = w->status == BC_OK ? yyjson_mut_strncpy(w->doc, value->data, value->len) : NULL;
    put(w, v, name, n);
}
static yyjson_mut_val *attribution(Water *w) {
    yyjson_mut_val *v = object(w), *ports = array(w), *transfers = array(w);
    put(w, v, "cycle_id", copy(w, f(w->source, "cycle_id"))); put(w, v, "model_id", text(w, w->context->id));
    put(w, v, "source_sha256", text(w, w->context->source.sha256)); put(w, v, "scope_id", copy(w, f(w->source, "scope_id")));
    put(w, v, "interval", copy(w, f(w->source, "interval")));
    decimal_field(w, v, "external_inflow_m3", &w->inflow); decimal_field(w, v, "wastewater_outflow_m3", &w->outfall);
    decimal_field(w, v, "opening_stock_m3", &w->opening); decimal_field(w, v, "closing_stock_m3", &w->closing); decimal_field(w, v, "loss_m3", &w->loss);
    put(w, v, "balance_residual_m3", text(w, "0"));
    for (size_t i = 0; i < w->port_count && step(w); ++i) {
        WPort *p = &w->ports[i]; bool supply = !strcmp(p->role, "external_supply"); yyjson_mut_val *row = object(w);
        put(w, row, "port_id", copy(w, f(p->value, supply ? "inflow_id" : "outfall_id")));
        put(w, row, "role", text(w, p->role)); put(w, row, "physical_boundary_id", copy(w, f(p->value, supply ? "physical_origin_id" : "physical_outfall_id")));
        put(w, row, "node_id", copy(w, f(p->value, supply ? "destination_node_id" : "source_node_id")));
        put(w, row, "water_input_id", text(w, p->input_id)); decimal_field(w, row, "quantity_m3", &p->amount);
        put(w, row, "factor_revision", copy(w, f(p->value, "factor_revision"))); decimal_field(w, row, "expected_kgco2e", &p->climate);
        put(w, row, "lines", array(w)); append(w, ports, row);
    }
    for (size_t i = 0; i < w->transfer_count && step(w); ++i) {
        WTransfer *t = &w->transfers[i]; yyjson_mut_val *row = object(w);
        put(w, row, "transfer_id", copy(w, f(t->value, "transfer_id"))); put(w, row, "from_node_id", copy(w, f(t->value, "from_node_id")));
        put(w, row, "to_node_id", copy(w, f(t->value, "to_node_id"))); decimal_field(w, row, "quantity_m3", &t->amount); append(w, transfers, row);
    }
    put(w, v, "ports", ports); put(w, v, "internal_transfers", transfers);
    put(w, v, "unmodeled_processes", copy(w, f(w->source, "unmodeled_processes")));
    put(w, v, "process_coverage", text(w, "partial_external_supply_and_wastewater_only"));
    put(w, v, "contributes_to_ledger", boolean(w, false));
    return v;
}
static bool output(Water *w, yyjson_mut_val *value, const char *definition, BcJson *out) {
    yyjson_doc *d = immutable(w, value);
    if (d && w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "water_cycle_rt", definition, yyjson_doc_get_root(d), w->error);
    if (w->status == BC_OK) *out = (BcJson){d, w->a}; else yyjson_doc_free(d);
    return w->status == BC_OK;
}
static bool context_valid(Water *w) {
    const BcWaterCycleContext *c = w->context;
    w->status = bc_schema_validate(w->schemas, "base", "Project", c->project_revision, w->error);
    if (w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "base", "MethodologyProfileRevision", c->profile, w->error);
    if (w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "whole_life", "ExtensionPolicy", c->policy, w->error);
    if (w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "whole_life", "BuildingDescription", c->building_description, w->error);
    char hash[65];
    if (digest(w, BC_CANONICAL_BASE, c->project_revision, "record", hash) && !is(f(c->project_revision, "content_hash"), hash))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_PROJECT_PIN_MISMATCH", "Project seal differs");
    if (digest(w, BC_CANONICAL_BASE, c->profile, "record", hash) && !is(f(c->profile, "content_hash"), hash))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_PROFILE_PIN_MISMATCH", "Profile seal differs");
    if (digest(w, BC_CANONICAL_WHOLE_LIFE, c->policy, "record", hash) && !is(f(c->policy, "content_hash"), hash))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_POLICY_PIN_MISMATCH", "Policy seal differs");
    yyjson_val *profile_ref = f(c->policy, "base_methodology_profile_ref");
    if (w->status == BC_OK && (!same(f(profile_ref, "id"), f(c->profile, "id")) || !same(f(profile_ref, "content_hash"), f(c->profile, "content_hash")) ||
        !is(f(c->project_revision, "methodology_profile_revision_id"), s(f(c->profile, "id"))) ||
        !is(f(c->project_revision, "workspace_id"), c->workspace_id) || !is(f(c->building_description, "review_state"), "accepted") ||
        yyjson_is_true(f(c->policy, "normative_compliance_claim"))))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_CONTEXT_MISMATCH", "Exact project/profile/policy source context is required");
    (void)profile_rule(w, c->profile, true);
    return w->status == BC_OK;
}
BcStatus bc_water_cycle_prepare(BcAllocator *a, BcSchemaRegistry *schemas, BcStringView original,
    const BcWaterCycleContext *c, const BcWaterCycleLimits *limits, BcJson *out, BcError *error) {
    if (out) *out = (BcJson){0};
    if (!a || !schemas || !out || !c || !c->id || !c->workspace_id || !c->project_id || !c->created_at || !c->created_by ||
        !c->project_revision || !c->profile || !c->policy || !c->building_description || !c->factors || !c->support_evidence ||
        !c->source.artifact_id || !c->source.sha256 || !c->source.media_type || !c->source.redistribution || !original.data || !original.len)
        return bc_error(error, BC_INVALID_INPUT, "WATER_CYCLE_ARGUMENT", "water_cycle", "Exact source bytes and context are required");
    Water w = {.a = a, .schemas = schemas, .error = error, .context = c, .limits = limits ? *limits : bc_water_cycle_limits()};
    if (original.len > BC_WATER_CYCLE_SOURCE_BYTES || c->source.byte_length != original.len)
        (void)bad(&w, BC_RESOURCE_LIMIT, "WATER_CYCLE_SOURCE_BYTE_LIMIT", "Original water document exceeds its declared byte bound");
    char hash[65];
    if (w.status == BC_OK) w.status = bc_sha256(original.data, original.len, hash, error);
    if (w.status == BC_OK && strcmp(hash, c->source.sha256)) (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_HASH_MISMATCH", "Original water bytes differ from the source pin");
    if (strcmp(c->source.media_type, BC_WATER_CYCLE_MEDIA) && strcmp(c->source.media_type, "application/json"))
        (void)bad(&w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_MEDIA_UNSUPPORTED", "Typed water source JSON is required");
    BcJson source = {0}; BcJsonLimits json_limits = bc_json_limits();
    json_limits.max_bytes = BC_WATER_CYCLE_SOURCE_BYTES; json_limits.max_depth = 32; json_limits.max_nodes = 100000;
    if (w.status == BC_OK) w.status = bc_json_parse(a, original.data, original.len, &json_limits, &source, error);
    w.source = yyjson_doc_get_root(source.doc);
    if (w.status == BC_OK) w.status = bc_schema_validate(schemas, "water_cycle_rt", "SourceDocument", w.source, error);
    if (w.status == BC_OK) (void)json_keys(&w, w.source, 0);
    if (w.status == BC_OK) (void)context_valid(&w);
    if (w.status == BC_OK) (void)start(&w);
    if (w.status == BC_OK) (void)graph(&w);
    yyjson_mut_val *root = object(&w), *source_evidence = root_evidence(&w, original);
    yyjson_doc *evidence_doc = immutable(&w, source_evidence); yyjson_val *ev = yyjson_doc_get_root(evidence_doc);
    yyjson_mut_val *projected = inputs(&w, ev), *view_value = attribution(&w);
    yyjson_mut_val *seed = object(&w), *building = object(&w);
    put(&w, seed, "project_id", text(&w, c->project_id)); put(&w, seed, "source_evidence", pin(&w, ev));
    put(&w, seed, "profile", pin(&w, c->profile)); put(&w, seed, "policy", pin(&w, c->policy));
    if (digest(&w, BC_CANONICAL_WHOLE_LIFE, c->building_description, "record", hash)) {
        put(&w, building, "id", copy(&w, f(c->building_description, "id"))); put(&w, building, "content_hash", text(&w, hash));
    }
    put(&w, seed, "building_description", building);
    yyjson_mut_val *factor_seed = w.status == BC_OK ? yyjson_mut_val_mut_copy(w.doc, w.used_factors) : NULL;
    put(&w, seed, "factors", factor_seed);
    yyjson_mut_val *evidence_seed = w.status == BC_OK ? yyjson_mut_val_mut_copy(w.doc, w.used_evidence) : NULL;
    put(&w, seed, "support_evidence", evidence_seed);
    yyjson_doc *seed_doc = immutable(&w, seed);
    if (seed_doc) (void)digest(&w, BC_CANONICAL_BASE, yyjson_doc_get_root(seed_doc), "record", hash);
    put(&w, root, "model_input_hash", text(&w, w.status == BC_OK ? hash : "")); yyjson_doc_free(seed_doc);
    put(&w, root, "id", text(&w, c->id)); put(&w, root, "workspace_id", text(&w, c->workspace_id)); put(&w, root, "project_id", text(&w, c->project_id));
    put(&w, root, "created_at", text(&w, c->created_at)); put(&w, root, "created_by", text(&w, c->created_by));
    put(&w, root, "source_project", pin(&w, c->project_revision)); put(&w, root, "context_project", copy(&w, c->project_revision));
    put(&w, root, "profile", copy(&w, c->profile)); put(&w, root, "policy", copy(&w, c->policy));
    put(&w, root, "building_description", copy(&w, c->building_description));
    yyjson_mut_val *artifact = object(&w);
    put(&w, artifact, "artifact_id", text(&w, c->source.artifact_id)); put(&w, artifact, "sha256", text(&w, c->source.sha256));
    char count_text[32]; (void)snprintf(count_text, sizeof(count_text), "%" PRIu64, c->source.byte_length);
    put(&w, artifact, "byte_length", w.status == BC_OK ? yyjson_mut_rawcpy(w.doc, count_text) : NULL);
    put(&w, artifact, "media_type", text(&w, c->source.media_type)); put(&w, artifact, "redistribution", text(&w, c->source.redistribution));
    put(&w, root, "source_artifact", artifact); put(&w, root, "source_document", copy(&w, w.source));
    put(&w, root, "root_evidence", source_evidence); put(&w, root, "water_input_candidates", projected);
    put(&w, root, "factor_records", w.used_factors); put(&w, root, "support_evidence", w.used_evidence); put(&w, root, "attribution", view_value);
    (void)seal(&w, root); (void)output(&w, root, "PreparedModel", out);
    yyjson_doc_free(evidence_doc); cleanup(&w); bc_json_free(&source);
    return w.status;
}
static bool canonical_equal(Water *w, BcCanonicalProfile mode, yyjson_val *a, yyjson_val *b) {
    BcString left = {0}, right = {0};
    if (step(w)) w->status = bc_canonical_encode(w->a, mode, a, NULL, &left, w->error);
    if (w->status == BC_OK) w->status = bc_canonical_encode(w->a, mode, b, NULL, &right, w->error);
    bool okay = w->status == BC_OK && left.len == right.len && !memcmp(left.data, right.data, left.len);
    bc_string_free(&left); bc_string_free(&right);
    return okay;
}
BcStatus bc_water_cycle_prepared_validate(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *value,
    const BcWaterCycleLimits *limits, BcError *error) {
    Water w = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_water_cycle_limits()};
    if (!a || !schemas || !value) return bc_error(error, BC_INVALID_INPUT, "WATER_CYCLE_ARGUMENT", "", "Exact prepared source model is required");
    w.status = bc_schema_validate(schemas, "water_cycle_rt", "PreparedModel", value, error);
    yyjson_val *source = f(value, "source_artifact"), *root = f(value, "root_evidence");
    BcWaterCycleContext c = {.id = s(f(value, "id")), .workspace_id = s(f(value, "workspace_id")), .project_id = s(f(value, "project_id")),
        .created_at = s(f(value, "created_at")), .created_by = s(f(value, "created_by")), .project_revision = f(value, "context_project"),
        .profile = f(value, "profile"), .policy = f(value, "policy"), .building_description = f(value, "building_description"),
        .factors = f(value, "factor_records"), .support_evidence = f(value, "support_evidence"),
        .source = {s(f(source, "artifact_id")), s(f(source, "sha256")), s(f(source, "media_type")), s(f(source, "redistribution")), byte_count(f(source, "byte_length"))}};
    BcJson expected = {0};
    if (w.status == BC_OK) w.status = bc_water_cycle_prepare(a, schemas, bc_json_string(f(root, "source_text")), &c, limits, &expected, error);
    if (w.status == BC_OK && !canonical_equal(&w, BC_CANONICAL_BASE, value, yyjson_doc_get_root(expected.doc)))
        (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_PREPARATION_MISMATCH", "Prepared model differs from the original source native rebuild");
    bc_json_free(&expected);
    return w.status;
}
static BcStatus shared_step(void *context, BcError *error) {
    Water *w = context; (void)error; (void)step(w); return w->status;
}
static yyjson_val *resource_array(yyjson_val *resource, const char *name) { return f(f(resource, "payload"), name); }
static yyjson_val *water_input(Water *w, yyjson_val *bundle, yyjson_val *id) {
    yyjson_val *found = NULL, *resource; yyjson_arr_iter resources = yyjson_arr_iter_with(f(bundle, "resource_revisions"));
    while ((resource = yyjson_arr_iter_next(&resources)) && step(w)) {
        yyjson_arr_iter values = yyjson_arr_iter_with(resource_array(resource, "water_inputs")); yyjson_val *v;
        while ((v = yyjson_arr_iter_next(&values)) && step(w)) if (same(f(v, "id"), id)) {
            if (found) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_INPUT_AMBIGUOUS", "Water input identity is duplicated");
            found = v;
        }
    }
    if (!found) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_INPUT_REQUIRED", "Selected water input is absent");
    return found;
}
static bool water_owner(yyjson_val *owner) {
    return is(f(f(owner, "owner"), "namespace"), "extension") &&
        is(f(f(f(owner, "owner"), "target"), "definition"), "WaterInputExtension");
}
static bool contains_marker(yyjson_val *evidence_value) {
    if (!is(f(f(evidence_value, "locator"), "kind"), "json") || !is(f(f(evidence_value, "locator"), "pointer"), "")) return false;
    return strstr(s(f(evidence_value, "supported_claim")), WC_CLAIM_KIND) != NULL ||
           strstr(s(f(evidence_value, "source_text")), WC_SOURCE_KIND) != NULL;
}
static void add_record(Water *w, yyjson_mut_val *values, yyjson_val *record) {
    yyjson_mut_arr_iter it = yyjson_mut_arr_iter_with(values); yyjson_mut_val *old;
    while ((old = yyjson_mut_arr_iter_next(&it)) && step(w))
        if (yyjson_mut_equals_str(yyjson_mut_obj_get(old, "id"), s(f(record, "id")))) {
            yyjson_doc *doc = immutable(w, old);
            if (doc && !canonical_equal(w, BC_CANONICAL_BASE, yyjson_doc_get_root(doc), record))
                (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_RECORD_AMBIGUOUS", "Frozen record identity has conflicting contents");
            yyjson_doc_free(doc); return;
        }
    append(w, values, copy(w, record));
}
static void gather(Water *w, yyjson_val *bundle, yyjson_mut_val *evidence_values, yyjson_mut_val *reviews,
    yyjson_mut_val *factors) {
    yyjson_val *base = f(bundle, "base_bundle"), *v;
    yyjson_arr_iter ev = yyjson_arr_iter_with(f(base, "evidence"));
    while ((v = yyjson_arr_iter_next(&ev)) && step(w)) add_record(w, evidence_values, v);
    yyjson_arr_iter rv = yyjson_arr_iter_with(f(base, "review_decisions"));
    while ((v = yyjson_arr_iter_next(&rv)) && step(w)) add_record(w, reviews, v);
    yyjson_arr_iter supports = yyjson_arr_iter_with(f(bundle, "base_support_records"));
    while ((v = yyjson_arr_iter_next(&supports)) && step(w)) {
        if (is(f(v, "definition"), "Evidence")) add_record(w, evidence_values, f(v, "record"));
        if (is(f(v, "definition"), "ReviewDecision")) add_record(w, reviews, f(v, "record"));
    }
    yyjson_arr_iter resources = yyjson_arr_iter_with(f(bundle, "resource_revisions"));
    while ((v = yyjson_arr_iter_next(&resources)) && step(w)) {
        yyjson_arr_iter values = yyjson_arr_iter_with(resource_array(v, "factors")); yyjson_val *factor_value;
        while ((factor_value = yyjson_arr_iter_next(&values)) && step(w)) append(w, factors, copy(w, factor_value));
    }
}
static yyjson_val *record_by_id(Water *w, yyjson_val *records, yyjson_val *id) {
    yyjson_val *found = NULL, *v; yyjson_arr_iter it = yyjson_arr_iter_with(records);
    while ((v = yyjson_arr_iter_next(&it)) && step(w)) if (same(f(v, "id"), id)) {
        if (found && !same(found, v)) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_RECORD_AMBIGUOUS", "Frozen record is ambiguous");
        found = v;
    }
    return found;
}
static yyjson_val *proof_for_input(Water *w, yyjson_val *input, yyjson_val *evidence_values, bool required) {
    yyjson_val *proof = NULL, *ref; yyjson_arr_iter it = yyjson_arr_iter_with(f(input, "evidence_refs"));
    while ((ref = yyjson_arr_iter_next(&it)) && step(w)) {
        yyjson_val *candidate = record_by_id(w, evidence_values, f(f(ref, "revision"), "id"));
        if (!candidate || !contains_marker(candidate)) continue;
        char hash[65];
        if (digest(w, BC_CANONICAL_BASE, candidate, "record", hash) &&
            (!is(f(f(ref, "revision"), "content_hash"), hash) || !is(f(candidate, "content_hash"), hash)))
            (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_WITNESS_MISMATCH", "Selected water proof hash differs");
        if (proof && !same(proof, candidate)) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_WITNESS_AMBIGUOUS", "One water input cannot select multiple different source graphs");
        proof = candidate;
    }
    if (required && !proof) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_WITNESS_REQUIRED", "Every selected water owner requires its exact original root Evidence");
    return proof;
}
static bool evidence_review(Water *w, yyjson_val *value, yyjson_val *reviews) {
    size_t count = 0; yyjson_val *review, *accepted = NULL; yyjson_arr_iter it = yyjson_arr_iter_with(reviews);
    while ((review = yyjson_arr_iter_next(&it)) && step(w)) {
        if (!is(f(review, "subject_type"), "evidence_anchor") || !same(f(review, "subject_id"), f(value, "id"))) continue;
        count++; accepted = review;
    }
    char hash[65];
    if (digest(w, BC_CANONICAL_BASE, value, "record", hash) && (count != 1 || !is(f(accepted, "decision"), "accepted") ||
        !is(f(accepted, "approval_scope"), "evidence_anchor") || !is(f(accepted, "subject_content_hash"), hash) ||
        !is(f(accepted, "interpreted_value_hash"), hash) || !same(f(f(accepted, "subject_revision"), "id"), f(value, "id")) ||
        !is(f(f(accepted, "subject_revision"), "content_hash"), hash) || yyjson_arr_size(f(accepted, "dependency_hashes")) != 1 ||
        !same(yyjson_arr_get(f(accepted, "dependency_hashes"), 0), f(value, "source_content_hash")) ||
        !same(f(accepted, "workspace_id"), f(value, "workspace_id"))))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_EVIDENCE_UNREVIEWED", "Exact captured ordinary source Evidence review is required");
    if (w->status == BC_OK) w->status = bc_schema_validate(w->schemas, "base", "ReviewDecision", accepted, w->error);
    return w->status == BC_OK;
}
static bool claim(Water *w, yyjson_val *value, yyjson_val *bundle) {
    BcStringView raw = bc_json_string(f(value, "supported_claim")); BcJson parsed = {0};
    BcJsonLimits limits = bc_json_limits(); limits.max_bytes = 2048; limits.max_depth = 8; limits.max_nodes = 64;
    if (step(w)) w->status = bc_json_parse(w->a, raw.data, raw.len, &limits, &parsed, w->error);
    yyjson_val *v = yyjson_doc_get_root(parsed.doc), *profile = f(f(bundle, "base_bundle"), "methodology_profile"), *policy = f(bundle, "policy");
    if (w->status == BC_OK) (void)json_keys(w, v, 0);
    if (w->status == BC_OK && (!yyjson_is_obj(v) || yyjson_obj_size(v) != 4 || !is(f(v, "kind"), WC_CLAIM_KIND) ||
        !same(f(v, "project_id"), f(bundle, "project_id")) ||
        !same(f(f(v, "profile_revision"), "id"), f(profile, "id")) || !same(f(f(v, "profile_revision"), "content_hash"), f(profile, "content_hash")) ||
        !same(f(f(v, "policy_revision"), "id"), f(policy, "id")) || !same(f(f(v, "policy_revision"), "content_hash"), f(policy, "content_hash"))))
        (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_CONTEXT_MISMATCH", "Reviewed source interpretation is pinned to another project/profile/policy");
    bc_json_free(&parsed);
    return w->status == BC_OK;
}
static bool projection_equal(Water *w, yyjson_val *actual, yyjson_val *expected) {
    if (!is(f(actual, "review_state"), "accepted")) return false;
    yyjson_mut_val *candidate = copy(w, actual);
    if (w->status == BC_OK) {
        yyjson_mut_obj_remove_key(candidate, "review_state");
        put(w, candidate, "review_state", text(w, "candidate"));
    }
    yyjson_doc *d = immutable(w, candidate);
    bool okay = d && canonical_equal(w, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(d), expected);
    yyjson_doc_free(d);
    return okay;
}
static bool selected_projection(Water *w, yyjson_val *bundle, yyjson_val *expected) {
    yyjson_val *v; yyjson_arr_iter it = yyjson_arr_iter_with(expected);
    while ((v = yyjson_arr_iter_next(&it)) && step(w)) {
        size_t count = 0; yyjson_arr_iter owners = yyjson_arr_iter_with(f(f(bundle, "calculation_plan"), "process_owners")); yyjson_val *owner;
        while ((owner = yyjson_arr_iter_next(&owners)) && step(w))
            if (water_owner(owner) && same(f(f(f(owner, "owner"), "target"), "id"), f(v, "id"))) count++;
        yyjson_val *actual = water_input(w, bundle, f(v, "id"));
        if (w->status == BC_OK && (count != 1 || !actual || !projection_equal(w, actual, v)))
            (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_OWNER_PROJECTION_MISMATCH", "Each generated external/outfall owner must be selected once with its exact reviewed source projection");
    }
    return w->status == BC_OK;
}
static bool no_foreign_owner(Water *w, yyjson_val *bundle, yyjson_val *proof, yyjson_val *expected, yyjson_val *evidence_values) {
    yyjson_arr_iter owners = yyjson_arr_iter_with(f(f(bundle, "calculation_plan"), "process_owners")); yyjson_val *owner;
    while ((owner = yyjson_arr_iter_next(&owners)) && step(w)) {
        if (!water_owner(owner)) continue;
        yyjson_val *id = f(f(f(owner, "owner"), "target"), "id"), *input = water_input(w, bundle, id);
        yyjson_val *source_proof = input ? proof_for_input(w, input, evidence_values, true) : NULL;
        if (!same(source_proof, proof)) continue;
        if (!record_by_id(w, expected, id)) (void)bad(w, BC_INVALID_INPUT, "WATER_CYCLE_INTERNAL_OWNER_FORBIDDEN", "Internal transfer or foreign water row cannot become another external supply owner");
    }
    return w->status == BC_OK;
}
static bool independent(Water *w, yyjson_val *views) {
    for (size_t i = 0; i < yyjson_arr_size(views) && step(w); ++i) {
        yyjson_val *a = yyjson_arr_get(views, i), *ports_a = f(a, "ports");
        for (size_t j = 0; j < i && step(w); ++j) {
            yyjson_val *b = yyjson_arr_get(views, j), *ports_b = f(b, "ports");
            if (!overlaps(f(a, "interval"), f(b, "interval"))) continue;
            for (size_t x = 0; x < yyjson_arr_size(ports_a) && step(w); ++x)
                for (size_t y = 0; y < yyjson_arr_size(ports_b) && step(w); ++y) {
                    yyjson_val *pa = yyjson_arr_get(ports_a, x), *pb = yyjson_arr_get(ports_b, y);
                    if (same(f(pa, "role"), f(pb, "role")) && same(f(pa, "physical_boundary_id"), f(pb, "physical_boundary_id")))
                        (void)bad(w, BC_CONFLICT, "WATER_CYCLE_DUPLICATE_EXTERNAL_OWNER", "One explicit physical origin/outfall cannot own overlapping external accounting in two selected bindings");
                }
        }
    }
    return w->status == BC_OK;
}
BcStatus bc_water_cycle_validate_bundle(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *bundle,
    const BcWaterCycleLimits *limits, BcJson *out, BcError *error) {
    if (out) *out = (BcJson){0};
    if (!a || !schemas || !bundle) return bc_error(error, BC_INVALID_INPUT, "WATER_CYCLE_ARGUMENT", "", "Exact frozen EXT bundle is required");
    Water w = {.a = a, .schemas = schemas, .error = error, .limits = limits ? *limits : bc_water_cycle_limits()};
    yyjson_val *base = f(bundle, "base_bundle"), *profile = f(base, "methodology_profile");
    bool opted_in = profile_rule(&w, profile, false), has_water = false;
    yyjson_arr_iter owners = yyjson_arr_iter_with(f(f(bundle, "calculation_plan"), "process_owners")); yyjson_val *owner;
    while ((owner = yyjson_arr_iter_next(&owners)) && step(&w)) if (water_owner(owner)) has_water = true;
    if (w.status != BC_OK || !has_water) return w.status;
    /* Legacy inputs with no registered source witness retain their byte recipe.
     * Inspect only selected water evidence; unrelated stored context is not a
     * reason to activate a new numeric rule. */
    if (!opted_in) {
        bool seen = false;
        for (size_t k = 0; k < 2 && step(&w); ++k) {
            yyjson_arr_iter supports = yyjson_arr_iter_with(f(k ? bundle : base, k ? "base_support_records" : "evidence")); yyjson_val *support;
            while ((support = yyjson_arr_iter_next(&supports)) && step(&w)) {
                yyjson_val *source_evidence = k ? f(support, "record") : support;
                if ((k && !is(f(support, "definition"), "Evidence")) || !contains_marker(source_evidence)) continue;
                yyjson_arr_iter selected = yyjson_arr_iter_with(f(f(bundle, "calculation_plan"), "process_owners")); yyjson_val *o;
                while ((o = yyjson_arr_iter_next(&selected)) && step(&w)) if (water_owner(o)) {
                    yyjson_val *v = water_input(&w, bundle, f(f(f(o, "owner"), "target"), "id"));
                    yyjson_arr_iter refs = yyjson_arr_iter_with(f(v, "evidence_refs")); yyjson_val *ref;
                    while ((ref = yyjson_arr_iter_next(&refs)) && step(&w)) if (same(f(f(ref, "revision"), "id"), f(source_evidence, "id"))) seen = true;
                }
            }
        }
        if (seen) (void)bad(&w, BC_CAPABILITY_UNAVAILABLE, "WATER_CYCLE_PROFILE_REQUIRED", "Registered water source witness requires its exact opt-in profile");
        return w.status;
    }
    if (w.status == BC_OK) w.status = bc_schema_validate(schemas, "base", "MethodologyProfileRevision", profile, error);
    if (w.status == BC_OK) w.status = bc_schema_validate(schemas, "whole_life", "ExtensionPolicy", f(bundle, "policy"), error);
    char profile_hash[65], policy_hash[65];
    if (digest(&w, BC_CANONICAL_BASE, profile, "record", profile_hash) && !is(f(profile, "content_hash"), profile_hash))
        (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_PROFILE_PIN_MISMATCH", "Profile seal differs");
    if (digest(&w, BC_CANONICAL_WHOLE_LIFE, f(bundle, "policy"), "record", policy_hash) && !is(f(f(bundle, "policy"), "content_hash"), policy_hash))
        (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_POLICY_PIN_MISMATCH", "Policy seal differs");
    yyjson_val *profile_ref = f(f(bundle, "policy"), "base_methodology_profile_ref");
    if (w.status == BC_OK && (!is(f(profile_ref, "id"), s(f(profile, "id"))) || !is(f(profile_ref, "content_hash"), profile_hash)))
        (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_CONTEXT_MISMATCH", "Frozen policy does not pin the exact water-cycle profile");
    (void)start(&w);
    yyjson_mut_val *all_evidence = array(&w), *all_reviews = array(&w), *all_factors = array(&w), *views = array(&w);
    gather(&w, bundle, all_evidence, all_reviews, all_factors);
    yyjson_doc *ev_doc = immutable(&w, all_evidence), *rv_doc = immutable(&w, all_reviews), *factor_doc = immutable(&w, all_factors);
    yyjson_val *evidence_values = yyjson_doc_get_root(ev_doc), *reviews = yyjson_doc_get_root(rv_doc), *factors = yyjson_doc_get_root(factor_doc);
    yyjson_val *roots[BC_WATER_CYCLE_MODELS] = {0}; size_t count = 0, source_bytes = 0;
    owners = yyjson_arr_iter_with(f(f(bundle, "calculation_plan"), "process_owners"));
    while ((owner = yyjson_arr_iter_next(&owners)) && step(&w)) {
        if (!water_owner(owner)) continue;
        yyjson_val *input = water_input(&w, bundle, f(f(f(owner, "owner"), "target"), "id"));
        yyjson_val *root = input ? proof_for_input(&w, input, evidence_values, true) : NULL;
        bool known = false;
        for (size_t i = 0; i < count && step(&w); ++i) if (same(roots[i], root)) known = true;
        if (!root || known || w.status != BC_OK) continue;
        if (count >= BC_WATER_CYCLE_MODELS) { (void)bad(&w, BC_RESOURCE_LIMIT, "WATER_CYCLE_MODEL_LIMIT", "Too many selected water source models"); break; }
        roots[count++] = root;
        if (!same(f(root, "workspace_id"), f(bundle, "workspace_id")))
            (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_CONTEXT_MISMATCH", "Original source Evidence belongs to another workspace");
        (void)evidence_review(&w, root, reviews); (void)claim(&w, root, bundle);
        BcStringView raw = bc_json_string(f(root, "source_text"));
        source_bytes += raw.len;
        if (raw.len > BC_WATER_CYCLE_SOURCE_BYTES || source_bytes > BC_WATER_CYCLE_TOTAL_SOURCE_BYTES)
            (void)bad(&w, BC_RESOURCE_LIMIT, "WATER_CYCLE_SOURCE_BYTE_LIMIT", "Selected original water documents exceed their explicit total byte bound");
        char hash[65]; if (w.status == BC_OK) w.status = bc_sha256(raw.data, raw.len, hash, error);
        if (w.status == BC_OK && !is(f(root, "source_content_hash"), hash))
            (void)bad(&w, BC_INVALID_INPUT, "WATER_CYCLE_SOURCE_HASH_MISMATCH", "Frozen root Evidence does not preserve exact original bytes");
        BcJson document = {0}; BcJsonLimits jl = bc_json_limits(); jl.max_bytes = BC_WATER_CYCLE_SOURCE_BYTES; jl.max_depth = 32; jl.max_nodes = 100000;
        if (w.status == BC_OK) w.status = bc_json_parse(a, raw.data, raw.len, &jl, &document, error);
        if (w.status == BC_OK) w.status = bc_schema_validate(schemas, "water_cycle_rt", "SourceDocument", yyjson_doc_get_root(document.doc), error);
        BcWaterCycleContext c = {.id = s(f(root, "id")), .workspace_id = s(f(bundle, "workspace_id")), .project_id = s(f(bundle, "project_id")),
            .created_at = s(f(root, "created_at")), .created_by = s(f(root, "created_by")), .project_revision = f(base, "project_revision"),
            .profile = profile, .policy = f(bundle, "policy"), .factors = factors, .support_evidence = evidence_values,
            .source = {s(f(root, "source_document_id")), s(f(root, "source_content_hash")), "application/json", "unknown", raw.len}};
        Water child = {.a = a, .schemas = schemas, .error = error, .context = &c, .source = yyjson_doc_get_root(document.doc),
            .status = w.status, .limits = {.max_operations = w.limits.max_operations, .stop = w.limits.stop, .step = shared_step, .step_context = &w}};
        if (child.status == BC_OK) (void)json_keys(&child, child.source, 0);
        if (child.status == BC_OK) (void)start(&child);
        if (child.status == BC_OK) (void)graph(&child);
        yyjson_mut_val *expected = inputs(&child, root), *view_value = attribution(&child);
        yyjson_doc *expected_doc = immutable(&child, expected), *view_doc = immutable(&child, view_value), *used_doc = immutable(&child, child.used_evidence);
        if (w.status == BC_OK) w.status = child.status;
        if (w.status == BC_OK) {
            yyjson_arr_iter sources = yyjson_arr_iter_with(yyjson_doc_get_root(used_doc)); yyjson_val *source;
            while ((source = yyjson_arr_iter_next(&sources)) && step(&w)) (void)evidence_review(&w, source, reviews);
            (void)selected_projection(&w, bundle, yyjson_doc_get_root(expected_doc));
            (void)no_foreign_owner(&w, bundle, root, yyjson_doc_get_root(expected_doc), evidence_values);
            if (w.status == BC_OK) w.status = bc_schema_validate(schemas, "water_cycle_rt", "AttributionView", yyjson_doc_get_root(view_doc), error);
            if (w.status == BC_OK) append(&w, views, copy(&w, yyjson_doc_get_root(view_doc)));
        }
        yyjson_doc_free(expected_doc); yyjson_doc_free(view_doc); yyjson_doc_free(used_doc); cleanup(&child); bc_json_free(&document);
    }
    yyjson_doc *view_array = immutable(&w, views);
    if (w.status == BC_OK) (void)independent(&w, yyjson_doc_get_root(view_array));
    if (w.status == BC_OK && out) *out = (BcJson){view_array, a}; else yyjson_doc_free(view_array);
    yyjson_doc_free(ev_doc); yyjson_doc_free(rv_doc); yyjson_doc_free(factor_doc); cleanup(&w);
    return w.status;
}
