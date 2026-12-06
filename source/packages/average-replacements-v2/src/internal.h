#ifndef BC_AVERAGE_V2_INTERNAL_H
#define BC_AVERAGE_V2_INTERNAL_H
#include "bc/average_replacements_v2.h"
#include "bc/canonical.h"
#include "bc/decimal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    BcAllocator *a;
    BcSchemaRegistry *schemas;
    BcAverageV2Limits limits;
    BcError *error;
    BcStatus status;
    size_t checks, operations;
    yyjson_mut_doc *doc;
} Av2;
typedef struct {
    const char *definition, *id;
    yyjson_val *value;
    char hash[65];
} Av2Entry;
typedef struct {
    const char *id;
    yyjson_val *value;
    size_t ordinal;
    char hash[65];
} Av2Life;
typedef struct {
    const char *subject, *scope;
    yyjson_val *value;
} Av2Review;
typedef struct {
    char id[37], hash[65];
} Av2Validated;
struct BcAverageV2Context {
    Av2 w;
    yyjson_val *facts, *index;
    Av2Entry *entries;
    size_t entry_count, record_count;
    Av2Life *lives;
    size_t life_count;
    Av2Review *reviews;
    size_t review_count;
    Av2Life *events, *routes;
    size_t event_count, route_count;
    yyjson_val **artifacts;
    size_t artifact_count;
    Av2Validated *validated;
    size_t validated_capacity, validated_count;
};
struct BcAverageV2AdoptionIndex {
    Av2 w;
    Av2Entry *entries;
    size_t count;
    BcAverageV2ReviewClosure review_closure;
    Av2Review *reviews;
    size_t review_count;
};

