#include "mapping_context.h"
#include "bc/canonical.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const BcScenarioRecord *record; size_t ordinal; } Entry;
typedef struct {
    BcAllocator *allocator;
    const BcScenarioSources *sources;
    BcMappingLimits limits;
    Entry *index;
    bool *factors, *prospective, *target_products, *owned_products, *quantities;
    const char **variants; size_t variant_count;
    bool selecting_prospective;
    size_t checks;
    BcStatus status;
    BcError *error;
} Selection;
static yyjson_val *field(yyjson_val *v, const char *key) { return yyjson_obj_get(v, key); }
static const char *string(yyjson_val *v) { const char *s = yyjson_get_str(v); return s ? s : ""; }
static BcStatus fail(Selection *s, const char *code) {
    if (s->status == BC_OK) s->status = bc_error(s->error, BC_INVALID_INPUT, code, "records",
        "Mapping factor membership requires the exact Scenario source containers and record pins");
    return s->status;
}
static bool step(Selection *s) {
    if (s->status != BC_OK) return false;
    if (s->limits.cancelled && s->limits.cancelled(s->limits.cancellation_context)) {
        s->status = bc_error(s->error, BC_CANCELLED, "MAPPING_CANCELLED", "", "Mapping source selection cancelled");
        return false;
    }
    if (s->checks++ >= s->limits.max_reference_checks) {
        s->status = bc_error(s->error, BC_RESOURCE_LIMIT, "MAPPING_REFERENCE_LIMIT", "", "Mapping source selection budget exceeded");
        return false;
    }
    return true;
}
static int order(const void *left, const void *right) {
    const Entry *a = left, *b = right;
    int n = strcmp(a->record->definition, b->record->definition);
    return n ? n : strcmp(string(field(a->record->value, "id")), string(field(b->record->value, "id")));
}
static const Entry *lookup(Selection *s, const char *kind, const char *id) {
    size_t low = 0, high = s->sources->record_count;
    while (low < high && step(s)) {
        size_t mid = low + (high - low) / 2; const Entry *e = &s->index[mid];
        int cmp = strcmp(e->record->definition, kind);
        if (!cmp) cmp = strcmp(string(field(e->record->value, "id")), id);
        if (cmp < 0) low = mid + 1; else high = mid;
    }
    if (s->status != BC_OK) return NULL;
    if (low == s->sources->record_count || strcmp(s->index[low].record->definition, kind) ||
        strcmp(string(field(s->index[low].record->value, "id")), id)) {
        (void)fail(s, "MAPPING_SELECTED_SOURCE_MISSING"); return NULL;
    }
    return &s->index[low];
}
static const Entry *find(Selection *s, const char *kind, yyjson_val *pin) {
    const Entry *entry = lookup(s, kind, string(field(pin, "id")));
    if (!entry) return NULL;
    if (!bc_json_equal(field(pin, "content_hash"), field(entry->record->value, "content_hash"))) {
        (void)fail(s, "MAPPING_SELECTED_SOURCE_PIN"); return NULL;
    }
    return entry;
}
static void factor(Selection *s, yyjson_val *pin, bool embedded) {
    const Entry *entry = find(s, "ImpactObservation", pin);
    if (!entry) return;
    if (embedded) {
        /* The source loader has sealed the standalone record. The embedded
         * catalogue copy must seal to the same exact BASE content, whose
         * designated sets may have a different serialization order. */
        char hash[65];
        s->status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, pin,
            "record", hash, s->error);
        if (s->status != BC_OK) return;
        if (strcmp(hash, string(field(pin, "content_hash")))) {
            (void)fail(s, "MAPPING_SELECTED_SOURCE_CONTENT"); return;
        }
    }
    (s->selecting_prospective ? s->prospective : s->factors)[entry->ordinal] = true;
}
static int pin_order(const void *left, const void *right) {
    yyjson_val *const *a = left, *const *b = right;
    return strcmp(string(field(*a, "id")), string(field(*b, "id")));
}
static void section(Selection *s, yyjson_val *value, const char *kind) {
    yyjson_val *refs = field(value, "record_refs"); size_t n = yyjson_arr_size(refs), bytes = 0;
    if (n > s->limits.max_records || !bc_size_multiply(n, sizeof(yyjson_val *), &bytes)) {
        s->status = bc_error(s->error, BC_RESOURCE_LIMIT, "MAPPING_RECORD_LIMIT", "sections", "Selected factor section exceeds its bound"); return;
    }
    BcStringView declared = bc_json_number(field(value, "record_count")); char digits[32];
    (void)snprintf(digits, sizeof(digits), "%zu", n);
    if (declared.len != strlen(digits) || memcmp(declared.data, digits, declared.len)) {
        (void)fail(s, "DATASET_SECTION_COUNT_MISMATCH"); return;
    }
    yyjson_val **pins = bc_alloc(s->allocator, bytes ? bytes : 1);
    if (!pins) { s->status = bc_error(s->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed"); return; }
    yyjson_arr_iter it = yyjson_arr_iter_with(refs); yyjson_val *pin; size_t used = 0;
    while ((pin = yyjson_arr_iter_next(&it)) && step(s)) pins[used++] = pin;
    if (s->status == BC_OK) qsort(pins, used, sizeof(*pins), pin_order);
    yyjson_mut_doc *doc = s->status == BC_OK ? yyjson_mut_doc_new(NULL) : NULL;
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL, *array = doc ? yyjson_mut_arr(doc) : NULL;
    if (s->status == BC_OK && (!root || !array)) s->status = bc_error(s->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed");
    for (size_t i = 0; i < used && step(s); i++) {
        if (i && !strcmp(string(field(pins[i - 1], "id")), string(field(pins[i], "id")))) {
            (void)fail(s, "MAPPING_SELECTED_SOURCE_AMBIGUOUS"); break;
        }
        if (!yyjson_mut_arr_append(array, yyjson_val_mut_copy(doc, pins[i])))
            s->status = bc_error(s->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed");
    }
    size_t length = 0; char *raw = NULL; BcJson frozen = {0};
    if (s->status == BC_OK && !yyjson_mut_obj_add_val(doc, root, "records", array))
        s->status = bc_error(s->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed");
    if (s->status == BC_OK) { yyjson_mut_doc_set_root(doc, root); raw = yyjson_mut_write(doc, 0, &length); }
    if (s->status == BC_OK && !raw) s->status = bc_error(s->error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed");
    if (s->status == BC_OK) s->status = bc_calculation_private_parse(s->allocator, raw, length, &frozen, s->error);
    char hash[65] = {0};
    if (s->status == BC_OK) s->status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, yyjson_doc_get_root(frozen.doc), "record", hash, s->error);
    if (s->status == BC_OK && strcmp(hash, string(field(value, "section_hash")))) (void)fail(s, "DATASET_SECTION_HASH_MISMATCH");
    for (size_t i = 0; i < used && step(s); i++) {
        if (!strcmp(kind, "ImpactObservation")) factor(s, pins[i], false);
        else { const Entry *entry = find(s, kind, pins[i]);
            if (entry && s->target_products[entry->ordinal]) s->owned_products[entry->ordinal] = true;
        }
    }
    free(raw); yyjson_mut_doc_free(doc); bc_json_free(&frozen); bc_free(s->allocator, pins);
}
static int string_order(const void *left, const void *right) {
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}
static bool target_variant(Selection *s, yyjson_val *factor_value) {
    const char *id = string(field(factor_value, "product_variant_id"));
    size_t low = 0, high = s->variant_count;
    while (low < high && step(s)) { size_t mid = low + (high - low) / 2;
        if (strcmp(s->variants[mid], id) < 0) low = mid + 1; else high = mid;
    }
    return low < s->variant_count && !strcmp(s->variants[low], id);
}
static void target_product(Selection *s, yyjson_val *pin) {
    const Entry *entry = find(s, "ProductRevision", pin);
    if (!entry || s->target_products[entry->ordinal]) return;
    s->target_products[entry->ordinal] = true;
    s->variants[s->variant_count++] = string(field(entry->record->value, "product_variant_id"));
}
static void catalog(Selection *s, yyjson_val *value) {
    yyjson_val *payload = field(value, "payload"); yyjson_val *record;
    if (s->selecting_prospective) {
        yyjson_arr_iter products = yyjson_arr_iter_with(field(payload, "products"));
        while ((record = yyjson_arr_iter_next(&products)) && step(s)) {
            const Entry *entry = find(s, "ProductRevision", record); char hash[65];
            if (!entry) break;
            s->status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, record, "record", hash, s->error);
            if (s->status != BC_OK) break;
            if (strcmp(hash, string(field(record, "content_hash")))) { (void)fail(s, "MAPPING_SELECTED_SOURCE_CONTENT"); break; }
            if (s->target_products[entry->ordinal]) s->owned_products[entry->ordinal] = true;
        }
    }
    yyjson_arr_iter impacts = yyjson_arr_iter_with(field(payload, "impacts"));
    while ((record = yyjson_arr_iter_next(&impacts)) && step(s)) factor(s, record, true);
}
/* Graph reachability includes old mapping-review dependencies. Only exact
 * scenario-selected quantity choices participate in a new mapping evaluation;
 * historical choices remain resolvable in the graph, not effective candidates. */
static void quantity_selection(Selection *s, yyjson_val *value, bool embedded, bool replace) {
    const Entry *entry = find(s, "QuantitySelection", value);
    if (!entry) return;
    if (embedded) {
        char hash[65];
        s->status = bc_canonical_digest(s->allocator, BC_CANONICAL_BASE, value, "record", hash, s->error);
        if (s->status != BC_OK) return;
        if (strcmp(hash, string(field(value, "content_hash")))) {
            (void)fail(s, "MAPPING_SELECTED_SOURCE_CONTENT"); return;
        }
    }
    yyjson_val *material = field(entry->record->value, "material_use_id");
    for (size_t i = 0; i < s->sources->record_count && step(s); ++i) {
        if (!s->quantities[i] || i == entry->ordinal ||
            !bc_json_equal(field(s->sources->records[i].value, "material_use_id"), material)) continue;
        if (!replace) { (void)fail(s, "MAPPING_SELECTED_SOURCE_AMBIGUOUS"); return; }
        s->quantities[i] = false;
    }
    s->quantities[entry->ordinal] = true;
}
static void quantity_lineage(Selection *s) {
    yyjson_val *lineage[64], *current = s->sources->scenario_revision;
    size_t count = 0;
    while (current && step(s)) {
        if (count == 64) { (void)fail(s, "MAPPING_SCENARIO_ANCESTRY_LIMIT"); return; }
        for (size_t i = 0; i < count; ++i)
            if (bc_json_equal(field(lineage[i], "id"), field(current, "id"))) {
                (void)fail(s, "MAPPING_SCENARIO_CYCLE"); return;
            }
        lineage[count++] = current;
        yyjson_val *parent = field(current, "parent_revision");
        if (!yyjson_is_obj(parent)) break;
        const Entry *entry = find(s, "ScenarioRevision", parent);
        current = entry ? entry->record->value : NULL;
    }
    while (count && step(s)) {
        yyjson_val *changes = field(lineage[--count], "changes");
        for (size_t i = 0; i < yyjson_arr_size(changes) && step(s); ++i) {
            yyjson_val *change = yyjson_arr_get(changes, i);
            if (strcmp(string(field(change, "type")), "quantity_override")) continue;
            for (size_t j = 0; j < i && step(s); ++j) {
                yyjson_val *earlier = yyjson_arr_get(changes, j);
                if (!strcmp(string(field(earlier, "type")), "quantity_override") &&
                    bc_json_equal(field(earlier, "subject_id"), field(change, "subject_id"))) {
                    (void)fail(s, "MAPPING_SELECTED_SOURCE_AMBIGUOUS"); return;
                }
            }
            yyjson_val *after = field(change, "new_value"), *pin = field(after, "quantity_selection_revision");
            const Entry *selection = find(s, "QuantitySelection", pin);
            const Entry *quantity = find(s, "QuantityObservation", field(after, "quantity_observation_revision"));
            if (!selection || !quantity) return;
            if (!bc_json_equal(field(selection->record->value, "material_use_id"), field(change, "subject_id")) ||
                !bc_json_equal(field(selection->record->value, "quantity_observation_id"), field(quantity->record->value, "id"))) {
                (void)fail(s, "MAPPING_SELECTED_SOURCE_SCOPE"); return;
            }
            quantity_selection(s, pin, false, true);
        }
    }
}
static void resource(Selection *s, yyjson_val *ref) {
    const Entry *entry = find(s, "RevisionedResource", field(ref, "revision")); if (!entry) return;
    yyjson_val *value = entry->record->value;
    if (!bc_json_equal(field(ref, "resource_type"), field(value, "resource_type")) ||
        !bc_json_equal(field(value, "project_id"), field(s->sources->project_revision, "project_id"))) {
        (void)fail(s, "MAPPING_SELECTED_SOURCE_SCOPE"); return;
    }
    if (!strcmp(string(field(value, "resource_type")), "manual_catalog")) catalog(s, value);
    if (!s->selecting_prospective && !strcmp(string(field(value, "resource_type")), "quantity_selections")) {
        yyjson_arr_iter choices = yyjson_arr_iter_with(field(field(value, "payload"), "selections"));
        yyjson_val *choice;
        while ((choice = yyjson_arr_iter_next(&choices)) && step(s)) quantity_selection(s, choice, true, false);
    }
}
static void dataset(Selection *s, yyjson_val *ref) {
    const Entry *entry = find(s, "DatasetManifest", ref); if (!entry) return;
    yyjson_val *value = entry->record->value;
    if (strcmp(string(field(value, "state")), "accepted") ||
        !bc_json_equal(field(value, "workspace_id"), field(s->sources->project_revision, "workspace_id"))) {
        (void)fail(s, "MAPPING_SELECTED_SOURCE_SCOPE"); return;
    }
    yyjson_arr_iter sections = yyjson_arr_iter_with(field(value, "sections")); yyjson_val *part;
    while ((part = yyjson_arr_iter_next(&sections)) && step(s)) {
        if (!strcmp(string(field(part, "kind")), "impact")) section(s, part, "ImpactObservation");
        else if (s->selecting_prospective && !strcmp(string(field(part, "kind")), "product")) section(s, part, "ProductRevision");
    }
}
BcStatus bc_api_mapping_intent_records(BcAllocator *a, const BcScenarioSources *sources,
    yyjson_val *request, yyjson_val *context, const BcMappingLimits *limits, BcScenarioRecord **out, size_t *count, size_t *checks, BcError *error) {
    if (out) *out = NULL;
    if (count) *count = 0;
    if (checks) *checks = 0;
    if (!a || !sources || !out || !count || !checks || (!sources->records && sources->record_count))
        return bc_error(error, BC_INVALID_INPUT, "MAPPING_ARGUMENT", "", "Mapping source selection arguments are required");
    Selection s = {.allocator=a, .sources=sources, .limits=limits ? *limits : bc_mapping_limits(), .error=error};
    size_t n = sources->record_count, bytes = 0;
    if (n > s.limits.max_records || !bc_size_multiply(n, sizeof(*s.index), &bytes))
        return bc_error(error, BC_RESOURCE_LIMIT, "MAPPING_RECORD_LIMIT", "records", "Mapping source selection exceeds its bound");
    s.index = bc_alloc(a, bytes ? bytes : 1); s.factors = bc_alloc(a, n ? n * sizeof(bool) : 1);
    s.prospective = bc_alloc(a, n ? n * sizeof(bool) : 1);
    s.target_products = bc_alloc(a, n ? n * sizeof(bool) : 1);
    s.owned_products = bc_alloc(a, n ? n * sizeof(bool) : 1);
    s.variants = bc_alloc(a, n ? n * sizeof(*s.variants) : 1);
    s.quantities = bc_alloc(a, n ? n * sizeof(bool) : 1);
    if (!s.index || !s.factors || !s.prospective || !s.target_products || !s.owned_products || !s.variants || !s.quantities) s.status = bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed");
    if (s.quantities) memset(s.quantities, 0, n * sizeof(bool));
    if (s.factors) memset(s.factors, 0, n * sizeof(bool));
    if (s.prospective) memset(s.prospective, 0, n * sizeof(bool));
    if (s.target_products) memset(s.target_products, 0, n * sizeof(bool));
    if (s.owned_products) memset(s.owned_products, 0, n * sizeof(bool));
    for (size_t i = 0; i < n && step(&s); i++) {
        const BcScenarioRecord *record = &sources->records[i];
        if (!record->definition || !yyjson_is_obj(record->value) || yyjson_get_len(field(record->value, "id")) != 36) { (void)fail(&s, "MAPPING_SOURCE_IDENTITY"); break; }
        s.index[i] = (Entry){record, i};
    }
    if (s.status == BC_OK) qsort(s.index, n, sizeof(*s.index), order);
    for (size_t i = 1; i < n && step(&s); i++)
        if (!order(&s.index[i - 1], &s.index[i])) { (void)fail(&s, "MAPPING_SELECTED_SOURCE_AMBIGUOUS"); break; }
    yyjson_arr_iter refs = yyjson_arr_iter_with(field(sources->scenario_revision, "resource_revision_refs")); yyjson_val *ref;
    while ((ref = yyjson_arr_iter_next(&refs)) && step(&s)) resource(&s, ref);
    refs = yyjson_arr_iter_with(field(sources->scenario_revision, "dataset_revision_refs"));
    while ((ref = yyjson_arr_iter_next(&refs)) && step(&s)) dataset(&s, ref);
    if (s.status == BC_OK) quantity_lineage(&s);
    if (context && s.status == BC_OK) {
        yyjson_val *project_pin = field(context, "project_revision");
        if (!bc_json_equal(field(project_pin, "id"), field(sources->project_revision, "id")) ||
            !bc_json_equal(field(project_pin, "content_hash"), field(sources->project_revision, "content_hash")))
            (void)fail(&s, "MAPPING_INTENT_PROJECT_PIN");
        if (field(request, "identity")) target_product(&s, field(request, "proposed_target_revision"));
        else {
            refs = yyjson_arr_iter_with(field(request, "mapping_rule_revision_ids"));
            while ((ref = yyjson_arr_iter_next(&refs)) && step(&s)) {
                const Entry *rule = lookup(&s, "MappingRule", string(ref));
                if (rule) target_product(&s, field(rule->record->value, "target_product_revision"));
            }
        }
        if (s.status == BC_OK) qsort(s.variants, s.variant_count, sizeof(*s.variants), string_order);
        s.selecting_prospective = true;
        refs = yyjson_arr_iter_with(field(context, "resource_revision_refs"));
        while ((ref = yyjson_arr_iter_next(&refs)) && step(&s)) resource(&s, ref);
        refs = yyjson_arr_iter_with(field(context, "dataset_revision_refs"));
        while ((ref = yyjson_arr_iter_next(&refs)) && step(&s)) dataset(&s, ref);
        yyjson_val *identity = field(context, "identity_source");
        if (yyjson_is_obj(identity) && step(&s)) {
            if (strcmp(string(field(identity, "id")), string(field(request, "source_revision_id")))) (void)fail(&s, "MAPPING_INTENT_SOURCE_PIN");
            else if (!strcmp(string(field(identity, "definition")), "DatasetManifest")) dataset(&s, identity);
            else if (!strcmp(string(field(identity, "definition")), "RevisionedResource")) {
                const Entry *entry = find(&s, "RevisionedResource", identity);
                if (entry && !strcmp(string(field(entry->record->value, "resource_type")), "manual_catalog") &&
                    bc_json_equal(field(entry->record->value, "project_id"), field(sources->project_revision, "project_id"))) catalog(&s, entry->record->value);
                else if (entry) (void)fail(&s, "MAPPING_SELECTED_SOURCE_SCOPE");
            } else (void)fail(&s, "MAPPING_INTENT_SOURCE_PIN");
        }
        for (size_t i = 0; i < n && step(&s); i++)
            if (s.target_products[i] && !s.owned_products[i]) (void)fail(&s, "MAPPING_INTENT_PRODUCT_NOT_OWNED");
    }
    BcScenarioRecord *result = NULL;
    if (s.status == BC_OK && !bc_size_multiply(n, sizeof(*result), &bytes)) s.status = BC_RESOURCE_LIMIT;
    if (s.status == BC_OK) { result = bc_alloc(a, bytes ? bytes : 1); if (!result) s.status = bc_error(error, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping source allocation failed"); }
    size_t used = 0;
    for (size_t i = 0; i < n && step(&s); i++)
        if ((strcmp(sources->records[i].definition, "QuantitySelection") || s.quantities[i]) &&
            (strcmp(sources->records[i].definition, "ImpactObservation") ||
            (context && target_variant(&s, sources->records[i].value) ? s.prospective[i] : s.factors[i])))
            result[used++] = sources->records[i];
    if (s.status == BC_OK) { *out = result; *count = used; } else bc_free(a, result);
    *checks = s.checks; bc_free(a, s.index); bc_free(a, s.factors); bc_free(a, s.prospective);
    bc_free(a, s.target_products); bc_free(a, s.owned_products); bc_free(a, s.variants); bc_free(a, s.quantities); return s.status;
}
BcStatus bc_api_mapping_selected_records(BcAllocator *a, const BcScenarioSources *sources,
    const BcMappingLimits *limits, BcScenarioRecord **out, size_t *count, size_t *checks, BcError *error) {
    return bc_api_mapping_intent_records(a, sources, NULL, NULL, limits, out, count, checks, error);
}
