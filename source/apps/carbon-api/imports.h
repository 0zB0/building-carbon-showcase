#ifndef BC_API_IMPORTS_H
#define BC_API_IMPORTS_H
#include "api.h"
#include "bc/base_import_jobs.h"
BcStatus bc_api_import_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                               const char *project_id, BcApiResponse *, BcError *);
BcStatus bc_api_import_commit(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                              const char *import_id, yyjson_val *command, BcApiResponse *, BcError *);
BcStatus bc_api_import_preview(BcStore *, BcSchemaRegistry *, const BcApiRequest *, const char *import_id,
                               BcApiResponse *, BcError *);
#endif