static inline yyjson_val *af(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static inline const char *as(yyjson_val *v) {
    const char *s = yyjson_get_str(v);
    return s ? s : "";
}
static inline bool ai(yyjson_val *v, const char *s) {
    return yyjson_equals_str(v, s);
}
static inline bool ae(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static inline bool ap(yyjson_val *ref, yyjson_val *v) {
    return ae(af(ref, "id"), af(v, "id")) && ae(af(ref, "content_hash"), af(v, "content_hash"));
}
static inline BcStatus av2_fail(Av2 *w, BcStatus st, const char *code, const char *message) {
    if (w->status == BC_OK)
        w->status = bc_error(w->error, st, code, "average_replacements_v2", message);
    return w->status;
}
static inline bool av2_step(Av2 *w) {
    if (w->status != BC_OK)
        return false;
    if (w->limits.cancelled && w->limits.cancelled(w->limits.cancellation_context)) {
        (void)av2_fail(w, BC_CANCELLED, "AVERAGE_V2_CANCELLED", "Average source preparation was cancelled");
        return false;
    }
    if (w->checks++ >= w->limits.max_reference_checks) {
        (void)av2_fail(w, BC_RESOURCE_LIMIT, "AVERAGE_V2_REFERENCE_LIMIT",
                       "Cumulative source work exceeds its bound");
        return false;
    }
    return true;
}
static inline void *av2_alloc(void *c, size_t n) {
    return bc_alloc(c, n);
}
static inline void *av2_resize(void *c, void *p, size_t o, size_t n) {
    return bc_resize(c, p, o, n);
}
static inline void av2_free(void *c, void *p) {
    bc_free(c, p);
}
static inline void av2_memory(Av2 *w) {
    (void)av2_fail(w, BC_OUT_OF_MEMORY, "AVERAGE_V2_MEMORY", "Average source allocation failed");
}
static inline void av2_begin(Av2 *w, BcError *error) {
    w->error = error;
    w->status = BC_OK;
    yyjson_alc a = {av2_alloc, av2_resize, av2_free, w->a};
    w->doc = yyjson_mut_doc_new(&a);
    if (!w->doc)
        av2_memory(w);
}
static inline yyjson_mut_val *ao(Av2 *w) {
    yyjson_mut_val *v = w->status == BC_OK ? yyjson_mut_obj(w->doc) : NULL;
    if (!v && w->status == BC_OK)
        av2_memory(w);
    return v;
}
static inline yyjson_mut_val *aa(Av2 *w) {
    yyjson_mut_val *v = w->status == BC_OK ? yyjson_mut_arr(w->doc) : NULL;
    if (!v && w->status == BC_OK)
        av2_memory(w);
    return v;
}
static inline yyjson_mut_val *ac(Av2 *w, yyjson_val *v) {
    yyjson_mut_val *r = w->status == BC_OK && v ? yyjson_val_mut_copy(w->doc, v) : NULL;
    if (!r && w->status == BC_OK)
        av2_memory(w);
    return r;
}
static inline void av2_put(Av2 *w, yyjson_mut_val *v, const char *key, yyjson_mut_val *value) {
    if (w->status == BC_OK && (!value || !yyjson_mut_obj_add_val(w->doc, v, key, value)))
        av2_memory(w);
}
static inline void at(Av2 *w, yyjson_mut_val *v, const char *key, const char *text) {
    av2_put(w, v, key, w->status == BC_OK && text ? yyjson_mut_strcpy(w->doc, text) : NULL);
}
static inline void av2_copy(Av2 *w, yyjson_mut_val *v, const char *key, yyjson_val *value) {
    av2_put(w, v, key, ac(w, value));
}
static inline void ab(Av2 *w, yyjson_mut_val *v, const char *key, bool value) {
    av2_put(w, v, key, w->status == BC_OK ? yyjson_mut_bool(w->doc, value) : NULL);
}
static inline void an(Av2 *w, yyjson_mut_val *v, const char *key, size_t value) {
    char digits[32];
    (void)snprintf(digits, sizeof(digits), "%zu", value);
    av2_put(w, v, key, w->status == BC_OK ? yyjson_mut_rawcpy(w->doc, digits) : NULL);
}
static inline size_t av2_size(Av2 *w, yyjson_val *v) {
    if (!av2_step(w))
        return 0;
    BcString number = {0};
    w->status = bc_decimal_normalize_number(w->a, bc_json_number(v), &number, w->error);
    size_t out = 0;
    for (size_t i = 0; i < number.len && w->status == BC_OK; ++i) {
        unsigned char digit = (unsigned char)number.data[i];
        if (digit < '0' || digit > '9' || out > (SIZE_MAX - (size_t)(digit - '0')) / 10)
            (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_INTEGER",
                           "A bounded exact nonnegative integer is required");
        else
            out = out * 10 + (size_t)(digit - '0');
    }
    bc_string_free(&number);
    return out;
}
static inline void av2_append(Av2 *w, yyjson_mut_val *v, yyjson_mut_val *value) {
    if (w->status == BC_OK && (!value || !yyjson_mut_arr_append(v, value)))
        av2_memory(w);
}
static inline yyjson_doc *av2_imut(Av2 *w, yyjson_mut_val *v) {
    yyjson_alc a = {av2_alloc, av2_resize, av2_free, w->a};
    yyjson_doc *d = w->status == BC_OK ? yyjson_mut_val_imut_copy(v, &a) : NULL;
    if (!d && w->status == BC_OK)
        av2_memory(w);
    return d;
}
static inline void av2_digest(Av2 *w, yyjson_val *v, char hash[65]) {
    if (av2_step(w))
        w->status = bc_canonical_digest_ex(w->a, BC_CANONICAL_BASE, v, "record",
                                           BC_CALCULATION_PRIVATE_CANONICAL_BYTES, hash, w->error);
}
static inline void av2_seal(Av2 *w, yyjson_mut_val *v) {
    if (w->status == BC_OK)
        yyjson_mut_obj_remove_key(v, "content_hash");
    yyjson_doc *d = av2_imut(w, v);
    char hash[65];
    if (d)
        av2_digest(w, yyjson_doc_get_root(d), hash);
    yyjson_doc_free(d);
    if (w->status == BC_OK)
        at(w, v, "content_hash", hash);
}
static inline void av2_check_seal(Av2 *w, yyjson_val *v) {
    char hash[65];
    av2_digest(w, v, hash);
    if (w->status == BC_OK && !ai(af(v, "content_hash"), hash))
        (void)av2_fail(w, BC_INVALID_INPUT, "AVERAGE_V2_CONTENT_HASH", "Exact source content hash differs");
}
static inline void av2_schema(Av2 *w, const char *ns, const char *def, yyjson_val *v) {
    if (av2_step(w))
        w->status =
            bc_schema_validate_ex(w->schemas, ns, def, v, BC_CALCULATION_PRIVATE_SCHEMA_STEPS, w->error);
}
static inline BcStatus av2_finish(Av2 *w, yyjson_mut_val *v, const char *definition, BcJson *out) {
    out->doc = av2_imut(w, v);
    if (out->doc)
        out->allocator = w->a;
    if (w->status == BC_OK && definition)
        av2_schema(w, "average_v2_rt", definition, yyjson_doc_get_root(out->doc));
    yyjson_mut_doc_free(w->doc);
    w->doc = NULL;
    if (w->status != BC_OK)
        bc_json_free(out);
    return w->status;
}
static inline yyjson_mut_val *av2_pin(Av2 *w, yyjson_val *v) {
    yyjson_mut_val *p = ao(w);
    av2_copy(w, p, "id", af(v, "id"));
    av2_copy(w, p, "content_hash", af(v, "content_hash"));
    return p;
}
static inline void av2_meta(Av2 *w, yyjson_mut_val *v, yyjson_val *facts, const BcAverageV2Metadata *m) {
    at(w, v, "id", m->id);
    av2_copy(w, v, "workspace_id", af(facts, "workspace_id"));
    av2_copy(w, v, "project_id", af(facts, "project_id"));
    at(w, v, "created_at", m->created_at);
    at(w, v, "created_by", m->created_by);
}

Av2Entry *av2_lookup(Av2 *, Av2Entry *, size_t, const char *, yyjson_val *);
Av2Entry *av2_id(Av2 *, Av2Entry *, size_t, const char *, yyjson_val *);
Av2Life *av2_life(BcAverageV2Context *, yyjson_val *);
bool av2_evidence_reviewed(BcAverageV2Context *, yyjson_val *);
void av2_witness_validate(BcAverageV2Context *, yyjson_val *);
yyjson_mut_val *av2_key(BcAverageV2Context *, yyjson_val *, yyjson_val *, const char *);
bool av2_candidate_known(BcAverageV2Context *, yyjson_val *, bool remember);
yyjson_val *av2_current_review(BcAverageV2AdoptionIndex *, yyjson_val *, const char *);
#endif
