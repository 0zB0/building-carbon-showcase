#ifndef BC_SCENARIO_INTERNAL_H
#define BC_SCENARIO_INTERNAL_H
#include "bc/canonical.h"
#include "bc/decimal.h"
#include "bc/scenarios.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct ScRecordIndex ScRecordIndex;
typedef struct ScArrayIndex ScArrayIndex;

typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcError *error;
    BcStatus status;
    BcScenarioLimits limits;
    size_t checks;
    yyjson_mut_doc *doc;
    ScRecordIndex *index;
    ScArrayIndex *arrays;
} Sc;
static inline void sc_arrays_free(Sc *);
static inline yyjson_val *sf(yyjson_val *v, const char *k) {
    return yyjson_obj_get(v, k);
}
static inline bool seq(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static inline bool sis(yyjson_val *v, const char *s) {
    return yyjson_is_str(v) && yyjson_get_len(v) == strlen(s) && memcmp(yyjson_get_str(v), s, strlen(s)) == 0;
}
static inline const char *ss(yyjson_val *v) {
    const char *s = yyjson_get_str(v);
    return s ? s : "";
}
static inline BcStatus serr(Sc *c, BcStatus st, const char *code, const char *path, const char *message) {
    if (c->status == BC_OK)
        c->status = bc_error(c->error, st, code, path, message);
    return c->status;
}
static inline void soom(Sc *c) {
    (void)serr(c, BC_OUT_OF_MEMORY, "ALLOCATION_FAILED", "", "Scenario allocation failed");
}
static inline bool step(Sc *c) {
    if (c->status != BC_OK)
        return false;
    if (c->limits.cancelled && c->limits.cancelled(c->limits.cancellation_context)) {
        (void)serr(c, BC_CANCELLED, "SCENARIO_CANCELLED", "", "Scenario preparation was cancelled");
        return false;
    }
    if (c->checks++ >= c->limits.max_reference_checks) {
        (void)serr(c, BC_RESOURCE_LIMIT, "SCENARIO_REFERENCE_LIMIT", "",
                   "Scenario exceeds its reference work budget");
        return false;
    }
    return true;
}
static inline void *smalloc(void *ctx, size_t size) {
    return bc_alloc(ctx, size);
}
static inline void *srealloc(void *ctx, void *ptr, size_t old_size, size_t size) {
    return bc_resize(ctx, ptr, old_size, size);
}
static inline void sfree(void *ctx, void *ptr) {
    bc_free(ctx, ptr);
}
static inline yyjson_alc salc(Sc *c) {
    return (yyjson_alc){smalloc, srealloc, sfree, c->a};
}
static inline bool sdoc(Sc *c) {
    yyjson_alc a = salc(c);
    c->doc = yyjson_mut_doc_new(&a);
    if (!c->doc)
        soom(c);
    return c->doc != NULL;
}
static inline yyjson_mut_val *sobj(Sc *c) {
    if (c->status != BC_OK)
        return NULL;
    yyjson_mut_val *v = yyjson_mut_obj(c->doc);
    if (!v)
        soom(c);
    return v;
}
static inline yyjson_mut_val *sarr(Sc *c) {
    if (c->status != BC_OK)
        return NULL;
    yyjson_mut_val *v = yyjson_mut_arr(c->doc);
    if (!v)
        soom(c);
    return v;
}
static inline yyjson_mut_val *scopy(Sc *c, yyjson_val *v) {
    if (c->status != BC_OK)
        return NULL;
    yyjson_mut_val *r = v ? yyjson_val_mut_copy(c->doc, v) : yyjson_mut_null(c->doc);
    if (!r)
        soom(c);
    return r;
}
static inline yyjson_mut_val *sstr(Sc *c, const char *s) {
    if (c->status != BC_OK)
        return NULL;
    yyjson_mut_val *r = s ? yyjson_mut_strcpy(c->doc, s) : NULL;
    if (!r)
        soom(c);
    return r;
}
static inline bool sput(Sc *c, yyjson_mut_val *o, const char *k, yyjson_mut_val *v) {
    if (c->status != BC_OK)
        return false;
    yyjson_mut_val *key = yyjson_mut_strcpy(c->doc, k);
    if (!key || !v || !yyjson_mut_obj_add(o, key, v)) {
        soom(c);
        return false;
    }
    return true;
}
static inline bool sapp(Sc *c, yyjson_mut_val *a, yyjson_mut_val *v) {
    if (c->status != BC_OK)
        return false;
    if (!v || !yyjson_mut_arr_append(a, v)) {
        soom(c);
        return false;
    }
    return true;
}
static inline BcStatus schema(Sc *c, const char *ns, const char *def, yyjson_val *v) {
    if (c->status == BC_OK)
        c->status =
            bc_schema_validate_ex(c->schemas, ns, def, v, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, c->error);
    return c->status;
}
static inline BcStatus seal_check(Sc *c, BcCanonicalProfile p, yyjson_val *v, const char *kind,
                                  const char *member) {
    if (c->status != BC_OK)
        return c->status;
    char h[65];
    c->status = bc_canonical_digest_ex(c->a, p, v, kind, BC_CALCULATION_PRIVATE_CANONICAL_BYTES, h, c->error);
    if (c->status == BC_OK && !sis(sf(v, member), h))
        (void)serr(c, BC_INVALID_INPUT, "CONTENT_HASH_MISMATCH", member,
                   "Pinned source content digest does not match");
    return c->status;
}
static inline yyjson_doc *simut(Sc *c, yyjson_mut_val *v) {
    if (c->status != BC_OK)
        return NULL;
    yyjson_alc a = salc(c);
    yyjson_doc *d = yyjson_mut_val_imut_copy(v, &a);
    if (!d)
        soom(c);
    return d;
}
static inline bool sseal(Sc *c, yyjson_mut_val *v, BcCanonicalProfile p, const char *kind,
                         const char *member) {
    yyjson_doc *d = simut(c, v);
    if (!d)
        return false;
    char h[65];
    c->status = bc_canonical_digest_ex(c->a, p, yyjson_doc_get_root(d), kind,
                                       BC_CALCULATION_PRIVATE_CANONICAL_BYTES, h, c->error);
    yyjson_doc_free(d);
    if (c->status != BC_OK)
        return false;
    yyjson_mut_obj_remove_str(v, member);
    return sput(c, v, member, sstr(c, h));
}
static inline BcStatus sfinish(Sc *c, yyjson_mut_val *v, BcJson *out) {
    if (c->status == BC_OK) {
        out->doc = simut(c, v);
        if (out->doc)
            out->allocator = c->a;
    }
    sc_arrays_free(c);
    yyjson_mut_doc_free(c->doc);
    c->doc = NULL;
    return c->status;
}
static inline bool spin(yyjson_val *ref, yyjson_val *record) {
    return seq(sf(ref, "id"), sf(record, "id")) && seq(sf(ref, "content_hash"), sf(record, "content_hash"));
}
/* The graph helpers use the typed source index. */
// clang-format off
#include "source_index.h"
#include "graph.h"
// clang-format on
BcStatus sc_uuid(Sc *c, yyjson_mut_val *key, char out[37]);
BcStatus sc_scenario_describe_base(BcAllocator *, BcSchemaRegistry *, const BcScenarioSources *,
                                   const BcScenarioMetadata *, const BcScenarioLimits *, BcJson *, BcError *);
BcStatus sc_review_dependencies(BcAllocator *, BcSchemaRegistry *, const BcScenarioRecord *, size_t,
                                yyjson_val *, const char *, yyjson_val *, const BcScenarioLimits *, size_t *,
                                ScRecordIndex *, BcJson *, BcError *);
BcStatus sc_scenario_inspect_physical(BcAllocator *,BcSchemaRegistry *,const BcScenarioSources *,
                                     const BcScenarioMetadata *,const BcScenarioLimits *,yyjson_val *,BcJson *,BcError *);
#endif
