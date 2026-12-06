#ifndef BC_QUANTITY_REBASE_H
#define BC_QUANTITY_REBASE_H
#include "bc/quantity_import.h"

typedef struct {
    yyjson_val *parent_scenario;
    yyjson_val *parent_support_context, *support_context;
    yyjson_val *pinned_resources, *bridges;
} BcQuantityRebaseContext;
typedef struct {
    const char *id, *created_at, *created_by, *expires_at;
} BcQuantityRebaseMetadata;
/* Pure provenance-only gate. Every bridge contains the actual old/new
 * committed publications, their exact support contexts and the current slot.
 * No quantities, selections, evidence, material uses or resource pins change.
 * The caller resolves authorization, current heads and expiry under locks. */
BcStatus bc_quantity_rebase_preview(BcAllocator *, BcSchemaRegistry *, yyjson_val *request,
                                    const BcQuantityRebaseContext *, const BcQuantityRebaseMetadata *,
                                    BcJson *preview, BcError *);
#endif
