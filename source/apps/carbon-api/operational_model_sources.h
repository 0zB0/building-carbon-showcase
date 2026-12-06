#ifndef BC_API_OPERATIONAL_MODEL_SOURCES_H
#define BC_API_OPERATIONAL_MODEL_SOURCES_H
#include "api.h"
/* Upload parses the exact original req->body; the dispatcher must not replace
 * it with a canonicalized JSON body before invoking this handler. */
BcStatus bc_api_operational_source_upload(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                          const BcApiRequest *, const char *project_id, BcApiResponse *,
                                          BcError *);
BcStatus bc_api_operational_source_checks_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *,
                                               const BcApiRequest *, const char *snapshot_id, BcApiResponse *,
                                               BcError *);
#endif
