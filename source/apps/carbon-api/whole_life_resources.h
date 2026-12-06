#ifndef BC_API_WHOLE_LIFE_RESOURCES_H
#define BC_API_WHOLE_LIFE_RESOURCES_H
#include "api.h"
typedef struct {
    const char *definition;
    yyjson_val *value;
} BcWholeLifeExtraEntity;
/* Caller owns an authorized transaction. Reads include all seven types; the
 * write adapter owns six non-mapping slots. Mapping rules keep their adapter. */
BcStatus bc_api_whole_life_resource_slot(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                         const char *project_id, const char *resource_type, yyjson_val *,
                                         BcApiResponse *, BcError *);
/* Public source-backed writes verify exact original bytes before review or replay.
 * The legacy wrapper has no source store and rejects recognized PV models. */
BcStatus bc_api_whole_life_resource_slot_with_sources(BcArtifactStore *, BcStore *, BcSchemaRegistry *,
                                                      const BcApiRequest *, const char *project_id,
                                                      const char *resource_type, yyjson_val *,
                                                      BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_resource_revision(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                             const char *id, BcApiResponse *, BcError *);
/* Runtime.PolicyConfigureRequest stages these exact ModuleMapping records with
 * the explicitly requested operational_models replacement. No hidden review
 * records or resource changes are injected by this authoring operation. */
BcStatus bc_api_whole_life_resource_configure(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                              const char *project_id, yyjson_val *review_resource,
                                              const BcWholeLifeExtraEntity *, size_t extra_count,
                                              yyjson_val *policy_units, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_resource_configure_with_sources(
    BcArtifactStore *, BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *project_id,
    yyjson_val *review_resource, const BcWholeLifeExtraEntity *, size_t extra_count,
    yyjson_val *policy_units, BcApiResponse *, BcError *);
/* Metadata-only exact source authorization, also used by scenarios/freeze. */
BcStatus bc_api_whole_life_record_access(BcStore *, const char *project_id, const BcRecordRef *, BcError *);
#endif
