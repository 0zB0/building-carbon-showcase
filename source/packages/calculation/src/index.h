#ifndef BC_CALCULATION_INDEX_H
#define BC_CALCULATION_INDEX_H

/* Per-calculation indexes borrow the immutable input. Sorting never mutates its
 * arrays, and duplicate-key ties retain original input order. */
typedef struct {
    yyjson_val *value;
    BcStringView key;
    size_t position;
} CalcIndexItem;
struct CalcArray {
    CalcArray *next;
    yyjson_val *array;
    size_t count;
    yyjson_val **values;
};
struct CalcIndex {
    CalcIndex *next;
    yyjson_val *array;
    const char *key;
    size_t count;
    CalcIndexItem *items;
};
static int view_compare(BcStringView a, BcStringView b) {
    size_t n = a.len < b.len ? a.len : b.len;
    int order = n ? memcmp(a.data, b.data, n) : 0;
    return order ? order : (a.len > b.len) - (a.len < b.len);
}
static int index_item_compare(const void *left, const void *right) {
    const CalcIndexItem *a = left, *b = right;
    int order = view_compare(a->key, b->key);
    return order ? order : (a->position > b->position) - (a->position < b->position);
}
static yyjson_val *at(Calculation *c, yyjson_val *array, size_t position) {
    size_t n = yyjson_arr_size(array);
    if (n <= 16 || position >= n)
        return yyjson_arr_get(array, position);
    if (c->status != BC_OK)
        return NULL;
    for (CalcArray *v = c->arrays; v; v = v->next)
        if (v->array == array)
            return v->values[position];
    size_t bytes = 0;
    if (!bc_size_multiply(n, sizeof(yyjson_val *), &bytes) || bytes > SIZE_MAX - sizeof(CalcArray)) {
        (void)fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Array index size overflow");
        return NULL;
    }
    CalcArray *v = bc_alloc(c->allocator, sizeof(*v) + bytes);
    if (!v) {
        (void)oom(c);
        return NULL;
    }
    *v = (CalcArray){c->arrays, array, n, (yyjson_val **)(v + 1)};
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < n; ++i)
        v->values[i] = yyjson_arr_iter_next(&it);
    c->arrays = v;
    return v->values[position];
}
static CalcIndex *index_for(Calculation *c, yyjson_val *array, const char *key) {
    if (c->status != BC_OK)
        return NULL;
    for (CalcIndex *v = c->indexes; v; v = v->next)
        if (v->array == array && !strcmp(v->key, key))
            return v;
    size_t n = yyjson_arr_size(array), bytes = 0;
    if (!bc_size_multiply(n, sizeof(CalcIndexItem), &bytes) || bytes > SIZE_MAX - sizeof(CalcIndex)) {
        (void)fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Reference index size overflow");
        return NULL;
    }
    CalcIndex *v = bc_alloc(c->allocator, sizeof(*v) + bytes);
    if (!v) {
        (void)oom(c);
        return NULL;
    }
    *v = (CalcIndex){c->indexes, array, key, n, (CalcIndexItem *)(v + 1)};
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < n; ++i) {
        yyjson_val *record = yyjson_arr_iter_next(&it);
        v->items[i] = (CalcIndexItem){record, bc_json_string(*key ? field(record, key) : record), i};
    }
    qsort(v->items, n, sizeof(*v->items), index_item_compare);
    c->indexes = v;
    return v;
}
static size_t index_lower(CalcIndex *index, BcStringView key) {
    size_t lo = 0, hi = index->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (view_compare(index->items[mid].key, key) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}
static uint64_t identity_hash(yyjson_val *id) {
    BcStringView key = bc_json_string(id);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < key.len; ++i) {
        hash ^= (unsigned char)key.data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}
static bool seen_record(Calculation *c, yyjson_val *record) {
    if (!reference_step(c))
        return false;
    if (c->seen_count >= c->seen_capacity / 2) {
        size_t capacity = c->seen_capacity ? c->seen_capacity * 2 : 64, bytes = 0;
        if (capacity < c->seen_capacity || !bc_size_multiply(capacity, sizeof(SeenRecord), &bytes)) {
            (void)fail(c, BC_RESOURCE_LIMIT, "CALCULATION_SIZE_OVERFLOW", "", "Record index size overflow");
            return false;
        }
        SeenRecord *records = bc_alloc(c->allocator, bytes);
        if (!records) {
            (void)oom(c);
            return false;
        }
        memset(records, 0, bytes);
        for (size_t i = 0; i < c->seen_capacity; ++i) {
            SeenRecord old = c->seen_records[i];
            if (!old.id)
                continue;
            size_t slot = (size_t)identity_hash(old.id) & (capacity - 1);
            while (records[slot].id)
                slot = (slot + 1) & (capacity - 1);
            records[slot] = old;
        }
        bc_free(c->allocator, c->seen_records);
        c->seen_records = records;
        c->seen_capacity = capacity;
    }
    yyjson_val *id = field(record, "id"), *hash = field(record, "content_hash");
    size_t slot = (size_t)identity_hash(id) & (c->seen_capacity - 1);
    while (c->seen_records[slot].id) {
        if (equal(c->seen_records[slot].id, id)) {
            if (!equal(c->seen_records[slot].hash, hash))
                (void)fail(c, BC_INVALID_INPUT, "RECORD_IDENTITY_CONFLICT", "id",
                           "One immutable record identity has different embedded contents");
            return c->status == BC_OK;
        }
        if (!reference_step(c))
            return false;
        slot = (slot + 1) & (c->seen_capacity - 1);
    }
    c->seen_records[slot] = (SeenRecord){id, hash};
    ++c->seen_count;
    return true;
}
static void indexes_free(Calculation *c) {
    while (c->arrays) {
        CalcArray *next = c->arrays->next;
        bc_free(c->allocator, c->arrays);
        c->arrays = next;
    }
    while (c->indexes) {
        CalcIndex *next = c->indexes->next;
        bc_free(c->allocator, c->indexes);
        c->indexes = next;
    }
    bc_free(c->allocator, c->seen_records);
    bc_free(c->allocator, c->scope_lines);
    bc_free(c->allocator, c->physical_factor_masks);
}
#endif
