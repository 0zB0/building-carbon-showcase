#ifndef BC_API_AVERAGE_REPLACEMENTS_V2_H
#define BC_API_AVERAGE_REPLACEMENTS_V2_H
#include "api.h"

BcStatus bc_api_average_v2_plan_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                        const BcApiRequest *, const char *project_id, yyjson_val *body,
                                        BcApiResponse *, BcError *);
BcStatus bc_api_average_v2_plan_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                    const char *source_plan_id, BcApiResponse *, BcError *);
BcStatus bc_api_average_v2_materials_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                         const BcApiRequest *, const char *source_plan_id, BcApiResponse *,
                                         BcError *);
BcStatus bc_api_average_v2_model_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                         const BcApiRequest *, const char *source_plan_id, yyjson_val *body,
                                         BcApiResponse *, BcError *);
BcStatus bc_api_average_v2_candidate_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                         const BcApiRequest *, const char *candidate_id, BcApiResponse *,
                                         BcError *);
BcStatus bc_api_average_v2_bind_batch(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                      const BcApiRequest *, const char *project_id, yyjson_val *body,
                                      BcApiResponse *, BcError *);
BcStatus bc_api_average_v2_binding_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                       const BcApiRequest *, const char *binding_id, BcApiResponse *,
                                       BcError *);
BcStatus bc_api_average_v2_period_summary_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                              const BcApiRequest *, const char *snapshot_id, BcApiResponse *,
                                              BcError *);
BcStatus bc_api_average_v2_period_rows_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                           const BcApiRequest *, const char *snapshot_id, BcApiResponse *,
                                           BcError *);
BcStatus bc_api_average_v2_binding_progress_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                                const BcApiRequest *, const char *source_plan_id,
                                                BcApiResponse *, BcError *);
#endif
