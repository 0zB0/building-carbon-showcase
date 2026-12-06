#ifndef BC_API_WATER_CYCLES_H
#define BC_API_WATER_CYCLES_H
#include "api.h"
BcStatus bc_api_water_cycle_source_upload(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *project_id, BcApiResponse *,
                                          BcError *);
BcStatus bc_api_water_cycle_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                    const char *project_id, BcApiResponse *, BcError *);
BcStatus bc_api_water_cycle_model_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                      const BcApiRequest *, const char *model_id, BcApiResponse *, BcError *);
BcStatus bc_api_water_cycle_review(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                   const char *model_id, BcApiResponse *, BcError *);
BcStatus bc_api_water_cycle_bind(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                 const char *model_id, BcApiResponse *, BcError *);
BcStatus bc_api_water_cycle_binding_get(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                        const BcApiRequest *, const char *binding_id, BcApiResponse *,
                                        BcError *);
BcStatus bc_api_water_cycle_binding_sources(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                            const BcApiRequest *, const char *model_id, BcApiResponse *,
                                            BcError *);
BcStatus bc_api_water_cycle_source_checks(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *snapshot_id, BcApiResponse *,
                                          BcError *);
#endif
