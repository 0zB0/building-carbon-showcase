#include "internal.h"

typedef struct {
    char key[65], value[65];
} VerifiedRow;
typedef struct {
    VerifiedRow *rows;
    size_t count, capacity;
} VerifiedRows;

static int row_order(const void *a, const void *b) {
    const VerifiedRow *x = a, *y = b;
    int order = strcmp(x->key, y->key);
    return order ? order : strcmp(x->value, y->value);
}
static bool temporary(Cp *c, Cp *temp) {
    if (!cp_step(c))
        return false;
    *temp = *c;
    yyjson_alc a = {c->a->allocate, c->a->resize, c->a->release, c->a->context};
    temp->doc = yyjson_mut_doc_new(&a);
    if (!temp->doc) {
        (void)cp_oom(c);
        return false;
    }
    return true;
}
static void finish(Cp *c, Cp *temp) {
    if (c->status == BC_OK)
        c->status = temp->status;
    yyjson_mut_doc_free(temp->doc);
}
static bool listed(yyjson_val *key, const char *const *names, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (cp_is(key, names[i]))
            return true;
    return false;
}
static BcStatus projection_hash(Cp *c, yyjson_val *record, const char *const *fields, size_t count,
                                bool exclude, char hash[65]) {
    Cp temp;
    if (!temporary(c, &temp))
        return c->status;
    yyjson_mut_val *root = cp_object(&temp);
    yyjson_obj_iter it = yyjson_obj_iter_with(record);
    yyjson_val *key;
    while ((key = yyjson_obj_iter_next(&it)) && temp.status == BC_OK)
        if (listed(key, fields, count) != exclude)
            (void)cp_value(&temp, root, cp_text(key), yyjson_obj_iter_get_val(key));
    (void)cp_hash_mutable(&temp, root, "record", hash);
    finish(c, &temp);
    return c->status;
}
static BcStatus add_row(Cp *c, VerifiedRows *out, const VerifiedRow *row) {
    if (!cp_step(c))
        return c->status;
    if (out->count >= c->limits.max_records)
        return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_RECORD_LIMIT", "",
                       "Semantic replay expansion exceeds its finite record limit");
    if (out->count == out->capacity) {
        size_t n = out->capacity ? out->capacity * 2 : 32, bytes = 0;
        if (n > c->limits.max_records)
            n = c->limits.max_records;
        if (!bc_size_multiply(n, sizeof(VerifiedRow), &bytes))
            return cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_SIZE_OVERFLOW", "",
                           "Semantic replay table size overflow");
        void *p = bc_resize(c->a, out->rows, out->capacity * sizeof(VerifiedRow), bytes);
        if (!p)
            return cp_oom(c);
        out->rows = p;
        out->capacity = n;
    }
    out->rows[out->count++] = *row;
    return c->status;
}
static BcStatus stable_key(Cp *c, yyjson_val *line) {
    static const char *const fields[] = {"physical_flow_id",     "event_id",           "scope_id",
                                         "material_use_id",      "coverage_key",       "report_set_id",
                                         "reporting_module_id",  "method_revision_id", "indicator_id",
                                         "factor_observation_id"};
    Cp temp;
    if (!temporary(c, &temp))
        return c->status;
    yyjson_mut_val *key = cp_array(&temp);
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
        (void)cp_append(&temp, key, cp_copy(&temp, cp_field(line, fields[i])));
    char hash[65];
    (void)cp_hash_mutable(&temp, key, NULL, hash);
    if (temp.status == BC_OK && !cp_is(cp_field(line, "stable_line_key"), hash))
        (void)cp_fail(&temp, BC_INVALID_INPUT, "COMPARISON_STABLE_KEY_MISMATCH", "stable_line_key",
                      "A source line does not match the frozen stable identity recipe");
    finish(c, &temp);
    return c->status;
}
static BcStatus line_rows(Cp *c, yyjson_val *snapshot, VerifiedRows *out) {
    static const char *const excluded[] = {"id", "created_at", "created_by", "coverage_key",
                                           "stable_line_key"};
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(snapshot, "lines"));
    yyjson_val *line;
    while ((line = yyjson_arr_iter_next(&it)) && cp_step(c)) {
        (void)stable_key(c, line);
        VerifiedRow row = {{0}, {0}};
        if (c->status == BC_OK)
            (void)projection_hash(c, line, excluded, sizeof(excluded) / sizeof(*excluded), true, row.value);
        if (c->status == BC_OK) {
            memcpy(row.key, row.value, sizeof(row.key));
            (void)add_row(c, out, &row);
        }
    }
    /* Identity uniqueness is independent of the producer's free-text coverage
     * discriminator. Numeric projections below may legitimately have equal rows. */
    CpIndex keys = {0};
    (void)cp_index(c, cp_field(snapshot, "lines"), "stable_line_key", &keys);
    for (size_t i = 1; i < keys.count && cp_step(c); ++i)
        if (keys.entries[i - 1].key.len == keys.entries[i].key.len &&
            !memcmp(keys.entries[i - 1].key.data, keys.entries[i].key.data, keys.entries[i].key.len))
            (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_STABLE_KEY_DUPLICATE", "stable_line_key",
                          "A frozen source contains duplicate stable line identities");
    bc_free(c->a, keys.entries);
    return c->status;
}
static BcStatus total_rows(Cp *c, yyjson_val *snapshot, VerifiedRows *out) {
    static const char *const included[] = {"report_set_id", "known_total_kgco2e", "complete"};
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(snapshot, "report_totals"));
    yyjson_val *total;
    while ((total = yyjson_arr_iter_next(&it)) && cp_step(c)) {
        VerifiedRow row = {{0}, {0}};
        (void)projection_hash(c, total, included, sizeof(included) / sizeof(*included), false, row.value);
        if (c->status == BC_OK) {
            memcpy(row.key, row.value, sizeof(row.key));
            (void)add_row(c, out, &row);
        }
    }
    return c->status;
}
static BcStatus coverage_atom(Cp *c, yyjson_val *cell, yyjson_val *rid, yyjson_val *atom, VerifiedRow *row) {
    Cp temp;
    if (!temporary(c, &temp))
        return c->status;
    yyjson_mut_val *key = cp_object(&temp), *module = cp_object(&temp);
    (void)cp_value(&temp, key, "scope_id", cp_field(cell, "scope_id"));
    (void)cp_value(&temp, module, "registry_revision_id", rid);
    (void)cp_value(&temp, module, "module_id", atom);
    (void)cp_put(&temp, key, "module", module);
    (void)cp_hash_mutable(&temp, key, "record", row->key);
    (void)cp_value(&temp, key, "state", cp_field(cell, "state"));
    if (cp_field(cell, "rule_id"))
        (void)cp_value(&temp, key, "rule_id", cp_field(cell, "rule_id"));
    (void)cp_hash_mutable(&temp, key, "record", row->value);
    finish(c, &temp);
    return c->status;
}
static BcStatus coverage_rows(Cp *c, CpSide *s, yyjson_val *snapshot, VerifiedRows *out) {
    CpIndex evidence = {0};
    (void)cp_index(c, cp_field(s->bundle, "evidence"), "id", &evidence);
    yyjson_arr_iter it = yyjson_arr_iter_with(cp_field(cp_field(snapshot, "coverage"), "cells"));
    yyjson_val *cell;
    while ((cell = yyjson_arr_iter_next(&it)) && cp_step(c)) {
        yyjson_val *ref = cp_field(cell, "module"), *rid = cp_field(ref, "registry_revision_id");
        if (!cp_equal(rid, cp_field(s->registry, "id"))) {
            (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_COVERAGE_REGISTRY_MISMATCH", "coverage",
                          "A coverage cell names a different frozen module registry");
            break;
        }
        yyjson_val *module = cp_lookup(c, &s->modules, cp_field(ref, "module_id"));
        if (!module && c->status == BC_OK) {
            (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_MODULE_UNKNOWN", "coverage",
                          "A coverage cell names an absent registered module");
            break;
        }
        yyjson_arr_iter refs = yyjson_arr_iter_with(cp_field(cell, "evidence_ids"));
        /* Coverage explanations may cite another retained source revision.
         * Numeric line evidence is compared exactly; coverage citations must
         * resolve inside the frozen input but need not match one producer's
         * chosen explanatory citation. */
        yyjson_val *id;
        while ((id = yyjson_arr_iter_next(&refs)) && c->status == BC_OK)
            if (!cp_lookup(c, &evidence, id) && c->status == BC_OK)
                (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_COVERAGE_EVIDENCE_MISSING", "coverage",
                              "A coverage citation is absent from the exact frozen evidence collection");
        yyjson_arr_iter atoms = yyjson_arr_iter_with(cp_field(module, "atomic_module_ids"));
        yyjson_val *atom;
        while ((atom = yyjson_arr_iter_next(&atoms)) && cp_step(c)) {
            VerifiedRow row = {{0}, {0}};
            (void)coverage_atom(c, cell, rid, atom, &row);
            if (c->status == BC_OK)
                (void)add_row(c, out, &row);
        }
    }
    bc_free(c->a, evidence.entries);
    return c->status;
}
static BcStatus equal_rows(Cp *c, VerifiedRows *a, VerifiedRows *b, bool unique, const char *path) {
    if (c->status != BC_OK)
        return c->status;
    if (a->count)
        qsort(a->rows, a->count, sizeof(*a->rows), row_order);
    if (b->count)
        qsort(b->rows, b->count, sizeof(*b->rows), row_order);
    if (unique)
        for (unsigned side = 0; side < 2; ++side) {
            VerifiedRows *r = side ? b : a;
            for (size_t i = 1; i < r->count && cp_step(c); ++i)
                if (!strcmp(r->rows[i - 1].key, r->rows[i].key))
                    return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_COVERAGE_OVERLAP", path,
                                   "Coverage repeats or overlaps an indivisible atomic scope");
        }
    if (a->count != b->count)
        return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_SNAPSHOT_REPLAY_MISMATCH", path,
                       "Frozen source row count differs from deterministic native replay");
    for (size_t i = 0; i < a->count && cp_step(c); ++i)
        if (strcmp(a->rows[i].key, b->rows[i].key) || strcmp(a->rows[i].value, b->rows[i].value))
            return cp_fail(c, BC_INVALID_INPUT, "COMPARISON_SNAPSHOT_REPLAY_MISMATCH", path,
                           "Frozen numeric or coverage facts differ from deterministic native replay");
    return c->status;
}
BcStatus cp_verify_replay(Cp *c, CpSide *s, yyjson_val *calculated) {
    /* Valid frozen examples use producer-specific coverage discriminators,
     * labels and aggregate coverage cells. Validate their exact numeric ledger
     * and atomic coverage rather than requiring one producer's presentation. */
    VerifiedRows original = {0}, replayed = {0};
    (void)line_rows(c, s->snapshot, &original);
    (void)line_rows(c, calculated, &replayed);
    (void)equal_rows(c, &original, &replayed, false, "lines");
    bc_free(c->a, original.rows);
    bc_free(c->a, replayed.rows);
    original = replayed = (VerifiedRows){0};
    (void)total_rows(c, s->snapshot, &original);
    (void)total_rows(c, calculated, &replayed);
    (void)equal_rows(c, &original, &replayed, false, "report_totals");
    bc_free(c->a, original.rows);
    bc_free(c->a, replayed.rows);
    original = replayed = (VerifiedRows){0};
    (void)coverage_rows(c, s, s->snapshot, &original);
    (void)coverage_rows(c, s, calculated, &replayed);
    (void)equal_rows(c, &original, &replayed, true, "coverage.cells");
    bc_free(c->a, original.rows);
    bc_free(c->a, replayed.rows);
    static const char *const excluded[] = {"cells", "limitations"};
    char a[65], b[65];
    (void)projection_hash(c, cp_field(s->snapshot, "coverage"), excluded,
                          sizeof(excluded) / sizeof(*excluded), true, a);
    (void)projection_hash(c, cp_field(calculated, "coverage"), excluded, sizeof(excluded) / sizeof(*excluded),
                          true, b);
    if (c->status == BC_OK &&
        (strcmp(a, b) || !cp_equal(cp_field(s->snapshot, "state"), cp_field(calculated, "state"))))
        (void)cp_fail(c, BC_INVALID_INPUT, "COMPARISON_SNAPSHOT_REPLAY_MISMATCH", "coverage",
                      "Frozen coverage summary or snapshot state differs from deterministic replay");
    return c->status;
}
