#ifndef BC_API_PHYSICAL_PREVIEWS_H
#define BC_API_PHYSICAL_PREVIEWS_H
#include "scenario_store.h"
#include "bc/scenario_commands.h"
BcStatus bc_api_physical_preview_publish(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const char *,
                                         yyjson_val *,yyjson_val *,const BcScenarioCommandContext *,
                                         const BcScenarioCommandMetadata *,BcError *);
BcStatus bc_api_physical_preview_records(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,
                                         const char *,BcApiResponse *,BcError *);
BcStatus bc_api_physical_lifecycle_write(const BcApiConfig *,BcStore *,BcSchemaRegistry *,const BcApiRequest *,
                                         const char *,yyjson_val *,BcApiResponse *,BcError *);
#endif
