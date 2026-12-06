#ifndef BC_API_REPORTS_H
#define BC_API_REPORTS_H
#include "internal.h"
/* Caller owns a newly authorized transaction; every path follows the exact
 * immutable source snapshot before any FS read or successful replay. */
bool bc_report_origin_valid(const char *);
BcStatus bc_api_report_enqueue(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                               const char *, bool, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_report_read(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const char *, bool,
                            const char *, BcApiResponse *, BcError *);
BcStatus bc_api_report_transition(const BcApiConfig *, BcStore *, BcSchemaRegistry *, const BcApiRequest *,
                                  const char *, bool, yyjson_val *, BcApiResponse *, BcError *);
BcStatus bc_api_report_job_access(BcStore *, const char *, char[37], BcError *);
BcStatus bc_api_report_access(BcStore *, const char *, char[37], BcError *);
BcStatus bc_api_report_artifact_access(BcStore *, BcArtifactStore *, const char *, BcError *);
BcStatus bc_api_report_response_access(BcStore *, yyjson_val *, BcError *);
BcStatus bc_api_report_worker_once(const BcWorkerConfig *, bool *, BcError *);
#endif
