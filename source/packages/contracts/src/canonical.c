#include "bc/canonical.h"
#include "bc/decimal.h"
#include <openssl/evp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define OUTPUT_LIMIT (32u * 1024u * 1024u)
typedef struct {
    BcAllocator *allocator;
    char *data;
    size_t len, capacity, limit;
    EVP_MD_CTX *digest;
    const char *const *excluded;
    size_t excluded_count;
    BcError *error;
} Buffer;
typedef struct {
    yyjson_val *key, *value;
    BcString first, second;
    size_t index;
} Item;
static BcStatus oom(BcError *e) {
    return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Canonical allocation failed");
}
static BcStatus append(Buffer *b, const char *p, size_t n) {
    if (n > b->limit - b->len)
        return bc_error(b->error, BC_RESOURCE_LIMIT, "CANONICAL_BYTE_LIMIT", "",
                        "Canonical output exceeds byte limit");
    if (b->digest) {
        if (n && EVP_DigestUpdate(b->digest, p, n) != 1)
            return bc_error(b->error, BC_INTERNAL_ERROR, "DIGEST_FAILED", "", "SHA-256 failed");
        b->len += n;
        return BC_OK;
    }
    size_t needed = b->len + n + 1;
    if (needed > b->capacity) {
        size_t capacity = b->capacity ? b->capacity : 256;
        while (capacity < needed) {
            if (capacity > b->limit / 2u) {
                capacity = b->limit + 1u;
                break;
            }
            capacity *= 2;
        }
        char *next = bc_resize(b->allocator, b->data, b->capacity, capacity);
        if (!next)
            return oom(b->error);
        b->data = next;
        b->capacity = capacity;
    }
    if (n) {
        memcpy(b->data + b->len, p, n);
    }
    b->len += n;
    b->data[b->len] = '\0';
    return BC_OK;
}
static int bytes_compare(const char *x, size_t nx, const char *y, size_t ny) {
    size_t n = nx < ny ? nx : ny;
    int c = memcmp(x, y, n);
    return c ? c : (nx > ny) - (nx < ny);
}
static int object_compare(const void *a, const void *b) {
    const Item *x = a, *y = b;
    return bytes_compare(yyjson_get_str(x->key), yyjson_get_len(x->key), yyjson_get_str(y->key),
                         yyjson_get_len(y->key));
}
static int array_compare(const void *a, const void *b) {
    const Item *x = a, *y = b;
    int c = bytes_compare(x->first.data, x->first.len, y->first.data, y->first.len);
    if (!c)
        c = bytes_compare(x->second.data ? x->second.data : "", x->second.len,
                          y->second.data ? y->second.data : "", y->second.len);
    return c ? c : (x->index > y->index) - (x->index < y->index);
}
static bool named(const char *name, const char *const *set, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (strcmp(name, set[i]) == 0)
            return true;
    return false;
}
static BcStatus encode(Buffer *, BcCanonicalProfile, yyjson_val *, const char *, size_t);
static BcStatus copy_string(BcAllocator *a, BcStringView value, BcString *out, BcError *e) {
    char *p = bc_alloc(a, value.len + 1);
    if (!p)
        return oom(e);
    if (value.len) {
        memcpy(p, value.data, value.len);
    }
    p[value.len] = '\0';
    *out = (BcString){p, value.len, a};
    return BC_OK;
}
static BcStatus json_string(Buffer *b, yyjson_val *v) {
    yyjson_alc a = {b->allocator->allocate, b->allocator->resize, b->allocator->release,
                    b->allocator->context};
    size_t size = 0;
    char *encoded = yyjson_val_write_opts(v, YYJSON_WRITE_LOWERCASE_HEX, &a, &size, NULL);
    if (!encoded)
        return oom(b->error);
    BcStatus status = append(b, encoded, size);
    bc_free(b->allocator, encoded);
    return status;
}
static BcStatus sort_key(BcAllocator *a, yyjson_val *v, BcString *out, BcError *e) {
    Buffer b = {.allocator = a, .limit = OUTPUT_LIMIT, .error = e};
    BcStatus status = encode(&b, BC_CANONICAL_JSON, v, "", 0);
    if (status != BC_OK) {
        bc_free(a, b.data);
        return status;
    }
    *out = (BcString){b.data, b.len, a};
    return BC_OK;
}
static BcStatus field_key(BcAllocator *a, yyjson_val *v, const char *key, BcString *out, BcError *e) {
    yyjson_val *value = yyjson_obj_get(v, key);
    if (!value)
        return copy_string(a, (BcStringView){"", 0}, out, e);
    if (!yyjson_is_str(value))
        return bc_error(e, BC_INVALID_INPUT, "CANONICAL_KEY_TYPE", "",
                        "Entity ordering key must be a string");
    return copy_string(a, bc_json_string(value), out, e);
}
static BcStatus prepare_array(Buffer *b, BcCanonicalProfile profile, const char *member, Item *items,
                              size_t count, bool *sort) {
    static const char *const base_sets[] = {"evidence_ids",       "covered_module_ids",
                                            "atomic_module_ids",  "factor_observation_ids",
                                            "allowed_indicators", "element_scope_rule_ids"};
    static const char *const base_entities[] = {"quantity_observations",
                                                "factor_observations",
                                                "conversions",
                                                "mapping_decisions",
                                                "evidence",
                                                "product_revisions",
                                                "material_uses",
                                                "application_requirements",
                                                "lifecycle_events",
                                                "physical_flows",
                                                "review_decisions",
                                                "declaration_revisions",
                                                "transport_plans",
                                                "energy_inputs",
                                                "water_inputs",
                                                "modules",
                                                "units",
                                                "rules",
                                                "report_sets",
                                                "lines",
                                                "mapping_rules",
                                                "quantity_selections",
                                                "biogenic_stock_records",
                                                "dataset_manifests",
                                                "resource_revisions"};
    static const char *const base_keys[] = {"stable_line_key", "id",      "module_id",
                                            "unit_id",         "rule_id", "report_set_id"};
    static const char *const ext_sets[] = {
        "required_resource_types", "active_routes",         "base_line_keys",
        "aligned_coverage_keys",   "omitted_baseline_keys", "omitted_alternative_keys",
        "included_process_ids",    "covered_epd_processes", "report_set_ids",
        "applicable_carrier_ids",  "permitted_energy_bases"};
    static const char *const ext_entities[] = {"contexts",
                                               "areas",
                                               "factors",
                                               "conversions",
                                               "construction_activities",
                                               "models",
                                               "buildings",
                                               "zones",
                                               "envelope",
                                               "use_schedules",
                                               "climate",
                                               "systems",
                                               "equipment",
                                               "refrigerant_inventories",
                                               "refrigerant_movements",
                                               "demands",
                                               "delivered",
                                               "intensities",
                                               "demand_conversions",
                                               "energy_balances",
                                               "water_inputs",
                                               "events",
                                               "declared_aggregations",
                                               "treatment_flows",
                                               "shipments",
                                               "legs",
                                               "reviews",
                                               "rules",
                                               "resource_revision_refs",
                                               "resource_revisions",
                                               "units",
                                               "process_owners",
                                               "required_coverage",
                                               "report_sets",
                                               "carriers",
                                               "energy_source_allocations",
                                               "module_mappings",
                                               "branches"};
    bool set = profile == BC_CANONICAL_BASE
                   ? named(member, base_sets, sizeof(base_sets) / sizeof(base_sets[0]))
                   : profile == BC_CANONICAL_WHOLE_LIFE &&
                         named(member, ext_sets, sizeof(ext_sets) / sizeof(ext_sets[0]));
    bool entity = profile == BC_CANONICAL_BASE
                      ? named(member, base_entities, sizeof(base_entities) / sizeof(base_entities[0]))
                      : profile == BC_CANONICAL_WHOLE_LIFE &&
                            named(member, ext_entities, sizeof(ext_entities) / sizeof(ext_entities[0]));
    bool support = profile == BC_CANONICAL_WHOLE_LIFE && strcmp(member, "base_support_refs") == 0;
    *sort = set || entity || support;
    if (!*sort)
        return BC_OK;
    for (size_t i = 0; i < count; ++i) {
        BcStatus status = BC_OK;
        yyjson_val *v = items[i].value;
        if (set) {
            status = sort_key(b->allocator, v, &items[i].first, b->error);
        } else if (support) {
            status = field_key(b->allocator, v, "definition", &items[i].first, b->error);
            if (status == BC_OK)
                status =
                    field_key(b->allocator, yyjson_obj_get(v, "revision"), "id", &items[i].second, b->error);
        } else if (profile == BC_CANONICAL_BASE) {
            const char *key = NULL;
            for (size_t j = 0; j < sizeof(base_keys) / sizeof(base_keys[0]); ++j)
                if (yyjson_obj_get(v, base_keys[j])) {
                    key = base_keys[j];
                    break;
                }
            status = key ? field_key(b->allocator, v, key, &items[i].first, b->error)
                         : sort_key(b->allocator, v, &items[i].first, b->error);
        } else {
            status = field_key(b->allocator, v, "resource_type", &items[i].first, b->error);
            static const char *const keys[] = {"id", "coverage_key", "unit_id", "report_set_id",
                                               "carrier_id"};
            const char *key = "id";
            for (size_t j = 0; j < sizeof(keys) / sizeof(keys[0]); ++j)
                if (yyjson_obj_get(v, keys[j])) {
                    key = keys[j];
                    break;
                }
            if (status == BC_OK)
                status = field_key(b->allocator, v, key, &items[i].second, b->error);
        }
        if (status != BC_OK)
            return status;
    }
    qsort(items, count, sizeof(*items), array_compare);
    return BC_OK;
}
static BcStatus encode(Buffer *b, BcCanonicalProfile profile, yyjson_val *v, const char *member,
                       size_t depth) {
    if (depth > 64)
        return bc_error(b->error, BC_RESOURCE_LIMIT, "CANONICAL_DEPTH_LIMIT", "",
                        "Canonical nesting exceeds limit");
    if (yyjson_is_obj(v) || yyjson_is_arr(v)) {
        bool object = yyjson_is_obj(v);
        size_t n = object ? yyjson_obj_size(v) : yyjson_arr_size(v), size = 0;
        if (!bc_size_multiply(n, sizeof(Item), &size))
            return bc_error(b->error, BC_RESOURCE_LIMIT, "CANONICAL_SIZE_OVERFLOW", "",
                            "Collection size overflow");
        Item *items = bc_alloc(b->allocator, size ? size : 1);
        if (!items)
            return oom(b->error);
        memset(items, 0, size);
        if (object) {
            yyjson_obj_iter it = yyjson_obj_iter_with(v);
            yyjson_val *key;
            size_t index = 0;
            while ((key = yyjson_obj_iter_next(&it))) {
                if (!depth && b->excluded && strlen(yyjson_get_str(key)) == yyjson_get_len(key) &&
                    named(yyjson_get_str(key), b->excluded, b->excluded_count))
                    continue;
                items[index] = (Item){.key = key, .value = yyjson_obj_iter_get_val(key), .index = index};
                ++index;
            }
            n = index;
            qsort(items, n, sizeof(*items), object_compare);
        } else {
            yyjson_arr_iter it = yyjson_arr_iter_with(v);
            yyjson_val *item;
            size_t i = 0;
            while ((item = yyjson_arr_iter_next(&it))) {
                items[i] = (Item){.value = item, .index = i};
                i++;
            }
        }
        bool sort = false;
        BcStatus status = object ? BC_OK : prepare_array(b, profile, member, items, n, &sort);
        (void)sort;
        if (status == BC_OK)
            status = append(b, object ? "{" : "[", 1);
        for (size_t i = 0; i < n && status == BC_OK; ++i) {
            if (i)
                status = append(b, ",", 1);
            if (status == BC_OK && object) {
                status = json_string(b, items[i].key);
                if (status == BC_OK)
                    status = append(b, ":", 1);
            }
            if (status == BC_OK) {
                const char *next = object ? yyjson_get_str(items[i].key) : "";
                if (object && memchr(next, 0, yyjson_get_len(items[i].key))) {
                    next = "";
                }
                status = encode(b, profile, items[i].value, next, depth + 1);
            }
        }
        if (status == BC_OK)
            status = append(b, object ? "}" : "]", 1);
        for (size_t i = 0; i < n; ++i) {
            bc_string_free(&items[i].first);
            bc_string_free(&items[i].second);
        }
        bc_free(b->allocator, items);
        return status;
    }
    if (yyjson_is_raw(v)) {
        BcStringView raw = bc_json_number(v);
        if (profile == BC_CANONICAL_JSON) {
            BcString normal = {0};
            BcStatus status = bc_decimal_normalize_number(b->allocator, raw, &normal, b->error);
            if (status == BC_OK)
                status = append(b, normal.data, normal.len);
            bc_string_free(&normal);
            return status;
        }
        size_t i = raw.len && raw.data[0] == '-' ? 1u : 0u;
        if (i >= raw.len)
            return bc_error(b->error, BC_INVALID_INPUT, "CANONICAL_NUMBER", "", "Canonical integer required");
        for (; i < raw.len; ++i)
            if (raw.data[i] < '0' || raw.data[i] > '9')
                return bc_error(b->error, BC_INVALID_INPUT, "CANONICAL_NUMBER", "",
                                "Canonical profiles require integer JSON numbers");
        if (raw.len == 2 && memcmp(raw.data, "-0", 2) == 0)
            return bc_error(b->error, BC_INVALID_INPUT, "CANONICAL_NUMBER", "",
                            "Negative integer zero is not canonical");
        return append(b, raw.data, raw.len);
    }
    if (yyjson_is_str(v) || yyjson_is_bool(v) || yyjson_is_null(v))
        return json_string(b, v);
    return bc_error(b->error, BC_INVALID_INPUT, "CANONICAL_VALUE", "", "Unsupported canonical value");
}
BcStatus bc_canonical_encode(BcAllocator *a, BcCanonicalProfile profile, yyjson_val *value,
                             const char *member, BcString *out, BcError *e) {
    return bc_canonical_encode_ex(a, profile, value, member, OUTPUT_LIMIT, out, e);
}
BcStatus bc_canonical_encode_ex(BcAllocator *a, BcCanonicalProfile profile, yyjson_val *value,
                                const char *member, size_t max_output_bytes, BcString *out, BcError *e) {
    if (!out || !a || !value)
        return bc_error(e, BC_INVALID_INPUT, "CANONICAL_ARGUMENT", "", "Canonical input and output required");
    *out = (BcString){0};
    if (!max_output_bytes || max_output_bytes == SIZE_MAX)
        return bc_error(e, BC_INVALID_INPUT, "CANONICAL_LIMIT_INVALID", "", "Finite output byte limit required");
    if (profile < BC_CANONICAL_BASE || profile > BC_CANONICAL_JSON)
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "CANONICAL_PROFILE_UNKNOWN", "",
                        "Unknown canonical profile");
    Buffer b = {.allocator = a, .limit = max_output_bytes, .error = e};
    BcStatus status = encode(&b, profile, value, member ? member : "", 0);
    if (status != BC_OK) {
        bc_free(a, b.data);
        return status;
    }
    *out = (BcString){b.data, b.len, a};
    return BC_OK;
}
BcStatus bc_sha256(const void *data, size_t size, char out[65], BcError *e) {
    if (!out || (!data && size))
        return bc_error(e, BC_INVALID_INPUT, "OUTPUT_REQUIRED", "", "Hash output required");
    out[0] = '\0';
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx)
        return oom(e);
    bool ok = EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1 && EVP_DigestUpdate(ctx, data, size) == 1 &&
              EVP_DigestFinal_ex(ctx, digest, &n) == 1 && n == 32;
    EVP_MD_CTX_free(ctx);
    if (!ok)
        return bc_error(e, BC_INTERNAL_ERROR, "DIGEST_FAILED", "", "SHA-256 failed");
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; ++i) {
        out[i * 2] = hex[digest[i] >> 4];
        out[i * 2 + 1] = hex[digest[i] & 15u];
    }
    out[64] = '\0';
    return BC_OK;
}
static yyjson_mut_val *copy_fields(yyjson_mut_doc *doc, yyjson_val *value, const char *const *excluded,
                                   size_t count) {
    if (!yyjson_is_obj(value))
        return NULL;
    yyjson_mut_val *out = yyjson_mut_obj(doc);
    if (!out)
        return NULL;
    yyjson_obj_iter it = yyjson_obj_iter_with(value);
    yyjson_val *key;
    while ((key = yyjson_obj_iter_next(&it))) {
        if (strlen(yyjson_get_str(key)) == yyjson_get_len(key) && named(yyjson_get_str(key), excluded, count))
            continue;
        yyjson_mut_val *k = yyjson_mut_strncpy(doc, yyjson_get_str(key), yyjson_get_len(key));
        yyjson_mut_val *v = yyjson_val_mut_copy(doc, yyjson_obj_iter_get_val(key));
        if (!k || !v || !yyjson_mut_obj_add(out, k, v))
            return NULL;
    }
    return out;
}
static bool add_copy(yyjson_mut_doc *doc, yyjson_mut_val *out, const char *key, yyjson_val *value) {
    return value && yyjson_mut_obj_add_val(doc, out, key, yyjson_val_mut_copy(doc, value));
}
static bool add_pin(BcAllocator *a, yyjson_mut_doc *doc, yyjson_mut_val *out, const char *key,
                    yyjson_val *source, BcError *e) {
    yyjson_val *id = yyjson_obj_get(source, "id"), *hash = yyjson_obj_get(source, "content_hash");
    if (!id)
        return false;
    yyjson_mut_val *pin = yyjson_mut_obj(doc);
    if (!pin || !add_copy(doc, pin, "id", id))
        return false;
    if (hash) {
        if (!add_copy(doc, pin, "content_hash", hash))
            return false;
    } else {
        char digest[65];
        if (bc_canonical_digest(a, BC_CANONICAL_BASE, source, "record", digest, e) != BC_OK)
            return false;
        if (!yyjson_mut_obj_add_strcpy(doc, pin, "content_hash", digest))
            return false;
    }
    return yyjson_mut_obj_add_val(doc, out, key, pin);
}
static BcStatus select_lines(BcAllocator *a, yyjson_mut_doc *doc, yyjson_mut_val *out, yyjson_val *source,
                             bool base, BcError *e) {
    yyjson_val *array = yyjson_obj_get(source, "lines");
    if (!yyjson_is_arr(array))
        return bc_error(e, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "/lines", "Result lines required");
    size_t count = yyjson_arr_size(array), bytes = 0;
    if (!bc_size_multiply(count, sizeof(Item), &bytes))
        return bc_error(e, BC_RESOURCE_LIMIT, "CANONICAL_SIZE_OVERFLOW", "", "Result size overflow");
    Item *items = bc_alloc(a, bytes ? bytes : 1);
    if (!items)
        return oom(e);
    memset(items, 0, bytes);
    BcStatus status = BC_OK;
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < count && status == BC_OK; ++i) {
        items[i].value = yyjson_arr_iter_next(&it);
        items[i].index = i;
        status = field_key(a, items[i].value, "stable_line_key", &items[i].first, e);
    }
    yyjson_mut_val *lines = yyjson_mut_arr(doc);
    if (!lines)
        status = oom(e);
    if (status == BC_OK) {
        qsort(items, count, sizeof(*items), array_compare);
        const char *const excluded[] = {"id", "created_at", "created_by"};
        for (size_t i = 0; i < count; ++i) {
            yyjson_mut_val *line = copy_fields(doc, items[i].value, excluded, base ? 3u : 1u);
            if (!line || !yyjson_mut_arr_append(lines, line)) {
                status = oom(e);
                break;
            }
        }
    }
    if (status == BC_OK && !yyjson_mut_obj_add_val(doc, out, "lines", lines))
        status = oom(e);
    for (size_t i = 0; i < count; ++i) {
        bc_string_free(&items[i].first);
    }
    bc_free(a, items);
    return status;
}
static bool pin_source_valid(yyjson_val *value) {
    yyjson_val *hash = yyjson_obj_get(value, "content_hash");
    return yyjson_is_str(yyjson_obj_get(value, "id")) && (!hash || yyjson_is_str(hash));
}
static BcStatus preimage_fields(BcCanonicalProfile profile, yyjson_val *source, const char *kind,
                                BcError *error) {
    if (profile == BC_CANONICAL_WHOLE_LIFE && strcmp(kind, "input") == 0) {
        const char *const keys[] = {"contract_version", "base_contract_version",   "project_id",
                                    "purpose",          "required_resource_types", "calculation_plan"};
        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
            if (!yyjson_obj_get(source, keys[i]))
                return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "",
                                "Input preimage field missing");
        if (!yyjson_is_str(yyjson_obj_get(yyjson_obj_get(source, "base_bundle"), "input_hash")) ||
            !yyjson_is_str(
                yyjson_obj_get(yyjson_obj_get(source, "base_calculation_snapshot"), "result_hash")) ||
            !pin_source_valid(yyjson_obj_get(source, "scenario_revision")) ||
            !pin_source_valid(yyjson_obj_get(source, "policy")))
            return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "", "Input preimage pin missing");
        const char *const names[] = {"resource_revisions", "base_support_records"};
        for (size_t which = 0; which < 2; ++which) {
            yyjson_val *array = yyjson_obj_get(source, names[which]);
            if (!yyjson_is_arr(array))
                return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "",
                                "Input pin array missing");
            for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
                yyjson_val *row = yyjson_arr_get(array, i);
                if (!yyjson_is_str(yyjson_obj_get(row, which ? "definition" : "resource_type")) ||
                    !pin_source_valid(which ? yyjson_obj_get(row, "record") : row))
                    return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "",
                                    "Input pin entry missing");
            }
        }
    }
    if (profile != BC_CANONICAL_QUANTITY && strcmp(kind, "result") == 0) {
        if (!yyjson_is_str(yyjson_obj_get(yyjson_obj_get(source, "input_bundle"), "input_hash")))
            return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "", "Result input hash missing");
        if (profile == BC_CANONICAL_WHOLE_LIFE) {
            const char *const names[] = {"engine_version", "engine_capability", "coverage", "report_totals",
                                         "state"};
            for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
                if (!yyjson_obj_get(source, names[i]))
                    return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "",
                                    "Result preimage field missing");
            if (!yyjson_is_str(yyjson_obj_get(yyjson_obj_get(source, "base_result_ref"), "result_hash")))
                return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "",
                                "Base result hash missing");
        }
        yyjson_val *lines = yyjson_obj_get(source, "lines");
        if (!yyjson_is_arr(lines))
            return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "/lines", "Result lines missing");
        for (size_t i = 0; i < yyjson_arr_size(lines); ++i)
            if (!yyjson_is_str(yyjson_obj_get(yyjson_arr_get(lines, i), "stable_line_key")))
                return bc_error(error, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "/lines",
                                "Result line key missing");
    }
    return BC_OK;
}
static BcStatus preimage(BcAllocator *a, BcCanonicalProfile profile, yyjson_val *source, const char *kind,
                         yyjson_mut_doc *doc, yyjson_mut_val **result, BcError *e) {
    static const char *const record[] = {"content_hash"}, *const state[] = {"state_hash"};
    static const char *const base_input[] = {"id", "created_at", "created_by", "input_hash"};
    static const char *const base_preview[] = {"id", "created_at", "created_by", "preview_hash",
                                               "expires_at"};
    static const char *const ext_preview[] = {"id", "preview_hash", "expires_at"};
    static const char *const base_result[] = {"id",
                                              "created_at",
                                              "created_by",
                                              "result_hash",
                                              "published_at",
                                              "newer_changes_available",
                                              "publication_guard",
                                              "assessment_revision_ref",
                                              "input_bundle",
                                              "lines"};
    yyjson_mut_val *out = NULL;
    if (profile == BC_CANONICAL_QUANTITY) {
        const char *exclude = strcmp(kind, "record") == 0 ? "content_hash"
                              : strcmp(kind, "none") == 0 ? NULL
                                                          : kind;
        yyjson_mut_val *payload = copy_fields(doc, source, &exclude, exclude ? 1u : 0u);
        out = yyjson_mut_obj(doc);
        if (!payload || !out ||
            !yyjson_mut_obj_add_str(doc, out, "canonicalization_version", "quantity-import-canonical-v2") ||
            !yyjson_mut_obj_add_val(doc, out, "value", payload))
            return oom(e);
    } else if (strcmp(kind, "record") == 0) {
        out = copy_fields(doc, source, record, 1);
    } else if (strcmp(kind, "state") == 0) {
        out = copy_fields(doc, source, state, 1);
    } else if (strcmp(kind, "preview") == 0) {
        out = copy_fields(doc, source, profile == BC_CANONICAL_BASE ? base_preview : ext_preview,
                          profile == BC_CANONICAL_BASE ? 5u : 3u);
    } else if (strcmp(kind, "input") == 0 && profile == BC_CANONICAL_BASE) {
        out = copy_fields(doc, source, base_input, 4);
    } else if (strcmp(kind, "input") == 0 && profile == BC_CANONICAL_WHOLE_LIFE) {
        out = yyjson_mut_obj(doc);
        const char *const fields[] = {"contract_version", "base_contract_version",   "project_id",
                                      "purpose",          "required_resource_types", "calculation_plan"};
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
            if (!add_copy(doc, out, fields[i], yyjson_obj_get(source, fields[i])))
                return oom(e);
        if (!add_copy(doc, out, "base_input_hash",
                      yyjson_obj_get(yyjson_obj_get(source, "base_bundle"), "input_hash")) ||
            !add_copy(doc, out, "base_result_hash",
                      yyjson_obj_get(yyjson_obj_get(source, "base_calculation_snapshot"), "result_hash")) ||
            !add_pin(a, doc, out, "scenario_revision", yyjson_obj_get(source, "scenario_revision"), e) ||
            !add_pin(a, doc, out, "policy", yyjson_obj_get(source, "policy"), e))
            return e && e->status != BC_OK ? e->status : oom(e);
        const char *const arrays[] = {"resource_revisions", "base_support_records"};
        for (size_t index = 0; index < 2; ++index) {
            yyjson_val *array = yyjson_obj_get(source, arrays[index]);
            if (!yyjson_is_arr(array))
                return bc_error(e, BC_INVALID_INPUT, "HASH_PREIMAGE_FIELD", "",
                                "Whole-life input pin list missing");
            yyjson_mut_val *refs = yyjson_mut_arr(doc);
            if (!refs)
                return oom(e);
            for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
                yyjson_val *row = yyjson_arr_get(array, i);
                yyjson_mut_val *ref = yyjson_mut_obj(doc);
                if (!ref)
                    return oom(e);
                if (!add_copy(doc, ref, index ? "definition" : "resource_type",
                              yyjson_obj_get(row, index ? "definition" : "resource_type")) ||
                    !add_pin(a, doc, ref, "revision", index ? yyjson_obj_get(row, "record") : row, e) ||
                    !yyjson_mut_arr_append(refs, ref))
                    return e && e->status != BC_OK ? e->status : oom(e);
            }
            if (!yyjson_mut_obj_add_val(doc, out, index ? "base_support_refs" : "resource_revision_refs",
                                        refs))
                return oom(e);
        }
    } else if (strcmp(kind, "result") == 0) {
        if (profile == BC_CANONICAL_BASE) {
            out = copy_fields(doc, source, base_result, sizeof(base_result) / sizeof(base_result[0]));
        } else {
            out = yyjson_mut_obj(doc);
            const char *const keys[] = {"engine_version", "engine_capability", "coverage", "report_totals",
                                        "state"};
            for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
                if (!add_copy(doc, out, keys[i], yyjson_obj_get(source, keys[i])))
                    return oom(e);
            if (!add_copy(doc, out, "base_result_hash",
                          yyjson_obj_get(yyjson_obj_get(source, "base_result_ref"), "result_hash")))
                return oom(e);
        }
        if (!out)
            return oom(e);
        if (!add_copy(doc, out, "input_hash",
                      yyjson_obj_get(yyjson_obj_get(source, "input_bundle"), "input_hash")))
            return oom(e);
        BcStatus status = select_lines(a, doc, out, source, profile == BC_CANONICAL_BASE, e);
        if (status != BC_OK)
            return status;
    } else {
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "HASH_KIND_UNKNOWN", "", "Unknown preimage kind");
    }
    if (!out) {
        return oom(e);
    }
    *result = out;
    return BC_OK;
}
/* Large BASE input/record projections only exclude root fields. Encode the
 * borrowed tree directly into SHA-256; do not duplicate a 100 MiB input twice
 * merely to remove one metadata field. The byte policy remains explicit. */
