#ifndef BC_SCENARIO_SOURCE_INDEX_H
#define BC_SCENARIO_SOURCE_INDEX_H
struct ScArrayIndex {
    ScArrayIndex *next;
    yyjson_val *array;
    yyjson_val **values;
};
static inline yyjson_val *sc_at(Sc *c, yyjson_val *array, size_t position) {
    size_t n = yyjson_arr_size(array);
    if (n <= 16 || position >= n)
        return yyjson_arr_get(array, position);
    if (c->status != BC_OK)
        return NULL;
    for (ScArrayIndex *v = c->arrays; v; v = v->next)
        if (v->array == array)
            return v->values[position];
    size_t bytes = 0;
    if (!bc_size_multiply(n, sizeof(yyjson_val *), &bytes) || bytes > SIZE_MAX - sizeof(ScArrayIndex)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "", "Array index size overflow");
        return NULL;
    }
    ScArrayIndex *v = bc_alloc(c->a, sizeof(*v) + bytes);
    if (!v) {
        soom(c);
        return NULL;
    }
    *v = (ScArrayIndex){c->arrays, array, (yyjson_val **)(v + 1)};
    yyjson_arr_iter it = yyjson_arr_iter_with(array);
    for (size_t i = 0; i < n; ++i)
        v->values[i] = yyjson_arr_iter_next(&it);
    c->arrays = v;
    return v->values[position];
}
static inline void sc_arrays_free(Sc *c) {
    while (c->arrays) {
        ScArrayIndex *next = c->arrays->next;
        bc_free(c->a, c->arrays);
        c->arrays = next;
    }
}
typedef struct {
    const char *definition;
    yyjson_val *value;
    BcStringView key;
    size_t position;
    bool checked, reviewed;
    uint64_t report_known, report_allowed;
} ScIndexEntry;
typedef struct ScFieldIndex {
    struct ScFieldIndex *next;
    const char *definition, *field;
    ScIndexEntry *entries;
    size_t count;
} ScFieldIndex;
struct ScRecordIndex {
    ScIndexEntry *entries;
    size_t count;
    ScFieldIndex *fields;
};
static inline int sc_view_compare(BcStringView a, BcStringView b) {
    size_t n = a.len < b.len ? a.len : b.len;
    int order = n ? memcmp(a.data, b.data, n) : 0;
    return order ? order : (a.len > b.len) - (a.len < b.len);
}
static inline int sc_entry_compare(const void *left, const void *right) {
    const ScIndexEntry *a = left, *b = right;
    int order = strcmp(a->definition, b->definition);
    if (!order)
        order = sc_view_compare(a->key, b->key);
    return order ? order : (a->position > b->position) - (a->position < b->position);
}
static inline ScRecordIndex *sc_index_create(Sc *c, const BcScenarioRecord *records, size_t count) {
    if (c->status != BC_OK)
        return NULL;
    size_t n = count, bytes = 0;
    for (size_t i = 0; i < count; ++i)
        if (!strcmp(records[i].definition, "MethodologyProfileRevision"))
            ++n;
    if (n < count || !bc_size_multiply(n, sizeof(ScIndexEntry), &bytes)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "records", "Source index size overflow");
        return NULL;
    }
    ScRecordIndex *index = bc_alloc(c->a, sizeof(*index));
    if (!index) {
        soom(c);
        return NULL;
    }
    *index = (ScRecordIndex){0};
    index->entries = bc_alloc(c->a, bytes ? bytes : 1);
    if (!index->entries) {
        bc_free(c->a, index);
        soom(c);
        return NULL;
    }
    for (size_t i = 0; i < count; ++i) {
        const BcScenarioRecord *r = &records[i];
        index->entries[index->count++] = (ScIndexEntry){
            r->definition, r->value, bc_json_string(sf(r->value, "id")), i, false, false, 0, 0};
        if (!strcmp(r->definition, "MethodologyProfileRevision")) {
            yyjson_val *registry = sf(r->value, "module_registry");
            index->entries[index->count++] = (ScIndexEntry){"ModuleRegistryRevision",
                                                            registry,
                                                            bc_json_string(sf(registry, "id")),
                                                            count + i,
                                                            false,
                                                            false,
                                                            0,
                                                            0};
        }
    }
    qsort(index->entries, index->count, sizeof(*index->entries), sc_entry_compare);
    return index;
}
static inline void sc_index_free(BcAllocator *a, ScRecordIndex *index) {
    if (!index)
        return;
    while (index->fields) {
        ScFieldIndex *field = index->fields;
        index->fields = field->next;
        bc_free(a, field->entries);
        bc_free(a, field);
    }
    bc_free(a, index->entries);
    bc_free(a, index);
}
static inline size_t sc_index_lower(ScIndexEntry *entries, size_t count, const char *definition,
                                    BcStringView key) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int order = strcmp(entries[mid].definition, definition);
        if (!order)
            order = sc_view_compare(entries[mid].key, key);
        if (order < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}
