#include "internal.h"
#include <stdio.h>

yyjson_mut_val *rp_integer(Rp *r, size_t value) {
    if (r->status != BC_OK)
        return NULL;
    char raw[32];
    int length = snprintf(raw, sizeof(raw), "%zu", value);
    if (length < 1 || (size_t)length >= sizeof(raw)) {
        (void)rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_SIZE_OVERFLOW", "", "Report integer formatting overflow");
        return NULL;
    }
    yyjson_mut_val *number = yyjson_mut_rawcpy(r->doc, raw);
    if (!number)
        (void)rp_oom(r);
    return number;
}

int rp_view_order(BcStringView a, BcStringView b) {
    size_t n = a.len < b.len ? a.len : b.len;
    int order = n ? memcmp(a.data, b.data, n) : 0;
    return order ? order : (a.len > b.len) - (a.len < b.len);
}
static int entry_order(const void *a, const void *b) {
    return rp_view_order(((const RpEntry *)a)->key, ((const RpEntry *)b)->key);
}
BcStatus rp_index_append(Rp *r, RpIndex *index, yyjson_val *value, const char *field) {
    if (!rp_step(r))
        return r->status;
    if (index->count >= r->limits.max_records)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_RECORD_LIMIT", "",
                       "Report index exceeds its finite record limit");
    if (index->count == index->capacity) {
        size_t n = index->capacity ? index->capacity * 2 : 32, bytes = 0;
        if (n > r->limits.max_records || n < index->capacity)
            n = r->limits.max_records;
        if (!bc_size_multiply(n, sizeof(RpEntry), &bytes))
            return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_SIZE_OVERFLOW", "", "Report index size overflow");
        void *p = bc_resize(r->a, index->entries, index->capacity * sizeof(RpEntry), bytes);
        if (!p)
            return rp_oom(r);
        index->entries = p;
        index->capacity = n;
    }
    index->entries[index->count++] = (RpEntry){value, bc_json_string(*field ? rp_get(value, field) : value)};
    return r->status;
}
BcStatus rp_index_sort(Rp *r, RpIndex *index) {
    if (r->status != BC_OK)
        return r->status;
    if (index->count)
        qsort(index->entries, index->count, sizeof(RpEntry), entry_order);
    size_t used = 0;
    for (size_t i = 0; i < index->count && rp_step(r); ++i) {
        if (used && !rp_view_order(index->entries[used - 1].key, index->entries[i].key)) {
            yyjson_val *a = index->entries[used - 1].value, *b = index->entries[i].value;
            bool equal =
                rp_get(a, "content_hash") && rp_equal(rp_get(a, "content_hash"), rp_get(b, "content_hash"));
            if (!equal && !bc_json_equal(a, b))
                return rp_fail(r, BC_INVALID_INPUT, "REPORT_IMMUTABLE_ID_CONFLICT", "",
                               "One report source identity has different contents");
        } else
            index->entries[used++] = index->entries[i];
    }
    index->count = used;
    return r->status;
}
BcStatus rp_index(Rp *r, yyjson_val *array, const char *field, RpIndex *out) {
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    yyjson_val *value;
    while ((value = yyjson_arr_iter_next(&it)) && r->status == BC_OK)
        (void)rp_index_append(r, out, value, field);
    return rp_index_sort(r, out);
}
yyjson_val *rp_find_key(Rp *r, const RpIndex *index, BcStringView key) {
    if (!rp_step(r))
        return NULL;
    size_t lo = 0, hi = index->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rp_view_order(index->entries[mid].key, key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < index->count && !rp_view_order(index->entries[lo].key, key) ? index->entries[lo].value : NULL;
}
yyjson_val *rp_find(Rp *r, const RpIndex *index, yyjson_val *id) {
    return rp_find_key(r, index, bc_json_string(id));
}
BcStatus rp_calculate(Rp *r, BcDecimalOperation operation, BcStringView left, BcStringView right,
                      BcString *out) {
    *out = (BcString){0};
    if (!rp_step(r))
        return r->status;
    if (r->diagnostics.decimal_operations >= r->limits.max_decimal_operations)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_OPERATION_LIMIT", "",
                       "Report exceeds its ledger aggregation operation budget");
    ++r->diagnostics.decimal_operations;
    uint32_t flags = 0;
    r->status = bc_decimal_calculate(r->a, operation,
                                     r->family == BC_REPORT_BASE ? BC_DECIMAL_BASE_V1 : BC_DECIMAL_STRICT_V1,
                                     left, right, out, &flags, r->error);
    r->diagnostics.decimal_status |= flags;
    return r->status;
}
BcStatus rp_add(Rp *r, BcString *sum, yyjson_val *value) {
    BcString next = {0};
    (void)rp_calculate(r, BC_DECIMAL_ADD,
                       sum->data ? (BcStringView){sum->data, sum->len} : (BcStringView){"0", 1},
                       bc_json_string(value), &next);
    bc_string_free(sum);
    *sum = next;
    return r->status;
}
BcStatus rp_append(RpBuffer *buffer, const char *data, size_t length) {
    Rp *r = buffer->report;
    if (r->status != BC_OK)
        return r->status;
    if (length > r->limits.max_output_bytes - buffer->len ||
        length > r->limits.max_total_output_bytes - r->total_bytes)
        return rp_fail(r, BC_RESOURCE_LIMIT, "REPORT_OUTPUT_LIMIT", "",
                       "Generated report exceeds its finite artifact or total byte limit");
    size_t needed = buffer->len + length + 1;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 1024;
        while (capacity < needed) {
            if (capacity > r->limits.max_output_bytes / 2) {
                capacity = r->limits.max_output_bytes + 1;
                break;
            }
            capacity *= 2;
        }
        if (capacity > r->limits.max_output_bytes + 1)
            capacity = r->limits.max_output_bytes + 1;
        void *p = bc_resize(r->a, buffer->data, buffer->capacity, capacity);
        if (!p)
            return rp_oom(r);
        buffer->data = p;
        buffer->capacity = capacity;
    }
    if (length)
        memcpy(buffer->data + buffer->len, data, length);
    buffer->len += length;
    buffer->data[buffer->len] = '\0';
    r->total_bytes += length;
    return r->status;
}
BcStatus rp_literal(RpBuffer *buffer, const char *text) {
    return rp_append(buffer, text, strlen(text));
}
BcStatus rp_html_text(RpBuffer *buffer, BcStringView text) {
    size_t first = 0;
    for (size_t i = 0; i < text.len && buffer->report->status == BC_OK; ++i) {
        const char *escaped = text.data[i] == '&'    ? "&amp;"
                              : text.data[i] == '<'  ? "&lt;"
                              : text.data[i] == '>'  ? "&gt;"
                              : text.data[i] == '"'  ? "&quot;"
                              : text.data[i] == '\'' ? "&#39;"
                                                     : NULL;
        if (escaped) {
            (void)rp_append(buffer, text.data + first, i - first);
            (void)rp_literal(buffer, escaped);
            first = i + 1;
        }
    }
    return rp_append(buffer, text.data ? text.data + first : "", text.len - first);
}
BcStatus rp_json_value(Rp *r, yyjson_val *value, BcCanonicalProfile profile, BcString *out) {
    *out = (BcString){0};
    if (!rp_step(r))
        return r->status;
    r->status = bc_canonical_encode_ex(r->a, profile, value, "", r->limits.max_output_bytes, out, r->error);
    return r->status;
}
BcStatus rp_json_mutable(Rp *r, yyjson_mut_val *value, BcString *out) {
    *out = (BcString){0};
    if (r->status != BC_OK)
        return r->status;
    yyjson_alc a = {r->a->allocate, r->a->resize, r->a->release, r->a->context};
    yyjson_doc *doc = yyjson_mut_val_imut_copy(value, &a);
    if (!doc)
        return rp_oom(r);
    (void)rp_json_value(r, yyjson_doc_get_root(doc), BC_CANONICAL_JSON, out);
    yyjson_doc_free(doc);
    return r->status;
}
BcStatus rp_digest_mutable(Rp *r, yyjson_mut_val *value, BcCanonicalProfile profile, const char *kind,
                           char hash[65]) {
    hash[0] = '\0';
    if (r->status != BC_OK)
        return r->status;
    yyjson_alc a = {r->a->allocate, r->a->resize, r->a->release, r->a->context};
    yyjson_doc *doc = yyjson_mut_val_imut_copy(value, &a);
    if (!doc)
        return rp_oom(r);
    if (kind)
        r->status = bc_canonical_digest_ex(r->a, profile, yyjson_doc_get_root(doc), kind,
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, r->error);
    else {
        BcString bytes = {0};
        r->status = bc_canonical_encode_ex(r->a, profile, yyjson_doc_get_root(doc), "",
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, &bytes, r->error);
        if (r->status == BC_OK)
            r->status = bc_sha256(bytes.data, bytes.len, hash, r->error);
        bc_string_free(&bytes);
    }
    yyjson_doc_free(doc);
    return r->status;
}
BcStatus rp_html_value(RpBuffer *buffer, yyjson_val *value) {
    if (!value || yyjson_is_null(value))
        return rp_literal(buffer, "absent");
    if (yyjson_is_str(value))
        return rp_html_text(buffer, bc_json_string(value));
    BcString encoded = {0};
    (void)rp_json_value(buffer->report, value, BC_CANONICAL_JSON, &encoded);
    (void)rp_html_text(buffer, (BcStringView){encoded.data, encoded.len});
    bc_string_free(&encoded);
    return buffer->report->status;
}
BcStatus rp_diagnostic(Rp *r, const char *code, const char *message, size_t count) {
    yyjson_mut_val *row = rp_object(r);
    (void)rp_word(r, row, "code", code);
    (void)rp_word(r, row, "message", message);
    (void)rp_uint(r, row, "count", count);
    (void)rp_push(r, r->diagnostic_rows, row);
    return r->status;
}
void rp_cleanup(Rp *r) {
    RpIndex *indices[] = {&r->base_factors, &r->ext_factors, &r->evidence,   &r->flows,       &r->events,
                          &r->materials,    &r->elements,    &r->base_lines, &r->conversions, &r->reports,
                          &r->plan_reports, &r->modules,     &r->areas,      &r->scopes,      &r->entities,
                          &r->average_periods};
    for (size_t i = 0; i < sizeof(indices) / sizeof(*indices); ++i)
        bc_free(r->a, indices[i]->entries);
    bc_free(r->a, r->records);
    bc_free(r->a, r->sources);
    bc_free(r->a, r->lines);
    bc_json_free(&r->average_period_view);
    bc_json_free(&r->pv_numeric_view);
    yyjson_mut_doc_free(r->doc);
}
BcReportLimits bc_report_limits(void) {
    return (BcReportLimits){10000, 400000, 32u * 1024u * 1024u, 128u * 1024u * 1024u, 8000000, 100000,
                            NULL,  NULL};
}
void bc_report_prepared_free(BcReportPrepared *prepared) {
    if (prepared) {
        bc_string_free(&prepared->html);
        bc_string_free(&prepared->csv);
        bc_string_free(&prepared->portable_json);
        bc_string_free(&prepared->manifest_json);
        *prepared = (BcReportPrepared){0};
    }
}
BcStatus bc_report_prepare(BcAllocator *a, BcSchemaRegistry *schemas, BcReportFamily family,
                           yyjson_val *request, yyjson_val *snapshot, const BcReportContext *context,
                           const BcReportMetadata *metadata, const BcReportLimits *limits,
                           BcReportDiagnostics *diagnostics, BcReportPrepared *out, BcError *error) {
    if (out)
        *out = (BcReportPrepared){0};
    if (diagnostics)
        *diagnostics = (BcReportDiagnostics){0};
    if (!a || !schemas || !request || !snapshot || !metadata || !metadata->report_id ||
        !metadata->created_at || !metadata->created_by || !metadata->template_revision ||
        !metadata->renderer_build_hash || !metadata->snapshot_artifact_hash || !out ||
        (family != BC_REPORT_BASE && family != BC_REPORT_WHOLE_LIFE))
        return bc_error(error, BC_INVALID_INPUT, "REPORT_ARGUMENT_INVALID", "",
                        "Exact source, fixed server template/build metadata and output owner are required");
    Rp r = {.a = a,
            .schemas = schemas,
            .error = error,
            .family = family,
            .limits = limits ? *limits : bc_report_limits(),
            .metadata = metadata,
            .context = context ? *context : (BcReportContext){0},
            .request = request,
            .snapshot = snapshot};
    if (r.limits.max_output_bytes > BC_CALCULATION_PRIVATE_CANONICAL_BYTES ||
        r.limits.max_total_output_bytes > 4u * (size_t)BC_CALCULATION_PRIVATE_CANONICAL_BYTES)
        return bc_error(error, BC_RESOURCE_LIMIT, "REPORT_POLICY_LIMIT", "",
                        "Report artifact policy exceeds the finite private serializer ceiling");
    yyjson_alc allocator = {a->allocate, a->resize, a->release, a->context};
    r.doc = yyjson_mut_doc_new(&allocator);
    if (!r.doc)
        return rp_oom(&r);
    r.diagnostic_rows = rp_array(&r);
    r.attachment_plan = rp_array(&r);
    r.rights_rows = rp_array(&r);
    (void)rp_validate(&r);
    if (r.status == BC_OK)
        (void)rp_prepare_rights(&r);
    if (r.status == BC_OK)
        (void)rp_prepare_lines(&r);
    if (r.status == BC_OK)
        (void)rp_prepare_average_periods(&r);
    if (r.status == BC_OK)
        (void)rp_prepare_pv_numeric(&r);
    BcReportPrepared result = {.pdf_requested = r.pdf_requested};
    if (r.status == BC_OK)
        (void)rp_html(&r, &result.html);
    if (r.status == BC_OK && r.csv_requested)
        (void)rp_csv(&r, &result.csv);
    if (r.status == BC_OK && r.portable_requested)
        (void)rp_portable(&r, &result.portable_json, &result.portable_replay_complete);
    BcString *bytes[] = {&result.html, &result.csv, &result.portable_json};
    char *hashes[] = {result.html_hash, result.csv_hash, result.portable_json_hash};
    for (size_t i = 0; i < sizeof(bytes) / sizeof(*bytes) && r.status == BC_OK; ++i)
        if (bytes[i]->data)
            r.status = bc_sha256(bytes[i]->data, bytes[i]->len, hashes[i], error);
    if (r.status == BC_OK)
        (void)rp_manifest(&r, &result);
    if (diagnostics)
        *diagnostics = r.diagnostics;
    rp_cleanup(&r);
    if (r.status == BC_OK)
        *out = result;
    else
        bc_report_prepared_free(&result);
    return r.status;
}
