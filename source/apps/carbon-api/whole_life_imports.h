#ifndef BC_API_WHOLE_LIFE_IMPORTS_H
#define BC_API_WHOLE_LIFE_IMPORTS_H
#include "api.h"
#include "bc/jobs.h"
BcStatus bc_api_whole_life_import_prepare(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *project_id,
                                          BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_import_preview(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *import_id,
                                          BcApiResponse *, BcError *);
BcStatus bc_api_whole_life_import_commit(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                         const BcApiRequest *, const char *import_id, yyjson_val *,
                                         BcApiResponse *, BcError *);
BcStatus bc_whole_life_import_job_access(BcStore *, const char *job_id, BcError *);
BcStatus bc_whole_life_import_worker_once(const BcWorkerConfig *, bool *, BcError *);
#endif
