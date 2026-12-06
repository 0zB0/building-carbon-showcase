#ifndef BC_CALCULATION_WATER_DISPATCH_H
#define BC_CALCULATION_WATER_DISPATCH_H
#include "bc/water_cycle_sources.h"

static inline BcStatus cj_water_sources_current(BcStore *store, BcSchemaRegistry *schemas,
                                                BcArtifactStore *files, const char *project,
                                                yyjson_val *payload, yyjson_val *bundle, atomic_bool *stopped,
                                                BcError *error) {
    yyjson_val *captured = yyjson_obj_get(yyjson_obj_get(payload, "metadata"), "water_cycle_source_context");
    if (!yyjson_obj_get(bundle, "base_bundle") && !captured)
        return BC_OK;
    return bc_water_cycle_sources_current(store, schemas, files, project, captured, bundle, stopped, error);
}
#endif