static inline ScIndexEntry *sc_index_entry(Sc *c, ScRecordIndex *index, const char *definition,
                                           yyjson_val *id) {
    if (!index || !step(c))
        return NULL;
    size_t position = sc_index_lower(index->entries, index->count, definition, bc_json_string(id));
    if (position >= index->count || strcmp(index->entries[position].definition, definition) ||
        !seq(sf(index->entries[position].value, "id"), id))
        return NULL;
    ScIndexEntry *entry = &index->entries[position];
    for (size_t i = position + 1; i < index->count && !strcmp(index->entries[i].definition, definition) &&
                                  !sc_view_compare(index->entries[i].key, entry->key);
         ++i)
        if (!seq(entry->value, index->entries[i].value)) {
            (void)serr(c, BC_INVALID_INPUT, "AMBIGUOUS_DEPENDENCY", definition,
                       "One immutable identity has different source contents");
            return NULL;
        }
    return entry;
}
static inline ScFieldIndex *sc_field_index(Sc *c, ScRecordIndex *index, const char *definition,
                                           const char *field) {
    if (!index || c->status != BC_OK)
        return NULL;
    for (ScFieldIndex *v = index->fields; v; v = v->next)
        if (!strcmp(v->definition, definition) && !strcmp(v->field, field))
            return v;
    bool all = !strcmp(definition, "*");
    size_t first = all ? 0 : sc_index_lower(index->entries, index->count, definition, (BcStringView){"", 0}),
           n = 0;
    while (first + n < index->count && (all || !strcmp(index->entries[first + n].definition, definition)))
        ++n;
    size_t bytes = 0;
    if (!bc_size_multiply(n, sizeof(ScIndexEntry), &bytes)) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_SIZE_OVERFLOW", "records",
                   "Source field index size overflow");
        return NULL;
    }
    ScFieldIndex *v = bc_alloc(c->a, sizeof(*v));
    if (!v) {
        soom(c);
        return NULL;
    }
    *v = (ScFieldIndex){index->fields, definition, field, NULL, n};
    v->entries = bc_alloc(c->a, bytes ? bytes : 1);
    if (!v->entries) {
        bc_free(c->a, v);
        soom(c);
        return NULL;
    }
    for (size_t i = 0; i < n; ++i) {
        v->entries[i] = index->entries[first + i];
        if (all)
            v->entries[i].definition = definition;
        v->entries[i].key = bc_json_string(sf(v->entries[i].value, field));
    }
    qsort(v->entries, n, sizeof(*v->entries), sc_entry_compare);
    index->fields = v;
    return v;
}
static inline size_t sc_field_first(ScFieldIndex *index, yyjson_val *value) {
    return index ? sc_index_lower(index->entries, index->count, index->definition, bc_json_string(value)) : 0;
}
static inline bool sc_field_matches(ScFieldIndex *index, size_t position, yyjson_val *value) {
    return index && position < index->count && seq(sf(index->entries[position].value, index->field), value);
}
#endif
