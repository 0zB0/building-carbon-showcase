#include "bc/average_v2_period.h"
#include "bc/average_v2_application.h"
#include "internal.h"

typedef struct {
    const char *a, *b, *c;
    yyjson_val *value;
} PeriodEntry;
typedef struct {
    PeriodEntry *items;
    size_t count;
    size_t *slots;
    size_t capacity;
} PeriodIndex;

static int entry_order(const void *left, const void *right) {
    const PeriodEntry *a = left, *b = right;
    int order = strcmp(a->a, b->a);
    if (!order)
        order = strcmp(a->b, b->b);
    return order ? order : strcmp(a->c, b->c);
}
static void index_allocate(Av2 *w, PeriodIndex *index, size_t count) {
    size_t bytes = 0;
    if (!av2_step(w))
        return;
    if (count > 1280000u || !bc_size_multiply(count, sizeof(*index->items), &bytes)) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite period index exceeds its bound");
        return;
    }
    index->items = bc_alloc(w->a, bytes ? bytes : 1);
    if (!index->items)
        av2_memory(w);
}
static void index_sort(Av2 *w, PeriodIndex *index) {
    if (w->status != BC_OK)
        return;
    qsort(index->items, index->count, sizeof(*index->items), entry_order);
    for (size_t i = 1; i < index->count && av2_step(w); ++i)
        if (!entry_order(&index->items[i - 1], &index->items[i]))
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_OWNER_AMBIGUOUS", "Period source index has duplicate owners");
}
static uint64_t entry_hash(const PeriodEntry *entry) {
    uint64_t hash = UINT64_C(14695981039346656037);
    const char *keys[] = {entry->a, entry->b, entry->c};
    for (size_t i = 0; i < 3; ++i) {
        for (const unsigned char *at = (const unsigned char *)keys[i]; *at; ++at) {
            hash ^= *at;
            hash *= UINT64_C(1099511628211);
        }
        hash ^= UINT64_C(255);
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}
static void index_hash(Av2 *w, PeriodIndex *index) {
    size_t wanted = 0, bytes = 0, capacity = 1;
    if (!bc_size_multiply(index->count, 2, &wanted)) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite period hash capacity overflow");
        return;
    }
    while (capacity < wanted) {
        if (capacity > SIZE_MAX / 2) {
            (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite period hash capacity overflow");
            return;
        }
        capacity *= 2;
    }
    if (!bc_size_multiply(capacity, sizeof(*index->slots), &bytes)) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite period hash bytes overflow");
        return;
    }
    index->slots = bc_alloc(w->a, bytes);
    if (!index->slots) {
        av2_memory(w);
        return;
    }
    memset(index->slots, 0, bytes);
    index->capacity = capacity;
    for (size_t i = 0; i < index->count && av2_step(w); ++i) {
        size_t slot = (size_t)entry_hash(&index->items[i]) & (capacity - 1), probes = 0;
        while (index->slots[slot] && av2_step(w)) {
            if (!entry_order(&index->items[index->slots[slot] - 1], &index->items[i])) {
                (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_OWNER_AMBIGUOUS", "Period source index has duplicate owners");
                break;
            }
            if (++probes >= capacity) {
                (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite period hash probe bound");
                break;
            }
            slot = (slot + 1) & (capacity - 1);
        }
        if (w->status == BC_OK)
            index->slots[slot] = i + 1;
    }
}
static yyjson_val *index_get(Av2 *w, PeriodIndex *index, const char *a, const char *b, const char *c) {
    if (w->status != BC_OK || !index->count)
        return NULL;
    /* The sidecar belongs to this call. Sorted entries still determine output
     * order; full tuple equality, rather than the hash, identifies each owner. */
    if (!index->slots)
        index_hash(w, index);
    if (w->status != BC_OK)
        return NULL;
    PeriodEntry key = {a, b, c, NULL};
    size_t slot = (size_t)entry_hash(&key) & (index->capacity - 1);
    for (size_t probes = 0; probes < index->capacity && av2_step(w); ++probes) {
        size_t n = index->slots[slot];
        if (!n)
            return NULL;
        if (!entry_order(&index->items[n - 1], &key))
            return index->items[n - 1].value;
        slot = (slot + 1) & (index->capacity - 1);
    }
    if (w->status == BC_OK)
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite period hash probe bound");
    return NULL;
}
static void index_array(Av2 *w, PeriodIndex *index, yyjson_val *array,
                        const char *a, const char *b, const char *c) {
    index_allocate(w, index, yyjson_arr_size(array));
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *value;
    while (w->status == BC_OK && (value = yyjson_arr_iter_next(&it)) && av2_step(w))
        if (!c || strcmp(c, "purpose") || ai(af(value, "purpose"), "installed_product"))
            index->items[index->count++] = (PeriodEntry){as(af(value, a)), b ? as(af(value, b)) : "",
                                                        c ? as(af(value, c)) : "", value};
    index_sort(w, index);
}
static void index_records(Av2 *w, PeriodIndex *index, yyjson_val *base) {
    static const char *const names[][2] = {
        {"MaterialUseRevision", "material_uses"}, {"QuantityObservation", "quantity_observations"},
        {"ProductRevision", "product_revisions"}, {"MappingDecision", "mapping_decisions"},
        {"ImpactObservation", "factor_observations"}, {"DeclarationRevision", "declaration_revisions"},
        {"Evidence", "evidence"}, {"RevisionedResource", "resource_revisions"}
    };
    size_t count = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        size_t n = yyjson_arr_size(af(base, names[i][1]));
        if (n > 160000u - count) {
            (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_RECORD_LIMIT", "Period source record limit exceeded");
            return;
        }
        count += n;
    }
    index_allocate(w, index, count);
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        yyjson_arr_iter it = yyjson_arr_iter_with(af(base, names[i][1]));
        yyjson_val *value;
        while (w->status == BC_OK && (value = yyjson_arr_iter_next(&it)) && av2_step(w))
            index->items[index->count++] = (PeriodEntry){names[i][0], as(af(value, "id")), "", value};
    }
    index_sort(w, index);
    /* A shared lifecycle Resource or engineering Evidence is hashed once in
     * this record index, never once again for each of its 10k materials. */
    for (size_t i = 0; i < index->count && av2_step(w); ++i)
        av2_check_seal(w, index->items[i].value);
}
static yyjson_val *record_get(Av2 *w, PeriodIndex *records, const char *kind, yyjson_val *pin) {
    yyjson_val *record = index_get(w, records, kind, as(af(pin, "id")), "");
    if (w->status == BC_OK && (!record || !ap(pin, record)))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_SELECTED_SOURCE", "Actual frozen source differs from the exact binding");
    return record;
}
static void index_selections(Av2 *w, PeriodIndex *index, yyjson_val *base) {
    size_t count = 0;
    yyjson_arr_iter it = yyjson_arr_iter_with(af(base, "factor_selections"));
    yyjson_val *selection;
    while ((selection = yyjson_arr_iter_next(&it)) && av2_step(w)) {
        size_t n = yyjson_arr_size(af(selection, "factor_observation_ids"));
        if (n > 1280000u - count) {
            (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_PERIOD_INDEX_LIMIT", "Finite selected factor index exceeds its bound");
            return;
        }
        count += n;
    }
    index_allocate(w, index, count);
    it = yyjson_arr_iter_with(af(base, "factor_selections"));
    while (w->status == BC_OK && (selection = yyjson_arr_iter_next(&it))) {
        yyjson_arr_iter factors = yyjson_arr_iter_with(af(selection, "factor_observation_ids"));
        yyjson_val *factor;
        while ((factor = yyjson_arr_iter_next(&factors)) && av2_step(w))
            index->items[index->count++] = (PeriodEntry){as(af(selection, "physical_flow_id")),
                as(af(selection, "report_set_id")), as(factor), selection};
    }
    index_sort(w, index);
}
static void record_seal(Av2 *w, yyjson_val *value, const char *family, const char *definition) {
    av2_schema(w, family, definition, value);
    av2_check_seal(w, value);
}
static bool version2_marker(yyjson_val *impact) {
    yyjson_arr_iter it = yyjson_arr_iter_with(af(af(impact, "reference_basis"), "conditions"));
    yyjson_val *condition;
    while ((condition = yyjson_arr_iter_next(&it)))
        if (ai(af(condition, "property_namespace"), "urn:building-carbon:replacement-period-accounting") &&
            ai(af(condition, "property_id"), "model_revision_hash") && ai(af(condition, "property_revision"), "2"))
            return true;
    return false;
}
BcStatus bc_average_v2_period_required(BcAllocator *allocator, yyjson_val *base,
    const BcAverageV2Limits *limits, bool *required, BcError *error) {
    if (required)
        *required = false;
    if (!allocator || !base || !required)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_ARGUMENT", "", "Actual base input is required");
    if (bc_average_v2_profile(af(base, "methodology_profile"))) {
        *required = true;
        return BC_OK;
    }
    Av2 w = {.a=allocator, .limits=limits ? *limits : bc_average_v2_limits(), .error=error};
    bool marked = false;
    yyjson_arr_iter it = yyjson_arr_iter_with(af(base, "factor_observations"));
    yyjson_val *impact;
    while ((impact = yyjson_arr_iter_next(&it)) && av2_step(&w))
        marked |= version2_marker(impact);
    if (!marked || w.status != BC_OK)
        return w.status;
    PeriodIndex observations = {0};
    index_array(&w, &observations, af(base, "factor_observations"), "id", NULL, NULL);
    it = yyjson_arr_iter_with(af(base, "factor_selections"));
    yyjson_val *selection;
    while (!*required && w.status == BC_OK && (selection = yyjson_arr_iter_next(&it))) {
        yyjson_arr_iter ids = yyjson_arr_iter_with(af(selection, "factor_observation_ids"));
        yyjson_val *id;
        while ((id = yyjson_arr_iter_next(&ids)) && av2_step(&w))
            if (version2_marker(index_get(&w, &observations, as(id), "", ""))) {
                *required = true;
                break;
            }
    }
    bc_free(allocator, observations.items);
    bc_free(allocator, observations.slots);
    return w.status;
}
static void input_seals(Av2 *w, yyjson_val *snapshot, yyjson_val *input, bool extended) {
    if (!ae(af(snapshot, "input_bundle"), input)) {
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_INPUT", "Snapshot must retain its exact actual input");
        return;
    }
    const char *family = extended ? "whole_life" : "base";
    av2_schema(w, family, extended ? "ExtendedCalculationSnapshot" : "CalculationSnapshot", snapshot);
    char hash[65];
    if (av2_step(w))
        w->status = bc_canonical_digest_ex(w->a, extended ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
            input, "input", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, w->error);
    if (w->status == BC_OK && !ai(af(input, "input_hash"), hash))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_INPUT_HASH", "Actual input seal differs");
    if (av2_step(w))
        w->status = bc_canonical_digest_ex(w->a, extended ? BC_CANONICAL_WHOLE_LIFE : BC_CANONICAL_BASE,
            snapshot, "result", BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, w->error);
    if (w->status == BC_OK && !ai(af(snapshot, "result_hash"), hash))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_RESULT_HASH", "Actual snapshot seal differs");
}
static yyjson_mut_val *copy_or_null(Av2 *w, yyjson_val *value) {
    return value ? ac(w, value) : (w->status == BC_OK ? yyjson_mut_null(w->doc) : NULL);
}
static void line_key_hash(Av2 *w, BcCanonicalProfile profile, yyjson_val *key, char hash[65]) {
    BcString bytes = {0};
    if (av2_step(w))
        w->status = bc_canonical_encode_ex(w->a, profile, key, "",
            BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &bytes, w->error);
    if (w->status == BC_OK) w->status = bc_sha256(bytes.data, bytes.len, hash, w->error);
    bc_string_free(&bytes);
}
static void base_line_seal(Av2 *w, yyjson_val *line) {
    const char *const keys[] = {"physical_flow_id", "event_id", "scope_id", "material_use_id", "coverage_key",
        "report_set_id", "reporting_module_id", "method_revision_id", "indicator_id", "factor_observation_id"};
    yyjson_mut_val *key = aa(w);
    for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); ++i)
        av2_append(w, key, copy_or_null(w, af(line, keys[i])));
    yyjson_doc *doc = av2_imut(w, key);
    char hash[65];
    line_key_hash(w, BC_CANONICAL_JSON, yyjson_doc_get_root(doc), hash);
    if (w->status == BC_OK && !ai(af(line, "stable_line_key"), hash))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_LINE_KEY", "Actual BASE line identity differs");
    yyjson_doc_free(doc);
}
static yyjson_val *target_id(yyjson_val *target) {
    yyjson_val *id = af(target, "id");
    return id ? id : af(af(target, "revision"), "id");
}
static void extended_line_seal(Av2 *w, yyjson_val *line) {
    static const char *const paths[][3] = {
        {"origin", "namespace", NULL}, {"origin", "target", "definition"}, {"origin", "target", "@id"},
        {"physical_flow_key", NULL, NULL}, {"event_key", NULL, NULL}, {"event_time_years", NULL, NULL},
        {"coverage_key", NULL, NULL}, {"report_set_id", NULL, NULL},
        {"reporting_module", "registry_revision_id", NULL}, {"reporting_module", "module_id", NULL},
        {"factor", "namespace", NULL}, {"factor", "target", "@id"},
        {"method_revision_id", NULL, NULL}, {"indicator_id", NULL, NULL},
        {"source_allocation_ref", NULL, NULL}, {"activity_interval", NULL, NULL}, {"module_mapping_ref", NULL, NULL}
    };
    yyjson_mut_val *key = aa(w);
    for (size_t i = 0; i < sizeof(paths) / sizeof(*paths); ++i) {
        yyjson_val *value = line;
        for (size_t j = 0; j < 3 && paths[i][j]; ++j)
            value = !strcmp(paths[i][j], "@id") ? target_id(value) : af(value, paths[i][j]);
        av2_append(w, key, copy_or_null(w, value));
    }
    yyjson_doc *doc = av2_imut(w, key);
    char hash[65];
    line_key_hash(w, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(doc), hash);
    if (w->status == BC_OK && !ai(af(line, "stable_line_key"), hash))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_LINE_KEY", "Actual EXT line identity differs");
    yyjson_doc_free(doc);
}
static yyjson_mut_val *snapshot_pin(Av2 *w, yyjson_val *snapshot, const char *namespace_name) {
    yyjson_mut_val *pin = ao(w);
    at(w, pin, "namespace", namespace_name);
    av2_copy(w, pin, "id", af(snapshot, "id"));
    av2_copy(w, pin, "input_hash", af(af(snapshot, "input_bundle"), "input_hash"));
    av2_copy(w, pin, "result_hash", af(snapshot, "result_hash"));
    return pin;
}
static yyjson_mut_val *extended_rows(Av2 *w, yyjson_val *snapshot, yyjson_val *base_snapshot,
                                     yyjson_val *base_rows) {
    PeriodIndex rows = {0}, base_lines = {0}, selected = {0}, transferred = {0};
    index_array(w, &rows, base_rows, "stable_line_key", NULL, NULL);
    index_array(w, &base_lines, af(base_snapshot, "lines"), "stable_line_key", NULL, NULL);
    yyjson_val *plan = af(af(snapshot, "input_bundle"), "calculation_plan"),
               *keys = af(plan, "base_line_keys");
    index_allocate(w, &selected, yyjson_arr_size(keys));
    yyjson_arr_iter it = yyjson_arr_iter_with(keys);
    yyjson_val *key;
    size_t expected = 0;
    while (w->status == BC_OK && (key = yyjson_arr_iter_next(&it)) && av2_step(w)) {
        selected.items[selected.count++] = (PeriodEntry){as(key), "", "", key};
        if (index_get(w, &rows, as(key), "", ""))
            ++expected;
    }
    index_sort(w, &selected);
    index_allocate(w, &transferred, expected);
    yyjson_mut_val *out = aa(w);
    it = yyjson_arr_iter_with(af(snapshot, "lines"));
    yyjson_val *line;
    while (w->status == BC_OK && (line = yyjson_arr_iter_next(&it)) && av2_step(w)) {
        const char *base_key = as(af(line, "source_base_line_key"));
        yyjson_val *source = index_get(w, &rows, base_key, "", "");
        if (!source)
            continue;
        yyjson_val *base_line = index_get(w, &base_lines, base_key, "", ""),
                   *factor = af(line, "factor"), *origin = af(line, "origin");
        char flow[64], event[64];
        (void)snprintf(flow, sizeof(flow), "base:%s", as(af(af(source, "source_installed_flow_revision"), "id")));
        (void)snprintf(event, sizeof(event), "base:%s", as(af(af(source, "source_installation_event_revision"), "id")));
        if (!base_line || !index_get(w, &selected, base_key, "", "") ||
            !ai(af(factor, "namespace"), "base") || !ai(af(af(factor, "target"), "definition"), "ImpactObservation") ||
            !ae(af(af(factor, "target"), "revision"), af(source, "derived_factor_revision")) ||
            !ai(af(origin, "namespace"), "base") || !ai(af(af(origin, "target"), "definition"), "MaterialUseRevision") ||
            !ae(af(af(origin, "target"), "revision"), af(source, "material_use_revision")) ||
            !ai(af(line, "physical_flow_key"), flow) || !ai(af(line, "event_key"), event) ||
            !ai(af(line, "event_time_years"), "0") ||
            !ai(af(af(line, "reporting_module"), "module_id"), "B4") ||
            !ai(af(line, "derivation_rule_id"), "base_line_transfer_v1") ||
            !ae(af(line, "result_kgco2e"), af(base_line, "result_kgco2e")) ||
            !ae(af(line, "activity_value"), af(af(base_line, "activity"), "value")) ||
            !ae(af(line, "activity_unit_id"), af(af(af(base_line, "activity"), "unit"), "unit_id"))) {
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_EXT_SOURCE", "Actual EXT transfer differs from its exact installed BASE period line");
            break;
        }
        if (transferred.count >= expected) {
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_EXT_DUPLICATE", "Selected BASE period line transferred more than once");
            break;
        }
        transferred.items[transferred.count++] = (PeriodEntry){base_key, "", "", line};
        extended_line_seal(w, line);
        yyjson_mut_val *row = ac(w, source);
        if (row) {
            yyjson_mut_obj_remove_key(row, "stable_line_key");
            yyjson_mut_obj_remove_key(row, "base_line_key");
            yyjson_mut_obj_remove_key(row, "inherited_base_snapshot");
            yyjson_mut_obj_remove_key(row, "report_set_id");
        }
        av2_copy(w, row, "stable_line_key", af(line, "stable_line_key"));
        av2_copy(w, row, "base_line_key", af(source, "stable_line_key"));
        av2_put(w, row, "inherited_base_snapshot", snapshot_pin(w, base_snapshot, "base"));
        av2_copy(w, row, "report_set_id", af(line, "report_set_id"));
        av2_append(w, out, row);
    }
    index_sort(w, &transferred);
    if (w->status == BC_OK && transferred.count != expected)
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_EXT_MISSING", "Every selected BASE period line must have one actual EXT transfer");
    bc_free(w->a, rows.items);
    bc_free(w->a, rows.slots);
    bc_free(w->a, base_lines.items);
    bc_free(w->a, base_lines.slots);
    bc_free(w->a, selected.items);
    bc_free(w->a, selected.slots);
    bc_free(w->a, transferred.items);
    bc_free(w->a, transferred.slots);
    return out;
}
static yyjson_mut_val *base_row(Av2 *w, const BcAverageV2PeriodSource *source,
                                yyjson_val *base, PeriodIndex *records, PeriodIndex *flows,
                                PeriodIndex *events, PeriodIndex *selections,
                                PeriodIndex *lines) {
    yyjson_val *binding = source->binding, *anchor = source->source_anchor,
               *witness = source->rsl_witness, *candidate = source->candidate,
               *model = af(candidate, "model"), *selection = af(binding, "selection");
    record_seal(w, binding, "average_v2_rt", "Binding");
    record_seal(w, anchor, "average_v2_rt", "SourceAnchor");
    record_seal(w, witness, "average_v2_rt", "RslWitness");
    record_seal(w, candidate, "average_v2_rt", "Candidate");
    if (w->status == BC_OK && (!ap(af(binding, "source_anchor_revision"), anchor) ||
        !ap(af(binding, "rsl_witness_revision"), witness) || !ap(af(binding, "candidate_revision"), candidate) ||
        !ap(af(binding, "factor_model_revision"), model) ||
        !ae(af(binding, "source_plan_revision"), af(anchor, "source_plan_revision")) ||
        !ae(af(binding, "source_plan_revision"), af(witness, "source_plan_revision")) ||
        !ae(af(binding, "source_plan_revision"), af(model, "source_plan_revision")) ||
        !ae(af(selection, "material_use_revision"), af(anchor, "material_use_revision")) ||
        !ae(af(selection, "material_use_revision"), af(witness, "material_use_revision")) ||
        !ae(af(selection, "quantity_revision"), af(anchor, "quantity_revision")) ||
        !ap(af(selection, "methodology_profile_revision"), af(base, "methodology_profile")) ||
        !ap(af(selection, "lifecycle_plan_revision"), af(base, "lifecycle_plan"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_BINDING", "Exact captured binding/source relations differ");
    yyjson_val *material = record_get(w, records, "MaterialUseRevision", af(selection, "material_use_revision"));
    (void)record_get(w, records, "QuantityObservation", af(selection, "quantity_revision"));
    (void)record_get(w, records, "ProductRevision", af(selection, "product_revision"));
    (void)record_get(w, records, "MappingDecision", af(selection, "mapping_revision"));
    (void)record_get(w, records, "Evidence", af(selection, "evidence_revision"));
    yyjson_val *impact = record_get(w, records, "ImpactObservation", af(selection, "impact_revision"));
    yyjson_val *original = record_get(w, records, "ImpactObservation", af(anchor, "original_factor_revision"));
    yyjson_val *resource = record_get(w, records, "RevisionedResource", af(selection, "lifecycle_resource_revision"));
    if (w->status == BC_OK && (!ap(af(selection, "lifecycle_plan_revision"), af(resource, "payload")) ||
        !ai(af(resource, "resource_type"), "lifecycle_plan") ||
        !ae(af(impact, "value"), af(af(model, "calculation"), "derived_factor_value")) ||
        !ae(af(original, "value"), af(af(model, "calculation"), "source_factor_value"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_SELECTED_SOURCE", "Actual source plan or factor value differs");
    yyjson_val *flow = index_get(w, flows, as(af(material, "physical_scope_id")),
        as(af(af(selection, "quantity_revision"), "id")), "installed_product");
    yyjson_val *event = index_get(w, events, as(af(flow, "event_id")), "", "");
    if (w->status == BC_OK && (!flow || !event || !ai(af(event, "event_type"), "install") ||
        !ai(af(event, "time_years"), "0") || !ae(af(flow, "scope_id"), af(event, "physical_scope_id")) ||
        !ae(af(flow, "activity"), af(af(anchor, "source_flow"), "activity")) ||
        !ae(af(flow, "scope_id"), af(af(anchor, "source_flow"), "scope_id"))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_INSTALLATION", "Actual genuine installation is absent or changed");
    const char *flow_id = as(af(flow, "id")), *report = as(af(selection, "report_set_id"));
    yyjson_val *selected = index_get(w, selections, flow_id, report, as(af(impact, "id")));
    yyjson_val *initial_selected = index_get(w, selections, flow_id, report, as(af(original, "id")));
    yyjson_val *line = index_get(w, lines, flow_id, report, as(af(impact, "id")));
    yyjson_val *initial_line = index_get(w, lines, flow_id, report, as(af(original, "id")));
    if (w->status == BC_OK && (!selected || !initial_selected || !line || !initial_line ||
        !ae(af(selected, "event_id"), af(flow, "event_id")) ||
        !ae(af(initial_selected, "event_id"), af(flow, "event_id")) ||
        !ai(af(line, "reporting_module_id"), "B4") || !ai(af(initial_line, "reporting_module_id"), "A1-A3") ||
        !ae(af(line, "event_id"), af(flow, "event_id")) || !ai(af(line, "event_time_years"), "0") ||
        !ae(af(line, "scope_id"), af(flow, "scope_id")) ||
        (af(line, "material_use_id") && !ae(af(line, "material_use_id"), af(material, "id")))))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_LINE", "Each exact installed source must retain one original and one B4 period contribution");
    base_line_seal(w, line);
    base_line_seal(w, initial_line);
    if (!source->material_label || !*source->material_label || strlen(source->material_label) > 2000)
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_LABEL", "Captured source label is missing or outside its bound");
    yyjson_mut_val *row = ao(w);
    const char *pins[] = {"source_plan_revision", "source_anchor_revision", "rsl_witness_revision", "factor_model_revision"};
    for (size_t i = 0; i < sizeof(pins) / sizeof(*pins); ++i)
        av2_copy(w, row, pins[i], af(binding, pins[i]));
    av2_put(w, row, "binding_revision", av2_pin(w, binding));
    av2_put(w, row, "prepared_source_installed_flow_revision", av2_pin(w, af(anchor, "source_flow")));
    av2_put(w, row, "source_installation_event_revision", av2_pin(w, event));
    av2_put(w, row, "source_installed_flow_revision", av2_pin(w, flow));
    av2_copy(w, row, "material_use_revision", af(selection, "material_use_revision"));
    at(w, row, "material_label", source->material_label);
    av2_copy(w, row, "original_factor_revision", af(anchor, "original_factor_revision"));
    av2_copy(w, row, "derived_factor_revision", af(selection, "impact_revision"));
    av2_copy(w, row, "stable_line_key", af(line, "stable_line_key"));
    av2_put(w, row, "base_line_key", w->status == BC_OK ? yyjson_mut_null(w->doc) : NULL);
    av2_put(w, row, "inherited_base_snapshot", w->status == BC_OK ? yyjson_mut_null(w->doc) : NULL);
    at(w, row, "report_set_id", report);
    at(w, row, "source_report_set_id", report);
    at(w, row, "reporting_module_id", "B4");
    at(w, row, "period_start_years", "0");
    av2_copy(w, row, "period_end_years", af(af(af(base, "project_revision"), "reference_period"), "value"));
    av2_copy(w, row, "replacement_count", af(af(model, "calculation"), "replacement_count"));
    at(w, row, "physical_anchor_time_years", "0");
    at(w, row, "semantics", "whole_period_aggregate_no_modelled_replacement_date");
    at(w, row, "process_scope", "replacement_production_only");
    at(w, row, "terminal_instance_history", "not_modelled_outside_supported_scope");
    ab(w, row, "normative", false);
    return row;
}

BcStatus bc_average_v2_period_rows(BcAllocator *allocator, BcSchemaRegistry *schemas,
    yyjson_val *snapshot, yyjson_val *input, const BcAverageV2PeriodSource *sources, size_t count,
    const BcAverageV2Limits *limits, BcJson *out, BcError *error) {
    if (out)
        *out = (BcJson){0};
    if (!allocator || !schemas || !snapshot || !input || (!sources && count) || !count || count > 10000 || !out)
        return bc_error(error, BC_INVALID_INPUT, "AVERAGE_V2_PERIOD_ARGUMENT", "", "Actual verified source contexts and snapshot are required");
    Av2 w = {.a = allocator, .schemas = schemas, .limits = limits ? *limits : bc_average_v2_limits()};
    av2_begin(&w, error);
    bool extended = af(input, "base_bundle") != NULL;
    yyjson_val *base = extended ? af(input, "base_bundle") : input;
    yyjson_val *base_snapshot = extended ? af(input, "base_calculation_snapshot") : snapshot;
    input_seals(&w, snapshot, input, extended);
    if (extended)
        input_seals(&w, base_snapshot, base, false);
    PeriodIndex records = {0}, flows = {0}, events = {0}, selections = {0}, lines = {0};
    index_records(&w, &records, base);
    index_array(&w, &flows, af(base, "physical_flows"), "scope_id", "quantity_observation_id", "purpose");
    index_array(&w, &events, af(base, "lifecycle_events"), "id", NULL, NULL);
    index_selections(&w, &selections, base);
    index_array(&w, &lines, af(base_snapshot, "lines"), "physical_flow_id", "report_set_id", "factor_observation_id");
    yyjson_mut_val *rows = aa(&w);
    for (size_t i = 0; i < count && av2_step(&w); ++i)
        av2_append(&w, rows, base_row(&w, &sources[i], base, &records, &flows, &events, &selections, &lines));
    yyjson_doc *base_rows_doc = NULL;
    if (extended && w.status == BC_OK) {
        base_rows_doc = av2_imut(&w, rows);
        rows = extended_rows(&w, snapshot, base_snapshot, yyjson_doc_get_root(base_rows_doc));
    }
    yyjson_doc *unordered_rows = av2_imut(&w, rows);
    PeriodIndex order = {0};
    index_array(&w, &order, yyjson_doc_get_root(unordered_rows), "report_set_id", "stable_line_key", NULL);
    rows = aa(&w);
    for (size_t i = 0; i < order.count && av2_step(&w); ++i)
        av2_append(&w, rows, ac(&w, order.items[i].value));
    bc_free(allocator, order.items);
    bc_free(allocator, order.slots);
    yyjson_doc *validate_rows = av2_imut(&w, rows);
    yyjson_arr_iter it = yyjson_arr_iter_with(yyjson_doc_get_root(validate_rows));
    yyjson_val *row;
    while (w.status == BC_OK && (row = yyjson_arr_iter_next(&it)))
        av2_schema(&w, "average_v2_rt", "PeriodAttributionRow", row);
    yyjson_doc_free(validate_rows);
    yyjson_doc_free(unordered_rows);
    yyjson_doc_free(base_rows_doc);
    bc_free(allocator, records.items);
    bc_free(allocator, records.slots);
    bc_free(allocator, flows.items);
    bc_free(allocator, flows.slots);
    bc_free(allocator, events.items);
    bc_free(allocator, events.slots);
    bc_free(allocator, selections.items);
    bc_free(allocator, selections.slots);
    bc_free(allocator, lines.items);
    bc_free(allocator, lines.slots);
    return av2_finish(&w, rows, NULL, out);
}
