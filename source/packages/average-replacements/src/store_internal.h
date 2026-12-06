#ifndef BC_AVERAGE_STORE_INTERNAL_H
#define BC_AVERAGE_STORE_INTERNAL_H
#include "bc/average_replacement_store.h"
#include "bc/scenario_initial_anchor.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static inline yyjson_val *avf(yyjson_val *v, const char *key) {
    return yyjson_obj_get(v, key);
}
static inline const char *avs(yyjson_val *v, const char *key) {
    const char *p = yyjson_get_str(avf(v, key));
    return p ? p : "";
}
static inline bool aveq(yyjson_val *a, yyjson_val *b) {
    return a && b && bc_json_equal(a, b);
}
static inline BcStatus avfail(BcError *e, BcStatus status, const char *code) {
    return bc_error(e, status, code, "average_replacements",
                    "Exact native period source custody is unavailable");
}
BcStatus av_query(PGconn *, const char *, int, const char *const *, PGresult **, BcError *);
BcStatus av_get(PGconn *, BcAllocator *, BcSchemaRegistry *, const char *, const char *, const BcRecordRef *,
                BcJson *, BcError *);
BcStatus av_validate(BcAllocator *, BcSchemaRegistry *, const char *, yyjson_val *, const char *,
                     const char *, const char *, BcError *);
BcStatus av_sources(PGconn *, BcArtifactStore *, const char *, const char *, const BcStore *, yyjson_val *,
                    BcError *);
BcStatus av_heads(BcStore *, const char *, yyjson_val *, BcError *);
BcStatus av_context(BcStore *, BcSchemaRegistry *, BcArtifactStore *, const char *, yyjson_val *, bool,
                    BcError *);
BcStatus av_put(BcStore *, const char *, const char *, yyjson_val *, BcError *);
BcStatus av_link(BcStore *, const char *, const BcRecordRef *, const char *, const char *, yyjson_val *,
                 BcError *);
BcStatus av_capture_records(PGconn *, BcAllocator *, BcSchemaRegistry *, BcArtifactStore *, const char *,
                            const char *, yyjson_val *, const BcStore *, BcError *);
#endif
