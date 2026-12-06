#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/operational_models.h"
#include "bc/operational_source_schema.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    BcPvSourceLimits limits;
    size_t operations;
    BcError *error;
} Pv;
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
    if (p->limits.stop && atomic_load(p->limits.stop))
        return fail(p->error, BC_CANCELLED, "PV_SOURCE_CANCELLED");
    if (++p->operations > p->limits.max_operations)
        return fail(p->error, BC_RESOURCE_LIMIT, "PV_SOURCE_OPERATION_LIMIT");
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
BcPvSourceLimits bc_pv_source_limits(void) {
    return (BcPvSourceLimits){BC_PV_SOURCE_BYTES, 256, NULL};
}
bool bc_operational_model_is_pv(yyjson_val *model) {
    return is(get(get(model, "tool"), "name"), BC_PV_SOURCE_TOOL);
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
static BcStatus model_binding(Pv *p, yyjson_val *source, const BcPvSourcePin *pin, const BcPvSourceContext *c,
                              char model_hash[65]) {
    yyjson_val *model = c->model, *tool = get(model, "tool"),
               *manifest = get(model, "external_input_manifest");
    BcStatus status =
        bc_schema_validate(p->schemas, "whole_life", "OperationalModelRevision", model, p->error);
    if (status == BC_OK &&
        (!bc_operational_model_is_pv(model) || !is(get(tool, "engine_version"), "1") ||
         !is(get(tool, "adapter_version"), "0.1.0") || !is(get(model, "model_kind"), "reviewed_manual") ||
         !is(get(model, "purpose"), "operational_prediction")))
        status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_MODEL_CAPABILITY_MISMATCH");
    if (status == BC_OK &&
        (!source_pin(get(model, "source_artifact_ref"), pin) ||
         !source_pin(get(manifest, "artifact_ref"), pin) || !is(get(manifest, "content_hash"), pin->sha256) ||
         !is(get(manifest, "locator"), BC_PV_SOURCE_LOCATOR)))
        status = fail(p->error, BC_INVALID_INPUT, "PV_MODEL_SOURCE_MISMATCH");
    yyjson_val *coverage = get(model, "coverage_manifest"), *row = yyjson_arr_get(coverage, 0);
    if (status == BC_OK &&
        (yyjson_arr_size(coverage) != 1 ||
         !bc_json_equal(get(row, "coverage_id"), get(source, "physical_scope_id")) ||
         !is(get(row, "service_id"), "on_site_electricity_balance") ||
         !is(get(row, "energy_boundary"), "on_site_generation") ||
         yyjson_get_bool(get(row, "selected_for_calculation")) || yyjson_arr_size(get(row, "zone_ids")) ||
         yyjson_arr_size(get(row, "system_ids")) ||
         !bc_json_equal(get(row, "interval"), get(source, "interval")) ||
         yyjson_arr_size(get(row, "included_process_ids")) != 1 ||
         !is(yyjson_arr_get(get(row, "included_process_ids"), 0), "pv_nonstorage_balance_v1")))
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
                if (bc_json_equal(get(get(item, "model_ref"), "id"), get(model, "id"))) {
                    status = fail(p->error, BC_CAPABILITY_UNAVAILABLE, "PV_NUMERIC_OUTPUT_UNSUPPORTED");
                    break;
                }
            }
        }
    }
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
BcStatus bc_pv_source_check(BcAllocator *a, BcSchemaRegistry *schemas, BcStringView bytes,
                            const BcPvSourcePin *pin, const BcPvSourceContext *c,
                            const BcPvSourceLimits *provided, BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !pin || !c || !out || !bytes.data || !bytes.len || !c->workspace_id ||
        !c->project_id || !pin->artifact_id || !hash(pin->sha256) || pin->byte_length != bytes.len)
        return fail(e, BC_INVALID_INPUT, "PV_SOURCE_ARGUMENT_INVALID");
    Pv p = {a, schemas, provided ? *provided : bc_pv_source_limits(), 0, e};
    if (!p.limits.max_source_bytes || p.limits.max_source_bytes > BC_PV_SOURCE_BYTES ||
        !p.limits.max_operations || p.limits.max_operations > 2048)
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
        status = bc_schema_validate(schemas, "energy_rt", "PvSourceDocument", v, e);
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
    if (status == BC_OK)
        status = step(&p);
    yyjson_mut_doc *d = document(a);
    yyjson_mut_val *root = d ? yyjson_mut_obj(d) : NULL, *artifact = d ? yyjson_mut_obj(d) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, root);
    bool ok =
        root && artifact && string(d, root, "guard_id", "pv-source-balance") &&
        string(d, root, "guard_revision", "0.1.0") &&
        string(d, root, "source_schema_sha256", BC_PV_SOURCE_SCHEMA_SHA256) &&
        string(d, root, "workspace_id", c->workspace_id) && string(d, root, "project_id", c->project_id) &&
        string(d, artifact, "artifact_id", pin->artifact_id) &&
        string(d, artifact, "content_hash", pin->sha256) &&
        yyjson_mut_obj_add_uint(d, artifact, "byte_length", pin->byte_length) &&
        string(d, artifact, "media_type", BC_PV_SOURCE_MEDIA) &&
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
        yyjson_mut_obj_add_false(d, root, "normative");
    if (status == BC_OK)
        status = ok ? freeze(&p, d, out) : fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    if (status == BC_OK)
        status = bc_schema_validate(schemas, "energy_rt", "PvSourceCheck", yyjson_doc_get_root(out->doc), e);
    if (status != BC_OK)
        bc_json_free(out);
    yyjson_mut_doc_free(d);
    bc_string_free(&balance);
    bc_json_free(&source);
    return status;
}
BcStatus bc_operational_capture_validate(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *capture,
                                         BcError *e) {
    BcStatus status = bc_schema_validate(schemas, "energy_rt", "SnapshotCapture", capture, e);
    char digest[65];
    if (status == BC_OK)
        status = bc_canonical_digest(a, BC_CANONICAL_BASE, capture, "record", digest, e);
    if (status == BC_OK && (!is(get(capture, "content_hash"), digest) ||
                            !is(get(capture, "source_schema_sha256"), BC_PV_SOURCE_SCHEMA_SHA256)))
        status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_HASH_OR_SCHEMA_MISMATCH");
    size_t count = yyjson_arr_size(get(capture, "checks"));
    if (status == BC_OK && (!count || count > BC_PV_SOURCE_MAX_MODELS))
        status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_CHECKS_INVALID");
    Pv p = {a, schemas, bc_pv_source_limits(), 0, e};
    yyjson_arr_iter checks = yyjson_arr_iter_with(get(capture, "checks"));
    yyjson_val *row;
    while (status == BC_OK && (row = yyjson_arr_iter_next(&checks))) {
        if (!bc_json_equal(get(row, "workspace_id"), get(capture, "workspace_id")) ||
            !bc_json_equal(get(row, "project_id"), get(capture, "project_id")) ||
            !is(get(row, "balance_state"), "balanced") || !is(get(row, "residual_kwh"), "0") ||
            !yyjson_get_bool(get(row, "calculation_allowed")) || yyjson_is_null(get(row, "model_revision")) ||
            yyjson_is_null(get(row, "resource_revision")) || yyjson_is_null(get(row, "policy_revision")) ||
            !is(get(row, "source_schema_sha256"), BC_PV_SOURCE_SCHEMA_SHA256) ||
            !bc_json_equal(get(get(row, "document"), "workspace_id"), get(capture, "workspace_id")) ||
            !bc_json_equal(get(get(row, "document"), "project_id"), get(capture, "project_id")) ||
            yyjson_is_null(get(row, "model_input_hash")) ||
            !contains(get(capture, "source_pins"), get(row, "source")))
            status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_SOURCE_BINDING_MISMATCH");
        BcString balance = {0};
        if (status == BC_OK)
            status = residual(&p, get(row, "document"), &balance);
        if (status == BC_OK && (balance.len != 1 || balance.data[0] != '0'))
            status = fail(e, BC_INVALID_INPUT, "PV_CAPTURE_BALANCE_MISMATCH");
        bc_string_free(&balance);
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
BcStatus bc_operational_capture_sources(BcAllocator *a, BcSchemaRegistry *schemas, yyjson_val *capture,
                                        BcJson *out, BcError *e) {
    if (out)
        *out = (BcJson){0};
    if (!a || !schemas || !out)
        return fail(e, BC_INVALID_INPUT, "PV_CAPTURE_ARGUMENT_INVALID");
    BcStatus status = bc_operational_capture_validate(a, schemas, capture, e);
    yyjson_mut_doc *d = document(a);
    yyjson_mut_val *v = d ? yyjson_val_mut_copy(d, get(capture, "source_pins")) : NULL;
    if (d)
        yyjson_mut_doc_set_root(d, v);
    Pv p = {a, schemas, bc_pv_source_limits(), 0, e};
    if (status == BC_OK)
        status = v ? freeze(&p, d, out) : fail(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED");
    yyjson_mut_doc_free(d);
    return status;
}
