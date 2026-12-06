#include "bc/json.h"
#include "bc/decimal.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
BcJsonLimits bc_json_limits(void) {
    return (BcJsonLimits){16u * 1024u * 1024u, 1000000u, 64u, 2u * 1024u * 1024u, 1024u};
}
typedef struct {
    yyjson_val *key;
} Key;
static int key_compare(const void *a, const void *b) {
    yyjson_val *x = ((const Key *)a)->key, *y = ((const Key *)b)->key;
    size_t nx = yyjson_get_len(x), ny = yyjson_get_len(y), n = nx < ny ? nx : ny;
    int cmp = memcmp(yyjson_get_str(x), yyjson_get_str(y), n);
    return cmp ? cmp : (nx > ny) - (nx < ny);
}
static BcStatus inspect(BcAllocator *a, yyjson_val *v, const BcJsonLimits *l, size_t depth, size_t *nodes,
                        BcError *e) {
    if (depth > l->max_depth || ++*nodes > l->max_nodes)
        return bc_error(e, BC_RESOURCE_LIMIT, "JSON_COMPLEXITY_LIMIT", "",
                        "JSON exceeds nesting/node limits");
    if (yyjson_is_str(v) && yyjson_get_len(v) > l->max_string_bytes)
        return bc_error(e, BC_RESOURCE_LIMIT, "JSON_STRING_LIMIT", "", "JSON string exceeds byte limit");
    if (yyjson_is_raw(v) && yyjson_get_len(v) > l->max_number_bytes)
        return bc_error(e, BC_RESOURCE_LIMIT, "JSON_NUMBER_LIMIT", "", "JSON number exceeds lexical limit");
    if (yyjson_is_obj(v)) {
        size_t n = yyjson_obj_size(v), bytes = 0;
        if (!bc_size_multiply(n, sizeof(Key), &bytes))
            return bc_error(e, BC_RESOURCE_LIMIT, "JSON_SIZE_OVERFLOW", "", "JSON object size overflow");
        Key *keys = bc_alloc(a, bytes ? bytes : 1);
        if (!keys)
            return bc_error(e, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "JSON object allocation failed");
        yyjson_obj_iter it = yyjson_obj_iter_with(v);
        yyjson_val *key;
        size_t index = 0;
        BcStatus status = BC_OK;
        while ((key = yyjson_obj_iter_next(&it))) {
            if (yyjson_get_len(key) > l->max_string_bytes) {
                status =
                    bc_error(e, BC_RESOURCE_LIMIT, "JSON_STRING_LIMIT", "", "JSON key exceeds byte limit");
                break;
            }
            keys[index++] = (Key){key};
            status = inspect(a, yyjson_obj_iter_get_val(key), l, depth + 1, nodes, e);
            if (status != BC_OK)
                break;
        }
        if (status == BC_OK) {
            qsort(keys, n, sizeof(*keys), key_compare);
            for (size_t i = 1; i < n; ++i)
                if (key_compare(keys + i - 1, keys + i) == 0) {
                    status = bc_error(e, BC_INVALID_INPUT, "JSON_DUPLICATE_KEY", "",
                                      "Duplicate JSON member is forbidden");
                    break;
                }
        }
        bc_free(a, keys);
        return status;
    }
    if (yyjson_is_arr(v)) {
        yyjson_arr_iter it = yyjson_arr_iter_with(v);
        yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&it))) {
            BcStatus s = inspect(a, item, l, depth + 1, nodes, e);
            if (s != BC_OK)
                return s;
        }
    }
    return BC_OK;
}
BcStatus bc_json_parse(BcAllocator *a, const char *data, size_t length, const BcJsonLimits *limits,
                       BcJson *out, BcError *e) {
    if (!out || !a || !data)
        return bc_error(e, BC_INVALID_INPUT, "JSON_ARGUMENT", "", "JSON input and output are required");
    *out = (BcJson){0};
    BcJsonLimits l = limits ? *limits : bc_json_limits();
    if (!length || length > l.max_bytes)
        return bc_error(e, BC_RESOURCE_LIMIT, "JSON_BYTE_LIMIT", "",
                        "JSON input exceeds the byte limit or is empty");
    yyjson_alc allocator = {a->allocate, a->resize, a->release, a->context};
    yyjson_read_err err = {0};
    yyjson_doc *doc =
        yyjson_read_opts((char *)(void *)data, length, YYJSON_READ_NUMBER_AS_RAW, &allocator, &err);
    if (!doc)
        return bc_error(e,
                        err.code == YYJSON_READ_ERROR_MEMORY_ALLOCATION ? BC_OUT_OF_MEMORY : BC_INVALID_INPUT,
                        err.code == YYJSON_READ_ERROR_MEMORY_ALLOCATION ? "ALLOCATION_FAILED" : "JSON_SYNTAX",
                        "", "Strict UTF-8 JSON could not be parsed");
    size_t count = 0;
    BcStatus status = inspect(a, yyjson_doc_get_root(doc), &l, 0, &count, e);
    if (status != BC_OK) {
        yyjson_doc_free(doc);
        return status;
    }
    *out = (BcJson){doc, a};
    return BC_OK;
}
void bc_json_free(BcJson *j) {
    if (j) {
        yyjson_doc_free(j->doc);
        memset(j, 0, sizeof(*j));
    }
}
BcStringView bc_json_string(yyjson_val *v) {
    return (BcStringView){yyjson_get_str(v), yyjson_get_len(v)};
}
BcStringView bc_json_number(yyjson_val *v) {
    return (BcStringView){yyjson_get_raw(v), yyjson_get_len(v)};
}
bool bc_json_equal(yyjson_val *x, yyjson_val *y) {
    if (!x || !y)
        return x == y;
    if (yyjson_is_raw(x) && yyjson_is_raw(y)) {
        int c = 1;
        return bc_decimal_compare_numbers(bc_json_number(x), bc_json_number(y), &c, NULL) == BC_OK && c == 0;
    }
    if (yyjson_get_type(x) != yyjson_get_type(y))
        return false;
    if (yyjson_is_null(x))
        return true;
    if (yyjson_is_bool(x))
        return yyjson_get_bool(x) == yyjson_get_bool(y);
    if (yyjson_is_str(x))
        return yyjson_get_len(x) == yyjson_get_len(y) &&
               memcmp(yyjson_get_str(x), yyjson_get_str(y), yyjson_get_len(x)) == 0;
    if (yyjson_is_arr(x)) {
        if (yyjson_arr_size(x) != yyjson_arr_size(y))
            return false;
        yyjson_arr_iter ix = yyjson_arr_iter_with(x), iy = yyjson_arr_iter_with(y);
        yyjson_val *item;
        while ((item = yyjson_arr_iter_next(&ix)))
            if (!bc_json_equal(item, yyjson_arr_iter_next(&iy)))
                return false;
        return true;
    }
    if (yyjson_is_obj(x)) {
        if (yyjson_obj_size(x) != yyjson_obj_size(y))
            return false;
        yyjson_obj_iter it = yyjson_obj_iter_with(x);
        yyjson_val *key;
        while ((key = yyjson_obj_iter_next(&it)))
            if (!bc_json_equal(yyjson_obj_iter_get_val(key),
                               yyjson_obj_getn(y, yyjson_get_str(key), yyjson_get_len(key))))
                return false;
        return true;
    }
    return false;
}
BcStatus bc_json_path(const char *parent, const char *key, size_t len, char out[1024], BcError *e) {
    size_t n = strlen(parent);
    if (n >= 1022)
        return bc_error(e, BC_RESOURCE_LIMIT, "JSON_PATH_LIMIT", "", "JSON pointer exceeds limit");
    memcpy(out, parent, n);
    out[n++] = '/';
    for (size_t i = 0; i < len; ++i) {
        if (n + (key[i] == '~' || key[i] == '/' ? 2u : 1u) >= 1024)
            return bc_error(e, BC_RESOURCE_LIMIT, "JSON_PATH_LIMIT", "", "JSON pointer exceeds limit");
        if (key[i] == '~' || key[i] == '/') {
            out[n++] = '~';
            out[n++] = key[i] == '~' ? '0' : '1';
        } else if (key[i] == '\0')
            return bc_error(e, BC_INVALID_INPUT, "JSON_PATH_NULL", "",
                            "Null member name cannot identify a schema field");
        else
            out[n++] = key[i];
    }
    out[n] = '\0';
    return BC_OK;
}
