#ifndef BC_COMPARISON_INTERNAL_H
#define BC_COMPARISON_INTERNAL_H
#include "bc/canonical.h"
#include "bc/comparisons.h"
#include "bc/decimal.h"
#include <stdlib.h>
#include <string.h>

#define CP_ATOMS 256u
#define CP_WORDS (CP_ATOMS / 64u)
typedef struct {
    uint64_t word[CP_WORDS];
} CpBits;
typedef struct {
    yyjson_val *value;
    BcStringView key;
} CpEntry;
typedef struct {
    CpEntry *entries;
    size_t count;
} CpIndex;
typedef struct {
    yyjson_val *registry_id, *id;
} CpAtom;
typedef struct {
    yyjson_val *record;
    CpBits bits;
} CpModule;
typedef struct {
    yyjson_val *snapshot, *bundle, *profile, *registry, *report, *total;
    CpIndex flows, events, factors, materials, quantities, requirements, modules;
    CpModule *module_bits;
    CpBits report_atoms;
} CpSide;
typedef struct {
    yyjson_val *line, *flow, *event, *factor, *use;
    unsigned side;
    CpBits atoms;
    char group_key[65];
    bool matched;
} CpLine;
typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    BcComparisonLimits limits;
    BcComparisonDiagnostics diagnostics;
    yyjson_val *request;
    const BcComparisonMetadata *metadata;
    CpSide side[2];
    CpAtom atoms[CP_ATOMS];
    size_t atom_count;
    CpLine *lines;
    size_t line_count;
    yyjson_mut_doc *doc;
    yyjson_mut_val *conditions, *alignment, *omitted[2];
    yyjson_mut_val *line_changes, *components, *unknown;
    bool incompatible, conditional;
    bool design_change, quantity_change, data_change, methodology_change;
    size_t rows;
    yyjson_val **omitted_ids[2];
    size_t omitted_count[2], omitted_capacity[2];
    BcString totals[2], delta, percent;
} Cp;
static inline yyjson_val *cp_field(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static inline const char *cp_text(yyjson_val *v) {
    const char *s = yyjson_get_str(v);
    return s ? s : "";
}
static inline bool cp_is(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) &&
           !memcmp(yyjson_get_str(v), s, yyjson_get_len(v));
}
static inline bool cp_equal(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static inline BcStatus cp_fail(Cp *c, BcStatus status, const char *code, const char *path,
                               const char *message) {
    if (c->status == BC_OK)
        c->status = bc_error(c->error, status, code, path, message);
    return c->status;
}
static inline BcStatus cp_oom(Cp *c) {
    return cp_fail(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Comparison allocation failed");
}
static inline bool cp_step(Cp *c) {
    if (c->status != BC_OK)
        return false;
    if (c->limits.cancelled && c->limits.cancelled(c->limits.cancellation_context)) {
        (void)cp_fail(c, BC_CANCELLED, "COMPARISON_CANCELLED", "", "Comparison was cancelled");
        return false;
    }
    if (c->diagnostics.reference_checks >= c->limits.max_reference_checks) {
        (void)cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_REFERENCE_LIMIT", "",
                      "Comparison exceeds its indexed reference budget");
        return false;
    }
    ++c->diagnostics.reference_checks;
    return true;
}
static inline yyjson_mut_val *cp_object(Cp *c) {
    yyjson_mut_val *v = c->status == BC_OK ? yyjson_mut_obj(c->doc) : NULL;
    if (!v && c->status == BC_OK)
        (void)cp_oom(c);
    return v;
}
static inline yyjson_mut_val *cp_array(Cp *c) {
    yyjson_mut_val *v = c->status == BC_OK ? yyjson_mut_arr(c->doc) : NULL;
    if (!v && c->status == BC_OK)
        (void)cp_oom(c);
    return v;
}
static inline yyjson_mut_val *cp_copy(Cp *c, yyjson_val *v) {
    if (c->status != BC_OK)
        return NULL;
    yyjson_mut_val *r = v ? yyjson_val_mut_copy(c->doc, v) : yyjson_mut_null(c->doc);
    if (!r)
        (void)cp_oom(c);
    return r;
}
static inline yyjson_mut_val *cp_string(Cp *c, const char *s) {
    yyjson_mut_val *v = c->status == BC_OK ? yyjson_mut_strcpy(c->doc, s) : NULL;
    if (!v && c->status == BC_OK)
        (void)cp_oom(c);
    return v;
}
static inline bool cp_put(Cp *c, yyjson_mut_val *v, const char *key, yyjson_mut_val *value) {
    if (c->status != BC_OK)
        return false;
    yyjson_mut_val *k = yyjson_mut_strcpy(c->doc, key);
    if (!k || !value || !yyjson_mut_obj_add(v, k, value)) {
        (void)cp_oom(c);
        return false;
    }
    return true;
}
static inline bool cp_append(Cp *c, yyjson_mut_val *a, yyjson_mut_val *v) {
    if (c->status != BC_OK)
        return false;
    if (!v || !yyjson_mut_arr_append(a, v)) {
        (void)cp_oom(c);
        return false;
    }
    return true;
}
static inline bool cp_value(Cp *c, yyjson_mut_val *v, const char *key, yyjson_val *value) {
    return cp_put(c, v, key, cp_copy(c, value));
}
static inline bool cp_word(Cp *c, yyjson_mut_val *v, const char *key, const char *value) {
    return cp_put(c, v, key, cp_string(c, value));
}
static inline bool cp_boolean(Cp *c, yyjson_mut_val *v, const char *key, bool value) {
    return cp_put(c, v, key, c->status == BC_OK ? yyjson_mut_bool(c->doc, value) : NULL);
}
static inline bool cp_row(Cp *c) {
    if (!cp_step(c))
        return false;
    if (c->rows >= c->limits.max_diff_rows) {
        (void)cp_fail(c, BC_RESOURCE_LIMIT, "COMPARISON_DIFF_LIMIT", "",
                      "Comparison detail exceeds its finite row limit");
        return false;
    }
    ++c->rows;
    return true;
}
static inline bool cp_bits_equal(CpBits a, CpBits b) {
    return !memcmp(&a, &b, sizeof(a));
}
static inline bool cp_bits_empty(CpBits a) {
    for (size_t i = 0; i < CP_WORDS; ++i)
        if (a.word[i])
            return false;
    return true;
}
static inline bool cp_bits_has(CpBits a, size_t bit) {
    return (a.word[bit / 64] & (UINT64_C(1) << (bit % 64))) != 0;
}
static inline void cp_bits_add(CpBits *a, size_t bit) {
    a->word[bit / 64] |= UINT64_C(1) << (bit % 64);
}
static inline void cp_bits_or(CpBits *a, CpBits b) {
    for (size_t i = 0; i < CP_WORDS; ++i)
        a->word[i] |= b.word[i];
}
static inline bool cp_bits_overlap(CpBits a, CpBits b) {
    for (size_t i = 0; i < CP_WORDS; ++i)
        if (a.word[i] & b.word[i])
            return true;
    return false;
}

BcStatus cp_index(Cp *, yyjson_val *, const char *, CpIndex *);
yyjson_val *cp_lookup(Cp *, const CpIndex *, yyjson_val *);
BcStatus cp_arithmetic(Cp *, BcDecimalOperation, BcStringView, BcStringView, BcString *);
BcStatus cp_sum(Cp *, BcString *, yyjson_val *);
BcStatus cp_number(Cp *, const char *, BcString *);
BcStatus cp_condition(Cp *, const char *, const char *, const char *);
BcStatus cp_hash_mutable(Cp *, yyjson_mut_val *, const char *, char[65]);
BcStatus cp_freeze(Cp *, yyjson_mut_val *, BcJson *);
BcStatus cp_prepare_lines(Cp *);
BcStatus cp_align(Cp *);
BcStatus cp_line_diff(Cp *);
BcStatus cp_unknown_coverage(Cp *);
BcStatus cp_conditions(Cp *);
BcStatus cp_material_conditions(Cp *, CpLine **, size_t);
BcStatus cp_prepare_modules(Cp *);
BcStatus cp_verify_replay(Cp *, CpSide *, yyjson_val *);
void cp_sides_free(Cp *);
#endif
