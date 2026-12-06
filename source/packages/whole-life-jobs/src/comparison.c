#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/whole_life_comparison.h"
#include "service_context.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    yyjson_val *value;
    const char *key, *stable;
    bool matched;
} Line;
static yyjson_val *get(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static const char *text(yyjson_val *v, const char *key) {
    const char *s = yyjson_get_str(get(v, key));
    return s ? s : "";
}
static BcStatus fail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "", "Whole-life comparison cannot safely use the requested snapshots");
}
static yyjson_mut_doc *document(BcAllocator *a) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    return yyjson_mut_doc_new(&alc);
}
static BcStatus frozen(BcAllocator *a, yyjson_mut_val *v, BcJson *out, BcError *e) {
    yyjson_alc alc = {a->allocate, a->resize, a->release, a->context};
    yyjson_doc *d = yyjson_mut_val_imut_copy(v, &alc);
    if (!d)
        return fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    *out = (BcJson){d, a};
    return BC_OK;
}
static bool put(yyjson_mut_doc *d, yyjson_mut_val *v, const char *key, const char *value) {
    return yyjson_mut_obj_add_strcpy(d, v, key, value);
}
static int key_order(const void *a, const void *b) {
    const Line *x = a, *y = b;
    int c = strcmp(x->key, y->key);
    if (!c)
        c = strcmp(text(get(x->value, "reporting_module"), "registry_revision_id"),
                   text(get(y->value, "reporting_module"), "registry_revision_id"));
    if (!c)
        c = strcmp(text(get(x->value, "reporting_module"), "module_id"),
                   text(get(y->value, "reporting_module"), "module_id"));
    if (!c)
        c = strcmp(text(x->value, "indicator_id"), text(y->value, "indicator_id"));
    return c ? c : strcmp(x->stable, y->stable);
}
static int stable_order(const void *a, const void *b) {
    return strcmp(((const Line *)a)->stable, ((const Line *)b)->stable);
}
static BcStatus check_cancel(const BcCalculationLimits *limits, BcError *e) {
    return limits->cancelled && limits->cancelled(limits->cancellation_context)
               ? fail(e, BC_CANCELLED, "COMPARISON_CANCELLED")
               : BC_OK;
}
static BcStatus verify(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *snapshot, yyjson_val *pin,
                       const BcCalculationLimits *limits, BcError *e) {
    BcStatus st = bc_schema_validate_ex(schemas, "whole_life", "ExtendedCalculationSnapshot", snapshot,
                                        BC_CALCULATION_PRIVATE_SCHEMA_STEPS, e);
    char hash[65];
    if (st == BC_OK && (strcmp(text(snapshot, "id"), text(pin, "id")) ||
                        strcmp(text(snapshot, "result_hash"), text(pin, "result_hash"))))
        st = fail(e, BC_CONFLICT, "EXT_COMPARISON_PIN_MISMATCH");
    if (st == BC_OK)
        st = bc_canonical_digest_ex(a, BC_CANONICAL_WHOLE_LIFE, snapshot, "result",
                                    BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
    if (st == BC_OK && strcmp(hash, text(snapshot, "result_hash")))
        st = fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_RESULT_INTEGRITY");
    if (st == BC_OK && yyjson_arr_size(get(snapshot, "lines")) > limits->max_lines)
        st = fail(e, BC_RESOURCE_LIMIT, "EXT_COMPARISON_LINE_LIMIT");
    yyjson_val *guard = get(snapshot, "publication_guard"),
               *assessment = get(snapshot, "assessment_revision_ref");
    BcStringView generation = bc_json_number(get(guard, "worker_fencing_token"));
    uint64_t fence = 0;
    if (st == BC_OK && (!generation.len || generation.len > 19))
        st = fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_FENCE_INVALID");
    for (size_t i = 0; st == BC_OK && i < generation.len; i++) {
        if (generation.data[i] < '0' || generation.data[i] > '9' ||
            fence > ((uint64_t)INT64_MAX - (uint64_t)(generation.data[i] - '0')) / 10)
            st = fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_FENCE_INVALID");
        else
            fence = fence * 10 + (uint64_t)(generation.data[i] - '0');
    }
    BcCalculationMetadata m = {text(snapshot, "id"),
                               text(snapshot, "created_at"),
                               text(snapshot, "created_by"),
                               text(guard, "job_id"),
                               fence,
                               text(assessment, "id"),
                               text(assessment, "content_hash")};
    BcJson replay = {0}, normalized = {0};
    BcCalculationDiagnostics diagnostics = {0};
    if (st == BC_OK)
        st = bc_calculate_whole_life_ex(a, schemas, get(snapshot, "input_bundle"), &m, limits, &diagnostics,
                                        &replay, e);
    yyjson_mut_doc *d = st == BC_OK ? document(a) : NULL;
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, snapshot) : NULL;
    /* Replay checks arithmetic and closure, while the original engine version
     * remains part of the independently verified source result seal. */
    bool ok = v && yyjson_mut_obj_put(
                       v, yyjson_mut_str(d, "engine_version"),
                       yyjson_mut_strcpy(d, text(yyjson_doc_get_root(replay.doc), "engine_version")));
    if (st == BC_OK)
        st = ok ? frozen(a, v, &normalized, e) : fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (st == BC_OK)
        st = bc_canonical_digest_ex(a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(normalized.doc), "result",
                                    BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, e);
    if (st == BC_OK && strcmp(hash, text(yyjson_doc_get_root(replay.doc), "result_hash")))
        st = fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_NUMERIC_REPLAY_MISMATCH");
    yyjson_mut_doc_free(d);
    bc_json_free(&normalized);
    bc_json_free(&replay);
    return st;
}
static BcStatus lines(BcAllocator *a, yyjson_val *snapshot, const char *report, Line **out, size_t *count,
                      BcError *e) {
    *out = NULL;
    *count = 0;
    size_t capacity = yyjson_arr_size(get(snapshot, "lines")), bytes = 0;
    if (!bc_size_multiply(capacity, sizeof(Line), &bytes))
        return fail(e, BC_RESOURCE_LIMIT, "EXT_COMPARISON_SIZE_OVERFLOW");
    Line *v = bc_alloc(a, bytes ? bytes : 1);
    if (!v)
        return fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_arr_iter it = yyjson_arr_iter_with(get(snapshot, "lines"));
    yyjson_val *line;
    while ((line = yyjson_arr_iter_next(&it)))
        if (!strcmp(text(line, "report_set_id"), report))
            v[(*count)++] = (Line){line, text(line, "coverage_key"), text(line, "stable_line_key"), false};
    qsort(v, *count, sizeof(*v), key_order);
    *out = v;
    return BC_OK;
}
static yyjson_val *report_view(yyjson_val *snapshot, const char *id) {
    yyjson_arr_iter it =
        yyjson_arr_iter_with(get(get(get(snapshot, "input_bundle"), "calculation_plan"), "report_sets"));
    yyjson_val *v;
    while ((v = yyjson_arr_iter_next(&it)))
        if (!strcmp(text(v, "report_set_id"), id))
            return v;
    return NULL;
}
static bool same_module(yyjson_val *a, yyjson_val *b) {
    return bc_json_equal(get(a, "reporting_module"), get(b, "reporting_module")) &&
           bc_json_equal(get(a, "indicator_id"), get(b, "indicator_id"));
}
static bool same_modules(Line *a, size_t n, Line *b, size_t m) {
    size_t i = 0, j = 0;
    while (i < n && j < m) {
        if (!same_module(a[i].value, b[j].value))
            return false;
        size_t next = i + 1;
        while (next < n && same_module(a[i].value, a[next].value))
            next++;
        i = next;
        next = j + 1;
        while (next < m && same_module(b[j].value, b[next].value))
            next++;
        j = next;
    }
    return i == n && j == m;
}
static BcStatus arithmetic(BcAllocator *a, BcDecimalOperation operation, BcStringView left,
                           BcStringView right, BcString *out, BcError *e) {
    uint32_t flags = 0;
    return bc_decimal_calculate(a, operation, BC_DECIMAL_STRICT_V1, left, right, out, &flags, e);
}
static BcStatus total(BcAllocator *a, Line *v, size_t count, const BcCalculationLimits *limits, BcString *out,
                      BcError *e) {
    BcStatus st = arithmetic(a, BC_DECIMAL_ADD, (BcStringView){"0", 1}, (BcStringView){"0", 1}, out, e);
    qsort(v, count, sizeof(*v), stable_order);
    for (size_t i = 0; i < count && st == BC_OK; i++)
        if (v[i].matched) {
            st = check_cancel(limits, e);
            BcString next = {0};
            if (st == BC_OK)
                st = arithmetic(a, BC_DECIMAL_ADD, (BcStringView){out->data, out->len},
                                bc_json_string(get(v[i].value, "result_kgco2e")), &next, e);
            bc_string_free(out);
            *out = next;
        }
    return st;
}
BcStatus bc_whole_life_compare(BcAllocator *a, BcSchemaRegistry *schemas, const char *id, yyjson_val *request,
                               yyjson_val *baseline, yyjson_val *alternative,
                               const BcCalculationLimits *given, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !id || !out)
        return fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_ARGUMENT");
    BcCalculationLimits limits = given ? *given : bc_calculation_limits();
    if (!limits.max_lines || limits.max_lines > 100000 || limits.max_operations < limits.max_lines * 2 ||
        !limits.max_reference_checks)
        return fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_LIMITS");
    BcStatus st = bc_schema_validate(schemas, "whole_life", "ExtendedComparisonRequest", request, e);
    if (st == BC_OK)
        st = verify(a, schemas, baseline, get(request, "baseline"), &limits, e);
    if (st == BC_OK)
        st = verify(a, schemas, alternative, get(request, "alternative"), &limits, e);
    const char *report = text(request, "report_set_id");
    yyjson_val *views[] = {report_view(baseline, report), report_view(alternative, report)};
    if (st == BC_OK && (!views[0] || !views[1]))
        st = fail(e, BC_INVALID_INPUT, "EXT_COMPARISON_REPORT_UNKNOWN");
    Line *v[2] = {0};
    size_t n[2] = {0};
    if (st == BC_OK)
        st = lines(a, baseline, report, &v[0], &n[0], e);
    if (st == BC_OK)
        st = lines(a, alternative, report, &v[1], &n[1], e);
    yyjson_mut_doc *d = st == BC_OK ? document(a) : NULL;
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *aligned = d ? yyjson_mut_arr(d) : NULL,
                   *omitted_a = d ? yyjson_mut_arr(d) : NULL, *omitted_b = d ? yyjson_mut_arr(d) : NULL,
                   *limitations = d ? yyjson_mut_arr(d) : NULL;
    bool ok = root && aligned && omitted_a && omitted_b && limitations;
    yyjson_val *ba = get(baseline, "input_bundle"), *bb = get(alternative, "input_bundle");
    bool incompatible =
        strcmp(text(baseline, "workspace_id"), text(alternative, "workspace_id")) ||
        strcmp(text(baseline, "project_id"), text(alternative, "project_id")) ||
        !bc_json_equal(get(get(ba, "policy"), "method"), get(get(bb, "policy"), "method")) ||
        !bc_json_equal(get(get(get(ba, "base_bundle"), "project_revision"), "reference_period"),
                       get(get(get(bb, "base_bundle"), "project_revision"), "reference_period")) ||
        !bc_json_equal(views[0], views[1]);
    size_t i = 0, j = 0, common = 0, omissions = 0;
    while (st == BC_OK && (i < n[0] || j < n[1])) {
        st = check_cancel(&limits, e);
        if (st != BC_OK)
            break;
        int order = i == n[0] ? 1 : j == n[1] ? -1 : strcmp(v[0][i].key, v[1][j].key);
        size_t ai = i, bj = j;
        if (order <= 0) {
            while (i < n[0] && !strcmp(v[0][i].key, v[0][ai].key))
                i++;
        }
        if (order >= 0) {
            while (j < n[1] && !strcmp(v[1][j].key, v[1][bj].key))
                j++;
        }
        if (!order) {
            ok = ok && yyjson_mut_arr_add_strcpy(d, aligned, v[0][ai].key);
            common++;
            if (!same_modules(v[0] + ai, i - ai, v[1] + bj, j - bj))
                incompatible = true;
            for (size_t k = ai; k < i; k++)
                v[0][k].matched = true;
            for (size_t k = bj; k < j; k++)
                v[1][k].matched = true;
        } else {
            ok = ok && yyjson_mut_arr_add_strcpy(d, order < 0 ? omitted_a : omitted_b,
                                                 order < 0 ? v[0][ai].key : v[1][bj].key);
            omissions++;
        }
    }
    if (!common)
        incompatible = true;
    unsigned service_differences = 0;
    if (st == BC_OK)
        st = bc_whole_life_service_context(a, baseline, alternative, report, &limits,
                                           &service_differences, e);
    if (service_differences)
        incompatible = true;
    bool complete = !strcmp(text(get(baseline, "coverage"), "profile_completeness"), "complete") &&
                    !strcmp(text(get(alternative, "coverage"), "profile_completeness"), "complete");
    if (st == BC_OK && !strcmp(text(request, "delta_mode"), "full_scope") &&
        (omissions || !complete || incompatible))
        st = fail(e, BC_CONFLICT, "EXT_COMPARISON_FULL_SCOPE_INCOMPLETE");
    BcString sums[2] = {{0}}, delta = {0}, saving = {0}, numerator = {0}, scaled = {0};
    if (st == BC_OK)
        st = total(a, v[0], n[0], &limits, &sums[0], e);
    if (st == BC_OK)
        st = total(a, v[1], n[1], &limits, &sums[1], e);
    if (st == BC_OK)
        st = arithmetic(a, BC_DECIMAL_SUBTRACT, (BcStringView){sums[1].data, sums[1].len},
                        (BcStringView){sums[0].data, sums[0].len}, &delta, e);
    int baseline_sign = 0;
    if (st == BC_OK)
        st = bc_decimal_compare_numbers((BcStringView){sums[0].data, sums[0].len}, (BcStringView){"0", 1},
                                        &baseline_sign, e);
    if (st == BC_OK && !incompatible && baseline_sign > 0) {
        st = arithmetic(a, BC_DECIMAL_SUBTRACT, (BcStringView){sums[0].data, sums[0].len},
                        (BcStringView){sums[1].data, sums[1].len}, &numerator, e);
        if (st == BC_OK)
            st = arithmetic(a, BC_DECIMAL_MULTIPLY, (BcStringView){numerator.data, numerator.len},
                            (BcStringView){"100", 3}, &scaled, e);
        if (st == BC_OK)
            st = arithmetic(a, BC_DECIMAL_DIVIDE, (BcStringView){scaled.data, scaled.len},
                            (BcStringView){sums[0].data, sums[0].len}, &saving, e);
    }
    const char *state = incompatible                                                       ? "incompatible"
                        : omissions || !strcmp(text(request, "delta_mode"), "conditional") ? "conditional"
                                                                                           : "comparable";
    const char *reason = incompatible         ? "incompatible_scope"
                         : baseline_sign == 0 ? "zero_baseline"
                         : baseline_sign < 0  ? "negative_baseline"
                                              : NULL;
    if (st == BC_OK) {
        ok = ok && put(d, root, "id", id) &&
             yyjson_mut_obj_add_val(d, root, "request", yyjson_val_mut_copy(d, request)) &&
             put(d, root, "status", state) &&
             yyjson_mut_obj_add_val(d, root, "aligned_coverage_keys", aligned) &&
             yyjson_mut_obj_add_val(d, root, "omitted_baseline_keys", omitted_a) &&
             yyjson_mut_obj_add_val(d, root, "omitted_alternative_keys", omitted_b) &&
             put(d, root, "baseline_known_kgco2e", sums[0].data) &&
             put(d, root, "alternative_known_kgco2e", sums[1].data) &&
             put(d, root, "delta_kgco2e", delta.data) &&
             put(d, root, "percent_policy", "positive_baseline_only_v1") &&
             (saving.data ? put(d, root, "percent_saving", saving.data)
                          : yyjson_mut_obj_add_null(d, root, "percent_saving")) &&
             (reason ? put(d, root, "percent_unavailable_reason", reason)
                     : yyjson_mut_obj_add_null(d, root, "percent_unavailable_reason")) &&
             yyjson_mut_obj_add_val(d, root, "limitations", limitations);
        if (strcmp(text(request, "delta_mode"), "full_scope"))
            ok = ok && yyjson_mut_arr_add_strcpy(
                           d, limitations, "Matched numeric scope only; no whole-building saving claim");
        if (incompatible)
            ok = ok && yyjson_mut_arr_add_strcpy(d, limitations,
                                                 "Method, report, reference-period or coverage module "
                                                 "contexts are incompatible; delta is unranked");
        if (service_differences & BC_SERVICE_CONTEXT_PURPOSE)
            ok = ok && yyjson_mut_arr_add_strcpy(
                           d, limitations, "Captured operational model purposes differ; no like-for-like saving claim");
        if (service_differences & BC_SERVICE_CONTEXT_NATURE)
            ok = ok && yyjson_mut_arr_add_strcpy(
                           d, limitations, "Captured operational source natures differ; no like-for-like saving claim");
        if (service_differences & BC_SERVICE_CONTEXT_REQUIREMENTS)
            ok = ok && yyjson_mut_arr_add_strcpy(
                           d, limitations, "Captured operational service, occupancy, schedule or comfort contexts differ; delta is unranked");
        if (!strcmp(text(request, "change_attribution"), "data_update"))
            ok =
                ok && yyjson_mut_arr_add_strcpy(
                          d, limitations, "Data update; numerical change does not establish a design saving");
        yyjson_mut_doc_set_root(d, root);
        BcJson unhashed = {0};
        char hash[65];
        st = ok ? frozen(a, root, &unhashed, e) : fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        if (st == BC_OK)
            st = bc_canonical_digest(a, BC_CANONICAL_WHOLE_LIFE, yyjson_doc_get_root(unhashed.doc), "record",
                                     hash, e);
        if (st == BC_OK && !put(d, root, "content_hash", hash))
            st = fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
        if (st == BC_OK)
            st = frozen(a, root, out, e);
        if (st == BC_OK)
            st = bc_schema_validate(schemas, "whole_life", "ExtendedComparison",
                                    yyjson_doc_get_root(out->doc), e);
        bc_json_free(&unhashed);
    }
    for (size_t k = 0; k < 2; k++) {
        bc_free(a, v[k]);
        bc_string_free(&sums[k]);
    }
    bc_string_free(&delta);
    bc_string_free(&saving);
    bc_string_free(&numerator);
    bc_string_free(&scaled);
    yyjson_mut_doc_free(d);
    if (st != BC_OK)
        bc_json_free(out);
    return st;
}
