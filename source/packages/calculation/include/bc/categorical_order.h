#ifndef BC_CATEGORICAL_ORDER_H
#define BC_CATEGORICAL_ORDER_H
#include "bc/json.h"

/* Opt-in ProfileRule strategy categorical_class_order_v1, revision 1. The
 * profile's immutable ID/hash pins this project convention; no class order is
 * inferred from labels. The structures below are private C views, not DTOs. */
#define BC_CATEGORICAL_MAX_REGISTRIES 64u
#define BC_CATEGORICAL_MAX_CLASSES 256u
#define BC_CATEGORICAL_MARKER_BYTES 129u
#define BC_CATEGORICAL_MARKER_PREFIX "mapping.ordinal_registry."
typedef struct {
    yyjson_val *rule, *property_namespace, *property_id, *property_revision, *classes;
} BcCategoricalOrderEntry;
typedef BcStatus (*BcCategoricalOrderStep)(void *);
typedef struct {
    yyjson_val *profile;
    size_t count;
    BcCategoricalOrderStep step;
    void *step_context;
    BcCategoricalOrderEntry entries[BC_CATEGORICAL_MAX_REGISTRIES];
} BcCategoricalOrderRegistry;
typedef enum {
    BC_CATEGORICAL_NOT_REQUIRED,
    BC_CATEGORICAL_MISSING_REGISTRY,
    BC_CATEGORICAL_UNVERIFIED,
    BC_CATEGORICAL_UNKNOWN_LABEL,
    BC_CATEGORICAL_UNSUPPORTED_COMPARATOR,
    BC_CATEGORICAL_ORDERED
} BcCategoricalOrderState;
typedef struct {
    BcCategoricalOrderState state;
    int order;
    yyjson_val *rule;
} BcCategoricalOrderResult;

BcStatus bc_categorical_order_registry(yyjson_val *profile, BcCategoricalOrderRegistry *,
                                       BcCategoricalOrderStep, void *, BcError *);
bool bc_categorical_order_required(yyjson_val *requirement);
BcStatus bc_categorical_order_requirements(const BcCategoricalOrderRegistry *, yyjson_val *application,
                                           bool *required, BcError *);
bool bc_categorical_order_marked(yyjson_val *mapping);
BcStatus bc_categorical_order_compare(const BcCategoricalOrderRegistry *, yyjson_val *requirement,
                                       yyjson_val *actual, BcCategoricalOrderResult *, BcError *);
BcStatus bc_categorical_order_marker(const BcCategoricalOrderRegistry *,
                                      char out[BC_CATEGORICAL_MARKER_BYTES], BcError *);
/* Called by both source factory and frozen BASE calculation. A compatible flag
 * or edited reason cannot replace exact profile pin and actual registered rank. */
BcStatus bc_categorical_order_mapping(const BcCategoricalOrderRegistry *, yyjson_val *application,
                                       yyjson_val *rule_application, yyjson_val *product,
                                       yyjson_val *mapping, BcError *);
#endif
