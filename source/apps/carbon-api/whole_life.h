#ifndef BC_API_WHOLE_LIFE_H
#define BC_API_WHOLE_LIFE_H
#include "api.h"
#include "whole_life_resources.h"
/* All handlers run inside the caller's fresh authorized transaction. */
BcStatus bc_api_whole_life_policies(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                    const char *project_id, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_policy_read(BcStore *, BcSchemaRegistry *, const char *id, BcApiResponse *,
                                       BcError *);
BcStatus bc_api_whole_life_policy_configure(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                            const char *project_id, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_policy_configure_with_sources(BcArtifactStore *, BcStore *, BcSchemaRegistry *,
                                                         const BcApiRequest *, const char *project_id,
                                                         yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_preview(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                   const char *project_id, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_preview_read(BcStore *, BcSchemaRegistry *, const char *id, BcApiResponse *,
                                        BcError *);
BcStatus bc_api_whole_life_commit(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *preview_id,
                                  yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_scenario_read(BcStore *, BcSchemaRegistry *, const char *id, BcApiResponse *,
                                         BcError *);
BcStatus bc_api_whole_life_scenarios(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                     const char *project_id, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_scenario_head(BcStore *, BcSchemaRegistry *, const char *project_id,
                                         const char *scenario_id, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_freeze(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                  const char *scenario_revision_id, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_input_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *id,
                                      BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_calculation_enqueue(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                               const BcApiRequest *, const char *project_id, yyjson_val *,
                                               BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_calculation_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                            const BcApiRequest *, const char *id, bool lines, BcApiResponse *,
                                            BcError *);
BcStatus bc_api_whole_life_assessment_reviews(BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                              const char *assessment_revision_id, BcApiResponse *, BcError *);
#endif
