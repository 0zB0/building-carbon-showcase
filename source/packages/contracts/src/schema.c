#include "bc/schema.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <ctype.h>
#include <libxml/uri.h>
#include <pcre2.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char bc_embedded_schemas[];
extern const size_t bc_embedded_schemas_length;
typedef struct {
    const char *source, *translated;
} Pattern;
static const Pattern patterns[] = {
#include "patterns.inc"
};
#define PATTERN_COUNT (sizeof(patterns) / sizeof(patterns[0]))
struct BcSchemaRegistry {
    BcAllocator *allocator;
    BcJson schemas;
    pcre2_general_context *general;
    pcre2_match_context *match;
    pcre2_match_data *match_data;
    pcre2_code *compiled[PATTERN_COUNT];
};
typedef struct {
    BcSchemaRegistry *registry;
    size_t steps, max_steps;
} Validation;
static void *regex_alloc(PCRE2_SIZE size, void *context) {
    return bc_alloc(context, size);
}
static void regex_free(void *ptr, void *context) {
    bc_free(context, ptr);
}
static BcStatus allocation_error(BcError *e) {
    return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Schema allocation failed");
}
BcStatus bc_schema_registry_create(BcAllocator *allocator, BcSchemaRegistry **out, BcError *e) {
    if (!allocator || !out)
        return bc_error(e, BC_INVALID_INPUT, "REGISTRY_ARGUMENT", "", "Schema registry output required");
    *out = NULL;
    BcSchemaRegistry *r = bc_alloc(allocator, sizeof(*r));
    if (!r)
        return allocation_error(e);
    memset(r, 0, sizeof(*r));
    r->allocator = allocator;
    BcStatus status = bc_json_parse(allocator, (const char *)bc_embedded_schemas, bc_embedded_schemas_length,
                                    NULL, &r->schemas, e);
    if (status == BC_OK) {
        r->general = pcre2_general_context_create(regex_alloc, regex_free, allocator);
        if (!r->general)
            status = allocation_error(e);
    }
    if (status == BC_OK) {
        r->match = pcre2_match_context_create(r->general);
        r->match_data = pcre2_match_data_create(32, r->general);
        if (!r->match || !r->match_data)
            status = allocation_error(e);
    }
    if (status == BC_OK) {
        (void)pcre2_set_match_limit(r->match, 100000);
        (void)pcre2_set_depth_limit(r->match, 128);
        (void)pcre2_set_heap_limit(r->match, 1024);
        pcre2_compile_context *context = pcre2_compile_context_create(r->general);
        if (!context)
            status = allocation_error(e);
        for (size_t i = 0; i < PATTERN_COUNT && status == BC_OK; ++i) {
            int code = 0;
            PCRE2_SIZE offset = 0;
            r->compiled[i] = pcre2_compile((PCRE2_SPTR)patterns[i].translated, PCRE2_ZERO_TERMINATED,
                                           PCRE2_UTF, &code, &offset, context);
            if (!r->compiled[i])
                status = code == PCRE2_ERROR_HEAP_FAILED
                             ? allocation_error(e)
                             : bc_error(e, BC_INTERNAL_ERROR, "BUNDLED_PATTERN_INVALID", "",
                                        "Bundled pattern failed compilation");
        }
        pcre2_compile_context_free(context);
    }
    if (status != BC_OK) {
        bc_schema_registry_free(r);
        return status;
    }
    *out = r;
    return BC_OK;
}
void bc_schema_registry_free(BcSchemaRegistry *r) {
    if (!r)
        return;
    for (size_t i = 0; i < PATTERN_COUNT; ++i)
        pcre2_code_free(r->compiled[i]);
    pcre2_match_data_free(r->match_data);
    pcre2_match_context_free(r->match);
    pcre2_general_context_free(r->general);
    bc_json_free(&r->schemas);
    bc_free(r->allocator, r);
}
BcStatus bc_schema_pattern(BcSchemaRegistry *r, const char *pattern, BcStringView value, bool *matched,
                           BcError *e) {
    if (!r || !pattern || !matched || !value.data)
        return bc_error(e, BC_INVALID_INPUT, "PATTERN_ARGUMENT", "", "Pattern arguments required");
    *matched = false;
    for (size_t i = 0; i < PATTERN_COUNT; ++i)
        if (strcmp(pattern, patterns[i].source) == 0) {
            int n =
                pcre2_match(r->compiled[i], (PCRE2_SPTR)value.data, value.len, 0, 0, r->match_data, r->match);
            if (n >= 0) {
                *matched = true;
                return BC_OK;
            }
            if (n == PCRE2_ERROR_NOMATCH)
                return BC_OK;
            if (n == PCRE2_ERROR_NOMEMORY)
                return allocation_error(e);
            return bc_error(e, BC_RESOURCE_LIMIT, "PATTERN_EVALUATION_LIMIT", "",
                            "Pattern evaluation failed or exceeded its limit");
        }
    return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "PATTERN_UNSUPPORTED", "",
                    "Pattern was not compiled into this capability");
}
size_t bc_schema_definition_count(const BcSchemaRegistry *r) {
    size_t count = 0;
    yyjson_val *array = yyjson_doc_get_root(r->schemas.doc);
    for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
        count += yyjson_obj_size(yyjson_obj_get(yyjson_obj_get(yyjson_arr_get(array, i), "schema"), "$defs"));
    }
    return count;
}
static yyjson_val *resource(BcSchemaRegistry *r, const char *key, size_t n, bool by_family) {
    yyjson_val *array = yyjson_doc_get_root(r->schemas.doc);
    for (size_t i = 0; i < yyjson_arr_size(array); ++i) {
        yyjson_val *entry = yyjson_arr_get(array, i), *schema = yyjson_obj_get(entry, "schema"),
                   *value = yyjson_obj_get(by_family ? entry : schema, by_family ? "family" : "$id");
        if (yyjson_get_len(value) == n && memcmp(yyjson_get_str(value), key, n) == 0)
            return schema;
    }
    return NULL;
}
static yyjson_val *resolve(BcSchemaRegistry *r, const char *ref) {
    const char *fragment = strchr(ref, '#');
    size_t n = fragment ? (size_t)(fragment - ref) : strlen(ref);
    yyjson_val *root = resource(r, ref, n, false);
    if (!root) {
        return NULL;
    }
    return fragment && fragment[1] ? yyjson_ptr_get(root, fragment + 1) : root;
}
static size_t scalar_count(yyjson_val *v) {
    const unsigned char *p = (const unsigned char *)yyjson_get_str(v);
    size_t n = yyjson_get_len(v), count = 0;
    for (size_t i = 0; i < n; ++i)
        if ((p[i] & 0xc0u) != 0x80u)
            ++count;
    return count;
}
static bool integer(yyjson_val *v, BcError *error) {
    if (!yyjson_is_raw(v)) {
        return false;
    }
    BcStringView raw = bc_json_number(v);
    if (raw.len > 1024)
        return false;
    char s[1025];
    memcpy(s, raw.data, raw.len);
    s[raw.len] = '\0';
    mpd_t *d = mpd_qnew();
    if (!d) {
        allocation_error(error);
        return false;
    }
    uint32_t flags = 0;
    mpd_qset_string_exact(d, s, &flags);
    if (flags & MPD_Malloc_error)
        allocation_error(error);
    bool ok = !flags && mpd_isfinite(d) && mpd_isinteger(d);
    mpd_del(d);
    return ok;
}
static bool matches_type(yyjson_val *v, const char *name, BcError *error) {
    if (strcmp(name, "object") == 0)
        return yyjson_is_obj(v);
    if (strcmp(name, "array") == 0)
        return yyjson_is_arr(v);
    if (strcmp(name, "string") == 0)
        return yyjson_is_str(v);
    if (strcmp(name, "integer") == 0)
        return integer(v, error);
    if (strcmp(name, "boolean") == 0)
        return yyjson_is_bool(v);
    if (strcmp(name, "null") == 0)
        return yyjson_is_null(v);
    return false;
}
static bool digits(const char *s, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}
static int decimal_digits(const char *s, size_t n) {
    int v = 0;
    for (size_t i = 0; i < n; ++i)
        v = v * 10 + (s[i] - '0');
    return v;
}
static bool valid_date(const char *s, size_t n) {
    if (n != 10 || s[4] != '-' || s[7] != '-' || !digits(s, 4) || !digits(s + 5, 2) || !digits(s + 8, 2))
        return false;
    int year = decimal_digits(s, 4), month = decimal_digits(s + 5, 2), day = decimal_digits(s + 8, 2);
    static const int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 1 || month < 1 || month > 12 || day < 1)
        return false;
    int limit = lengths[month - 1];
    if (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))
        ++limit;
    return day <= limit;
}
static bool valid_time(const char *s, size_t n) {
    if (n < 20 || !valid_date(s, 10) || (s[10] != 'T' && s[10] != 't') || s[13] != ':' || s[16] != ':' ||
        !digits(s + 11, 2) || !digits(s + 14, 2) || !digits(s + 17, 2))
        return false;
    int hour = decimal_digits(s + 11, 2), minute = decimal_digits(s + 14, 2),
        second = decimal_digits(s + 17, 2);
    if (hour > 23 || minute > 59 || second > 60)
        return false;
    size_t i = 19;
    if (i < n && s[i] == '.') {
        size_t start = ++i;
        while (i < n && s[i] >= '0' && s[i] <= '9')
            ++i;
        if (i == start)
            return false;
    }
    if (i + 1 == n && (s[i] == 'Z' || s[i] == 'z'))
        return second < 60 || (hour == 23 && minute == 59);
    if (!(i + 6 == n && (s[i] == '+' || s[i] == '-') && s[i + 3] == ':' && digits(s + i + 1, 2) &&
          digits(s + i + 4, 2) && decimal_digits(s + i + 1, 2) <= 23 && decimal_digits(s + i + 4, 2) <= 59))
        return false;
    int offset = decimal_digits(s + i + 1, 2) * 60 + decimal_digits(s + i + 4, 2);
    int utc_minute = (hour * 60 + minute + (s[i] == '+' ? -offset : offset) + 2880) % 1440;
    return second < 60 || utc_minute == 1439;
}
static bool valid_format(const char *format, yyjson_val *v) {
    const char *s = yyjson_get_str(v);
    size_t n = yyjson_get_len(v);
    if (strcmp(format, "binary") == 0)
        return true;
    if (memchr(s, 0, n))
        return false;
    if (strcmp(format, "date") == 0)
        return valid_date(s, n);
    if (strcmp(format, "date-time") == 0)
        return valid_time(s, n);
    if (strcmp(format, "uuid") == 0) {
        if (n != 36)
            return false;
        for (size_t i = 0; i < n; ++i) {
            if (i == 8 || i == 13 || i == 18 || i == 23) {
                if (s[i] != '-')
                    return false;
            } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') ||
                         (s[i] >= 'A' && s[i] <= 'F')))
                return false;
        }
        return true;
    }
    if (strcmp(format, "uri") == 0) {
        xmlURIPtr uri = xmlParseURI(s);
        bool ok = uri && uri->scheme && uri->scheme[0];
        xmlFreeURI(uri);
        return ok;
    }
    return false;
}
static size_t bound(yyjson_val *v) {
    return v ? (size_t)strtoull(yyjson_get_raw(v), NULL, 10) : 0;
}
static BcStatus reject(BcError *e, const char *code, const char *path, const char *message) {
    return bc_error(e, BC_INVALID_INPUT, code, path, message);
}
static BcStatus validate(Validation *, yyjson_val *, yyjson_val *, const char *, size_t, BcError *);
typedef struct {
    BcString encoded;
} Unique;
static int unique_compare(const void *left, const void *right) {
    const BcString *a = &((const Unique *)left)->encoded, *b = &((const Unique *)right)->encoded;
    size_t n = a->len < b->len ? a->len : b->len;
    int c = memcmp(a->data, b->data, n);
    return c ? c : (a->len > b->len) - (a->len < b->len);
}
static BcStatus unique_items(Validation *c, yyjson_val *v, const char *path, BcError *e) {
    size_t n = yyjson_arr_size(v), bytes = 0;
    if (n < 2)
        return BC_OK;
    if (!bc_size_multiply(n, sizeof(Unique), &bytes))
        return bc_error(e, BC_RESOURCE_LIMIT, "SCHEMA_SIZE_OVERFLOW", path, "Array size overflow");
    Unique *entries = bc_alloc(c->registry->allocator, bytes);
    if (!entries)
        return allocation_error(e);
    memset(entries, 0, bytes);
    BcStatus status = BC_OK;
    yyjson_arr_iter it = yyjson_arr_iter_with(v);
    for (size_t i = 0; i < n && status == BC_OK; ++i)
        status = bc_canonical_encode(c->registry->allocator, BC_CANONICAL_JSON, yyjson_arr_iter_next(&it), "",
                                     &entries[i].encoded, e);
    if (status == BC_OK) {
        qsort(entries, n, sizeof(*entries), unique_compare);
        for (size_t i = 1; i < n; ++i)
            if (unique_compare(entries + i - 1, entries + i) == 0) {
                status = reject(e, "SCHEMA_UNIQUE_ITEMS", path, "Array values must be unique");
                break;
            }
    }
    for (size_t i = 0; i < n; ++i) {
        bc_string_free(&entries[i].encoded);
    }
    bc_free(c->registry->allocator, entries);
    return status;
}
static BcStatus validate(Validation *c, yyjson_val *schema, yyjson_val *v, const char *path, size_t depth,
                         BcError *e) {
    if (++c->steps > c->max_steps || depth > 512u)
        return bc_error(e, BC_RESOURCE_LIMIT, "SCHEMA_COMPLEXITY_LIMIT", path,
                        "Schema evaluation exceeded its budget");
    if (yyjson_is_bool(schema))
        return yyjson_get_bool(schema) ? BC_OK
                                       : reject(e, "SCHEMA_FALSE", path, "Value is forbidden by schema");
    if (!yyjson_is_obj(schema))
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "SCHEMA_UNAVAILABLE", path,
                        "Schema reference is unavailable");
    yyjson_val *rule = yyjson_obj_get(schema, "$ref");
    BcStatus status = BC_OK;
    if (rule) {
        yyjson_val *target = resolve(c->registry, yyjson_get_str(rule));
        if (!target)
            return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "SCHEMA_REFERENCE_UNAVAILABLE", path,
                            "Schema reference is not embedded");
        status = validate(c, target, v, path, depth + 1, e);
        if (status != BC_OK)
            return status;
    }
    rule = yyjson_obj_get(schema, "type");
    if (rule) {
        BcError type_error = {0};
        if (!matches_type(v, yyjson_get_str(rule), &type_error)) {
            if (type_error.status != BC_OK) {
                if (e)
                    *e = type_error;
                return type_error.status;
            }
            return reject(e, "SCHEMA_TYPE", path, "Value has the wrong JSON type");
        }
    }
    rule = yyjson_obj_get(schema, "const");
    if (rule && !bc_json_equal(rule, v))
        return reject(e, "SCHEMA_CONST", path, "Value differs from the required constant");
    rule = yyjson_obj_get(schema, "enum");
    if (rule) {
        bool found = false;
        for (size_t i = 0; i < yyjson_arr_size(rule); ++i)
            if (bc_json_equal(yyjson_arr_get(rule, i), v)) {
                found = true;
                break;
            }
        if (!found)
            return reject(e, "SCHEMA_ENUM", path, "Value is outside the allowed enumeration");
    }
    if (yyjson_is_obj(v)) {
        size_t n = yyjson_obj_size(v);
        rule = yyjson_obj_get(schema, "minProperties");
        if (rule && n < bound(rule))
            return reject(e, "SCHEMA_MIN_PROPERTIES", path, "Object has too few members");
        rule = yyjson_obj_get(schema, "maxProperties");
        if (rule && n > bound(rule))
            return reject(e, "SCHEMA_MAX_PROPERTIES", path, "Object has too many members");
        rule = yyjson_obj_get(schema, "required");
        for (size_t i = 0; i < yyjson_arr_size(rule); ++i) {
            yyjson_val *key = yyjson_arr_get(rule, i);
            if (!yyjson_obj_getn(v, yyjson_get_str(key), yyjson_get_len(key))) {
                char child[1024];
                status = bc_json_path(path, yyjson_get_str(key), yyjson_get_len(key), child, e);
                return status == BC_OK ? reject(e, "SCHEMA_REQUIRED", child, "Required member is missing")
                                       : status;
            }
        }
        yyjson_val *properties = yyjson_obj_get(schema, "properties"),
                   *extra = yyjson_obj_get(schema, "additionalProperties");
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it))) {
            yyjson_val *child_schema = yyjson_obj_getn(properties, yyjson_get_str(key), yyjson_get_len(key));
            if (!child_schema)
                child_schema = extra;
            if (child_schema) {
                char child[1024];
                status = bc_json_path(path, yyjson_get_str(key), yyjson_get_len(key), child, e);
                if (status != BC_OK)
                    return status;
                status = validate(c, child_schema, yyjson_obj_iter_get_val(key), child, depth + 1, e);
                if (status != BC_OK)
                    return status;
            }
        }
    }
    if (yyjson_is_arr(v)) {
        size_t n = yyjson_arr_size(v);
        rule = yyjson_obj_get(schema, "minItems");
        if (rule && n < bound(rule))
            return reject(e, "SCHEMA_MIN_ITEMS", path, "Array has too few items");
        rule = yyjson_obj_get(schema, "maxItems");
        if (rule && n > bound(rule))
            return reject(e, "SCHEMA_MAX_ITEMS", path, "Array has too many items");
        rule = yyjson_obj_get(schema, "uniqueItems");
        if (yyjson_get_bool(rule)) {
            status = unique_items(c, v, path, e);
            if (status != BC_OK)
                return status;
        }
        rule = yyjson_obj_get(schema, "items");
        if (rule) {
            yyjson_arr_iter items = yyjson_arr_iter_with(v);
            for (size_t i = 0; i < n; ++i) {
                char index[32], child[1024];
                int len = snprintf(index, sizeof(index), "%zu", i);
                status = bc_json_path(path, index, (size_t)len, child, e);
                if (status != BC_OK)
                    return status;
                status = validate(c, rule, yyjson_arr_iter_next(&items), child, depth + 1, e);
                if (status != BC_OK)
                    return status;
            }
        }
    }
    if (yyjson_is_str(v)) {
        size_t n = scalar_count(v);
        rule = yyjson_obj_get(schema, "minLength");
        if (rule && n < bound(rule))
            return reject(e, "SCHEMA_MIN_LENGTH", path, "String has too few Unicode scalar values");
        rule = yyjson_obj_get(schema, "maxLength");
        if (rule && n > bound(rule))
            return reject(e, "SCHEMA_MAX_LENGTH", path, "String has too many Unicode scalar values");
        rule = yyjson_obj_get(schema, "pattern");
        if (rule) {
            bool matched = false;
            status = bc_schema_pattern(c->registry, yyjson_get_str(rule), bc_json_string(v), &matched, e);
            if (status != BC_OK)
                return status;
            if (!matched)
                return reject(e, "SCHEMA_PATTERN", path, "String does not match the required pattern");
        }
        rule = yyjson_obj_get(schema, "format");
        if (rule && !valid_format(yyjson_get_str(rule), v))
            return reject(e, "SCHEMA_FORMAT", path, "String has an invalid format");
    }
    if (yyjson_is_raw(v)) {
        const char *const limits[] = {"minimum", "maximum"};
        for (size_t i = 0; i < 2; ++i) {
            rule = yyjson_obj_get(schema, limits[i]);
            if (rule) {
                int comparison = 0;
                status = bc_decimal_compare_numbers(bc_json_number(v), bc_json_number(rule), &comparison, e);
                if (status != BC_OK)
                    return status;
                if ((i == 0 && comparison < 0) || (i == 1 && comparison > 0))
                    return reject(e, "SCHEMA_NUMERIC_BOUND", path, "Number is outside the allowed range");
            }
        }
    }
    rule = yyjson_obj_get(schema, "allOf");
    for (size_t i = 0; i < yyjson_arr_size(rule); ++i) {
        status = validate(c, yyjson_arr_get(rule, i), v, path, depth + 1, e);
        if (status != BC_OK)
            return status;
    }
    const char *const unions[] = {"anyOf", "oneOf"};
    for (size_t which = 0; which < 2; ++which) {
        rule = yyjson_obj_get(schema, unions[which]);
        if (!rule)
            continue;
        size_t matches = 0;
        for (size_t i = 0; i < yyjson_arr_size(rule); ++i) {
            BcError ignored = {0};
            status = validate(c, yyjson_arr_get(rule, i), v, path, depth + 1, &ignored);
            if (status == BC_OK) {
                ++matches;
                if (which == 0)
                    break;
            } else if (status != BC_INVALID_INPUT) {
                if (e)
                    *e = ignored;
                return status;
            }
        }
        if ((which == 0 && !matches) || (which == 1 && matches != 1))
            return reject(e, which ? "SCHEMA_ONE_OF" : "SCHEMA_ANY_OF", path,
                          "Value does not match the required schema alternatives");
    }
    rule = yyjson_obj_get(schema, "not");
    if (rule) {
        BcError ignored = {0};
        status = validate(c, rule, v, path, depth + 1, &ignored);
        if (status == BC_OK)
            return reject(e, "SCHEMA_NOT", path, "Value matches a forbidden schema");
        if (status != BC_INVALID_INPUT) {
            if (e)
                *e = ignored;
            return status;
        }
    }
    rule = yyjson_obj_get(schema, "if");
    if (rule) {
        BcError ignored = {0};
        status = validate(c, rule, v, path, depth + 1, &ignored);
        if (status != BC_OK && status != BC_INVALID_INPUT) {
            if (e)
                *e = ignored;
            return status;
        }
        yyjson_val *branch = yyjson_obj_get(schema, status == BC_OK ? "then" : "else");
        if (branch)
            return validate(c, branch, v, path, depth + 1, e);
    }
    return BC_OK;
}
BcStatus bc_schema_validate(BcSchemaRegistry *r, const char *family, const char *definition,
                            yyjson_val *value, BcError *e) {
    return bc_schema_validate_ex(r, family, definition, value, 2000000u, e);
}
BcStatus bc_schema_validate_ex(BcSchemaRegistry *r, const char *family, const char *definition,
                               yyjson_val *value, size_t max_steps, BcError *e) {
    if (!r || !family || !definition || !value)
        return bc_error(e, BC_INVALID_INPUT, "SCHEMA_ARGUMENT", "", "Schema arguments required");
    yyjson_val *root = resource(r, family, strlen(family), true);
    if (!root)
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "CONTRACT_FAMILY_UNKNOWN", "",
                        "Unknown contract family");
    yyjson_val *schema =
        strcmp(definition, "@root") == 0 ? root : yyjson_obj_get(yyjson_obj_get(root, "$defs"), definition);
    if (!schema)
        return bc_error(e, BC_CAPABILITY_UNAVAILABLE, "CONTRACT_DEFINITION_UNKNOWN", "",
                        "Unknown contract definition");
    Validation context = {r, 0, max_steps};
    return validate(&context, schema, value, "", 0, e);
}
