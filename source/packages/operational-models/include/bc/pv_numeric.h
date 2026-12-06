#ifndef BC_PV_NUMERIC_H
#define BC_PV_NUMERIC_H
#include "bc/operational_models.h"

#define BC_PV_NUMERIC_MEDIA "application/vnd.building-carbon.pv-net-delivery+json;version=0.2.0"
#define BC_PV_NUMERIC_TOOL "carbon.pv-net-delivery-allocation"
#define BC_PV_NUMERIC_LOCATOR "pv-net-delivery-document-root-v1"
#define BC_PV_NUMERIC_STRATEGY "pv_net_delivery_allocation_v1"

typedef struct {
    const char *workspace_id, *project_id;
    yyjson_val *model, *policy, *resource_revision, *bundle, *model_review;
    yyjson_val *profile, *factor, *system;
    bool require_model_binding;
    BcStatus (*budget_step)(void *, BcError *);
    void *step_context;
} BcPvNumericContext;
bool bc_pv_numeric_is_model(yyjson_val *);
bool bc_pv_numeric_bundle_required(yyjson_val *);
BcStatus bc_pv_numeric_check(BcAllocator *, BcSchemaRegistry *, BcStringView, const BcPvSourcePin *,
    const BcPvNumericContext *, const BcPvSourceLimits *, BcJson *, BcError *);
BcStatus bc_pv_numeric_capture_validate(BcAllocator *, BcSchemaRegistry *, yyjson_val *, BcError *);
BcStatus bc_pv_numeric_capture_sources(BcAllocator *, BcSchemaRegistry *, yyjson_val *, BcJson *, BcError *);
BcStatus bc_pv_numeric_snapshot_check(BcAllocator *, BcSchemaRegistry *, yyjson_val *capture,
    yyjson_val *snapshot, BcError *);
/* No I/O or approval. Original source Evidence and exact frozen resources are
 * rederived for selected numeric models under the caller's existing budget. */
BcStatus bc_pv_numeric_validate_bundle(BcAllocator *, BcSchemaRegistry *, yyjson_val *,
    BcStatus (*step)(void *, BcError *), void *, atomic_bool *, BcError *);
#endif
