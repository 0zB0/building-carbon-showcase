#ifndef BC_OPERATIONAL_MODELS_H
#define BC_OPERATIONAL_MODELS_H
#include "bc/json.h"
#include "bc/schema.h"
#include <stdatomic.h>

#define BC_PV_SOURCE_BYTES (256u * 1024u)
#define BC_PV_SOURCE_MAX_MODELS 16u
#define BC_PV_SOURCE_TOTAL_BYTES (4u * 1024u * 1024u)
#define BC_PV_SOURCE_MEDIA "application/vnd.building-carbon.pv-source-balance+json;version=0.1.0"
#define BC_PV_SOURCE_TOOL "carbon.pv-source-balance"
#define BC_PV_SOURCE_LOCATOR "pv-source-document-root-v1"
typedef struct {
    const char *artifact_id, *sha256;
    uint64_t byte_length;
} BcPvSourcePin;
typedef struct {
    const char *workspace_id, *project_id;
    yyjson_val *model, *policy, *resource_revision, *bundle;
    bool require_model_binding;
    yyjson_val *model_review;
} BcPvSourceContext;
typedef struct {
    size_t max_source_bytes, max_operations;
    atomic_bool *stop;
} BcPvSourceLimits;
BcPvSourceLimits bc_pv_source_limits(void);
bool bc_operational_model_is_pv(yyjson_val *);
/* Original borrowed bytes, exact source descriptor and trusted context.
 * Upload inspection may return an unbalanced candidate; required model binding
 * rejects it. No output approves Evidence or a model. Failure leaves out empty. */
BcStatus bc_pv_source_check(BcAllocator *, BcSchemaRegistry *, BcStringView, const BcPvSourcePin *,
                            const BcPvSourceContext *, const BcPvSourceLimits *, BcJson *out, BcError *);
/* Typed capture schema/hash/internal source consistency. Authority/original FS
 * bytes remain store responsibilities. Source output is a bounded owned array. */
BcStatus bc_operational_capture_validate(BcAllocator *, BcSchemaRegistry *, yyjson_val *, BcError *);
BcStatus bc_operational_capture_sources(BcAllocator *, BcSchemaRegistry *, yyjson_val *, BcJson *, BcError *);
#endif
