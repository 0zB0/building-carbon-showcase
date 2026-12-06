#ifndef BC_API_EPD_SOURCE_SETS_H
#define BC_API_EPD_SOURCE_SETS_H
#include "api.h"
#include "bc/epd_source_set_store.h"
#include "bc/scenarios.h"
BcStatus bc_api_epd_source_sets(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,
                                const char *project_id,yyjson_val *,BcApiResponse *,BcError *);
BcStatus bc_api_epd_source_set(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,
                               const char *source_set_id,BcApiResponse *,BcError *);
BcStatus bc_api_epd_source_set_review(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,
                                      const char *source_set_id,yyjson_val *,BcApiResponse *,BcError *);
BcStatus bc_api_epd_programme_status(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,
                                     const char *source_set_id,yyjson_val *,BcApiResponse *,BcError *);
BcStatus bc_api_epd_source_facts(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                 const BcScenarioSources *,BcJson *,BcError *);
BcStatus bc_api_epd_source_capture(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                   const BcScenarioSources *,yyjson_val *facts,const char *id,
                                   const char *created_at,BcJson *,BcError *);
#endif
