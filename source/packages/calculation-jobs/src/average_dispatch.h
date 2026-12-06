#ifndef BC_CALCULATION_AVERAGE_DISPATCH_H
#define BC_CALCULATION_AVERAGE_DISPATCH_H
#include "bc/average_replacement_sources.h"
#include "bc/average_replacements_v2_sources.h"

/* The immutable selected source/capture chooses its protocol. A v2 refusal
 * never falls back to v1, and legacy calls keep the existing v1 recipe. */
static inline BcStatus cj_average_sources_current_protocol(
    BcStore *store, BcSchemaRegistry *schemas, BcArtifactStore *files, const char *project,
    yyjson_val *payload, yyjson_val *bundle, bool *verified_v2, BcError *error) {
    if (verified_v2)
        *verified_v2 = false;
    bool handled = false;
    BcStatus status =
        bc_average_v2_sources_current(store, schemas, files, project, payload, bundle, &handled, error);
    if (status == BC_OK && handled && verified_v2)
        *verified_v2 = true;
    if (status == BC_OK && !handled)
        status =
            bc_average_replacement_sources_current(store, schemas, files, project, payload, bundle, error);
    return status;
}
static inline BcStatus cj_average_sources_current(BcStore *store, BcSchemaRegistry *schemas,
                                                  BcArtifactStore *files, const char *project,
                                                  yyjson_val *payload, yyjson_val *bundle, BcError *error) {
    return cj_average_sources_current_protocol(store, schemas, files, project, payload, bundle, NULL, error);
}
static inline BcStatus cj_average_sources_publish(BcStore *store, BcSchemaRegistry *schemas,
                                                  BcArtifactStore *files, const char *project,
                                                  yyjson_val *payload, yyjson_val *bundle,
                                                  yyjson_val *snapshot, const BcRecordRef *index,
                                                  atomic_bool *stopped, BcError *error) {
    bool handled = false;
    BcStatus status = bc_average_v2_sources_publish(store, schemas, files, project, payload, bundle, snapshot,
                                                    index, stopped, &handled, error);
    if (status == BC_OK && !handled)
        status = bc_average_replacement_sources_publish(store, schemas, files, project, payload, bundle,
                                                        snapshot, index, stopped, error);
    return status;
}
static inline BcStatus cj_average_snapshot_guard(BcStore *store, BcSchemaRegistry *schemas,
                                                 BcArtifactStore *files, const char *snapshot_id,
                                                 BcError *error) {
    bool handled = false;
    BcStatus status =
        bc_average_v2_sources_snapshot_guard(store, schemas, files, snapshot_id, &handled, error);
    if (status == BC_OK && !handled)
        status = bc_average_replacement_sources_snapshot_guard(store, schemas, files, snapshot_id, error);
    return status;
}
#endif
