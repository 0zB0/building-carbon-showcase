#ifndef BC_DECLARED_MAINTENANCE_H
#define BC_DECLARED_MAINTENANCE_H
#include "bc/calculation.h"

#define BC_DECLARED_MAINTENANCE_STRATEGY "aggregate_once_at_last_covered_maintenance_v1"
typedef struct {
    size_t max_reference_checks;
    bool (*cancelled)(void *);
    void *cancellation_context;
} BcDeclaredMaintenanceLimits;

/* Pure, source-bound projection. base_context may be the actual selected BASE
 * bundle/descriptor; NULL selects the exact historical context sealed inside
 * Binding. This validates immutable receipts, not current DB heads or roles.
 * No caller-created flow, replacement stock, event-count multiplier or new
 * frozen-contract kind enters the output. Every output is independently owned. */
BcStatus bc_declared_maintenance_project(BcAllocator *, BcSchemaRegistry *, yyjson_val *binding,
    yyjson_val *base_context, const BcDeclaredMaintenanceLimits *, size_t *reference_checks,
    BcJson *projection, BcError *);
/* Exactly one projected flow/selection per selected binding, with no duplicate
 * same-scope use of its opaque factor. Empty bindings return immediately and
 * allocate/scan nothing. Call before accepting every new numerical publication. */
BcStatus bc_declared_maintenance_gate_bundle(BcAllocator *, BcSchemaRegistry *, yyjson_val *bindings,
    yyjson_val *base_bundle, const BcDeclaredMaintenanceLimits *, size_t *reference_checks, BcError *);
/* Detection only, never authority: used to reject a missing private receipt
 * for an actual recognized opt-in aggregate in a verified frozen bundle. */
bool bc_declared_maintenance_capture_required(yyjson_val *base_bundle);
#endif