static BcStatus direct_base_digest(BcAllocator *a, yyjson_val *source, const char *kind,
                                    size_t max_output_bytes, char hash[65], BcError *e) {
    static const char *const record[] = {"content_hash"}, *const state[] = {"state_hash"};
    static const char *const input[] = {"id", "created_at", "created_by", "input_hash"};
    static const char *const preview[] = {"id", "created_at", "created_by", "preview_hash", "expires_at"};
    const char *const *excluded = NULL;
    size_t count = 0;
    if (!strcmp(kind, "record")) { excluded = record; count = 1; }
    else if (!strcmp(kind, "state")) { excluded = state; count = 1; }
    else if (!strcmp(kind, "input")) { excluded = input; count = 4; }
    else if (!strcmp(kind, "preview")) { excluded = preview; count = 5; }
    else return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "HASH_KIND_UNKNOWN", "", "Unknown preimage kind");
    if (!max_output_bytes || max_output_bytes == SIZE_MAX)
        return bc_error(e, BC_INVALID_INPUT, "CANONICAL_LIMIT_INVALID", "", "Finite output byte limit required");
    EVP_MD_CTX *digest = EVP_MD_CTX_new();
    if (!digest)
        return oom(e);
    Buffer b = {.allocator = a, .limit = max_output_bytes, .digest = digest,
                .excluded = excluded, .excluded_count = count, .error = e};
    BcStatus status = EVP_DigestInit_ex(digest, EVP_sha256(), NULL) == 1 ? BC_OK
                         : bc_error(e, BC_INTERNAL_ERROR, "DIGEST_FAILED", "", "SHA-256 failed");
    if (status == BC_OK)
        status = encode(&b, BC_CANONICAL_BASE, source, "", 0);
    unsigned char bytes[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    if (status == BC_OK && (EVP_DigestFinal_ex(digest, bytes, &n) != 1 || n != 32))
        status = bc_error(e, BC_INTERNAL_ERROR, "DIGEST_FAILED", "", "SHA-256 failed");
    if (status == BC_OK) {
        static const char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < 32; ++i) {
            hash[i * 2] = hex[bytes[i] >> 4];
            hash[i * 2 + 1] = hex[bytes[i] & 15u];
        }
        hash[64] = '\0';
    }
    EVP_MD_CTX_free(digest);
    return status;
}
BcStatus bc_canonical_digest(BcAllocator *a, BcCanonicalProfile profile, yyjson_val *source, const char *kind,
                             char hash[65], BcError *e) {
    return bc_canonical_digest_ex(a, profile, source, kind, OUTPUT_LIMIT, hash, e);
}
BcStatus bc_canonical_digest_ex(BcAllocator *a, BcCanonicalProfile profile, yyjson_val *source,
                                const char *kind, size_t max_output_bytes, char hash[65], BcError *e) {
    if (!a || !source || !kind || !hash)
        return bc_error(e, BC_INVALID_INPUT, "HASH_ARGUMENT", "", "Hash arguments required");
    hash[0] = '\0';
    if (e)
        memset(e, 0, sizeof(*e));
    if (profile < BC_CANONICAL_BASE || profile > BC_CANONICAL_JSON)
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "CANONICAL_PROFILE_UNKNOWN", "",
                        "Unknown canonical profile");
    if (!yyjson_is_obj(source))
        return bc_error(e, BC_INVALID_INPUT, "HASH_OBJECT_REQUIRED", "",
                        "Record preimage requires an object");
    BcStatus checked = preimage_fields(profile, source, kind, e);
    if (checked != BC_OK)
        return checked;
    if (profile == BC_CANONICAL_BASE && max_output_bytes > OUTPUT_LIMIT && strcmp(kind, "result"))
        return direct_base_digest(a, source, kind, max_output_bytes, hash, e);
    yyjson_alc allocator = {a->allocate, a->resize, a->release, a->context};
    yyjson_mut_doc *doc = yyjson_mut_doc_new(&allocator);
    if (!doc)
        return oom(e);
    yyjson_mut_val *root = NULL;
    BcStatus status = preimage(a, profile, source, kind, doc, &root, e);
    BcString encoded = {0};
    yyjson_doc *immutable = NULL;
    if (status == BC_OK) {
        yyjson_mut_doc_set_root(doc, root);
        immutable = yyjson_mut_doc_imut_copy(doc, &allocator);
        if (!immutable)
            status = oom(e);
    }
    if (status == BC_OK)
        status = bc_canonical_encode_ex(a, profile, yyjson_doc_get_root(immutable), "", max_output_bytes, &encoded, e);
    if (status == BC_OK)
        status = bc_sha256(encoded.data, encoded.len, hash, e);
    bc_string_free(&encoded);
    yyjson_doc_free(immutable);
    yyjson_mut_doc_free(doc);
    return status;
}
