#include "internal.h"

static int view_order(BcStringView a, BcStringView b) {
    size_t n = a.len < b.len ? a.len : b.len;
    int v = n ? memcmp(a.data, b.data, n) : 0;
    return v ? v : (a.len > b.len) - (a.len < b.len);
}
static int entry_order(const void *a, const void *b) {
    return view_order(((const CpEntry *)a)->key, ((const CpEntry *)b)->key);
}
BcStatus cp_index(Cp *c, yyjson_val *array, const char *field, CpIndex *out) {
    *out = (CpIndex){0};
    if (c->status != BC_OK)
        return c->status;
    size_t n = yyjson_arr_size(array), bytes = 0;
    if (n > c->limits.max_records || !bc_size_multiply(n, sizeof(CpEntry), &bytes))
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "",
                       "Comparison source index exceeds its finite record limit");
    CpEntry *entries = bc_alloc(c->a, bytes ? bytes : 1);
    if (!entries)
        return cp_oom(c);
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < n; ++i) {
        yyjson_val *v = yyjson_arr_iter_next(&it);
        entries[i] = (CpEntry){v, bc_json_string(*field ? cp_field(v, field) : v)};
    }
    qsort(entries, n, sizeof(*entries), entry_order);
    *out = (CpIndex){entries, n};
    return c->status;
}
yyjson_val *cp_lookup(Cp *c, const CpIndex *index, yyjson_val *id) {
    if (!cp_step(c))
        return NULL;
    BcStringView key = bc_json_string(id);
    size_t lo = 0, hi = index->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (view_order(index->entries[mid].key, key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < index->count && !view_order(index->entries[lo].key, key) ? index->entries[lo].value : NULL;
}
BcStatus cp_arithmetic(Cp *c, BcDecimalOperation op, BcStringView a, BcStringView b, BcString *out) {
    *out = (BcString){0};
    if (!cp_step(c))
        return c->status;
    if (c->diagnostics.decimal_operations >= c->limits.max_decimal_operations)
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_OPERATION_LIMIT", "",
                       "Comparison exceeds its decimal operation budget");
    ++c->diagnostics.decimal_operations;
    uint32_t flags = 0;
    c->status = bc_decimal_calculate(c->a, op, BC_DECIMAL_BASE_V1, a, b, out, &flags, c->error);
    c->diagnostics.decimal_status |= flags;
    return c->status;
}
BcStatus cp_number(Cp *c, const char *value, BcString *out) {
    if (c->status != BC_OK)
        return c->status;
    c->status = bc_decimal_normalize_number(c->a, (BcStringView){value, strlen(value)}, out, c->error);
    return c->status;
}
BcStatus cp_sum(Cp *c, BcString *sum, yyjson_val *value) {
    if (c->status != BC_OK)
        return c->status;
    if (!sum->data)
        (void)cp_number(c, "0", sum);
    BcString next = {0};
    if (c->status == BC_OK)
        (void)cp_arithmetic(c, BC_DECIMAL_ADD, (BcStringView){sum->data, sum->len}, bc_json_string(value),
                            &next);
    bc_string_free(sum);
    *sum = next;
    return c->status;
}
BcStatus cp_freeze(Cp *c, yyjson_mut_val *v, BcJson *out) {
    *out = (BcJson){0};
    if (c->status != BC_OK)
        return c->status;
    yyjson_alc a = {c->a->allocate, c->a->resize, c->a->release, c->a->context};
    yyjson_doc *d = yyjson_mut_val_imut_copy(v, &a);
    if (!d)
        return cp_oom(c);
    *out = (BcJson){d, c->a};
    return BC_OK;
}
BcStatus cp_hash_mutable(Cp *c, yyjson_mut_val *v, const char *kind, char hash[65]) {
    hash[0] = '\0';
    BcJson temp = {0};
    (void)cp_freeze(c, v, &temp);
    if (c->status == BC_OK) {
        if (kind)
            c->status = bc_canonical_digest_ex(c->a, BC_CANONICAL_BASE, yyjson_doc_get_root(temp.doc), kind,
                                               BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, c->error);
        else {
            BcString encoded = {0};
            c->status = bc_canonical_encode_ex(c->a, BC_CANONICAL_JSON, yyjson_doc_get_root(temp.doc), "",
                                               BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &encoded, c->error);
            if (c->status == BC_OK)
                c->status = bc_sha256(encoded.data, encoded.len, hash, c->error);
            bc_string_free(&encoded);
        }
    }
    bc_json_free(&temp);
    return c->status;
}
BcStatus cp_condition(Cp *c, const char *id, const char *status, const char *reason) {
    if (!cp_row(c))
        return c->status;
    yyjson_mut_val *v = cp_object(c);
    (void)cp_word(c, v, "requirement_id", id);
    (void)cp_word(c, v, "status", status);
    (void)cp_word(c, v, "reason", reason);
    (void)cp_put(c, v, "evidence_ids", cp_array(c));
    (void)cp_append(c, c->conditions, v);
    c->incompatible |= !strcmp(status, "incompatible");
    c->conditional |= !strcmp(status, "unknown");
    return c->status;
}
static BcStatus digest_check(Cp *c, yyjson_val *v, const char *kind, const char *member) {
    char hash[65];
    if (c->status != BC_OK)
        return c->status;
    c->status = bc_canonical_digest_ex(c->a, BC_CANONICAL_BASE, v, kind,
                                       BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, c->error);
    if (c->status == BC_OK && !cp_is(cp_field(v, member), hash))
        return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_SNAPSHOT_HASH_MISMATCH", member,
                       "Comparison source does not match its exact immutable digest");
    return c->status;
}
static BcStatus replay(Cp *c, unsigned side) {
    CpSide *s = &c->side[side];
    if (!cp_step(c))
        return c->status;
    c->status = bc_schema_validate_ex(c->schemas, "base", "CalculationSnapshot", s->snapshot,
                                      BC_CALCULATION_PRIVATE_SCHEMA_STEPS, c->error);
    if (c->status != BC_OK)
        return c->status;
    (void)digest_check(c, s->snapshot, "result", "result_hash");
    if (yyjson_arr_size(cp_field(s->snapshot, "lines")) > c->limits.max_lines_per_snapshot)
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_LINE_LIMIT", "lines",
                       "Comparison source exceeds the per-snapshot line limit");
    s->bundle = cp_field(s->snapshot, "input_bundle");
    s->profile = cp_field(s->bundle, "methodology_profile");
    s->registry = cp_field(s->profile, "module_registry");
    (void)cp_index(c, cp_field(s->registry, "modules"), "module_id", &s->modules);
    yyjson_mut_val *ids = cp_array(c);
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(s->snapshot, "report_totals"));
    yyjson_val *row;
    while ((row = yyjson_arr_iter_next(&it)) && cp_step(c)) {
        yyjson_val *id = cp_field(row, "report_set_id");
        (void)cp_append(c, ids, cp_copy(c, id));
        if (cp_equal(id, cp_field(c->request, "report_set_id"))) {
            if (s->total)
                return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_REPORT_DUPLICATE", "report_totals",
                               "Requested report appears more than once");
            s->total = row;
        }
    }
    if (!s->total)
        return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_REPORT_MISSING", "report_set_id",
                       "Requested report is absent from an actual source result");
    BcJson selection = {0}, calculated = {0};
    (void)cp_freeze(c, ids, &selection);
    const BcCalculationMetadata metadata = {
        "00000000-0000-4000-8000-000000000001",
        "2000-01-01T00:00:00Z",
        "native-comparison-verification",
        "00000000-0000-4000-8000-000000000002",
        1,
        "00000000-0000-4000-8000-000000000003",
        "0000000000000000000000000000000000000000000000000000000000000000"};
    BcCalculationLimits limits = {c->limits.max_lines_per_snapshot,
                                  c->limits.max_decimal_operations - c->diagnostics.decimal_operations,
                                  c->limits.max_reference_checks - c->diagnostics.reference_checks,
                                  c->limits.cancelled, c->limits.cancellation_context};
    BcCalculationDiagnostics d = {0};
    if (c->status == BC_OK)
        c->status =
            bc_calculate_base_selected_ex(c->a, c->schemas, s->bundle, yyjson_doc_get_root(selection.doc),
                                          &metadata, &limits, &d, &calculated, c->error);
    c->diagnostics.reference_checks += d.reference_checks;
    c->diagnostics.decimal_operations += d.decimal_operations;
    c->diagnostics.decimal_status |= d.decimal_status;
    if (c->status == BC_OK)
        (void)cp_verify_replay(c, s, yyjson_doc_get_root(calculated.doc));
    bc_json_free(&selection);
    bc_json_free(&calculated);
    if (c->status != BC_OK)
        return c->status;
    CpIndex reports = {0};
    (void)cp_index(c, cp_field(s->profile, "report_sets"), "report_set_id", &reports);
    s->report = cp_lookup(c, &reports, cp_field(c->request, "report_set_id"));
    bc_free(c->a, reports.entries);
    if (!s->report && c->status == BC_OK)
        (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_REPORT_MISSING", "report_set_id",
                      "Requested report is absent from its frozen profile");
    static const struct {
        const char *collection, *field;
        size_t offset;
    } indices[] = {{"physical_flows", "id", offsetof(CpSide, flows)},
                   {"lifecycle_events", "id", offsetof(CpSide, events)},
                   {"factor_observations", "id", offsetof(CpSide, factors)},
                   {"material_uses", "id", offsetof(CpSide, materials)},
                   {"quantity_observations", "id", offsetof(CpSide, quantities)},
                   {"application_requirements", "id", offsetof(CpSide, requirements)}};
    for (size_t i = 0; i < sizeof(indices) / sizeof(*indices) && c->status == BC_OK; ++i)
        (void)cp_index(c, cp_field(s->bundle, indices[i].collection), indices[i].field,
                       (CpIndex *)((unsigned char *)s + indices[i].offset));
    return c->status;
}
typedef struct {
    CpEntry *items;
    size_t count, capacity;
} Records;
static void collect(Cp *c, Records *r, yyjson_val *v, size_t depth) {
    if ((!yyjson_is_obj(v) && !yyjson_is_arr(v)) || !cp_step(c))
        return;
    if (depth > 64) {
        (void)cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_DEPTH_LIMIT", "",
                      "Comparison source nesting exceeds its finite limit");
        return;
    }
    if (yyjson_is_obj(v)) {
        if (cp_field(v, "id") && cp_field(v, "workspace_id") && cp_field(v, "content_hash")) {
            if (r->count >= c->limits.max_records) {
                (void)cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "",
                              "Comparison immutable source collection exceeds its finite limit");
                return;
            }
            if (r->count == r->capacity) {
                size_t n = r->capacity ? r->capacity * 2 : 128, bytes = 0;
                if (n > c->limits.max_records)
                    n = c->limits.max_records;
                if (!bc_size_multiply(n, sizeof(CpEntry), &bytes)) {
                    (void)cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_SIZE_OVERFLOW", "",
                                  "Comparison record index overflow");
                    return;
                }
                void *p = bc_resize(c->a, r->items, r->capacity * sizeof(CpEntry), bytes);
                if (!p) {
                    (void)cp_oom(c);
                    return;
                }
                r->items = p;
                r->capacity = n;
            }
            r->items[r->count++] = (CpEntry){v, bc_json_string(cp_field(v, "id"))};
        }
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            collect(c, r, yyjson_obj_iter_get_val(key), depth + 1);
    } else {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&it)))
            collect(c, r, item, depth + 1);
    }
}
static void cross_records(Cp *c) {
    Records records = {0};
    for (unsigned i = 0; i < 2; ++i)
        collect(c, &records, c->side[i].bundle, 0);
    if (records.count)
        qsort(records.items, records.count, sizeof(CpEntry), entry_order);
    for (size_t i = 1; i < records.count && cp_step(c); ++i)
        if (!view_order(records.items[i - 1].key, records.items[i].key) &&
            !cp_equal(cp_field(records.items[i - 1].value, "content_hash"),
                      cp_field(records.items[i].value, "content_hash")))
            (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_IMMUTABLE_ID_CONFLICT", "input_bundle",
                          "One immutable record ID has different contents across the source snapshots");
    bc_free(c->a, records.items);
}
static yyjson_mut_val *pin(Cp *c, yyjson_val *v) {
    yyjson_mut_val *p = cp_object(c);
    (void)cp_value(c, p, "id", cp_field(v, "id"));
    (void)cp_value(c, p, "content_hash", cp_field(v, "content_hash"));
    return p;
}
static yyjson_mut_val *source_pin(Cp *c, CpSide *s) {
    yyjson_mut_val *p = cp_object(c);
    (void)cp_value(c, p, "snapshot_id", cp_field(s->snapshot, "id"));
    (void)cp_value(c, p, "result_hash", cp_field(s->snapshot, "result_hash"));
    (void)cp_value(c, p, "input_hash", cp_field(s->bundle, "input_hash"));
    (void)cp_put(c, p, "scenario_revision", pin(c, cp_field(s->bundle, "scenario_revision")));
    (void)cp_put(c, p, "project_revision", pin(c, cp_field(s->bundle, "project_revision")));
    (void)cp_put(c, p, "methodology_profile", pin(c, s->profile));
    yyjson_val *scenario = cp_field(s->bundle, "scenario_revision");
    (void)cp_value(c, p, "resource_revision_refs", cp_field(scenario, "resource_revision_refs"));
    (void)cp_value(c, p, "dataset_revision_refs", cp_field(scenario, "dataset_revision_refs"));
    return p;
}
static void totals(Cp *c) {
    for (unsigned side = 0; side < 2 && c->status == BC_OK; ++side) {
        (void)cp_number(c, "0", &c->totals[side]);
        if (c->incompatible) {
            bc_string_free(&c->totals[side]);
            (void)cp_number(c, cp_text(cp_field(c->side[side].total, "known_total_kgco2e")),
                            &c->totals[side]);
        } else
            for (size_t i = 0; i < c->line_count && c->status == BC_OK; ++i)
                if (c->lines[i].side == side && c->lines[i].matched)
                    (void)cp_sum(c, &c->totals[side], cp_field(c->lines[i].line, "result_kgco2e"));
    }
    if (c->status != BC_OK)
        return;
    (void)cp_arithmetic(c, BC_DECIMAL_SUBTRACT, (BcStringView){c->totals[1].data, c->totals[1].len},
                        (BcStringView){c->totals[0].data, c->totals[0].len}, &c->delta);
    int positive = 0;
    if (c->status == BC_OK)
        c->status = bc_decimal_compare_numbers((BcStringView){c->totals[0].data, c->totals[0].len},
                                               (BcStringView){"0", 1}, &positive, c->error);
    if (c->status == BC_OK && !c->incompatible && !c->conditional &&
        !cp_is(cp_field(c->request, "delta_mode"), "conditional") && positive > 0) {
        BcString difference = {0}, scaled = {0};
        (void)cp_arithmetic(c, BC_DECIMAL_SUBTRACT, (BcStringView){c->totals[0].data, c->totals[0].len},
                            (BcStringView){c->totals[1].data, c->totals[1].len}, &difference);
        if (c->status == BC_OK)
            (void)cp_arithmetic(c, BC_DECIMAL_MULTIPLY, (BcStringView){difference.data, difference.len},
                                (BcStringView){"100", 3}, &scaled);
        if (c->status == BC_OK)
            (void)cp_arithmetic(c, BC_DECIMAL_DIVIDE, (BcStringView){scaled.data, scaled.len},
                                (BcStringView){c->totals[0].data, c->totals[0].len}, &c->percent);
        bc_string_free(&difference);
        bc_string_free(&scaled);
    }
}
static const char *attribution(Cp *c) {
    unsigned n = (unsigned)c->design_change + (unsigned)c->quantity_change + (unsigned)c->data_change +
                 (unsigned)c->methodology_change;
    return n > 1                   ? "mixed"
           : c->methodology_change ? "methodology_change"
           : c->design_change      ? "design_change"
           : c->quantity_change    ? "quantity_correction"
                                   : "data_update";
}
static const char *attribution_reason(Cp *c) {
    const char *a = attribution(c);
    return !strcmp(a, "mixed") ? "Multiple physical, quantity, source or methodology changes contribute; no "
                                 "single design-saving attribution is asserted."
           : !strcmp(a, "design_change")
               ? "Accepted product variants differ within the checked functional requirements; the numeric "
                 "delta is limited to the named aligned scope."
           : !strcmp(a, "quantity_correction") ? "The effective selected quantity changed; this is a "
                                                 "quantity correction rather than a product design saving."
           : !strcmp(a, "methodology_change")  ? "The methodology or assessment context changed; separate "
                                                 "totals do not establish an equivalent design saving."
                                               : "Source revisions changed or the matched numeric content is "
                                                 "unchanged; no physical product design saving is asserted.";
}
static yyjson_mut_val *comparison(Cp *c) {
    yyjson_mut_val *r = cp_object(c);
    (void)cp_word(c, r, "id", c->metadata->id);
    (void)cp_value(c, r, "workspace_id", cp_field(c->side[0].snapshot, "workspace_id"));
    (void)cp_word(c, r, "created_at", c->metadata->created_at);
    (void)cp_word(c, r, "created_by", c->metadata->created_by);
    (void)cp_value(c, r, "baseline_snapshot_id", cp_field(c->side[0].snapshot, "id"));
    (void)cp_value(c, r, "alternative_snapshot_id", cp_field(c->side[1].snapshot, "id"));
    (void)cp_word(c, r, "status",
                  c->incompatible  ? "incompatible"
                  : c->conditional ? "conditional"
                                   : "comparable");
    (void)cp_put(c, r, "condition_results", c->conditions);
    if (c->status == BC_OK) {
        (void)cp_word(c, r, "baseline_known_kgco2e", c->totals[0].data);
        (void)cp_word(c, r, "alternative_known_kgco2e", c->totals[1].data);
        (void)cp_word(c, r, "delta_kgco2e", c->delta.data);
    }
    if (c->percent.data)
        (void)cp_word(c, r, "percent_saving", c->percent.data);
    else {
        int sign = 0;
        if (c->status == BC_OK)
            c->status = bc_decimal_compare_numbers((BcStringView){c->totals[0].data, c->totals[0].len},
                                                   (BcStringView){"0", 1}, &sign, c->error);
        (void)cp_word(c, r, "percent_saving_unavailable_reason",
                      c->incompatible  ? "incompatible_scope"
                      : c->conditional ? "conditional_scope"
                      : sign < 0       ? "negative_baseline"
                      : sign == 0      ? "zero_baseline"
                                       : "unresolved_scope");
    }
    (void)cp_value(c, r, "delta_mode", cp_field(c->request, "delta_mode"));
    (void)cp_value(c, r, "report_set_id", cp_field(c->request, "report_set_id"));
    (void)cp_put(c, r, "coverage_alignment", c->alignment);
    (void)cp_put(c, r, "omitted_baseline_scope_ids", c->omitted[0]);
    (void)cp_put(c, r, "omitted_alternative_scope_ids", c->omitted[1]);
    (void)cp_word(c, r, "change_attribution", attribution(c));
    (void)cp_word(c, r, "attribution_reason", attribution_reason(c));
    return r;
}
void cp_sides_free(Cp *c) {
    for (unsigned i = 0; i < 2; ++i) {
        CpSide *s = &c->side[i];
        CpIndex *indices[] = {&s->flows,      &s->events,       &s->factors, &s->materials,
                              &s->quantities, &s->requirements, &s->modules};
        for (size_t j = 0; j < sizeof(indices) / sizeof(*indices); ++j)
            bc_free(c->a, indices[j]->entries);
        bc_free(c->a, s->module_bits);
        bc_free(c->a, c->omitted_ids[i]);
        bc_string_free(&c->totals[i]);
    }
    bc_free(c->a, c->lines);
    bc_string_free(&c->delta);
    bc_string_free(&c->percent);
    yyjson_mut_doc_free(c->doc);
}
BcComparisonLimits bc_comparison_limits(void) {
    return (BcComparisonLimits){10000, 400000, 500000, 8000000, 250000, NULL, NULL};
}
void bc_comparison_result_free(BcComparisonResult *r) {
    if (r) {
        bc_json_free(&r->comparison);
        bc_json_free(&r->diff);
        *r = (BcComparisonResult){0};
    }
}
BcStatus bc_compare_base_snapshots(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *request,
                                   yyjson_val *baseline, yyjson_val *alternative,
                                   const BcComparisonMetadata *metadata, const BcComparisonLimits *limits,
                                   BcComparisonDiagnostics *diagnostics, BcComparisonResult *out,
                                   BcError *error) {
    if (out)
        *out = (BcComparisonResult){0};
    if (diagnostics)
        *diagnostics = (BcComparisonDiagnostics){0};
    if (!a || !schemas || !request || !baseline || !alternative || !metadata || !metadata->id ||
        !metadata->created_at || !metadata->created_by || !out)
        return bc_error(error, BC_INVALID_INPUT, "COMPARISON_ARGUMENT_INVALID", "",
                        "Exact frozen snapshots, request and caller publication metadata are required");
    Cp c = {.a = a,
            .schemas = schemas,
            .error = error,
            .limits = limits ? *limits : bc_comparison_limits(),
            .request = request,
            .metadata = metadata,
            .side = {{.snapshot = baseline}, {.snapshot = alternative}}};
    yyjson_alc allocator = {a->allocate, a->resize, a->release, a->context};
    c.doc = yyjson_mut_doc_new(&allocator);
    if (!c.doc)
        return cp_oom(&c);
    c.conditions = cp_array(&c);
    c.alignment = cp_array(&c);
    c.omitted[0] = cp_array(&c);
    c.omitted[1] = cp_array(&c);
    c.line_changes = cp_array(&c);
    c.components = cp_array(&c);
    c.unknown = cp_array(&c);
    if (cp_step(&c))
        c.status = bc_schema_validate(schemas, "base", "ComparisonRequest", request, error);
    if (c.status == BC_OK &&
        (!cp_equal(cp_field(request, "baseline_snapshot_id"), cp_field(baseline, "id")) ||
         !cp_equal(cp_field(request, "alternative_snapshot_id"), cp_field(alternative, "id"))))
        (void)cp_fail(&c, BC_INVALID_INPUT, "COMPARISON_SNAPSHOT_PIN_MISMATCH", "",
                      "Request IDs differ from the exact supplied frozen snapshots");
    if (c.status == BC_OK)
        (void)replay(&c, 0);
    if (c.status == BC_OK)
        (void)replay(&c, 1);
    if (c.status == BC_OK && cp_equal(cp_field(baseline, "id"), cp_field(alternative, "id")) &&
        !cp_equal(cp_field(baseline, "result_hash"), cp_field(alternative, "result_hash")))
        (void)cp_fail(&c, BC_INVALID_INPUT, "COMPARISON_IMMUTABLE_SNAPSHOT_CONFLICT", "id",
                      "One immutable snapshot identity has different result digests");
    if (c.status == BC_OK)
        (void)cross_records(&c);
    if (c.status == BC_OK)
        (void)cp_prepare_modules(&c);
    if (c.status == BC_OK)
        (void)cp_conditions(&c);
    if (c.status == BC_OK)
        (void)cp_prepare_lines(&c);
    if (c.status == BC_OK)
        (void)cp_align(&c);
    if (c.status == BC_OK)
        (void)cp_line_diff(&c);
    if (c.status == BC_OK)
        (void)cp_unknown_coverage(&c);
    if (c.status == BC_OK && !strcmp(attribution(&c), "mixed"))
        (void)cp_condition(&c, "comparison.change_attribution", "unknown",
                           "Multiple change causes require a conditional attribution; no single "
                           "design-saving label is inferred.");
    if (c.status == BC_OK && cp_is(cp_field(request, "delta_mode"), "conditional"))
        c.conditional = true;
    if (c.status == BC_OK)
        (void)totals(&c);
    BcComparisonResult result = {0};
    yyjson_mut_val *r = comparison(&c);
    (void)cp_freeze(&c, r, &result.comparison);
    if (c.status == BC_OK)
        c.status =
            bc_schema_validate_ex(schemas, "base", "Comparison", yyjson_doc_get_root(result.comparison.doc),
                                  BC_CALCULATION_PRIVATE_SCHEMA_STEPS, error);
    if (c.status == BC_OK)
        c.status =
            bc_canonical_digest_ex(a, BC_CANONICAL_BASE, yyjson_doc_get_root(result.comparison.doc), "record",
                                   BC_CALCULATION_PRIVATE_CANONICAL_BYTES, result.comparison_hash, error);
    yyjson_mut_val *detail = cp_object(&c);
    (void)cp_word(&c, detail, "kind", "base-snapshot-diff-v1");
    (void)cp_word(&c, detail, "comparison_id", metadata->id);
    (void)cp_word(&c, detail, "comparison_hash", result.comparison_hash);
    (void)cp_put(&c, detail, "baseline", source_pin(&c, &c.side[0]));
    (void)cp_put(&c, detail, "alternative", source_pin(&c, &c.side[1]));
    (void)cp_value(&c, detail, "report_set_id", cp_field(request, "report_set_id"));
    (void)cp_value(&c, detail, "delta_mode", cp_field(request, "delta_mode"));
    (void)cp_word(&c, detail, "numeric_scope",
                  c.incompatible ? "unranked_incompatible_source_totals" : "whole_aligned_known_components");
    (void)cp_value(&c, detail, "baseline_source_total", c.side[0].total);
    (void)cp_value(&c, detail, "alternative_source_total", c.side[1].total);
    (void)cp_put(&c, detail, "line_changes", c.line_changes);
    (void)cp_put(&c, detail, "aligned_components", c.components);
    (void)cp_put(&c, detail, "unknown_coverage", c.unknown);
    (void)cp_freeze(&c, detail, &result.diff);
    if (c.status == BC_OK)
        c.status =
            bc_canonical_digest_ex(a, BC_CANONICAL_BASE, yyjson_doc_get_root(result.diff.doc), "record",
                                   BC_CALCULATION_PRIVATE_CANONICAL_BYTES, result.diff_hash, error);
    if (diagnostics)
        *diagnostics = c.diagnostics;
    cp_sides_free(&c);
    if (c.status == BC_OK)
        *out = result;
    else
        bc_comparison_result_free(&result);
    return c.status;
}
