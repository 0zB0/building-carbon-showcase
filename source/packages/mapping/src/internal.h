#ifndef BC_MAPPING_INTERNAL_H
#define BC_MAPPING_INTERNAL_H
#include "bc/canonical.h"
#include "bc/categorical_order.h"
#include "bc/decimal.h"
#include "bc/mapping.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *kind;
    yyjson_val *value;
    bool sealed;
    int review;
    yyjson_val *approval;
    bool approval_ambiguous;
    int factor_state;
    yyjson_val *factor_quantity;
    bool factor_semantics_required, factor_semantics_compatible;
    bool identity_candidate;
    yyjson_val *identity_accepted;
    bool source_used;
} MapRecord;
typedef struct { const char *key; MapRecord *record; } MapSourceEntry;
typedef struct {
    BcAllocator *allocator;
    BcSchemaRegistry *schemas;
    const BcScenarioSources *sources;
    const BcMappingMetadata *metadata;
    BcMappingLimits limits;
    BcStatus status;
    BcError *error;
    size_t checks, count, capacity;
    MapRecord *records;
    BcScenarioRecord *typed_records;
    BcScenarioReviewContext *review_context;
    size_t *index, index_size;
    yyjson_mut_doc *doc;
    yyjson_mut_val *decisions, *issues;
    BcJson effective, identity_rules, accepted_rules;
    yyjson_val *identity_request, *identity_source, *identity_property;
    BcCategoricalOrderRegistry categorical;
    bool source_trace;
    MapSourceEntry *source_hashes, *source_quantities;
    size_t source_hash_count, source_quantity_count;
} Map;
static inline yyjson_val *mf(yyjson_val *v, const char *k) { return yyjson_obj_get(v, k); }
static inline const char *ms(yyjson_val *v) { const char *s = yyjson_get_str(v); return s ? s : ""; }
static inline bool mis(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) && !memcmp(ms(v), s, strlen(s));
}
static inline bool meq(yyjson_val *a, yyjson_val *b) { return a && b && bc_json_equal(a, b); }
static inline BcStatus mfail(Map *m, BcStatus status, const char *code, const char *path, const char *detail) {
    if (m->status == BC_OK) m->status = bc_error(m->error, status, code, path, detail);
    return m->status;
}
static inline void moom(Map *m) { (void)mfail(m, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Mapping allocation failed"); }
static inline bool mstep(Map *m) {
    if (m->status != BC_OK) return false;
    if (m->limits.cancelled && m->limits.cancelled(m->limits.cancellation_context)) {
        (void)mfail(m, BC_CANCELLED, "MAPPING_CANCELLED", "", "Mapping evaluation was cancelled"); return false;
    }
    if (m->checks++ >= m->limits.max_reference_checks) {
        (void)mfail(m, BC_RESOURCE_LIMIT, "MAPPING_REFERENCE_LIMIT", "", "Mapping reference budget exceeded"); return false;
    }
    return true;
}
static inline void *mmalloc(void *ctx, size_t n) { return bc_alloc(ctx, n); }
static inline void *mrealloc(void *ctx, void *p, size_t old, size_t n) { return bc_resize(ctx, p, old, n); }
static inline void mmfree(void *ctx, void *p) { bc_free(ctx, p); }
static inline yyjson_alc malc(BcAllocator *a) { return (yyjson_alc){mmalloc, mrealloc, mmfree, a}; }
static inline yyjson_mut_val *mobj(Map *m) {
    yyjson_mut_val *v = m->status == BC_OK ? yyjson_mut_obj(m->doc) : NULL; if (!v && m->status == BC_OK) moom(m); return v;
}
static inline yyjson_mut_val *marr(Map *m) {
    yyjson_mut_val *v = m->status == BC_OK ? yyjson_mut_arr(m->doc) : NULL; if (!v && m->status == BC_OK) moom(m); return v;
}
static inline yyjson_mut_val *mcopy(Map *m, yyjson_val *v) {
    yyjson_mut_val *copy = m->status == BC_OK && v ? yyjson_val_mut_copy(m->doc, v) : NULL;
    if (!copy && m->status == BC_OK) moom(m);
    return copy;
}
static inline bool mput(Map *m, yyjson_mut_val *o, const char *key, yyjson_mut_val *v) {
    if (m->status != BC_OK) return false;
    yyjson_mut_val *k = yyjson_mut_strcpy(m->doc, key);
    if (!k || !v || !yyjson_mut_obj_put(o, k, v)) { moom(m); return false; } return true;
}
static inline bool mstring(Map *m, yyjson_mut_val *o, const char *key, const char *value) {
    yyjson_mut_val *v = m->status == BC_OK ? yyjson_mut_strcpy(m->doc, value) : NULL; return mput(m, o, key, v);
}
static inline bool mappend(Map *m, yyjson_mut_val *a, yyjson_mut_val *v) {
    if (m->status != BC_OK) return false;
    if (!v || !yyjson_mut_arr_append(a, v)) { moom(m); return false; } return true;
}
BcStatus mfreeze(Map *, yyjson_mut_val *, BcJson *);
BcStatus mseal(Map *, yyjson_mut_val *, const char *kind, const char *member);
yyjson_val *mresolve(Map *, const char *kind, yyjson_val *pin);
MapRecord *mrecord(Map *, const char *, const char *);
yyjson_mut_val *mpin(Map *, yyjson_val *record);
yyjson_mut_val *mcondition(Map *, const char *, const char *, const char *, yyjson_val *, yyjson_val *);
void mcollect_evidence(Map *, yyjson_mut_val *, yyjson_val *, size_t);
bool mreviewed(Map *, const char *, yyjson_val *, const char *, const char *);
BcStatus mbegin(Map *, BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                const BcMappingMetadata *, const BcMappingLimits *, BcError *);
void mfree(Map *);
void minsert(Map *, const char *, yyjson_val *);
void mrefresh_reviews(Map *);
bool meffective_record(Map *, const char *, yyjson_val *);
void msource_begin(Map *);
void msource_hashes(Map *, yyjson_val *);
yyjson_val *msource_quantity(Map *, yyjson_val *);
BcStatus msource_finish(Map *, BcJson *);
void midentity_prepare(Map *, yyjson_val *, yyjson_val *);
void midentity_accept_rules(Map *, yyjson_val *, yyjson_val *);
yyjson_val *midentity_accepted_rule(Map *, yyjson_val *);
bool midentity_candidate(Map *, yyjson_val *);
bool mcontains(yyjson_val *, yyjson_val *);
bool mtime_after(const char *, const char *);
typedef enum { MAP_UNKNOWN, MAP_COMPATIBLE, MAP_INCOMPATIBLE } MapTruth;
typedef struct {
    yyjson_val *material, *rule, *product;
    yyjson_mut_val *conditions;
    MapTruth truth;
    bool potentially_matches;
    uint64_t priority;
} MapEvaluation;
void mevaluate(Map *, yyjson_val *, yyjson_val *, MapEvaluation *);
#endif
